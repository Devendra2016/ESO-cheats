#pragma once
#include <cstdint>
#include <windows.h>
#include "../core/process.h"
#include "../core/config.h"
#include "../input/input_manager.h"
#include "../internal/stub.h"

class AutoDefense {
public:
    void Update(ProcessHandle& proc, const FrameworkConfig& config, InputManager& input);
    void UpdateInternal(SharedConfig& config);

private:
    DWORD m_lastDefenseAction   = 0;
    DWORD m_reactionWaitUntil   = 0;
    DWORD m_defenseCooldownMs   = 500;

    int  RandomRange(int minMs, int maxMs);
    void Bash(InputManager& input);
    void Block(InputManager& input);
    void DodgeRoll(InputManager& input);
};
