#include "security/syscalls.h"
#include <cstring>
#include <algorithm>
#include <vector>
#include <intrin.h>

namespace keen {

// Internal structures for Halo's Gate resolution
struct SyscallEntry {
    uint32_t    hash;       // djb2 hash of the Nt* export name
    DWORD       ssn;        // syscall number
    void*       address;    // address of the syscall stub in ntdll
    void*       syscallRet; // address of the `syscall; ret` gadget in that stub
};

struct SyscallStub {
    void*   code;       // executable memory with the dispatch stub
    DWORD   ssn;
    void*   gadget;     // indirect target: `syscall; ret` in ntdll
};

// SSN indices for our needed syscalls
enum SyscallId : int {
    SC_NtReadVirtualMemory = 0,
    SC_NtWriteVirtualMemory,
    SC_NtAllocateVirtualMemory,
    SC_NtProtectVirtualMemory,
    SC_NtOpenProcess,
    SC_NtQuerySystemInformation,
    SC_NtQueryInformationProcess,
    SC_NtClose,
    SC_COUNT
};

static const char* kSyscallNames[SC_COUNT] = {
    "NtReadVirtualMemory",
    "NtWriteVirtualMemory",
    "NtAllocateVirtualMemory",
    "NtProtectVirtualMemory",
    "NtOpenProcess",
    "NtQuerySystemInformation",
    "NtQueryInformationProcess",
    "NtClose"
};

static SyscallStub g_stubs[SC_COUNT] = {};
static bool g_initialized = false;

// PEB structures for ntdll base resolution
#pragma pack(push, 1)
struct _PEB_LDR_DATA {
    BYTE       Reserved1[8];
    PVOID      Reserved2[3];
    LIST_ENTRY InMemoryOrderModuleList;
};

struct _PEB64 {
    BYTE             Reserved1[2];
    BYTE             BeingDebugged;
    BYTE             Reserved2[1];
    PVOID            Reserved3[2];
    _PEB_LDR_DATA*   Ldr;
};

struct _LDR_DATA_TABLE_ENTRY {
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

static HMODULE GetNtdllFromPEB() {
#if defined(_M_X64)
    auto peb = reinterpret_cast<_PEB64*>(__readgsqword(0x60));
#else
    auto peb = reinterpret_cast<_PEB64*>(__readfsdword(0x30));
#endif

    auto head = &peb->Ldr->InMemoryOrderModuleList;
    for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
        auto entry = CONTAINING_RECORD(curr, _LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        if (!entry->BaseDllName.Buffer) continue;

        USHORT charCount = entry->BaseDllName.Length / sizeof(wchar_t);
        if (charCount != 9) continue;

        const wchar_t target[] = L"ntdll.dll";
        bool match = true;
        for (int i = 0; i < 9; ++i) {
            wchar_t c = entry->BaseDllName.Buffer[i];
            if (c >= L'A' && c <= L'Z') c += 32;
            if (c != target[i]) { match = false; break; }
        }
        if (match) return static_cast<HMODULE>(entry->DllBase);
    }
    return nullptr;
}

// Halo's Gate: if the stub is hooked (first bytes != 4C 8B D1 B8), look at neighboring
// Zw* stubs (sorted by address) and compute SSN by offset from the nearest clean one.
static bool IsStubClean(const BYTE* addr) {
    // Clean ntdll syscall stub pattern:
    // 4C 8B D1        mov r10, rcx
    // B8 xx xx 00 00  mov eax, <SSN>
    return (addr[0] == 0x4C && addr[1] == 0x8B && addr[2] == 0xD1 && addr[3] == 0xB8);
}

static DWORD ExtractSSN(const BYTE* addr) {
    // SSN is the DWORD at offset +4
    return *reinterpret_cast<const DWORD*>(addr + 4);
}

// Find the `syscall; ret` gadget in a clean stub. Pattern: 0F 05 C3
static void* FindSyscallRetGadget(const BYTE* stubAddr, size_t searchLen = 32) {
    for (size_t i = 0; i < searchLen - 2; ++i) {
        if (stubAddr[i] == 0x0F && stubAddr[i + 1] == 0x05 && stubAddr[i + 2] == 0xC3) {
            return const_cast<BYTE*>(&stubAddr[i]);
        }
    }
    return nullptr;
}

// Build a runtime dispatch stub in executable memory:
//   mov r10, rcx       ; 4C 8B D1
//   mov eax, <SSN>     ; B8 xx xx xx xx
//   jmp <gadget>       ; FF 25 00 00 00 00 <8-byte addr>
// Total: 3 + 5 + 6 + 8 = 22 bytes
static void* BuildDispatchStub(DWORD ssn, void* gadget) {
    // Allocate executable memory via VirtualAlloc — using the function pointer
    // resolved from PEB since we can't call the syscall version yet during init
    using FnVirtualAlloc = LPVOID(WINAPI*)(LPVOID, SIZE_T, DWORD, DWORD);

    static FnVirtualAlloc pVirtualAlloc = nullptr;
    if (!pVirtualAlloc) {
        HMODULE k32 = nullptr;
#if defined(_M_X64)
        auto peb = reinterpret_cast<_PEB64*>(__readgsqword(0x60));
#else
        auto peb = reinterpret_cast<_PEB64*>(__readfsdword(0x30));
#endif
        auto head = &peb->Ldr->InMemoryOrderModuleList;
        for (auto curr = head->Flink; curr != head; curr = curr->Flink) {
            auto entry = CONTAINING_RECORD(curr, _LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
            if (!entry->BaseDllName.Buffer) continue;
            USHORT charCount = entry->BaseDllName.Length / sizeof(wchar_t);
            if (charCount != 12) continue; // "kernel32.dll"
            const wchar_t target[] = L"kernel32.dll";
            bool match = true;
            for (int i = 0; i < 12; ++i) {
                wchar_t c = entry->BaseDllName.Buffer[i];
                if (c >= L'A' && c <= L'Z') c += 32;
                if (c != target[i]) { match = false; break; }
            }
            if (match) { k32 = static_cast<HMODULE>(entry->DllBase); break; }
        }
        if (!k32) return nullptr;

        auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(k32);
        auto nt  = reinterpret_cast<PIMAGE_NT_HEADERS>(reinterpret_cast<BYTE*>(k32) + dos->e_lfanew);
        auto& expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        auto exports = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(reinterpret_cast<BYTE*>(k32) + expDir.VirtualAddress);
        auto names     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(k32) + exports->AddressOfNames);
        auto functions = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(k32) + exports->AddressOfFunctions);
        auto ordinals  = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(k32) + exports->AddressOfNameOrdinals);
        for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
            auto name = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(k32) + names[i]);
            if (strcmp(name, "VirtualAlloc") == 0) {
                pVirtualAlloc = reinterpret_cast<FnVirtualAlloc>(
                    reinterpret_cast<BYTE*>(k32) + functions[ordinals[i]]);
                break;
            }
        }
    }
    if (!pVirtualAlloc) return nullptr;

    void* mem = pVirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) return nullptr;

    BYTE* p = static_cast<BYTE*>(mem);

    // mov r10, rcx
    p[0] = 0x4C; p[1] = 0x8B; p[2] = 0xD1;

    // mov eax, <SSN>
    p[3] = 0xB8;
    memcpy(&p[4], &ssn, 4);

    // jmp [rip+0]  ;  FF 25 00 00 00 00
    p[8]  = 0xFF;
    p[9]  = 0x25;
    p[10] = 0x00; p[11] = 0x00; p[12] = 0x00; p[13] = 0x00;

    // 8-byte absolute address of the syscall;ret gadget
    memcpy(&p[14], &gadget, 8);

    return mem;
}

