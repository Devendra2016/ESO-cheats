#pragma once
#include <cstdint>
#include "../core/process.h"
#include "../core/config.h"
#include "../input/input_manager.h"
#include "../internal/stub.h"

struct SkillSlot {
    uint32_t skillId  = 0;
    uint32_t priority = 0;
    float    resourceCost = 0.0f;
    float    cooldownMs   = 0.0f;
};

struct RotationConfig {
    SkillSlot frontBar[6]{};
    SkillSlot backBar[6]{};
    uint32_t  lightAttackDelayMs = 50;
    bool      autoSwap  = true;
    bool      autoUlt   = true;
    float     ultThreshold = 0.75f; // fraction of max ultimate
};

class CombatBot {
public:
    void Update(ProcessHandle& proc, const FrameworkConfig& config, InputManager& input);
    void UpdateInternal(SharedConfig& config);

private:
    enum class State { Idle, LightAttack, CastSkill, BarSwap, Ultimate };

    State    m_state       = State::Idle;
    int      m_currentBar  = 0; // 0=front, 1=back
    int      m_rotationIdx = 0;
    DWORD    m_lastAction  = 0;
    float    m_lastMagicka = 0;
    float    m_lastStamina = 0;
    float    m_lastUlt     = 0;

    int  FindBestSkill(const SkillSlot* bar, float magicka, float stamina);
    void SendSkillKey(InputManager& input, int slotIdx);
    void SendSkillKeyDirect(int slotIdx);
    int  Jitter(int base, int range);
};
