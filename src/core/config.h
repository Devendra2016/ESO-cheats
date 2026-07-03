#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <array>

namespace keen {

struct ESPConfig {
    bool        enabled          = true;
    bool        showNames        = true;
    bool        showHealth       = true;
    bool        showDistance      = true;
    bool        showBoundingBox  = true;
    float       maxDistance       = 200.0f;   // in-game units
    uint32_t    colorEnemy       = 0xFFFF0000; // ARGB red
    uint32_t    colorFriendly    = 0xFF00FF00; // ARGB green
    uint32_t    colorNeutral     = 0xFFFFFF00; // ARGB yellow
    uint32_t    colorResource    = 0xFF00FFFF; // ARGB cyan
    bool        filterPlayers    = true;
    bool        filterNPCs       = true;
    bool        filterResources  = true;
    bool        filterChests     = true;
};

struct CombatBotConfig {
    bool        enabled          = false;
    float       rotationDelay    = 0.8f;     // seconds between ability casts
    float       targetSwitchDelay= 0.5f;
    float       maxEngageRange   = 30.0f;
    bool        useHeavyAttack   = true;
    bool        useLight         = true;
    bool        blockCancel      = false;
    int         burstComboSlot   = 1;        // 1-5 skill bar slot
    std::vector<int> abilityRotation = {1, 2, 3, 4, 5};
};

struct SpeedHackConfig {
    bool        enabled          = false;
    float       multiplier       = 1.5f;
};

struct TeleportBookmark {
    std::string name;
    float       x = 0.f, y = 0.f, z = 0.f;
};

struct TeleportConfig {
    bool        enabled          = false;
    std::vector<TeleportBookmark> bookmarks;
};

struct HotkeyConfig {
    int         toggleMenu       = VK_INSERT;
    int         toggleESP        = VK_F1;
    int         toggleCombatBot  = VK_F2;
    int         toggleSpeedHack  = VK_F3;
    int         teleportToTarget = VK_F4;
    int         savePosition     = VK_F5;
    int         panic            = VK_END;    // kill-switch
};

struct BotTimingConfig {
    float       inputJitter      = 0.05f;    // random delay ± seconds
    float       actionCooldown   = 0.15f;
    float       harvestDelay     = 1.2f;
    float       lootDelay        = 0.3f;
};

struct ModuleConfig {
    bool enabled = false;
    // Extensible: modules register their own params via json
};

struct FrameworkConfig {
    HotkeyConfig     hotkeys;
    ESPConfig        esp;
    CombatBotConfig  combatBot;
    SpeedHackConfig  speedHack;
    TeleportConfig   teleport;
    BotTimingConfig  botTiming;

    bool Load(const std::string& path);
    bool Save(const std::string& path) const;

    static FrameworkConfig GetDefault();
};

} // namespace keen
