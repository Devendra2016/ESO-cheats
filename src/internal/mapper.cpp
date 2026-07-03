#include "mapper.h"
#include "../security/syscalls.h"
#include "../security/hash_imports.h"
#include <cstring>

bool ManualMapper::MapDll(ProcessHandle& proc, const std::vector<uint8_t>& dllBytes) {
    if (dllBytes.size() < sizeof(IMAGE_DOS_HEADER)) return false;

    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(dllBytes.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(dllBytes.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return false;

    SIZE_T imageSize = nt->OptionalHeader.SizeOfImage;
    PVOID remoteAlloc = nullptr;
    NTSTATUS st = SysNtAllocateVirtualMemory(
        proc.Handle(), &remoteAlloc, 0, &imageSize,
        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (st < 0 || !remoteAlloc) return false;

    auto remoteBase = static_cast<uint8_t*>(remoteAlloc);
    intptr_t delta = reinterpret_cast<intptr_t>(remoteBase) -
                     static_cast<intptr_t>(nt->OptionalHeader.ImageBase);

    // Write PE headers to remote
    proc.WriteRaw(remoteBase, dllBytes.data(), nt->OptionalHeader.SizeOfHeaders);

    if (!CopySections(proc, remoteBase, dllBytes.data(), dos->e_lfanew))
        return false;

    if (delta != 0) {
        if (!ProcessRelocations(proc, remoteBase, dllBytes.data(), dos->e_lfanew, delta))
            return false;
    }

    if (!ResolveImports(proc, remoteBase, dllBytes.data(), dos->e_lfanew))
        return false;

    if (!ProcessTlsCallbacks(proc, remoteBase, dllBytes.data(), dos->e_lfanew, delta))
        return false;

    if (!SetSectionProtections(proc, remoteBase, dllBytes.data(), dos->e_lfanew))
        return false;

    uintptr_t entryRva = nt->OptionalHeader.AddressOfEntryPoint;
    if (entryRva) {
        if (!CallEntryPoint(proc, remoteBase, entryRva))
            return false;
    }

    EraseHeaders(proc, remoteBase);
    return true;
}

bool ManualMapper::CopySections(ProcessHandle& proc, uint8_t* remoteBase,
                                const uint8_t* rawDll, uintptr_t ntOffset) {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(rawDll + ntOffset);
    auto sec = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (sec[i].SizeOfRawData == 0) continue;
        if (!proc.WriteRaw(remoteBase + sec[i].VirtualAddress,
                           rawDll + sec[i].PointerToRawData,
                           sec[i].SizeOfRawData))
            return false;
    }
    return true;
}

bool ManualMapper::ProcessRelocations(ProcessHandle& proc, uint8_t* remoteBase,
                                      const uint8_t* rawDll, uintptr_t ntOffset,
                                      intptr_t delta) {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(rawDll + ntOffset);
    auto& relocDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (!relocDir.VirtualAddress || !relocDir.Size) return true;

    auto block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(rawDll + relocDir.VirtualAddress);
    // Walk raw image to find the section containing reloc RVA
    auto sec = IMAGE_FIRST_SECTION(nt);
    const uint8_t* relocData = nullptr;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (relocDir.VirtualAddress >= sec[i].VirtualAddress &&
            relocDir.VirtualAddress < sec[i].VirtualAddress + sec[i].SizeOfRawData) {
            relocData = rawDll + sec[i].PointerToRawData +
                        (relocDir.VirtualAddress - sec[i].VirtualAddress);
            break;
        }
    }
    if (!relocData) return false;

    block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(relocData);
    const uint8_t* end = relocData + relocDir.Size;

    while (reinterpret_cast<const uint8_t*>(block) < end && block->SizeOfBlock > 0) {
        DWORD count = (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
        auto entries = reinterpret_cast<const WORD*>(
            reinterpret_cast<const uint8_t*>(block) + sizeof(IMAGE_BASE_RELOCATION));

        for (DWORD i = 0; i < count; ++i) {
            WORD type   = entries[i] >> 12;
            WORD offset = entries[i] & 0xFFF;

            if (type == IMAGE_REL_BASED_DIR64) {
                uintptr_t patchAddr = reinterpret_cast<uintptr_t>(remoteBase) +
                                      block->VirtualAddress + offset;
                uint64_t value = 0;
                proc.Read(patchAddr, &value, sizeof(value));
                value += delta;
                proc.Write(patchAddr, &value, sizeof(value));
            } else if (type == IMAGE_REL_BASED_HIGHLOW) {
                uintptr_t patchAddr = reinterpret_cast<uintptr_t>(remoteBase) +
                                      block->VirtualAddress + offset;
                uint32_t value = 0;
                proc.Read(patchAddr, &value, sizeof(value));
                value += static_cast<uint32_t>(delta);
                proc.Write(patchAddr, &value, sizeof(value));
            }
            // IMAGE_REL_BASED_ABSOLUTE = padding, skip
        }

        block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(
            reinterpret_cast<const uint8_t*>(block) + block->SizeOfBlock);
    }
    return true;
}

bool ManualMapper::ResolveImports(ProcessHandle& proc, uint8_t* remoteBase,
                                  const uint8_t* rawDll, uintptr_t ntOffset) {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(rawDll + ntOffset);
    auto& importDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!importDir.VirtualAddress || !importDir.Size) return true;

    // Find the section containing import RVA to index into raw data
    auto sec = IMAGE_FIRST_SECTION(nt);
    const uint8_t* importBase = nullptr;
    DWORD importSectionRva = 0;
    DWORD importSectionRaw = 0;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (importDir.VirtualAddress >= sec[i].VirtualAddress &&
            importDir.VirtualAddress < sec[i].VirtualAddress + sec[i].SizeOfRawData) {
            importSectionRva = sec[i].VirtualAddress;
            importSectionRaw = sec[i].PointerToRawData;
            importBase = rawDll + importSectionRaw +
                         (importDir.VirtualAddress - importSectionRva);
            break;
        }
    }
    if (!importBase) return false;

    auto desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(importBase);

    while (desc->Name) {
        const char* modName = reinterpret_cast<const char*>(
            rawDll + importSectionRaw + (desc->Name - importSectionRva));

        uintptr_t modBase = RemoteGetModuleBase(proc, modName);
        if (!modBase) return false;

        const auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA64*>(
            rawDll + importSectionRaw + (desc->OriginalFirstThunk - importSectionRva));

        uintptr_t iatAddr = reinterpret_cast<uintptr_t>(remoteBase) + desc->FirstThunk;

        while (origThunk->u1.AddressOfData) {
            uintptr_t resolved = 0;

            if (origThunk->u1.Ordinal & IMAGE_ORDINAL_FLAG64) {
                // Ordinal import — not common in game DLLs but handle it
                WORD ordinal = static_cast<WORD>(origThunk->u1.Ordinal & 0xFFFF);
                resolved = RemoteGetProcAddress(proc, modBase,
                    reinterpret_cast<const char*>(static_cast<uintptr_t>(ordinal)));
            } else {
                auto hint = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
                    rawDll + importSectionRaw +
                    (static_cast<DWORD>(origThunk->u1.AddressOfData) - importSectionRva));
                resolved = RemoteGetProcAddress(proc, modBase, hint->Name);
            }

            if (!resolved) return false;

            proc.Write(iatAddr, &resolved, sizeof(resolved));

            ++origThunk;
            iatAddr += sizeof(uint64_t);
        }

        ++desc;
    }
    return true;
}

