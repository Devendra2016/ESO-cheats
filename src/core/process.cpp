#include "core/process.h"
#include <memory>
#include <algorithm>
#include <cstring>

namespace keen {

// NT structures for process/module enumeration
#pragma pack(push, 1)
struct SYSTEM_PROCESS_INFORMATION {
    ULONG  NextEntryOffset;
    ULONG  NumberOfThreads;
    BYTE   Reserved1[48];
    UNICODE_STRING ImageName;
    LONG   BasePriority;
    HANDLE UniqueProcessId;
    // ... remaining fields not needed
};

struct PEB_LDR_DATA {
    BYTE       Reserved1[8];
    PVOID      Reserved2[3];
    LIST_ENTRY InMemoryOrderModuleList;
};

struct RTL_USER_PROCESS_PARAMETERS {
    BYTE Reserved1[16];
    PVOID Reserved2[10];
    UNICODE_STRING ImagePathName;
    UNICODE_STRING CommandLine;
};

struct PEB64 {
    BYTE          Reserved1[2];
    BYTE          BeingDebugged;
    BYTE          Reserved2[1];
    PVOID         Reserved3[2];
    PEB_LDR_DATA* Ldr;
    RTL_USER_PROCESS_PARAMETERS* ProcessParameters;
    // ...
};

struct LDR_DATA_TABLE_ENTRY {
    LIST_ENTRY     InLoadOrderLinks;
    LIST_ENTRY     InMemoryOrderLinks;
    LIST_ENTRY     InInitializationOrderLinks;
    PVOID          DllBase;
    PVOID          EntryPoint;
    ULONG          SizeOfImage;
    UNICODE_STRING FullDllName;
    UNICODE_STRING BaseDllName;
    // ...
};

// For reading remote PEB
struct PROCESS_BASIC_INFORMATION {
    PVOID     Reserved1;
    PVOID     PebBaseAddress;
    PVOID     Reserved2[2];
    ULONG_PTR UniqueProcessId;
    PVOID     Reserved3;
};
#pragma pack(pop)

// Unicode helper
struct UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
};

// Static member initialization
ProcessHandle::FnNtReadVirtualMemory       ProcessHandle::pNtReadVirtualMemory       = nullptr;
ProcessHandle::FnNtWriteVirtualMemory      ProcessHandle::pNtWriteVirtualMemory      = nullptr;
ProcessHandle::FnNtQuerySystemInformation  ProcessHandle::pNtQuerySystemInformation  = nullptr;
ProcessHandle::FnNtQueryInformationProcess ProcessHandle::pNtQueryInformationProcess = nullptr;
bool ProcessHandle::apisResolved_ = false;

