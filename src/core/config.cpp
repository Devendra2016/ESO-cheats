#include "core/config.h"
#include <nlohmann/json.hpp>
#include <fstream>

using json = nlohmann::json;

namespace keen {

// JSON serialization macros — avoid repetition
#define J_OPT(j, key, field) do { if (j.contains(key)) j.at(key).get_to(field); } while(0)

static void to_json(json& j, const ESPConfig& c) {
    j = json{
        {"enabled",         c.enabled},
        {"showNames",       c.showNames},
        {"showHealth",      c.showHealth},
        {"showDistance",     c.showDistance},
        {"showBoundingBox", c.showBoundingBox},
        {"maxDistance",      c.maxDistance},
        {"colorEnemy",      c.colorEnemy},
        {"colorFriendly",   c.colorFriendly},
        {"colorNeutral",    c.colorNeutral},
        {"colorResource",   c.colorResource},
        {"filterPlayers",   c.filterPlayers},
        {"filterNPCs",      c.filterNPCs},
        {"filterResources", c.filterResources},
        {"filterChests",    c.filterChests}
    };
}

static void from_json(const json& j, ESPConfig& c) {
    ESPConfig def;
    J_OPT(j, "enabled",         c.enabled);
    J_OPT(j, "showNames",       c.showNames);
    J_OPT(j, "showHealth",      c.showHealth);
    J_OPT(j, "showDistance",     c.showDistance);
    J_OPT(j, "showBoundingBox", c.showBoundingBox);
    J_OPT(j, "maxDistance",      c.maxDistance);
    J_OPT(j, "colorEnemy",      c.colorEnemy);
    J_OPT(j, "colorFriendly",   c.colorFriendly);
    J_OPT(j, "colorNeutral",    c.colorNeutral);
    J_OPT(j, "colorResource",   c.colorResource);
    J_OPT(j, "filterPlayers",   c.filterPlayers);
    J_OPT(j, "filterNPCs",      c.filterNPCs);
    J_OPT(j, "filterResources", c.filterResources);
    J_OPT(j, "filterChests",    c.filterChests);
}

static void to_json(json& j, const CombatBotConfig& c) {
    j = json{
        {"enabled",            c.enabled},
        {"rotationDelay",      c.rotationDelay},
        {"targetSwitchDelay",  c.targetSwitchDelay},
        {"maxEngageRange",     c.maxEngageRange},
        {"useHeavyAttack",     c.useHeavyAttack},
        {"useLight",           c.useLight},
        {"blockCancel",        c.blockCancel},
        {"burstComboSlot",     c.burstComboSlot},
        {"abilityRotation",    c.abilityRotation}
    };
}

static void from_json(const json& j, CombatBotConfig& c) {
    J_OPT(j, "enabled",           c.enabled);
    J_OPT(j, "rotationDelay",     c.rotationDelay);
    J_OPT(j, "targetSwitchDelay", c.targetSwitchDelay);
    J_OPT(j, "maxEngageRange",    c.maxEngageRange);
    J_OPT(j, "useHeavyAttack",    c.useHeavyAttack);
    J_OPT(j, "useLight",          c.useLight);
    J_OPT(j, "blockCancel",       c.blockCancel);
    J_OPT(j, "burstComboSlot",    c.burstComboSlot);
    J_OPT(j, "abilityRotation",   c.abilityRotation);
}

static void to_json(json& j, const SpeedHackConfig& c) {
    j = json{{"enabled", c.enabled}, {"multiplier", c.multiplier}};
}

static void from_json(const json& j, SpeedHackConfig& c) {
    J_OPT(j, "enabled",    c.enabled);
    J_OPT(j, "multiplier", c.multiplier);
}

static void to_json(json& j, const TeleportBookmark& b) {
    j = json{{"name", b.name}, {"x", b.x}, {"y", b.y}, {"z", b.z}};
}

static void from_json(const json& j, TeleportBookmark& b) {
    J_OPT(j, "name", b.name);
    J_OPT(j, "x",    b.x);
    J_OPT(j, "y",    b.y);
    J_OPT(j, "z",    b.z);
}

static void to_json(json& j, const TeleportConfig& c) {
    j = json{{"enabled", c.enabled}, {"bookmarks", c.bookmarks}};
}

static void from_json(const json& j, TeleportConfig& c) {
    J_OPT(j, "enabled",   c.enabled);
    J_OPT(j, "bookmarks", c.bookmarks);
}

static void to_json(json& j, const HotkeyConfig& c) {
    j = json{
        {"toggleMenu",       c.toggleMenu},
        {"toggleESP",        c.toggleESP},
        {"toggleCombatBot",  c.toggleCombatBot},
        {"toggleSpeedHack",  c.toggleSpeedHack},
        {"teleportToTarget", c.teleportToTarget},
        {"savePosition",     c.savePosition},
        {"panic",            c.panic}
    };
}

static void from_json(const json& j, HotkeyConfig& c) {
    J_OPT(j, "toggleMenu",       c.toggleMenu);
    J_OPT(j, "toggleESP",        c.toggleESP);
    J_OPT(j, "toggleCombatBot",  c.toggleCombatBot);
    J_OPT(j, "toggleSpeedHack",  c.toggleSpeedHack);
    J_OPT(j, "teleportToTarget", c.teleportToTarget);
    J_OPT(j, "savePosition",     c.savePosition);
    J_OPT(j, "panic",            c.panic);
}

static void to_json(json& j, const BotTimingConfig& c) {
    j = json{
        {"inputJitter",    c.inputJitter},
        {"actionCooldown", c.actionCooldown},
        {"harvestDelay",   c.harvestDelay},
        {"lootDelay",      c.lootDelay}
    };
}

static void from_json(const json& j, BotTimingConfig& c) {
    J_OPT(j, "inputJitter",    c.inputJitter);
    J_OPT(j, "actionCooldown", c.actionCooldown);
    J_OPT(j, "harvestDelay",   c.harvestDelay);
    J_OPT(j, "lootDelay",      c.lootDelay);
}

static void to_json(json& j, const FrameworkConfig& c) {
    j = json{
        {"hotkeys",   c.hotkeys},
        {"esp",       c.esp},
        {"combatBot", c.combatBot},
        {"speedHack", c.speedHack},
        {"teleport",  c.teleport},
        {"botTiming", c.botTiming}
    };
}

static void from_json(const json& j, FrameworkConfig& c) {
    J_OPT(j, "hotkeys",   c.hotkeys);
    J_OPT(j, "esp",       c.esp);
    J_OPT(j, "combatBot", c.combatBot);
    J_OPT(j, "speedHack", c.speedHack);
    J_OPT(j, "teleport",  c.teleport);
    J_OPT(j, "botTiming", c.botTiming);
}

#undef J_OPT

bool FrameworkConfig::Load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) return false;

    try {
        json j;
        file >> j;
        *this = j.get<FrameworkConfig>();
        return true;
    } catch (const json::exception&) {
        // Parse failure or missing fields — keep defaults for anything not loaded
        *this = GetDefault();
        return false;
    }
}

bool FrameworkConfig::Save(const std::string& path) const {
    std::ofstream file(path);
    if (!file.is_open()) return false;

    try {
        json j = *this;
        file << j.dump(4);
        return true;
    } catch (const json::exception&) {
        return false;
    }
}

FrameworkConfig FrameworkConfig::GetDefault() {
    FrameworkConfig cfg;
    // All structs default-initialize to their declared defaults
    return cfg;
}

} // namespace keen
