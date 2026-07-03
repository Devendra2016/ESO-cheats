#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include "process.h"

namespace keen {

struct Pattern {
    std::vector<uint8_t> bytes;
    std::vector<bool>    mask;  // true = must match, false = wildcard
    std::string          sig;   // original IDA string, used as cache key

    Pattern() = default;
    explicit Pattern(const char* ida_pattern);

    uintptr_t Scan(ProcessHandle& proc, uintptr_t start, size_t size) const;
    uintptr_t ScanModule(ProcessHandle& proc, const wchar_t* moduleName) const;
};

class PatternCache {
public:
    static PatternCache& Instance();

    // Returns cached result or 0 if not cached
    uintptr_t Get(const std::string& sig) const;
    void      Store(const std::string& sig, uintptr_t address);
    void      Clear();

private:
    PatternCache() = default;
    std::unordered_map<std::string, uintptr_t> cache_;
};

} // namespace keen
