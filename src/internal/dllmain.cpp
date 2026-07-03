#include <windows.h>
#include "security/hash_imports.h"

// No CRT — this is a manual-mapped DLL entry point
// Linker configured with /NODEFAULTLIB /ENTRY:DllEntry

using FnDisableThreadLibraryCalls = BOOL(WINAPI*)(HMODULE);
using FnCreateThread = HANDLE(WINAPI*)(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD);
using FnCloseHandle  = BOOL(WINAPI*)(HANDLE);
using FnSleep        = void(WINAPI*)(DWORD);

static DWORD WINAPI InternalMain(LPVOID param) {
    auto hModule = static_cast<HMODULE>(param);

    // Resolve Sleep for the init wait loop
    auto pSleep = keen::ResolveApiAs<FnSleep>(
        keen::hashes::KERNEL32, keen::hashes::Sleep);

    // Wait loop — internal initialization goes here
    // When entity system, hooks, etc. are wired, they initialize in this thread
    while (true) {
        if (pSleep) pSleep(100);

        // Check for unload signal (e.g., a shared memory flag or hotkey)
        // For now, keep the thread alive — kill via manual unmapper or panic key
    }

    return 0;
}

extern "C" BOOL WINAPI DllEntry(HMODULE hModule, DWORD reason, LPVOID reserved) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;

    // Disable thread notifications — resolved via hashed imports
    auto pDisable = keen::ResolveApiAs<FnDisableThreadLibraryCalls>(
        keen::hashes::KERNEL32, keen::hashes::DisableThreadLibraryCalls);
    if (pDisable) pDisable(hModule);

    // Spawn main thread
    auto pCreateThread = keen::ResolveApiAs<FnCreateThread>(
        keen::hashes::KERNEL32, keen::hashes::CreateThread);
    if (!pCreateThread) return FALSE;

    HANDLE hThread = pCreateThread(nullptr, 0, InternalMain, hModule, 0, nullptr);
    if (hThread) {
        auto pClose = keen::ResolveApiAs<FnCloseHandle>(
            keen::hashes::KERNEL32, keen::hashes::CloseHandle);
        if (pClose) pClose(hThread);
    }

    return TRUE;
}