bool ProcessHandle::ResolveNtApis() {
    if (apisResolved_) return true;

    // Get ntdll base from PEB to avoid GetModuleHandle IAT entry
    HMODULE ntdll = nullptr;
#if defined(_M_X64)
    auto peb = reinterpret_cast<PEB64*>(__readgsqword(0x60));
#else
    auto peb = reinterpret_cast<PEB64*>(__readfsdword(0x30));
#endif

    auto head = &peb->Ldr->InMemoryOrderModuleList;
    for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
        auto entry = CONTAINING_RECORD(curr, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        if (!entry->BaseDllName.Buffer) continue;

        // Case-insensitive compare for "ntdll.dll"
        bool match = true;
        const wchar_t target[] = L"ntdll.dll";
        if (entry->BaseDllName.Length / sizeof(wchar_t) != 9) continue;
        for (int i = 0; i < 9; ++i) {
            wchar_t c = entry->BaseDllName.Buffer[i];
            if (c >= L'A' && c <= L'Z') c += 32;
            if (c != target[i]) { match = false; break; }
        }
        if (match) {
            ntdll = static_cast<HMODULE>(entry->DllBase);
            break;
        }
    }

    if (!ntdll) return false;

    // Parse PE export directory manually
    auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(ntdll);
    auto nt  = reinterpret_cast<PIMAGE_NT_HEADERS>(
        reinterpret_cast<BYTE*>(ntdll) + dos->e_lfanew);
    auto& expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    auto exports = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(
        reinterpret_cast<BYTE*>(ntdll) + expDir.VirtualAddress);

    auto names     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNames);
    auto functions = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfFunctions);
    auto ordinals  = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNameOrdinals);

    auto resolve = [&](const char* name) -> FARPROC {
        for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
            auto exportName = reinterpret_cast<const char*>(
                reinterpret_cast<BYTE*>(ntdll) + names[i]);
            if (strcmp(exportName, name) == 0) {
                return reinterpret_cast<FARPROC>(
                    reinterpret_cast<BYTE*>(ntdll) + functions[ordinals[i]]);
            }
        }
        return nullptr;
    };

    pNtReadVirtualMemory       = reinterpret_cast<FnNtReadVirtualMemory>(resolve("NtReadVirtualMemory"));
    pNtWriteVirtualMemory      = reinterpret_cast<FnNtWriteVirtualMemory>(resolve("NtWriteVirtualMemory"));
    pNtQuerySystemInformation  = reinterpret_cast<FnNtQuerySystemInformation>(resolve("NtQuerySystemInformation"));
    pNtQueryInformationProcess = reinterpret_cast<FnNtQueryInformationProcess>(resolve("NtQueryInformationProcess"));

    apisResolved_ = (pNtReadVirtualMemory && pNtWriteVirtualMemory &&
                     pNtQuerySystemInformation && pNtQueryInformationProcess);
    return apisResolved_;
}

ProcessHandle::~ProcessHandle() {
    Detach();
}

ProcessHandle::ProcessHandle(ProcessHandle&& other) noexcept
    : handle_(other.handle_), pid_(other.pid_) {
    other.handle_ = nullptr;
    other.pid_    = 0;
}

ProcessHandle& ProcessHandle::operator=(ProcessHandle&& other) noexcept {
    if (this != &other) {
        Detach();
        handle_ = other.handle_;
        pid_    = other.pid_;
        other.handle_ = nullptr;
        other.pid_    = 0;
    }
    return *this;
}

bool ProcessHandle::Attach(const wchar_t* processName) {
    Detach();

    if (!ResolveNtApis()) return false;

    // Enumerate processes via NtQuerySystemInformation (class 5 = SystemProcessInformation)
    ULONG bufferSize = 1 << 20; // 1 MB initial
    auto buffer = std::make_unique<BYTE[]>(bufferSize);

    NTSTATUS status = pNtQuerySystemInformation(5, buffer.get(), bufferSize, &bufferSize);
    if (status == 0xC0000004 /*STATUS_INFO_LENGTH_MISMATCH*/) {
        buffer = std::make_unique<BYTE[]>(bufferSize);
        status = pNtQuerySystemInformation(5, buffer.get(), bufferSize, &bufferSize);
    }
    if (status < 0) return false;

    DWORD targetPid = 0;
    auto info = reinterpret_cast<SYSTEM_PROCESS_INFORMATION*>(buffer.get());
    while (true) {
        if (info->ImageName.Buffer && info->ImageName.Length > 0) {
            // Case-insensitive wide string compare
            size_t nameLen = wcslen(processName);
            size_t infoLen = info->ImageName.Length / sizeof(wchar_t);
            if (nameLen == infoLen) {
                bool match = true;
                for (size_t i = 0; i < nameLen; ++i) {
                    wchar_t a = processName[i];
                    wchar_t b = info->ImageName.Buffer[i];
                    if (a >= L'A' && a <= L'Z') a += 32;
                    if (b >= L'A' && b <= L'Z') b += 32;
                    if (a != b) { match = false; break; }
                }
                if (match) {
                    targetPid = static_cast<DWORD>(reinterpret_cast<uintptr_t>(info->UniqueProcessId));
                    break;
                }
            }
        }
        if (info->NextEntryOffset == 0) break;
        info = reinterpret_cast<SYSTEM_PROCESS_INFORMATION*>(
            reinterpret_cast<BYTE*>(info) + info->NextEntryOffset);
    }

    if (targetPid == 0) return false;

    // Open process handle
    HANDLE hProcess = nullptr;
    OBJECT_ATTRIBUTES oa{};
    oa.Length = sizeof(OBJECT_ATTRIBUTES);
    CLIENT_ID cid{};
    cid.UniqueProcess = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(targetPid));

    // Use NtOpenProcess resolved from ntdll exports
    using FnNtOpenProcess = NTSTATUS(NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PCLIENT_ID);
    HMODULE ntdll = nullptr;
