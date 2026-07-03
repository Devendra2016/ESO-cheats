#include "combat_bot.h"
#include <cstdlib>
#include <cmath>

// ESO entity structure offsets — stable relative offsets from pattern-scanned base
static constexpr uint32_t kOffMagicka    = 0x0B0;
static constexpr uint32_t kOffStamina    = 0x0B4;
static constexpr uint32_t kOffUltimate   = 0x0B8;
static constexpr uint32_t kOffHealth     = 0x0A8;
static constexpr uint32_t kOffMaxHealth  = 0x0AC;
static constexpr uint32_t kOffMaxMagicka = 0x0BC;
static constexpr uint32_t kOffMaxStamina = 0x0C0;
static constexpr uint32_t kOffActiveBar  = 0x1A0;
static constexpr uint32_t kOffCombatFlag = 0x1C8;
static constexpr uint32_t kOffTargetHP   = 0x0A8; // same layout on target entity
static constexpr uint32_t kOffTargetDist = 0x200;  // distance to current target

int CombatBot::Jitter(int base, int range) {
    if (range <= 0) return base;
    return base + (rand() % range);
}

int CombatBot::FindBestSkill(const SkillSlot* bar, float magicka, float stamina) {
    int bestIdx = -1;
    uint32_t bestPrio = UINT32_MAX;

    for (int i = 0; i < 6; ++i) {
        if (bar[i].skillId == 0) continue;
        if (bar[i].priority >= bestPrio) continue;

        // Check resource availability
        float cost = bar[i].resourceCost;
        if (cost > magicka && cost > stamina) continue;

        bestPrio = bar[i].priority;
        bestIdx = i;
    }
    return bestIdx;
}

void CombatBot::SendSkillKey(InputManager& input, int slotIdx) {
    if (slotIdx < 5) {
        input.KeyPress(static_cast<WORD>('1' + slotIdx));
    } else {
        input.KeyPress('R'); // ultimate slot
    }
}

void CombatBot::SendSkillKeyDirect(int slotIdx) {
    INPUT inp[2]{};
    WORD vk = (slotIdx < 5) ? static_cast<WORD>('1' + slotIdx) : static_cast<WORD>('R');
    inp[0].type = INPUT_KEYBOARD;
    inp[0].ki.wVk = vk;
    inp[1].type = INPUT_KEYBOARD;
    inp[1].ki.wVk = vk;
    inp[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inp, sizeof(INPUT));
}

void CombatBot::Update(ProcessHandle& proc, const FrameworkConfig& config, InputManager& input) {
    // Read player base from config addresses
    uintptr_t playerBase = 0;
    proc.Read(config.addrPlayerBase, playerBase);
    if (!playerBase) { m_state = State::Idle; return; }

    float magicka = 0, maxMagicka = 0, stamina = 0, maxStamina = 0, ult = 0;
    proc.Read(playerBase + kOffMagicka, magicka);
    proc.Read(playerBase + kOffMaxMagicka, maxMagicka);
    proc.Read(playerBase + kOffStamina, stamina);
    proc.Read(playerBase + kOffMaxStamina, maxStamina);
    proc.Read(playerBase + kOffUltimate, ult);

    uint8_t combatFlag = 0;
    proc.Read(playerBase + kOffCombatFlag, combatFlag);

    uint8_t activeBar = 0;
    proc.Read(playerBase + kOffActiveBar, activeBar);

    DWORD now = GetTickCount();
    DWORD elapsed = now - m_lastAction;

    auto& rotation = config.rotation;
    const SkillSlot* currentSkills = (m_currentBar == 0) ? rotation.frontBar : rotation.backBar;

    switch (m_state) {
    case State::Idle:
        if (combatFlag) {
            m_state = State::LightAttack;
            m_rotationIdx = 0;
            m_currentBar = activeBar;
        }
        break;

    case State::LightAttack:
        input.MouseClick(0); // left click = light attack
        m_lastAction = now;
        m_state = State::CastSkill;
        break;

    case State::CastSkill: {
        uint32_t delay = rotation.lightAttackDelayMs + Jitter(0, 20);
        if (elapsed < delay) break;

        // Check ultimate condition
        if (rotation.autoUlt && ult >= rotation.ultThreshold * 100.0f) {
            m_state = State::Ultimate;
            break;
        }

        // Resource threshold check — heavy attack if both pools low
        float magFrac = (maxMagicka > 0) ? magicka / maxMagicka : 1.0f;
        float stamFrac = (maxStamina > 0) ? stamina / maxStamina : 1.0f;
        if (magFrac < config.resourceThreshold && stamFrac < config.resourceThreshold) {
            // Heavy attack: hold left click
            input.KeyDown(VK_LBUTTON);
            Sleep(Jitter(700, 200));
            input.KeyUp(VK_LBUTTON);
            m_lastAction = GetTickCount();
            m_state = State::LightAttack;
            break;
        }

        int bestSlot = FindBestSkill(currentSkills, magicka, stamina);
        if (bestSlot >= 0) {
            SendSkillKey(input, bestSlot);
            m_lastAction = GetTickCount();
            m_rotationIdx++;

            if (m_rotationIdx >= 5 && rotation.autoSwap) {
                m_state = State::BarSwap;
            } else {
                m_state = State::LightAttack;
            }
        } else {
            // No usable skill — light attack weave
            m_state = State::LightAttack;
        }
        break;
    }

    case State::BarSwap:
        input.KeyPress(VK_OEM_3); // ~ key for bar swap
        m_currentBar = 1 - m_currentBar;
        m_rotationIdx = 0;
        m_lastAction = GetTickCount();
        Sleep(Jitter(40, 30)); // small delay after swap
        m_state = State::LightAttack;
        break;

    case State::Ultimate:
        SendSkillKey(input, 5); // ult slot
        m_lastAction = GetTickCount();
        m_state = State::LightAttack;
        break;
    }

    // Check if combat ended
    if (!combatFlag && m_state != State::Idle) {
        m_state = State::Idle;
    }
}