bool InitializeSyscalls() {
    if (g_initialized) return true;

    HMODULE ntdll = GetNtdllFromPEB();
    if (!ntdll) return false;

    auto dosHeader = reinterpret_cast<PIMAGE_DOS_HEADER>(ntdll);
    auto ntHeaders = reinterpret_cast<PIMAGE_NT_HEADERS>(
        reinterpret_cast<BYTE*>(ntdll) + dosHeader->e_lfanew);
    auto& expDir = ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!expDir.VirtualAddress) return false;

    auto exports   = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(
        reinterpret_cast<BYTE*>(ntdll) + expDir.VirtualAddress);
    auto names     = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNames);
    auto functions = reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfFunctions);
    auto ordinals  = reinterpret_cast<WORD*>(reinterpret_cast<BYTE*>(ntdll) + exports->AddressOfNameOrdinals);

    // Phase 1: Collect all Zw* exports (Zw* share stubs with Nt* but are cleaner for sorting)
    struct ZwExport {
        const char* name;
        void*       address;
    };
    std::vector<ZwExport> zwExports;
    zwExports.reserve(512);

    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        auto name = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(ntdll) + names[i]);
        if (name[0] == 'Z' && name[1] == 'w') {
            void* addr = reinterpret_cast<BYTE*>(ntdll) + functions[ordinals[i]];
            zwExports.push_back({name, addr});
        }
    }

    // Phase 2: Sort by address — SSN ordering matches address ordering
    std::sort(zwExports.begin(), zwExports.end(),
        [](const ZwExport& a, const ZwExport& b) {
            return reinterpret_cast<uintptr_t>(a.address) < reinterpret_cast<uintptr_t>(b.address);
        });

    // Phase 3: Build SSN map — each Zw export's index in the sorted array IS its SSN
    // Also find a clean `syscall; ret` gadget for indirect calls
    void* cleanSyscallRet = nullptr;

    // Find a known-clean gadget first by scanning sorted stubs
    for (auto& zw : zwExports) {
        auto stubBytes = static_cast<const BYTE*>(zw.address);
        if (IsStubClean(stubBytes)) {
            cleanSyscallRet = FindSyscallRetGadget(stubBytes);
            if (cleanSyscallRet) break;
        }
    }
    if (!cleanSyscallRet) return false;

    // Phase 4: For each needed syscall, find its Nt* export address, determine SSN
    // via Halo's Gate (check neighbors if hooked)
    for (int sc = 0; sc < SC_COUNT; ++sc) {
        const char* ntName = kSyscallNames[sc];

        // Find the Nt* export address
        void* ntAddr = nullptr;
        for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
            auto name = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(ntdll) + names[i]);
            if (strcmp(name, ntName) == 0) {
                ntAddr = reinterpret_cast<BYTE*>(ntdll) + functions[ordinals[i]];
                break;
            }
        }
        if (!ntAddr) return false;

        auto stubBytes = static_cast<const BYTE*>(ntAddr);
        DWORD ssn = 0;

        if (IsStubClean(stubBytes)) {
            // Clean stub — read SSN directly
            ssn = ExtractSSN(stubBytes);
        } else {
            // Halo's Gate: stub is hooked. Construct corresponding Zw name and find its
            // position in the sorted array (which gives us the SSN).
            // NtXxx -> ZwXxx
            char zwName[256];
            zwName[0] = 'Z';
            zwName[1] = 'w';
            size_t len = strlen(ntName);
            memcpy(&zwName[2], &ntName[2], len - 2 + 1); // includes null terminator

            // Find in sorted list — the index IS the SSN
            bool found = false;
            for (size_t i = 0; i < zwExports.size(); ++i) {
                if (strcmp(zwExports[i].name, zwName) == 0) {
                    ssn = static_cast<DWORD>(i);
                    found = true;
                    break;
                }
            }

            if (!found) {
                // Fallback: walk neighboring stubs (Hell's Gate / Tartarus' Gate approach)
                // Check up to 512 neighbors in both directions
                for (int offset = 1; offset < 512; ++offset) {
                    // Check neighbor below
                    const BYTE* neighbor = stubBytes - (offset * 32);
                    if (IsStubClean(neighbor)) {
                        ssn = ExtractSSN(neighbor) + static_cast<DWORD>(offset);
                        found = true;
                        break;
                    }
                    // Check neighbor above
                    neighbor = stubBytes + (offset * 32);
                    if (IsStubClean(neighbor)) {
                        ssn = ExtractSSN(neighbor) - static_cast<DWORD>(offset);
                        found = true;
                        break;
                    }
                }
                if (!found) return false;
            }
        }

        // Build the dispatch stub: mov r10,rcx; mov eax,SSN; jmp [syscall;ret gadget]
        void* dispatchCode = BuildDispatchStub(ssn, cleanSyscallRet);
        if (!dispatchCode) return false;

        g_stubs[sc].code   = dispatchCode;
        g_stubs[sc].ssn    = ssn;
        g_stubs[sc].gadget = cleanSyscallRet;
    }

    g_initialized = true;
    return true;
}