bool ManualMapper::ProcessTlsCallbacks(ProcessHandle& proc, uint8_t* remoteBase,
                                       const uint8_t* rawDll, uintptr_t ntOffset,
                                       intptr_t delta) {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(rawDll + ntOffset);
    auto& tlsDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    if (!tlsDir.VirtualAddress || !tlsDir.Size) return true;

    // Read TLS directory from remote (relocations already applied)
    IMAGE_TLS_DIRECTORY64 tls{};
    proc.Read(reinterpret_cast<uintptr_t>(remoteBase) + tlsDir.VirtualAddress,
              &tls, sizeof(tls));

    if (!tls.AddressOfCallBacks) return true;

    uintptr_t cbAddr = tls.AddressOfCallBacks;
    uintptr_t cb = 0;
    while (true) {
        proc.Read(cbAddr, &cb, sizeof(cb));
        if (!cb) break;

        // Each callback has same signature as DllMain
        // Build shellcode: call cb(remoteBase, DLL_PROCESS_ATTACH, 0); ret
        uint8_t shell[] = {
            0x48, 0xB9, 0,0,0,0,0,0,0,0,   // mov rcx, remoteBase
            0xBA, 0x01, 0x00, 0x00, 0x00,    // mov edx, DLL_PROCESS_ATTACH
            0x4D, 0x31, 0xC0,                // xor r8, r8
            0x48, 0xB8, 0,0,0,0,0,0,0,0,    // mov rax, callback
            0xFF, 0xD0,                      // call rax
            0xC3                             // ret
        };
        *reinterpret_cast<uint64_t*>(shell + 2) = reinterpret_cast<uint64_t>(remoteBase);
        *reinterpret_cast<uint64_t*>(shell + 20) = cb;

        SIZE_T shellSize = sizeof(shell);
        PVOID shellMem = nullptr;
        SysNtAllocateVirtualMemory(proc.Handle(), &shellMem, 0, &shellSize,
                                   MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!shellMem) return false;

        proc.WriteRaw(shellMem, shell, sizeof(shell));

        HANDLE hThread = nullptr;
        SysNtCreateThreadEx(&hThread, THREAD_ALL_ACCESS, nullptr,
                            proc.Handle(), shellMem, nullptr, 0, 0, 0, 0, nullptr);
        if (hThread) {
            WaitForSingleObject(hThread, 5000);
            CloseHandle(hThread);
        }

        SIZE_T zero = 0;
        SysNtFreeVirtualMemory(proc.Handle(), &shellMem, &zero, MEM_RELEASE);

        cbAddr += sizeof(uint64_t);
    }
    return true;
}

