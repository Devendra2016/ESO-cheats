#pragma once
#include <cstdint>

// Shared memory layout between external overlay and internal stub
// Mapped via Local\\EsoFrameworkShm

#pragma pack(push, 1)
struct SharedConfig {
    // Control
    uint32_t magic;              // 0xE50F0001
    uint8_t  shutdownSignal;
    uint8_t  pad0[3];

    // Tick rate
    uint32_t tickIntervalMs;

    // Combat bot
    uint8_t  combatBotEnabled;
    uint8_t  combatAutoSwap;
    uint8_t  combatAutoUlt;
    uint8_t  pad1;
    uint32_t lightAttackDelayMs;
    float    ultThreshold;       // 0.0–1.0
    float    resourceThreshold;  // below this fraction, heavy attack
    struct SkillEntry {
        uint32_t skillId;
        uint32_t priority;
        float    resourceCost;
        float    cooldownMs;
    } frontBar[6], backBar[6];

    // Auto defense
    uint8_t  autoDefenseEnabled;
    uint8_t  pad2[3];
    uint32_t defenseReactionMinMs;
    uint32_t defenseReactionMaxMs;
    float    interruptCastThreshold; // cast progress fraction to react at

    // GCD tweak
    uint8_t  gcdTweakEnabled;
    uint8_t  pad3[3];
    float    gcdReductionMs;

    // Speed hack
    uint8_t  speedHackEnabled;
    uint8_t  pad4[3];
    float    speedMultiplier;
    uint8_t  speedDisableInPvP;
    uint8_t  pad5[3];

    // Teleport
    uint8_t  teleportPending;    // set to 1 by external, cleared by internal after exec
    uint8_t  teleportStepped;
    uint8_t  pad6[2];
    float    teleportX, teleportY, teleportZ;
    float    teleportStepSize;

    // Addresses resolved by external pattern scanner, consumed by internal
    uint64_t addrPlayerBase;
    uint64_t addrEntityList;
    uint64_t addrGcdTimer;
    uint64_t addrCombatFlag;
    uint64_t addrCastBar;
    uint64_t addrActiveBar;
    uint64_t addrQuestJournal;
};
#pragma pack(pop)

static_assert(sizeof(SharedConfig) < 4096, "SharedConfig must fit in one page");

constexpr uint32_t kSharedConfigMagic = 0xE50F0001;
constexpr const char* kSharedMemName = "Local\\EsoFrameworkShm";

void StubMain();
