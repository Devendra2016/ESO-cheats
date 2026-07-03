#include "teleport.h"
#include <fstream>
#include <nlohmann/json.hpp>
#include <cmath>

using json = nlohmann::json;

static constexpr uint32_t kOffPosX = 0x050;
static constexpr uint32_t kOffPosY = 0x054;
static constexpr uint32_t kOffPosZ = 0x058;

void Teleport::TeleportTo(ProcessHandle& proc, float x, float y, float z) {
    uintptr_t playerBase = 0;
    proc.Read(m_playerBaseAddr, playerBase);
    if (!playerBase) return;

    proc.Write(playerBase + kOffPosX, x);
    proc.Write(playerBase + kOffPosY, y);
    proc.Write(playerBase + kOffPosZ, z);
}

void Teleport::StepTeleport(ProcessHandle& proc, float x, float y, float z, float stepSize) {
    uintptr_t playerBase = 0;
    proc.Read(m_playerBaseAddr, playerBase);
    if (!playerBase) return;

    float px = 0, py = 0, pz = 0;
    proc.Read(playerBase + kOffPosX, px);
    proc.Read(playerBase + kOffPosY, py);
    proc.Read(playerBase + kOffPosZ, pz);

    float dx = x - px;
    float dy = y - py;
    float dz = z - pz;
    float distSq = dx*dx + dy*dy + dz*dz;

    if (distSq < stepSize * stepSize) {
        // Snap to destination
        proc.Write(playerBase + kOffPosX, x);
        proc.Write(playerBase + kOffPosY, y);
        proc.Write(playerBase + kOffPosZ, z);
    } else {
        float dist = std::sqrt(distSq);
        float step = stepSize / dist;
        proc.Write(playerBase + kOffPosX, px + dx * step);
        proc.Write(playerBase + kOffPosY, py + dy * step);
        proc.Write(playerBase + kOffPosZ, pz + dz * step);
    }
}

void Teleport::SaveBookmark(const std::string& name, ProcessHandle& proc) {
    uintptr_t playerBase = 0;
    proc.Read(m_playerBaseAddr, playerBase);
    if (!playerBase) return;

    float px = 0, py = 0, pz = 0;
    proc.Read(playerBase + kOffPosX, px);
    proc.Read(playerBase + kOffPosY, py);
    proc.Read(playerBase + kOffPosZ, pz);

    Bookmark bm;
    bm.name = name;
    bm.x = px;
    bm.y = py;
    bm.z = pz;
    m_bookmarks.push_back(bm);
}

std::vector<Bookmark>& Teleport::GetBookmarks() {
    return m_bookmarks;
}

void Teleport::SaveBookmarksToFile(const std::string& path) {
    json j = json::array();
    for (const auto& bm : m_bookmarks) {
        j.push_back({
            {"name", bm.name},
            {"x", bm.x},
            {"y", bm.y},
            {"z", bm.z}
        });
    }

    std::ofstream out(path);
    if (out.is_open()) {
        out << j.dump(4);
    }
}

void Teleport::LoadBookmarksFromFile(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) return;

    json j;
    try {
        in >> j;
        m_bookmarks.clear();
        for (const auto& item : j) {
            Bookmark bm;
            bm.name = item.value("name", "Unknown");
            bm.x = item.value("x", 0.0f);
            bm.y = item.value("y", 0.0f);
            bm.z = item.value("z", 0.0f);
            m_bookmarks.push_back(bm);
        }
    } catch (...) {
        // Ignore parsing errors
    }
}
