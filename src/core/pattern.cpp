#include "core/pattern.h"
#include <sstream>
#include <algorithm>

namespace keen {

Pattern::Pattern(const char* ida_pattern) : sig(ida_pattern) {
    std::istringstream stream(ida_pattern);
    std::string token;
    while (stream >> token) {
        if (token == "?" || token == "??") {
            bytes.push_back(0x00);
            mask.push_back(false); // wildcard
        } else {
            bytes.push_back(static_cast<uint8_t>(std::stoul(token, nullptr, 16)));
            mask.push_back(true);  // must match
        }
    }
}

uintptr_t Pattern::Scan(ProcessHandle& proc, uintptr_t start, size_t size) const {
    // Check cache first
    auto cached = PatternCache::Instance().Get(sig);
    if (cached) return cached;

    if (bytes.empty()) return 0;

    constexpr size_t CHUNK_SIZE = 4096;
    // Read slightly more than chunk to handle patterns spanning chunk boundaries
    const size_t overlapSize = bytes.size() - 1;
    auto buffer = std::make_unique<uint8_t[]>(CHUNK_SIZE + overlapSize);

    size_t patLen = bytes.size();
    size_t scanned = 0;

    while (scanned < size) {
        size_t toRead = (std::min)(CHUNK_SIZE + overlapSize, size - scanned);
        if (!proc.ReadBuffer(start + scanned, buffer.get(), toRead)) {
            // Skip unreadable pages
            scanned += CHUNK_SIZE;
            continue;
        }

        size_t searchEnd = (toRead >= patLen) ? (toRead - patLen + 1) : 0;
        for (size_t i = 0; i < searchEnd; ++i) {
            bool found = true;
            for (size_t j = 0; j < patLen; ++j) {
                if (mask[j] && buffer[i + j] != bytes[j]) {
                    found = false;
                    break;
                }
            }
            if (found) {
                uintptr_t result = start + scanned + i;
                PatternCache::Instance().Store(sig, result);
                return result;
            }
        }

        // Advance by CHUNK_SIZE, keeping overlap for boundary patterns
        scanned += CHUNK_SIZE;
    }

    return 0;
}

uintptr_t Pattern::ScanModule(ProcessHandle& proc, const wchar_t* moduleName) const {
    uintptr_t base = proc.GetModuleBase(moduleName);
    size_t modSize  = proc.GetModuleSize(moduleName);
    if (!base || !modSize) return 0;
    return Scan(proc, base, modSize);
}

// Singleton cache
PatternCache& PatternCache::Instance() {
    static PatternCache instance;
    return instance;
}

uintptr_t PatternCache::Get(const std::string& sig) const {
    auto it = cache_.find(sig);
    return (it != cache_.end()) ? it->second : 0;
}

void PatternCache::Store(const std::string& sig, uintptr_t address) {
    cache_[sig] = address;
}

void PatternCache::Clear() {
    cache_.clear();
}

} // namespace keen