void CombatBot::UpdateInternal(SharedConfig& config) {
    // Internal mode — addresses are direct pointers, read/write in-process
    // Handled by stub.cpp CombatBotTick; this method is for completeness
    // when using the CombatBot class directly from the internal stub context

    uintptr_t playerBase = 0;
    if (!config.addrPlayerBase) return;
    __try {
        playerBase = *reinterpret_cast<uintptr_t*>(config.addrPlayerBase);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!playerBase) { m_state = State::Idle; return; }

    float magicka = 0, maxMagicka = 0, stamina = 0, maxStamina = 0, ult = 0;
    __try {
        magicka    = *reinterpret_cast<float*>(playerBase + kOffMagicka);
        maxMagicka = *reinterpret_cast<float*>(playerBase + kOffMaxMagicka);
        stamina    = *reinterpret_cast<float*>(playerBase + kOffStamina);
        maxStamina = *reinterpret_cast<float*>(playerBase + kOffMaxStamina);
        ult        = *reinterpret_cast<float*>(playerBase + kOffUltimate);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }

    uint8_t combatFlag = 0;
    __try {
        combatFlag = *reinterpret_cast<uint8_t*>(config.addrCombatFlag);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}

    DWORD now = GetTickCount();
    DWORD elapsed = now - m_lastAction;

    auto& skills = (m_currentBar == 0) ? config.frontBar : config.backBar;
    SkillSlot localSlots[6];
    for (int i = 0; i < 6; ++i) {
        localSlots[i].skillId     = skills[i].skillId;
        localSlots[i].priority    = skills[i].priority;
        localSlots[i].resourceCost = skills[i].resourceCost;
        localSlots[i].cooldownMs  = skills[i].cooldownMs;
    }

    switch (m_state) {
    case State::Idle:
        if (combatFlag) {
            m_state = State::LightAttack;
            m_rotationIdx = 0;
        }
        break;

    case State::LightAttack: {
        INPUT inp[2]{};
        inp[0].type = INPUT_MOUSE;
        inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        inp[1].type = INPUT_MOUSE;
        inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(2, inp, sizeof(INPUT));
        m_lastAction = now;
        m_state = State::CastSkill;
        break;
    }

    case State::CastSkill: {
        if (elapsed < config.lightAttackDelayMs) break;

        if (config.combatAutoUlt && ult >= config.ultThreshold * 100.0f) {
            m_state = State::Ultimate;
            break;
        }

        float magFrac = (maxMagicka > 0) ? magicka / maxMagicka : 1.0f;
        float stamFrac = (maxStamina > 0) ? stamina / maxStamina : 1.0f;
        if (magFrac < config.resourceThreshold && stamFrac < config.resourceThreshold) {
            INPUT inp{};
            inp.type = INPUT_MOUSE;
            inp.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            SendInput(1, &inp, sizeof(INPUT));
            Sleep(Jitter(700, 200));
            inp.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(1, &inp, sizeof(INPUT));
            m_lastAction = GetTickCount();
            m_state = State::LightAttack;
            break;
        }

        int best = FindBestSkill(localSlots, magicka, stamina);
        if (best >= 0) {
            SendSkillKeyDirect(best);
            m_lastAction = GetTickCount();
            m_rotationIdx++;
            if (m_rotationIdx >= 5 && config.combatAutoSwap) {
                m_state = State::BarSwap;
            } else {
                m_state = State::LightAttack;
            }
        } else {
            m_state = State::LightAttack;
        }
        break;
    }

    case State::BarSwap: {
        SendSkillKeyDirect(-1); // tilde
        INPUT inp[2]{};
        inp[0].type = INPUT_KEYBOARD;
        inp[0].ki.wVk = VK_OEM_3;
        inp[1].type = INPUT_KEYBOARD;
        inp[1].ki.wVk = VK_OEM_3;
        inp[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, inp, sizeof(INPUT));
        m_currentBar = 1 - m_currentBar;
        m_rotationIdx = 0;
        m_lastAction = GetTickCount();
        m_state = State::LightAttack;
        break;
    }

    case State::Ultimate:
        SendSkillKeyDirect(5);
        m_lastAction = GetTickCount();
        m_state = State::LightAttack;
        break;
    }

    if (!combatFlag && m_state != State::Idle) {
        m_state = State::Idle;
    }
}