// Dispatch helpers — cast the generated stub to the correct function signature and call
#define DISPATCH(id, ret, ...) \
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001); \
    using FnType = ret(NTAPI*)(__VA_ARGS__); \
    auto fn = reinterpret_cast<FnType>(g_stubs[id].code); \
    return fn

NTSTATUS SysNtReadVirtualMemory(
    HANDLE ProcessHandle, PVOID BaseAddress, PVOID Buffer,
    SIZE_T NumberOfBytesToRead, PSIZE_T NumberOfBytesRead)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtReadVirtualMemory].code);
    return fn(ProcessHandle, BaseAddress, Buffer, NumberOfBytesToRead, NumberOfBytesRead);
}

NTSTATUS SysNtWriteVirtualMemory(
    HANDLE ProcessHandle, PVOID BaseAddress, PVOID Buffer,
    SIZE_T NumberOfBytesToWrite, PSIZE_T NumberOfBytesWritten)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtWriteVirtualMemory].code);
    return fn(ProcessHandle, BaseAddress, Buffer, NumberOfBytesToWrite, NumberOfBytesWritten);
}

NTSTATUS SysNtAllocateVirtualMemory(
    HANDLE ProcessHandle, PVOID* BaseAddress, ULONG_PTR ZeroBits,
    PSIZE_T RegionSize, ULONG AllocationType, ULONG Protect)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE, PVOID*, ULONG_PTR, PSIZE_T, ULONG, ULONG);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtAllocateVirtualMemory].code);
    return fn(ProcessHandle, BaseAddress, ZeroBits, RegionSize, AllocationType, Protect);
}

