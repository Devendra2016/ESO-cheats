#pragma once
#include <cstdint>
#include <vector>

class ProcessHandle;

class MapReveal {
public:
    void Reveal(ProcessHandle& proc);
    void Restore(ProcessHandle& proc);

private:
    bool ResolveAddress(ProcessHandle& proc);

    uintptr_t discoveryBase_ = 0;
    uint32_t bitfieldSize_ = 0;
    std::vector<uint8_t> originalBitfield_;
    bool addressResolved_ = false;
    bool originalCached_ = false;

    // Pattern near the map discovery data load — reads the discovery bitfield array
    static constexpr const char* SIG_MAP_DISCOVERY = "48 8B 0D ?? ?? ?? ?? 0F B6 44 01 ?? 84 C0 74 ?? 48 8B 05";
    // Size field sits at this offset from the base pointer
    static constexpr uint32_t OFFSET_BITFIELD_SIZE = 0x10;
    static constexpr uint32_t OFFSET_BITFIELD_DATA = 0x18;
};