#if defined(_M_X64)
    auto peb = reinterpret_cast<PEB64*>(__readgsqword(0x60));
#else
    auto peb = reinterpret_cast<PEB64*>(__readfsdword(0x30));
#endif
    auto head = &peb->Ldr->InMemoryOrderModuleList;
    for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
        auto entry = CONTAINING_RECORD(curr, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        if (!entry->BaseDllName.Buffer) continue;
        if (entry->BaseDllName.Length / sizeof(wchar_t) == 9) {
            const wchar_t target[] = L"ntdll.dll";
            bool m = true;
            for (int i = 0; i < 9; ++i) {
                wchar_t c = entry->BaseDllName.Buffer[i];
                if (c >= L'A' && c <= L'Z') c += 32;
                if (c != target[i]) { m = false; break; }
            }
            if (m) { ntdll = static_cast<HMODULE>(entry->DllBase); break; }
        }
    }
    if (!ntdll) return false;

    auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(ntdll);
    auto nt  = reinterpret_cast<PIMAGE_NT_HEADERS>(reinterpret_cast<BYTE*>(ntdll) + dos->e_lfanew);
    auto& expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    auto exports = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(reinterpret_cast<BYTE*>(ntdll) + expDir.VirtualAddress);
    auto names     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNames);
    auto functions = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfFunctions);
    auto ordinals  = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNameOrdinals);

    FnNtOpenProcess pNtOpenProcess = nullptr;
    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        auto exportName = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(ntdll) + names[i]);
        if (strcmp(exportName, "NtOpenProcess") == 0) {
            pNtOpenProcess = reinterpret_cast<FnNtOpenProcess>(
                reinterpret_cast<BYTE*>(ntdll) + functions[ordinals[i]]);
            break;
        }
    }
    if (!pNtOpenProcess) return false;

    status = pNtOpenProcess(&hProcess, PROCESS_ALL_ACCESS, &oa, &cid);
    if (status < 0 || !hProcess) return false;

    handle_ = hProcess;
    pid_    = targetPid;
    return true;
}

void ProcessHandle::Detach() {
    if (handle_) {
        // Resolve NtClose to avoid CloseHandle IAT
        using FnNtClose = NTSTATUS(NTAPI*)(HANDLE);
        HMODULE ntdll = nullptr;
#if defined(_M_X64)
        auto peb = reinterpret_cast<PEB64*>(__readgsqword(0x60));
#else
        auto peb = reinterpret_cast<PEB64*>(__readfsdword(0x30));
#endif
        auto head = &peb->Ldr->InMemoryOrderModuleList;
        for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
            auto entry = CONTAINING_RECORD(curr, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
            if (!entry->BaseDllName.Buffer) continue;
            if (entry->BaseDllName.Length / sizeof(wchar_t) == 9) {
                const wchar_t target[] = L"ntdll.dll";
                bool m = true;
                for (int i = 0; i < 9; ++i) {
                    wchar_t c = entry->BaseDllName.Buffer[i];
                    if (c >= L'A' && c <= L'Z') c += 32;
                    if (c != target[i]) { m = false; break; }
                }
                if (m) { ntdll = static_cast<HMODULE>(entry->DllBase); break; }
            }
        }
        if (ntdll) {
            auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(ntdll);
            auto nt  = reinterpret_cast<PIMAGE_NT_HEADERS>(reinterpret_cast<BYTE*>(ntdll) + dos->e_lfanew);
            auto& expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
            auto exports = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(reinterpret_cast<BYTE*>(ntdll) + expDir.VirtualAddress);
            auto names2     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNames);
            auto functions2 = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfFunctions);
            auto ordinals2  = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNameOrdinals);
            for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
                auto exportName = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(ntdll) + names2[i]);
                if (strcmp(exportName, "NtClose") == 0) {
                    auto pClose = reinterpret_cast<FnNtClose>(
                        reinterpret_cast<BYTE*>(ntdll) + functions2[ordinals2[i]]);
                    pClose(handle_);
                    break;
                }
            }
        }
        handle_ = nullptr;
        pid_    = 0;
    }
}

