#pragma once
#include "../core/process.h"
#include "../core/config.h"

class GCDTweak {
public:
    void Apply(ProcessHandle& proc, const FrameworkConfig& config);
    void Restore(ProcessHandle& proc);

private:
    float     m_originalGcd = 0.0f;
    bool      m_patched     = false;
    uintptr_t m_gcdAddress  = 0;
};
