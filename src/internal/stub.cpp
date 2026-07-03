#include "stub.h"
#include <windows.h>

// Forward declarations — internal module ticks that operate on direct memory
static void CombatBotTick(SharedConfig* cfg);
static void AutoDefenseTick(SharedConfig* cfg);
static void SpeedHackTick(SharedConfig* cfg);
static void GCDPatchTick(SharedConfig* cfg);
static void TeleportTick(SharedConfig* cfg);

static void InternalSleep(DWORD ms) {
    // Avoid linking Sleep from IAT — resolve at runtime
    using FnSleep = void(WINAPI*)(DWORD);
    static FnSleep pSleep = nullptr;
    if (!pSleep) {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        pSleep = reinterpret_cast<FnSleep>(GetProcAddress(k32, "Sleep"));
    }
    if (pSleep) pSleep(ms);
}

static void SimulateKey(WORD vk) {
    INPUT inp[2]{};
    inp[0].type = INPUT_KEYBOARD;
    inp[0].ki.wVk = vk;
    inp[1].type = INPUT_KEYBOARD;
    inp[1].ki.wVk = vk;
    inp[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inp, sizeof(INPUT));
}

// Internal reads — we're in-process so just dereference after null-check
template<typename T>
static bool SafeRead(uintptr_t addr, T& out) {
    if (!addr) return false;
    __try {
        out = *reinterpret_cast<T*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template<typename T>
static bool SafeWrite(uintptr_t addr, const T& val) {
    if (!addr) return false;
    __try {
        *reinterpret_cast<T*>(addr) = val;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- Stub entry ----

void StubMain() {
    HANDLE hMap = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, kSharedMemName);
    if (!hMap) return;

    auto cfg = static_cast<SharedConfig*>(
        MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedConfig)));
    if (!cfg) {
        CloseHandle(hMap);
        return;
    }

    if (cfg->magic != kSharedConfigMagic) {
        UnmapViewOfFile(cfg);
        CloseHandle(hMap);
        return;
    }

    while (!cfg->shutdownSignal) {
        if (cfg->combatBotEnabled)     CombatBotTick(cfg);
        if (cfg->autoDefenseEnabled)   AutoDefenseTick(cfg);
        if (cfg->speedHackEnabled)     SpeedHackTick(cfg);
        if (cfg->gcdTweakEnabled)      GCDPatchTick(cfg);
        if (cfg->teleportPending)      TeleportTick(cfg);

        DWORD interval = cfg->tickIntervalMs;
        if (interval == 0) interval = 1;
        InternalSleep(interval);
    }

    // Restore speed on shutdown
    if (cfg->addrPlayerBase) {
        // Speed is at offset 0x140 from player entity base — same pattern as external module
        uintptr_t playerBase = 0;
        SafeRead(cfg->addrPlayerBase, playerBase);
        // Restore handled by SpeedHack cached value; on forced shutdown just leave it
    }

    UnmapViewOfFile(cfg);
    CloseHandle(hMap);
}

// ---- DLL entry point (no CRT) ----

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        HANDLE hThread = CreateThread(nullptr, 0,
            [](LPVOID) -> DWORD { StubMain(); return 0; },
            nullptr, 0, nullptr);
        if (hThread) CloseHandle(hThread);
    }
    return TRUE;
}

// ---- Internal module ticks ----

// Offsets within player entity — resolved externally via pattern scan,
// but relative offsets from entity base are stable across patches
static constexpr uint32_t kOffMagicka    = 0x0B0;
static constexpr uint32_t kOffStamina    = 0x0B4;
static constexpr uint32_t kOffUltimate   = 0x0B8;
static constexpr uint32_t kOffHealth     = 0x0A8;
static constexpr uint32_t kOffMaxHealth  = 0x0AC;
static constexpr uint32_t kOffMaxMagicka = 0x0BC;
static constexpr uint32_t kOffMaxStamina = 0x0C0;
static constexpr uint32_t kOffSpeed      = 0x140;
static constexpr uint32_t kOffPosX       = 0x050;
static constexpr uint32_t kOffPosY       = 0x054;
static constexpr uint32_t kOffPosZ       = 0x058;
static constexpr uint32_t kOffActiveBar  = 0x1A0;

