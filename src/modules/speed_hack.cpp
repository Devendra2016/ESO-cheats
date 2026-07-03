#include "speed_hack.h"

static constexpr uint32_t kOffSpeed  = 0x140;
static constexpr uint32_t kOffZoneId = 0x230;

// Cyrodiil and Imperial City zone IDs — PvP zones where speed hack is high-risk
static constexpr uint32_t kPvPZones[] = {
    181, 182, 183, 184,  // Cyrodiil campaigns
    584, 643,            // Imperial City + Sewers
};

static bool IsPvPZone(uint32_t zoneId) {
    for (auto z : kPvPZones) {
        if (z == zoneId) return true;
    }
    return false;
}

void SpeedHack::Update(ProcessHandle& proc, const FrameworkConfig& config) {
    uintptr_t playerBase = 0;
    proc.Read(config.addrPlayerBase, playerBase);
    if (!playerBase) return;

    m_playerBase = playerBase;

    // Read current speed
    float currentSpeed = 0;
    proc.Read(playerBase + kOffSpeed, currentSpeed);
    if (currentSpeed <= 0.0f) return;

    // Cache original on first valid read
    if (!m_cached) {
        m_originalSpeed = currentSpeed;
        m_cached = true;
    }

    // PvP zone auto-disable
    if (config.speedDisableInPvP) {
        uint32_t zoneId = 0;
        proc.Read(playerBase + kOffZoneId, zoneId);
        if (IsPvPZone(zoneId)) {
            // Restore to original if we patched it
            if (currentSpeed != m_originalSpeed) {
                proc.Write(playerBase + kOffSpeed, m_originalSpeed);
            }
            return;
        }
    }

    // Apply speed multiplier
    float target = m_originalSpeed * config.speedMultiplier;
    if (target != currentSpeed) {
        proc.Write(playerBase + kOffSpeed, target);
    }
}

void SpeedHack::Restore(ProcessHandle& proc) {
    if (!m_cached || !m_playerBase) return;

    proc.Write(m_playerBase + kOffSpeed, m_originalSpeed);
    m_cached = false;
    m_originalSpeed = 0.0f;
    m_playerBase = 0;
}
