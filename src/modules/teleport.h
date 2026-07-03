#pragma once
#include <string>
#include <vector>
#include "../core/process.h"

struct Bookmark {
    std::string name;
    float x = 0, y = 0, z = 0;
};

class Teleport {
public:
    void TeleportTo(ProcessHandle& proc, float x, float y, float z);
    void StepTeleport(ProcessHandle& proc, float x, float y, float z, float stepSize);
    void SaveBookmark(const std::string& name, ProcessHandle& proc);

    std::vector<Bookmark>& GetBookmarks();

    void SaveBookmarksToFile(const std::string& path);
    void LoadBookmarksFromFile(const std::string& path);

    void SetPlayerBaseAddr(uintptr_t addr) { m_playerBaseAddr = addr; }

private:
    std::vector<Bookmark> m_bookmarks;
    uintptr_t m_playerBaseAddr = 0;
    bool      m_stepping       = false;
    float     m_destX = 0, m_destY = 0, m_destZ = 0;
    float     m_stepSize = 1.0f;
};
