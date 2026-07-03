#include "security/hash_imports.h"
#include <intrin.h>
#include <cstring>

namespace keen {

// PEB structures (local copies to avoid header conflicts)
#pragma pack(push, 1)
struct HI_PEB_LDR_DATA {
    BYTE       Reserved1[8];
    PVOID      Reserved2[3];
    LIST_ENTRY InMemoryOrderModuleList;
};

struct HI_PEB64 {
    BYTE              Reserved1[2];
    BYTE              BeingDebugged;
    BYTE              Reserved2[1];
    PVOID             Reserved3[2];
    HI_PEB_LDR_DATA* Ldr;
};

struct HI_LDR_DATA_TABLE_ENTRY {
    LIST_ENTRY InLoadOrderLinks;
    LIST_ENTRY InMemoryOrderLinks;
    LIST_ENTRY InInitializationOrderLinks;
    PVOID      DllBase;
    PVOID      EntryPoint;
    ULONG      SizeOfImage;
    UNICODE_STRING FullDllName;
    UNICODE_STRING BaseDllName;
};
#pragma pack(pop)

uint32_t HashString(const char* str) {
    uint32_t hash = 5381;
    while (*str) {
        hash = ((hash << 5) + hash) + static_cast<uint8_t>(*str);
        ++str;
    }
    return hash;
}

uint32_t HashStringW(const wchar_t* str) {
    uint32_t hash = 5381;
    while (*str) {
        wchar_t c = (*str >= L'A' && *str <= L'Z') ? (*str + 32) : *str;
        hash = ((hash << 5) + hash) + static_cast<uint16_t>(c);
        ++str;
    }
    return hash;
}

HMODULE ResolveModule(uint32_t hash) {
#if defined(_M_X64)
    auto peb = reinterpret_cast<HI_PEB64*>(__readgsqword(0x60));
#else
    auto peb = reinterpret_cast<HI_PEB64*>(__readfsdword(0x30));
#endif

    auto head = &peb->Ldr->InMemoryOrderModuleList;
    for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
        auto entry = CONTAINING_RECORD(curr, HI_LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        if (!entry->BaseDllName.Buffer || entry->BaseDllName.Length == 0)
            continue;

        // Hash the module name (case-insensitive via lowercase conversion in HashStringW)
        uint32_t modHash = HashStringW(entry->BaseDllName.Buffer);
        if (modHash == hash) {
            return static_cast<HMODULE>(entry->DllBase);
        }
    }
    return nullptr;
}

FARPROC ResolveApi(uint32_t moduleHash, uint32_t apiHash) {
    HMODULE mod = ResolveModule(moduleHash);
    if (!mod) return nullptr;

    auto dosHeader = reinterpret_cast<PIMAGE_DOS_HEADER>(mod);
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;

    auto ntHeaders = reinterpret_cast<PIMAGE_NT_HEADERS>(
        reinterpret_cast<BYTE*>(mod) + dosHeader->e_lfanew);
    if (ntHeaders->Signature != IMAGE_NT_SIGNATURE) return nullptr;

    auto& exportDir = ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!exportDir.VirtualAddress || !exportDir.Size) return nullptr;

    auto exports = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(
        reinterpret_cast<BYTE*>(mod) + exportDir.VirtualAddress);

    auto nameRVAs     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(mod) + exports->AddressOfNames);
    auto functionRVAs = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(mod) + exports->AddressOfFunctions);
    auto ordinals     = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(mod) + exports->AddressOfNameOrdinals);

    // Export directory boundaries for forward detection
    auto exportStart = reinterpret_cast<uintptr_t>(
        reinterpret_cast<BYTE*>(mod) + exportDir.VirtualAddress);
    auto exportEnd = exportStart + exportDir.Size;

    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        auto name = reinterpret_cast<const char*>(
            reinterpret_cast<BYTE*>(mod) + nameRVAs[i]);

        if (HashString(name) == apiHash) {
            auto funcAddr = reinterpret_cast<uintptr_t>(
                reinterpret_cast<BYTE*>(mod) + functionRVAs[ordinals[i]]);

            // Check for forwarded export (address falls within export directory)
            if (funcAddr >= exportStart && funcAddr < exportEnd) {
                // Forwarded export — parse "MODULE.Function" string
                auto fwd = reinterpret_cast<const char*>(funcAddr);
                char fwdModule[256] = {};
                char fwdFunc[256]   = {};

                const char* dot = strchr(fwd, '.');
                if (!dot) return nullptr;

                size_t modLen = static_cast<size_t>(dot - fwd);
                memcpy(fwdModule, fwd, modLen);
                fwdModule[modLen] = '\0';

                // Append ".dll" for module hash
                strcat(fwdModule, ".dll");
                strcpy(fwdFunc, dot + 1);

                // Lowercase the module name for consistent hashing
                for (char* p = fwdModule; *p; ++p) {
                    if (*p >= 'A' && *p <= 'Z') *p += 32;
                }

                // Recursive resolution of forwarded export
                // Convert module name to wide for HashStringW compatibility
                wchar_t wideModule[256] = {};
                for (size_t k = 0; fwdModule[k]; ++k) {
                    wideModule[k] = static_cast<wchar_t>(fwdModule[k]);
                }

                uint32_t fwdModHash = HashStringW(wideModule);
                uint32_t fwdApiHash = HashString(fwdFunc);
                return ResolveApi(fwdModHash, fwdApiHash);
            }

            return reinterpret_cast<FARPROC>(funcAddr);
        }
    }
    return nullptr;
}

} // namespace keen