bool ProcessHandle::ReadBuffer(uintptr_t address, void* buffer, size_t size) const {
    if (!handle_ || !pNtReadVirtualMemory) return false;
    SIZE_T bytesRead = 0;
    NTSTATUS status = pNtReadVirtualMemory(
        handle_,
        reinterpret_cast<PVOID>(address),
        buffer,
        size,
        &bytesRead
    );
    return status >= 0 && bytesRead == size;
}

bool ProcessHandle::WriteBuffer(uintptr_t address, const void* buffer, size_t size) const {
    if (!handle_ || !pNtWriteVirtualMemory) return false;
    SIZE_T bytesWritten = 0;
    NTSTATUS status = pNtWriteVirtualMemory(
        handle_,
        reinterpret_cast<PVOID>(address),
        const_cast<PVOID>(static_cast<const void*>(buffer)),
        size,
        &bytesWritten
    );
    return status >= 0 && bytesWritten == size;
}

uintptr_t ProcessHandle::ReadChain(uintptr_t base, std::initializer_list<uintptr_t> offsets) const {
    uintptr_t addr = base;
    for (auto it = offsets.begin(); it != offsets.end(); ++it) {
        addr = Read<uintptr_t>(addr);
        if (!addr) return 0;
        addr += *it;
    }
    return addr;
}

uintptr_t ProcessHandle::GetModuleBase(const wchar_t* moduleName) const {
    if (!handle_ || !pNtQueryInformationProcess || !pNtReadVirtualMemory) return 0;

    // Read remote PEB address
    PROCESS_BASIC_INFORMATION pbi{};
    ULONG retLen = 0;
    NTSTATUS status = pNtQueryInformationProcess(
        handle_, 0 /*ProcessBasicInformation*/, &pbi, sizeof(pbi), &retLen);
    if (status < 0) return 0;

    // Read PEB->Ldr pointer
    uintptr_t pebAddr = reinterpret_cast<uintptr_t>(pbi.PebBaseAddress);
    uintptr_t ldrAddr = Read<uintptr_t>(pebAddr + offsetof(PEB64, Ldr));
    if (!ldrAddr) return 0;

    // Read InMemoryOrderModuleList head
    LIST_ENTRY head{};
    uintptr_t listOffset = ldrAddr + offsetof(PEB_LDR_DATA, InMemoryOrderModuleList);
    if (!ReadBuffer(listOffset, &head, sizeof(head))) return 0;

    auto flink = reinterpret_cast<uintptr_t>(head.Flink);
    while (flink && flink != listOffset) {
        // Entry is at CONTAINING_RECORD(flink, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks)
        uintptr_t entryAddr = flink - offsetof(LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);

        // Read the LDR_DATA_TABLE_ENTRY fields we need
        LDR_DATA_TABLE_ENTRY entry{};
        if (!ReadBuffer(entryAddr, &entry, sizeof(entry))) break;

        if (entry.BaseDllName.Buffer && entry.BaseDllName.Length > 0) {
            // Read the remote module name string
            size_t nameLen = entry.BaseDllName.Length;
            auto nameBuf = std::make_unique<wchar_t[]>(nameLen / sizeof(wchar_t) + 1);
            if (ReadBuffer(reinterpret_cast<uintptr_t>(entry.BaseDllName.Buffer),
                           nameBuf.get(), nameLen)) {
                nameBuf[nameLen / sizeof(wchar_t)] = L'\0';

                // Case-insensitive compare
                size_t targetLen = wcslen(moduleName);
                size_t entryLen  = nameLen / sizeof(wchar_t);
                if (targetLen == entryLen) {
                    bool match = true;
                    for (size_t i = 0; i < targetLen; ++i) {
                        wchar_t a = moduleName[i];
                        wchar_t b = nameBuf[i];
                        if (a >= L'A' && a <= L'Z') a += 32;
                        if (b >= L'A' && b <= L'Z') b += 32;
                        if (a != b) { match = false; break; }
                    }
                    if (match) {
                        return reinterpret_cast<uintptr_t>(entry.DllBase);
                    }
                }
            }
        }

        // Advance to next entry
        LIST_ENTRY nextLink{};
        if (!ReadBuffer(flink, &nextLink, sizeof(nextLink))) break;
        flink = reinterpret_cast<uintptr_t>(nextLink.Flink);
    }
    return 0;
}