bool ManualMapper::SetSectionProtections(ProcessHandle& proc, uint8_t* remoteBase,
                                         const uint8_t* rawDll, uintptr_t ntOffset) {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(rawDll + ntOffset);
    auto sec = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (sec[i].Misc.VirtualSize == 0) continue;

        DWORD prot = PAGE_NOACCESS;
        DWORD ch = sec[i].Characteristics;

        bool r = (ch & IMAGE_SCN_MEM_READ)    != 0;
        bool w = (ch & IMAGE_SCN_MEM_WRITE)   != 0;
        bool x = (ch & IMAGE_SCN_MEM_EXECUTE) != 0;

        if (x && w && r) prot = PAGE_EXECUTE_READWRITE;
        else if (x && r)  prot = PAGE_EXECUTE_READ;
        else if (x)       prot = PAGE_EXECUTE;
        else if (w && r)  prot = PAGE_READWRITE;
        else if (r)       prot = PAGE_READONLY;

        PVOID base = remoteBase + sec[i].VirtualAddress;
        SIZE_T size = sec[i].Misc.VirtualSize;
        ULONG old = 0;
        SysNtProtectVirtualMemory(proc.Handle(), &base, &size, prot, &old);
    }
    return true;
}

bool ManualMapper::CallEntryPoint(ProcessHandle& proc, uint8_t* remoteBase,
                                  uintptr_t entryRva) {
    // Shellcode: call DllMain(hModule, DLL_PROCESS_ATTACH, nullptr); ret
    uint8_t shell[] = {
        0x48, 0xB9, 0,0,0,0,0,0,0,0,   // mov rcx, remoteBase (hModule)
        0xBA, 0x01, 0x00, 0x00, 0x00,    // mov edx, DLL_PROCESS_ATTACH
        0x4D, 0x31, 0xC0,                // xor r8, r8
        0x48, 0xB8, 0,0,0,0,0,0,0,0,    // mov rax, entryPoint
        0xFF, 0xD0,                      // call rax
        0xC3                             // ret
    };
    *reinterpret_cast<uint64_t*>(shell + 2) = reinterpret_cast<uint64_t>(remoteBase);
    *reinterpret_cast<uint64_t*>(shell + 20) =
        reinterpret_cast<uint64_t>(remoteBase) + entryRva;

    SIZE_T shellSize = sizeof(shell);
    PVOID shellMem = nullptr;
    NTSTATUS st = SysNtAllocateVirtualMemory(proc.Handle(), &shellMem, 0, &shellSize,
                                              MEM_COMMIT | MEM_RESERVE,
                                              PAGE_EXECUTE_READWRITE);
    if (st < 0 || !shellMem) return false;

    proc.WriteRaw(shellMem, shell, sizeof(shell));

    HANDLE hThread = nullptr;
    st = SysNtCreateThreadEx(&hThread, THREAD_ALL_ACCESS, nullptr,
                              proc.Handle(), shellMem, nullptr, 0, 0, 0, 0, nullptr);
    if (st < 0 || !hThread) return false;

    WaitForSingleObject(hThread, 10000);
    CloseHandle(hThread);

    SIZE_T zero = 0;
    SysNtFreeVirtualMemory(proc.Handle(), &shellMem, &zero, MEM_RELEASE);
    return true;
}

