#include "anti_debug.h"
#include <windows.h>
#include <intrin.h>
#include <winternl.h>

#pragma comment(lib, "ntdll.lib")

extern "C" NTSTATUS NTAPI NtQueryInformationProcess(
    HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);

bool AntiDebug::Check() {
    if (CheckPebBeingDebugged()) return true;
    if (CheckDebugPort())        return true;
    if (CheckDebugObjectHandle()) return true;
    if (CheckHardwareBreakpoints()) return true;
    if (CheckNtGlobalFlag())     return true;
    if (CheckRdtsc())            return true;
    if (m_textHash && CheckTextIntegrity()) return true;
    return false;
}

bool AntiDebug::CheckPebBeingDebugged() {
#ifdef _WIN64
    auto peb = reinterpret_cast<PEB*>(__readgsqword(0x60));
#else
    auto peb = reinterpret_cast<PEB*>(__readfsdword(0x30));
#endif
    return peb->BeingDebugged != 0;
}

bool AntiDebug::CheckDebugPort() {
    DWORD_PTR port = 0;
    NTSTATUS st = NtQueryInformationProcess(
        GetCurrentProcess(),
        static_cast<PROCESSINFOCLASS>(7), // ProcessDebugPort
        &port, sizeof(port), nullptr);
    return (st >= 0 && port != 0);
}

bool AntiDebug::CheckDebugObjectHandle() {
    HANDLE obj = nullptr;
    NTSTATUS st = NtQueryInformationProcess(
        GetCurrentProcess(),
        static_cast<PROCESSINFOCLASS>(0x1E), // ProcessDebugObjectHandle
        &obj, sizeof(obj), nullptr);
    return (st >= 0);
}

bool AntiDebug::CheckHardwareBreakpoints() {
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (!GetThreadContext(GetCurrentThread(), &ctx))
        return false;
    return (ctx.Dr0 | ctx.Dr1 | ctx.Dr2 | ctx.Dr3) != 0;
}

bool AntiDebug::CheckRdtsc() {
    unsigned int aux;
    uint64_t t1 = __rdtscp(&aux);
    // Several instructions between to accumulate measurable delta
    volatile int dummy = 0;
    for (int i = 0; i < 100; ++i) dummy += i;
    uint64_t t2 = __rdtscp(&aux);
    // Under normal execution the delta is a few thousand cycles.
    // Single-stepping pushes it into hundreds of thousands.
    return (t2 - t1) > 100000;
}

bool AntiDebug::CheckNtGlobalFlag() {
#ifdef _WIN64
    auto peb = reinterpret_cast<PEB*>(__readgsqword(0x60));
    DWORD flag = *reinterpret_cast<DWORD*>(reinterpret_cast<uint8_t*>(peb) + 0xBC);
#else
    auto peb = reinterpret_cast<PEB*>(__readfsdword(0x30));
    DWORD flag = *reinterpret_cast<DWORD*>(reinterpret_cast<uint8_t*>(peb) + 0x68);
#endif
    constexpr DWORD kHeapDebugFlags = 0x70;
    return (flag & kHeapDebugFlags) != 0;
}

void AntiDebug::CacheTextHash() {
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt  = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (memcmp(sec[i].Name, ".text", 5) == 0) {
            m_textBase = base + sec[i].VirtualAddress;
            m_textSize = sec[i].Misc.VirtualSize;
            break;
        }
    }

    if (!m_textBase || !m_textSize) return;

    // FNV-1a 32
    uint32_t h = 2166136261u;
    auto p = static_cast<uint8_t*>(m_textBase);
    for (size_t j = 0; j < m_textSize; ++j) {
        h ^= p[j];
        h *= 16777619u;
    }
    m_textHash = h;
}

bool AntiDebug::CheckTextIntegrity() {
    if (!m_textBase || !m_textSize || !m_textHash) return false;

    uint32_t h = 2166136261u;
    auto p = static_cast<uint8_t*>(m_textBase);
    for (size_t j = 0; j < m_textSize; ++j) {
        h ^= p[j];
        h *= 16777619u;
    }
    return h != m_textHash;
}
