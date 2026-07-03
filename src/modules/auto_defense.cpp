#include "auto_defense.h"
#include <cstdlib>

// Cast bar structure read from memory
struct CastBarInfo {
    float   progress;      // 0.0 – 1.0
    uint8_t active;
    uint8_t interruptible;
    uint8_t pad[2];
};

// Animation IDs for target actions
static constexpr uint32_t kAnimHeavyAttackWindup = 0x4A; // heavy attack windup animation hash
static constexpr uint32_t kEntityTypeAoE         = 0x07; // area damage entity type

// Offsets relative to entity base
static constexpr uint32_t kOffTargetAnimState = 0x1D0;
static constexpr uint32_t kOffEntityType      = 0x030;
static constexpr uint32_t kOffEntityPosX      = 0x050;
static constexpr uint32_t kOffEntityPosY      = 0x054;
static constexpr uint32_t kOffEntityPosZ      = 0x058;
static constexpr uint32_t kOffPlayerPosX      = 0x050;
static constexpr uint32_t kOffPlayerPosY      = 0x054;
static constexpr uint32_t kOffPlayerPosZ      = 0x058;

int AutoDefense::RandomRange(int minMs, int maxMs) {
    if (maxMs <= minMs) return minMs;
    return minMs + (rand() % (maxMs - minMs + 1));
}

void AutoDefense::Bash(InputManager& input) {
    input.KeyDown(VK_RBUTTON);   // block
    Sleep(RandomRange(30, 60));
    input.MouseClick(0);          // attack while blocking = bash
    Sleep(RandomRange(30, 50));
    input.KeyUp(VK_RBUTTON);
}

void AutoDefense::Block(InputManager& input) {
    input.KeyDown(VK_RBUTTON);
    Sleep(RandomRange(200, 400));
    input.KeyUp(VK_RBUTTON);
}

void AutoDefense::DodgeRoll(InputManager& input) {
    // Double-tap a movement key for dodge roll
    input.KeyPress('W');
    Sleep(RandomRange(30, 60));
    input.KeyPress('W');
}

void AutoDefense::Update(ProcessHandle& proc, const FrameworkConfig& config, InputManager& input) {
    DWORD now = GetTickCount();

    // Global cooldown between defensive actions
    if (now - m_lastDefenseAction < m_defenseCooldownMs) return;
    if (m_reactionWaitUntil > now) return;

    uintptr_t playerBase = 0;
    proc.Read(config.addrPlayerBase, playerBase);
    if (!playerBase) return;

    // 1. Check for interruptible cast on target
    CastBarInfo castBar{};
    if (config.addrCastBar) {
        proc.Read(config.addrCastBar, castBar);
    }

    if (castBar.active && castBar.interruptible &&
        castBar.progress >= config.interruptCastThreshold) {
        int delay = RandomRange(config.defenseReactionMinMs, config.defenseReactionMaxMs);
        m_reactionWaitUntil = now + delay;
        if (now >= m_reactionWaitUntil) {
            Bash(input);
            m_lastDefenseAction = GetTickCount();
            m_reactionWaitUntil = 0;
        }
        return;
    }

    // 2. Check target animation for heavy attack windup
    uintptr_t targetBase = 0;
    proc.Read(config.addrCurrentTarget, targetBase);
    if (targetBase) {
        uint32_t animState = 0;
        proc.Read(targetBase + kOffTargetAnimState, animState);

        if (animState == kAnimHeavyAttackWindup) {
            int delay = RandomRange(config.defenseReactionMinMs, config.defenseReactionMaxMs);
            Sleep(delay);
            Block(input);
            m_lastDefenseAction = GetTickCount();
            return;
        }
    }

    // 3. Scan nearby entities for AoE damage zones at player position
    float px = 0, py = 0, pz = 0;
    proc.Read(playerBase + kOffPlayerPosX, px);
    proc.Read(playerBase + kOffPlayerPosY, py);
    proc.Read(playerBase + kOffPlayerPosZ, pz);

    uintptr_t entityListBase = 0;
    proc.Read(config.addrEntityList, entityListBase);
    if (!entityListBase) return;

    uint32_t entityCount = 0;
    proc.Read(entityListBase + 0x08, entityCount);
    if (entityCount > 2000) entityCount = 2000;

    uintptr_t arrayBase = 0;
    proc.Read(entityListBase + 0x10, arrayBase);
    if (!arrayBase) return;

    for (uint32_t i = 0; i < entityCount; ++i) {
        uintptr_t entAddr = 0;
        proc.Read(arrayBase + i * sizeof(uintptr_t), entAddr);
        if (!entAddr) continue;

        uint32_t entType = 0;
        proc.Read(entAddr + kOffEntityType, entType);
        if (entType != kEntityTypeAoE) continue;

        float ex = 0, ey = 0, ez = 0;
        proc.Read(entAddr + kOffEntityPosX, ex);
        proc.Read(entAddr + kOffEntityPosY, ey);
        proc.Read(entAddr + kOffEntityPosZ, ez);

        float dx = ex - px, dy = ey - py, dz = ez - pz;
        float distSq = dx*dx + dy*dy + dz*dz;

        // AoE danger zone — within 5 units
        if (distSq < 25.0f) {
            int delay = RandomRange(config.defenseReactionMinMs, config.defenseReactionMaxMs);
            Sleep(delay);
            DodgeRoll(input);
            m_lastDefenseAction = GetTickCount();
            return;
        }
    }
}

void AutoDefense::UpdateInternal(SharedConfig& config) {
    DWORD now = GetTickCount();
    if (now - m_lastDefenseAction < 500) return;
    if (m_reactionWaitUntil > now) return;

    if (!config.addrCastBar) return;

    CastBarInfo castBar{};
    __try {
        castBar = *reinterpret_cast<CastBarInfo*>(config.addrCastBar);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }

    if (castBar.active && castBar.interruptible &&
        castBar.progress >= config.interruptCastThreshold) {
        int delay = RandomRange(config.defenseReactionMinMs, config.defenseReactionMaxMs);
        m_reactionWaitUntil = now + delay;

        // Bash via direct input
        INPUT inp[2]{};
        inp[0].type = INPUT_MOUSE;
        inp[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        SendInput(1, &inp[0], sizeof(INPUT));
        Sleep(50);
        inp[1].type = INPUT_MOUSE;
        inp[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        SendInput(1, &inp[1], sizeof(INPUT));
        Sleep(30);
        inp[0].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &inp[0], sizeof(INPUT));
        inp[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
        SendInput(1, &inp[1], sizeof(INPUT));

        m_lastDefenseAction = now;
    }
}