void ManualMapper::EraseHeaders(ProcessHandle& proc, uint8_t* remoteBase) {
    uint8_t zeros[0x1000]{};
    proc.WriteRaw(remoteBase, zeros, sizeof(zeros));
}

uintptr_t ManualMapper::RemoteGetModuleBase(ProcessHandle& proc, const char* modName) {
    return proc.GetModuleBase(modName);
}

uintptr_t ManualMapper::RemoteGetProcAddress(ProcessHandle& proc, uintptr_t moduleBase,
                                              const char* funcName) {
    IMAGE_DOS_HEADER dos{};
    proc.Read(moduleBase, &dos, sizeof(dos));

    IMAGE_NT_HEADERS64 nt{};
    proc.Read(moduleBase + dos.e_lfanew, &nt, sizeof(nt));

    auto& exportDir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!exportDir.VirtualAddress) return 0;

    IMAGE_EXPORT_DIRECTORY exp{};
    proc.Read(moduleBase + exportDir.VirtualAddress, &exp, sizeof(exp));

    // Read all three export arrays
    std::vector<DWORD> functions(exp.NumberOfFunctions);
    std::vector<DWORD> names(exp.NumberOfNames);
    std::vector<WORD> ordinals(exp.NumberOfNames);

    proc.Read(moduleBase + exp.AddressOfFunctions,
              functions.data(), functions.size() * sizeof(DWORD));
    proc.Read(moduleBase + exp.AddressOfNames,
              names.data(), names.size() * sizeof(DWORD));
    proc.Read(moduleBase + exp.AddressOfNameOrdinals,
              ordinals.data(), ordinals.size() * sizeof(WORD));

    // Check if importing by ordinal
    if (reinterpret_cast<uintptr_t>(funcName) <= 0xFFFF) {
        WORD ord = static_cast<WORD>(reinterpret_cast<uintptr_t>(funcName));
        WORD idx = ord - static_cast<WORD>(exp.Base);
        if (idx < exp.NumberOfFunctions)
            return moduleBase + functions[idx];
        return 0;
    }

    // Import by name
    for (DWORD i = 0; i < exp.NumberOfNames; ++i) {
        char name[256]{};
        proc.Read(moduleBase + names[i], name, sizeof(name) - 1);

        if (strcmp(name, funcName) == 0) {
            WORD idx = ordinals[i];
            if (idx < exp.NumberOfFunctions)
                return moduleBase + functions[idx];
        }
    }
    return 0;
}
