#include "map_reveal.h"
#include "../core/process.h"
#include "../core/pattern.h"
#include <cstring>

bool MapReveal::ResolveAddress(ProcessHandle& proc) {
    Pattern pat;

    uintptr_t sig = pat.ScanModule(proc, "eso64.exe", SIG_MAP_DISCOVERY);
    if (!sig) return false;

    // Resolve RIP-relative: 48 8B 0D [XX XX XX XX]
    int32_t disp = proc.Read<int32_t>(sig + 3);
    uintptr_t discoveryMgr = sig + 7 + disp;

    // Dereference the manager pointer
    uintptr_t mgr = proc.Read<uintptr_t>(discoveryMgr);
    if (!mgr) return false;

    discoveryBase_ = mgr;

    // Read bitfield size from the structure
    bitfieldSize_ = proc.Read<uint32_t>(mgr + OFFSET_BITFIELD_SIZE);

    // Sanity check — ESO has ~3000+ discoverable locations, bitfield should be
    // in the hundreds of bytes range. Cap at 16KB to catch bad reads.
    if (bitfieldSize_ == 0 || bitfieldSize_ > 16384) {
        bitfieldSize_ = 0;
        return false;
    }

    return true;
}

void MapReveal::Reveal(ProcessHandle& proc) {
    if (!addressResolved_) {
        addressResolved_ = ResolveAddress(proc);
        if (!addressResolved_)
            return;
    }

    // Re-read the manager pointer in case the object moved
    // The pattern gives us the global pointer location which is stable,
    // but re-resolve each call for safety
    uintptr_t mgr = discoveryBase_;
    if (!mgr || !bitfieldSize_) return;

    uintptr_t dataAddr = mgr + OFFSET_BITFIELD_DATA;

    // Cache original bitfield if not yet done
    if (!originalCached_) {
        originalBitfield_.resize(bitfieldSize_);
        proc.Read(dataAddr, originalBitfield_.data(), bitfieldSize_);
        originalCached_ = true;
    }

    // Set all bits to 1 — reveals every discoverable location
    std::vector<uint8_t> revealed(bitfieldSize_, 0xFF);
    proc.Write(dataAddr, revealed.data(), bitfieldSize_);
}

void MapReveal::Restore(ProcessHandle& proc) {
    if (!originalCached_ || !addressResolved_ || originalBitfield_.empty())
        return;

    uintptr_t mgr = discoveryBase_;
    if (!mgr) return;

    uintptr_t dataAddr = mgr + OFFSET_BITFIELD_DATA;
    proc.Write(dataAddr, originalBitfield_.data(), bitfieldSize_);
}
