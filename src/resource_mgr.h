#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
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
    static ResourceFork createEmpty() { return ResourceFork{}; }

    // Parses a Macintosh Resource Fork binary buffer.
    // Handles empty (0-byte) forks and valid empty serialized forks (0 types) gracefully.
    bool parse(const std::vector<uint8_t>& raw);
    std::vector<uint8_t> serialize() const;

    void addResource(uint32_t type, int16_t id, const std::vector<uint8_t>& data, const std::string& name = "");
    ResourceEntry& addOrReplaceResource(uint32_t type, int16_t id, const std::vector<uint8_t>& data,
                                        const std::string& name = "", uint8_t attrs = 0, uint32_t handle = 0);
    bool removeResource(uint32_t type, int16_t id);

    // O(1) lookup by (type, id)
    const ResourceEntry* find(uint32_t type, int16_t id) const;
    ResourceEntry* find(uint32_t type, int16_t id);
    const ResourceEntry* findNamed(uint32_t type, const std::string& name) const;
    ResourceEntry* findNamed(uint32_t type, const std::string& name);
    const ResourceEntry* findNamedIgnoreCase(uint32_t type, const std::string& name) const;
    ResourceEntry* findNamedIgnoreCase(uint32_t type, const std::string& name);
    const ResourceEntry* findByHandle(uint32_t handle) const;
    ResourceEntry* findByHandle(uint32_t handle);

    std::vector<const ResourceEntry*> listType(uint32_t type) const;
    size_t countResources(uint32_t type) const;
    const ResourceEntry* getIndResource(uint32_t type, int16_t index1Based) const;
    ResourceEntry* getIndResource(uint32_t type, int16_t index1Based);
    size_t countTypes() const { return typeOrder_.size(); }
    uint32_t getIndType(int16_t index1Based) const;
    int16_t uniqueID(uint32_t type) const;

    const std::vector<ResourceEntry>& entries() const { return entries_; }
    std::vector<ResourceEntry>& entries() { return entries_; }
    void rebuildIndex();
    void clear();
    bool empty() const { return entries_.empty(); }

private:
    static uint64_t makeKey(uint32_t type, int16_t id) {
        return (static_cast<uint64_t>(type) << 16) | static_cast<uint16_t>(id);
    }

    std::vector<ResourceEntry> entries_;
    std::unordered_map<uint64_t, size_t> index_;
    std::unordered_map<uint32_t, std::vector<size_t>> typeIndex_;
    std::vector<uint32_t> typeOrder_;
};

// Hidden ClassicMac High-Resolution Capability Header ('HRES', 16 bytes big-endian).
// Can be embedded either as a Macintosh Resource Fork 'HRES' resource (ID 0 or 128)
// OR as a hidden 16-byte magic signature inside CODE 1. Vintage Classic Mac OS ignores it;
// ClassicMac uses it to enable 1024x684 Hi-Res mode for aware apps and automatically fall
// back to Classic 512x342 for legacy apps without this header!
struct HiResHeader {
    static constexpr uint32_t MAGIC = 0x48524553u; // 'HRES'
    static constexpr uint16_t FLAG_SUPPORTS_HIRES = 0x0001;
    static constexpr uint16_t FLAG_PREFERS_HIRES  = 0x0002;
    static constexpr uint16_t FLAG_SCALABLE       = 0x0004;

    uint16_t version = 1;
    uint16_t flags = FLAG_SUPPORTS_HIRES | FLAG_SCALABLE;
    uint16_t preferredWidth  = 1024;
    uint16_t preferredHeight = 684;
    uint16_t minWidth  = 512;
    uint16_t minHeight = 342;

    std::vector<uint8_t> serialize() const;
    static bool parse(const uint8_t* data, size_t len, HiResHeader& out);
    static bool detectInResourceFork(const ResourceFork& rsrc, HiResHeader& out);
};

} // namespace mac