NTSTATUS SysNtProtectVirtualMemory(
    HANDLE ProcessHandle, PVOID* BaseAddress, PSIZE_T RegionSize,
    ULONG NewProtect, PULONG OldProtect)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE, PVOID*, PSIZE_T, ULONG, PULONG);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtProtectVirtualMemory].code);
    return fn(ProcessHandle, BaseAddress, RegionSize, NewProtect, OldProtect);
}

NTSTATUS SysNtOpenProcess(
    PHANDLE ProcessHandle, ACCESS_MASK DesiredAccess,
    POBJECT_ATTRIBUTES ObjectAttributes, PCLIENT_ID ClientId)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PCLIENT_ID);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtOpenProcess].code);
    return fn(ProcessHandle, DesiredAccess, ObjectAttributes, ClientId);
}

NTSTATUS SysNtQuerySystemInformation(
    ULONG SystemInformationClass, PVOID SystemInformation,
    ULONG SystemInformationLength, PULONG ReturnLength)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtQuerySystemInformation].code);
    return fn(SystemInformationClass, SystemInformation, SystemInformationLength, ReturnLength);
}

NTSTATUS SysNtQueryInformationProcess(
    HANDLE ProcessHandle, ULONG ProcessInformationClass,
    PVOID ProcessInformation, ULONG ProcessInformationLength, PULONG ReturnLength)
{
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtQueryInformationProcess].code);
    return fn(ProcessHandle, ProcessInformationClass, ProcessInformation,
              ProcessInformationLength, ReturnLength);
}

NTSTATUS SysNtClose(HANDLE Handle) {
    if (!g_initialized) return static_cast<NTSTATUS>(0xC0000001);
    using Fn = NTSTATUS(NTAPI*)(HANDLE);
    auto fn = reinterpret_cast<Fn>(g_stubs[SC_NtClose].code);
    return fn(Handle);
}

} // namespace keen
