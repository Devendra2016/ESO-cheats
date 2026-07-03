#pragma once
#include <cstdint>
#include "../core/process.h"
#include "../core/config.h"

class SpeedHack {
public:
    void Update(ProcessHandle& proc, const FrameworkConfig& config);
    void Restore(ProcessHandle& proc);

private:
    float     m_originalSpeed = 0.0f;
    bool      m_cached        = false;
    uintptr_t m_playerBase    = 0;
};
