#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mac {

inline uint32_t fourCC(const char s[4]) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8)  |
            static_cast<uint32_t>(static_cast<uint8_t>(s[3]));
}

inline std::string fourCCToString(uint32_t v) {
    char s[5] = {
        static_cast<char>((v >> 24) & 0xFF),
        static_cast<char>((v >> 16) & 0xFF),
        static_cast<char>((v >> 8) & 0xFF),
        static_cast<char>(v & 0xFF),
        '\0'
    };
    return s;
}

struct ResourceEntry {
    uint32_t type = 0;
    int16_t  id = 0;
    std::string name;
    uint8_t  attrs = 0;
    std::vector<uint8_t> data;
    uint32_t handle = 0; // Cached handle in emulated Mac RAM (0 if not yet loaded)
};

class ResourceFork {
public:
    bool parse(const std::vector<uint8_t>& raw);
    std::vector<uint8_t> serialize() const;

    void addResource(uint32_t type, int16_t id, const std::vector<uint8_t>& data, const std::string& name = "");
    const ResourceEntry* find(uint32_t type, int16_t id) const;
    ResourceEntry* find(uint32_t type, int16_t id);
    const ResourceEntry* findNamed(uint32_t type, const std::string& name) const;
    std::vector<const ResourceEntry*> listType(uint32_t type) const;

    const std::vector<ResourceEntry>& entries() const { return entries_; }
    std::vector<ResourceEntry>& entries() { return entries_; }
    void clear() { entries_.clear(); }
    bool empty() const { return entries_.empty(); }

private:
    std::vector<ResourceEntry> entries_;
};

} // namespace mac
