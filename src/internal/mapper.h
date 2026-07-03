#pragma once
#include <cstdint>
#include <vector>
#include "../core/process.h"

class ManualMapper {
public:
    bool MapDll(ProcessHandle& proc, const std::vector<uint8_t>& dllBytes);

private:
    bool CopySections(ProcessHandle& proc, uint8_t* remoteBase,
                      const uint8_t* rawDll, uintptr_t ntOffset);
    bool ProcessRelocations(ProcessHandle& proc, uint8_t* remoteBase,
                            const uint8_t* rawDll, uintptr_t ntOffset,
                            intptr_t delta);
    bool ResolveImports(ProcessHandle& proc, uint8_t* remoteBase,
                        const uint8_t* rawDll, uintptr_t ntOffset);
    bool ProcessTlsCallbacks(ProcessHandle& proc, uint8_t* remoteBase,
                             const uint8_t* rawDll, uintptr_t ntOffset,
                             intptr_t delta);
    bool SetSectionProtections(ProcessHandle& proc, uint8_t* remoteBase,
                               const uint8_t* rawDll, uintptr_t ntOffset);
    bool CallEntryPoint(ProcessHandle& proc, uint8_t* remoteBase,
                        uintptr_t entryRva);
    void EraseHeaders(ProcessHandle& proc, uint8_t* remoteBase);

    uintptr_t RemoteGetProcAddress(ProcessHandle& proc, uintptr_t moduleBase,
                                   const char* funcName);
    uintptr_t RemoteGetModuleBase(ProcessHandle& proc, const char* modName);
};
