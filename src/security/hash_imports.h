#pragma once
#include <windows.h>
#include <cstdint>

namespace keen {

// djb2 hash — runtime
uint32_t HashString(const char* str);
uint32_t HashStringW(const wchar_t* str);

// djb2 hash — compile-time
constexpr uint32_t H(const char* str) {
    uint32_t hash = 5381;
    while (*str) {
        hash = ((hash << 5) + hash) + static_cast<uint8_t>(*str);
        ++str;
    }
    return hash;
}

constexpr uint32_t HW(const wchar_t* str) {
    uint32_t hash = 5381;
    while (*str) {
        // Hash the lowercase version for case-insensitive module matching
        wchar_t c = (*str >= L'A' && *str <= L'Z') ? (*str + 32) : *str;
        hash = ((hash << 5) + hash) + static_cast<uint16_t>(c);
        ++str;
    }
    return hash;
}

// Resolve module handle by hash (walks PEB->Ldr, no GetModuleHandle)
HMODULE ResolveModule(uint32_t hash);

// Resolve API address by module + api hash (parses PE exports, no GetProcAddress)
FARPROC ResolveApi(uint32_t moduleHash, uint32_t apiHash);

// Convenience: resolve and cast
template<typename T>
T ResolveApiAs(uint32_t moduleHash, uint32_t apiHash) {
    return reinterpret_cast<T>(ResolveApi(moduleHash, apiHash));
}

// Pre-computed hashes for common modules
namespace hashes {
    constexpr uint32_t NTDLL       = H("ntdll.dll");
    constexpr uint32_t KERNEL32    = H("kernel32.dll");
    constexpr uint32_t KERNELBASE  = H("kernelbase.dll");
    constexpr uint32_t USER32      = H("user32.dll");
    constexpr uint32_t D3D11       = H("d3d11.dll");
    constexpr uint32_t DXGI        = H("dxgi.dll");

    // Common APIs
    constexpr uint32_t VirtualAlloc         = H("VirtualAlloc");
    constexpr uint32_t VirtualProtect       = H("VirtualProtect");
    constexpr uint32_t VirtualFree          = H("VirtualFree");
    constexpr uint32_t CreateThread         = H("CreateThread");
    constexpr uint32_t CloseHandle          = H("CloseHandle");
    constexpr uint32_t Sleep                = H("Sleep");
    constexpr uint32_t GetModuleHandleA     = H("GetModuleHandleA");
    constexpr uint32_t LoadLibraryA         = H("LoadLibraryA");
    constexpr uint32_t GetProcAddress       = H("GetProcAddress");
    constexpr uint32_t DisableThreadLibraryCalls = H("DisableThreadLibraryCalls");
}

} // namespace keen