// Combat bot state (persistent across ticks)
static enum class CombatState { Idle, LightAttack, CastSkill, BarSwap, Ultimate } g_combatState = CombatState::Idle;
static int g_rotationIdx = 0;
static int g_currentBar = 0; // 0=front, 1=back
static DWORD g_lastActionTick = 0;

static void CombatBotTick(SharedConfig* cfg) {
    uintptr_t playerBase = 0;
    if (!SafeRead(cfg->addrPlayerBase, playerBase) || !playerBase) return;

    uint8_t combatFlag = 0;
    SafeRead(cfg->addrCombatFlag, combatFlag);

    float magicka = 0, maxMagicka = 0, stamina = 0, maxStamina = 0, ult = 0;
    SafeRead(playerBase + kOffMagicka, magicka);
    SafeRead(playerBase + kOffMaxMagicka, maxMagicka);
    SafeRead(playerBase + kOffStamina, stamina);
    SafeRead(playerBase + kOffMaxStamina, maxStamina);
    SafeRead(playerBase + kOffUltimate, ult);

    DWORD now = GetTickCount();
    DWORD elapsed = now - g_lastActionTick;

    auto& skills = (g_currentBar == 0) ? cfg->frontBar : cfg->backBar;

    switch (g_combatState) {
    case CombatState::Idle:
        if (combatFlag) {
            g_combatState = CombatState::LightAttack;
            g_rotationIdx = 0;
        }
        break;

    case CombatState::LightAttack:
        SimulateKey(VK_LBUTTON); // light attack
        g_lastActionTick = now;
        g_combatState = CombatState::CastSkill;
        break;

    case CombatState::CastSkill: {
        if (elapsed < cfg->lightAttackDelayMs) break; // wait for weave window

        // Check ultimate
        if (cfg->combatAutoUlt && ult >= cfg->ultThreshold * 100.0f) {
            g_combatState = CombatState::Ultimate;
            break;
        }

        // Check resource threshold — heavy attack if low
        bool lowResources = (maxMagicka > 0 && magicka / maxMagicka < cfg->resourceThreshold) ||
                            (maxStamina > 0 && stamina / maxStamina < cfg->resourceThreshold);
        if (lowResources) {
            // Hold left click for heavy attack
            INPUT inp{};
            inp.type = INPUT_KEYBOARD;
            inp.ki.wVk = VK_LBUTTON;
            SendInput(1, &inp, sizeof(INPUT));
            InternalSleep(800);
            inp.ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(1, &inp, sizeof(INPUT));
            g_lastActionTick = GetTickCount();
            g_combatState = CombatState::LightAttack;
            break;
        }

        // Find next usable skill by priority
        int bestIdx = -1;
        uint32_t bestPrio = UINT32_MAX;
        for (int i = 0; i < 6; ++i) {
            if (skills[i].skillId == 0) continue;
            if (skills[i].priority < bestPrio) {
                float cost = skills[i].resourceCost;
                if (cost <= magicka || cost <= stamina) {
                    bestPrio = skills[i].priority;
                    bestIdx = i;
                }
            }
        }

        if (bestIdx >= 0) {
            // Skills map to keys 1-5 on respective bar, slot 6 is typically R for ult
            WORD skillKey = (bestIdx < 5) ? static_cast<WORD>('1' + bestIdx) : static_cast<WORD>('R');
            SimulateKey(skillKey);
            g_lastActionTick = GetTickCount();
            g_rotationIdx++;

            // After cycling through rotation, swap bars
            if (g_rotationIdx >= 5 && cfg->combatAutoSwap) {
                g_combatState = CombatState::BarSwap;
            } else {
                g_combatState = CombatState::LightAttack;
            }
        } else {
            // No usable skills, go back to light attack
            g_combatState = CombatState::LightAttack;
        }
        break;
    }

    case CombatState::BarSwap:
        SimulateKey(VK_OEM_3); // tilde key for bar swap
        g_currentBar = 1 - g_currentBar;
        g_rotationIdx = 0;
        g_lastActionTick = GetTickCount();
        g_combatState = CombatState::LightAttack;
        break;

    case CombatState::Ultimate:
        SimulateKey('R');
        g_lastActionTick = GetTickCount();
        g_combatState = CombatState::LightAttack;
        break;
    }
}

static DWORD g_lastDefenseAction = 0;