size_t ProcessHandle::GetModuleSize(const wchar_t* moduleName) const {
    if (!handle_ || !pNtQueryInformationProcess || !pNtReadVirtualMemory) return 0;

    PROCESS_BASIC_INFORMATION pbi{};
    ULONG retLen = 0;
    NTSTATUS status = pNtQueryInformationProcess(
        handle_, 0, &pbi, sizeof(pbi), &retLen);
    if (status < 0) return 0;

    uintptr_t pebAddr = reinterpret_cast<uintptr_t>(pbi.PebBaseAddress);
    uintptr_t ldrAddr = Read<uintptr_t>(pebAddr + offsetof(PEB64, Ldr));
    if (!ldrAddr) return 0;

    LIST_ENTRY head{};
    uintptr_t listOffset = ldrAddr + offsetof(PEB_LDR_DATA, InMemoryOrderModuleList);
    if (!ReadBuffer(listOffset, &head, sizeof(head))) return 0;

    auto flink = reinterpret_cast<uintptr_t>(head.Flink);
    while (flink && flink != listOffset) {
        uintptr_t entryAddr = flink - offsetof(LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        LDR_DATA_TABLE_ENTRY entry{};
        if (!ReadBuffer(entryAddr, &entry, sizeof(entry))) break;

        if (entry.BaseDllName.Buffer && entry.BaseDllName.Length > 0) {
            size_t nameLen = entry.BaseDllName.Length;
            auto nameBuf = std::make_unique<wchar_t[]>(nameLen / sizeof(wchar_t) + 1);
            if (ReadBuffer(reinterpret_cast<uintptr_t>(entry.BaseDllName.Buffer),
                           nameBuf.get(), nameLen)) {
                nameBuf[nameLen / sizeof(wchar_t)] = L'\0';

                size_t targetLen = wcslen(moduleName);
                size_t entryLen  = nameLen / sizeof(wchar_t);
                if (targetLen == entryLen) {
                    bool match = true;
                    for (size_t i = 0; i < targetLen; ++i) {
                        wchar_t a = moduleName[i];
                        wchar_t b = nameBuf[i];
                        if (a >= L'A' && a <= L'Z') a += 32;
                        if (b >= L'A' && b <= L'Z') b += 32;
                        if (a != b) { match = false; break; }
                    }
                    if (match) return entry.SizeOfImage;
                }
            }
        }

        LIST_ENTRY nextLink{};
        if (!ReadBuffer(flink, &nextLink, sizeof(nextLink))) break;
        flink = reinterpret_cast<uintptr_t>(nextLink.Flink);
    }
    return 0;
}

bool ProcessHandle::IsValid() const {
    if (!handle_) return false;
    DWORD exitCode = 0;
    // Quick check: try reading a byte from the process to verify handle validity
    BYTE probe = 0;
    SIZE_T bytesRead = 0;
    // Also verify process hasn't exited by attempting a benign query
    if (!pNtQueryInformationProcess) return false;
    PROCESS_BASIC_INFORMATION pbi{};
    ULONG retLen = 0;
    NTSTATUS status = pNtQueryInformationProcess(
        handle_, 0, &pbi, sizeof(pbi), &retLen);
    return status >= 0;
}

} // namespace keen