static void AutoDefenseTick(SharedConfig* cfg) {
    DWORD now = GetTickCount();
    if (now - g_lastDefenseAction < 500) return; // global cooldown between defensive actions

    // Read cast bar
    if (!cfg->addrCastBar) return;

    struct CastBarData {
        float progress;    // 0.0 – 1.0
        uint8_t active;
        uint8_t interruptible;
    } castBar{};
    SafeRead(cfg->addrCastBar, castBar);

    // Random reaction delay
    static DWORD g_reactionWaitUntil = 0;
    if (g_reactionWaitUntil > now) return;

    if (castBar.active && castBar.interruptible &&
        castBar.progress >= cfg->interruptCastThreshold) {
        // Bash: block + light attack
        SimulateKey(VK_RBUTTON); // block
        InternalSleep(50);
        SimulateKey(VK_LBUTTON); // attack = bash while blocking

        DWORD jitter = cfg->defenseReactionMinMs +
            (GetTickCount() % (cfg->defenseReactionMaxMs - cfg->defenseReactionMinMs + 1));
        g_reactionWaitUntil = now + jitter;
        g_lastDefenseAction = now;
    }
}

static float g_originalSpeed = 0.0f;
static bool g_speedCached = false;

static void SpeedHackTick(SharedConfig* cfg) {
    uintptr_t playerBase = 0;
    if (!SafeRead(cfg->addrPlayerBase, playerBase) || !playerBase) return;

    float currentSpeed = 0;
    SafeRead(playerBase + kOffSpeed, currentSpeed);

    if (!g_speedCached && currentSpeed > 0.0f) {
        g_originalSpeed = currentSpeed;
        g_speedCached = true;
    }

    if (g_speedCached) {
        float target = g_originalSpeed * cfg->speedMultiplier;
        SafeWrite(playerBase + kOffSpeed, target);
    }
}

static float g_originalGcd = 0.0f;
static bool g_gcdPatched = false;

static void GCDPatchTick(SharedConfig* cfg) {
    if (!cfg->addrGcdTimer) return;

    float gcd = 0;
    SafeRead(cfg->addrGcdTimer, gcd);

    if (!g_gcdPatched) {
        g_originalGcd = gcd;
        float reduced = g_originalGcd - cfg->gcdReductionMs;
        if (reduced < 950.0f) reduced = 950.0f; // server rejects <950
        SafeWrite(cfg->addrGcdTimer, reduced);
        g_gcdPatched = true;
    }
}

static void TeleportTick(SharedConfig* cfg) {
    uintptr_t playerBase = 0;
    if (!SafeRead(cfg->addrPlayerBase, playerBase) || !playerBase) return;

    if (cfg->teleportStepped) {
        float px = 0, py = 0, pz = 0;
        SafeRead(playerBase + kOffPosX, px);
        SafeRead(playerBase + kOffPosY, py);
        SafeRead(playerBase + kOffPosZ, pz);

        float dx = cfg->teleportX - px;
        float dy = cfg->teleportY - py;
        float dz = cfg->teleportZ - pz;
        float dist = dx*dx + dy*dy + dz*dz;

        if (dist < cfg->teleportStepSize * cfg->teleportStepSize) {
            // Close enough, snap to final
            SafeWrite(playerBase + kOffPosX, cfg->teleportX);
            SafeWrite(playerBase + kOffPosY, cfg->teleportY);
            SafeWrite(playerBase + kOffPosZ, cfg->teleportZ);
            cfg->teleportPending = 0;
        } else {
            // Normalize and step
            float len = 1.0f;
            if (dist > 0) {
                len = dist;
                // Fast inverse sqrt approximation
                float x2 = dist * 0.5f;
                int i = *reinterpret_cast<int*>(&dist);
                i = 0x5f3759df - (i >> 1);
                float invSqrt = *reinterpret_cast<float*>(&i);
                invSqrt *= (1.5f - x2 * invSqrt * invSqrt);
                len = 1.0f / invSqrt;
            }
            float step = cfg->teleportStepSize / len;
            SafeWrite(playerBase + kOffPosX, px + dx * step);
            SafeWrite(playerBase + kOffPosY, py + dy * step);
            SafeWrite(playerBase + kOffPosZ, pz + dz * step);
        }
    } else {
        // Instant teleport
        SafeWrite(playerBase + kOffPosX, cfg->teleportX);
        SafeWrite(playerBase + kOffPosY, cfg->teleportY);
        SafeWrite(playerBase + kOffPosZ, cfg->teleportZ);
        cfg->teleportPending = 0;
    }
}
