#include "resource_mgr.h"
#include <algorithm>
#include <map>

namespace mac {

static uint16_t rd16be(const std::vector<uint8_t>& b, size_t off) {
    if (off + 2 > b.size()) return 0;
    return (static_cast<uint16_t>(b[off]) << 8) | b[off + 1];
}

static uint32_t rd32be(const std::vector<uint8_t>& b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return (static_cast<uint32_t>(rd16be(b, off)) << 16) | rd16be(b, off + 2);
}

static void wr16be(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    b.push_back(static_cast<uint8_t>(v & 0xFF));
}

static void wr32be(std::vector<uint8_t>& b, uint32_t v) {
    wr16be(b, static_cast<uint16_t>((v >> 16) & 0xFFFF));
    wr16be(b, static_cast<uint16_t>(v & 0xFFFF));
}

bool ResourceFork::parse(const std::vector<uint8_t>& raw) {
    entries_.clear();
    if (raw.size() < 256) return false;

    uint32_t dataOff = rd32be(raw, 0);
    uint32_t mapOff  = rd32be(raw, 4);
    uint32_t dataLen = rd32be(raw, 8);
    uint32_t mapLen  = rd32be(raw, 12);

    if (dataOff + dataLen > raw.size() || mapOff + mapLen > raw.size() || mapLen < 30) {
        return false;
    }

    uint16_t typeListRel = rd16be(raw, mapOff + 24);
    uint16_t nameListRel = rd16be(raw, mapOff + 26);
    size_t typeListOff = mapOff + typeListRel;
    size_t nameListOff = mapOff + nameListRel;
    if (typeListOff + 2 > raw.size()) return false;

    uint16_t numTypesMinus1 = rd16be(raw, typeListOff);
    int numTypes = (numTypesMinus1 == 0xFFFF) ? 0 : (static_cast<int>(numTypesMinus1) + 1);

    for (int t = 0; t < numTypes; ++t) {
        size_t te = typeListOff + 2 + static_cast<size_t>(t) * 8;
        if (te + 8 > raw.size()) break;
        uint32_t type = rd32be(raw, te);
        int count = static_cast<int>(rd16be(raw, te + 4)) + 1;
        uint16_t refRel = rd16be(raw, te + 6);
        size_t refBase = typeListOff + refRel;

        for (int i = 0; i < count; ++i) {
            size_t re = refBase + static_cast<size_t>(i) * 12;
            if (re + 12 > raw.size()) break;
            ResourceEntry entry;
            entry.type = type;
            entry.id = static_cast<int16_t>(rd16be(raw, re));
            uint16_t nameOff = rd16be(raw, re + 2);
            entry.attrs = raw[re + 4];
            uint32_t resDataRel = (static_cast<uint32_t>(raw[re + 5]) << 16) |
                                  (static_cast<uint32_t>(raw[re + 6]) << 8)  |
                                   static_cast<uint32_t>(raw[re + 7]);

            if (nameOff != 0xFFFF && nameListOff + nameOff < raw.size()) {
                uint8_t nlen = raw[nameListOff + nameOff];
                if (nameListOff + nameOff + 1 + nlen <= raw.size()) {
                    entry.name.assign(reinterpret_cast<const char*>(&raw[nameListOff + nameOff + 1]), nlen);
                }
            }

            size_t dPos = dataOff + resDataRel;
            if (dPos + 4 <= raw.size()) {
                uint32_t rlen = rd32be(raw, dPos);
                if (dPos + 4 + rlen <= raw.size()) {
                    entry.data.assign(raw.begin() + static_cast<ptrdiff_t>(dPos + 4),
                                      raw.begin() + static_cast<ptrdiff_t>(dPos + 4 + rlen));
                }
            }
            entries_.push_back(std::move(entry));
        }
    }
    return !entries_.empty();
}

std::vector<uint8_t> ResourceFork::serialize() const {
    // Group by type
    std::map<uint32_t, std::vector<const ResourceEntry*>> byType;
    for (const auto& e : entries_) {
        byType[e.type].push_back(&e);
    }

    // Build data section
    std::vector<uint8_t> dataSec;
    std::map<const ResourceEntry*, uint32_t> dataOffsets;
    for (const auto& e : entries_) {
        dataOffsets[&e] = static_cast<uint32_t>(dataSec.size());
        wr32be(dataSec, static_cast<uint32_t>(e.data.size()));
        dataSec.insert(dataSec.end(), e.data.begin(), e.data.end());
    }

    // Build name list and reference lists
    std::vector<uint8_t> nameList;
    std::vector<uint8_t> typeList;
    std::vector<uint8_t> refList;

    wr16be(typeList, byType.empty() ? 0xFFFF : static_cast<uint16_t>(byType.size() - 1));
    uint16_t typeListSize = static_cast<uint16_t>(2 + byType.size() * 8);

    for (const auto& [type, list] : byType) {
        wr32be(typeList, type);
        wr16be(typeList, static_cast<uint16_t>(list.size() - 1));
        wr16be(typeList, static_cast<uint16_t>(typeListSize + refList.size()));

        for (const ResourceEntry* e : list) {
            wr16be(refList, static_cast<uint16_t>(e->id));
            if (e->name.empty()) {
                wr16be(refList, 0xFFFF);
            } else {
                wr16be(refList, static_cast<uint16_t>(nameList.size()));
                uint8_t nlen = static_cast<uint8_t>(std::min<size_t>(e->name.size(), 255));
                nameList.push_back(nlen);
                nameList.insert(nameList.end(), e->name.begin(), e->name.begin() + nlen);
            }
            uint32_t doff = dataOffsets[e];
            refList.push_back(e->attrs);
            refList.push_back(static_cast<uint8_t>((doff >> 16) & 0xFF));
            refList.push_back(static_cast<uint8_t>((doff >> 8) & 0xFF));
            refList.push_back(static_cast<uint8_t>(doff & 0xFF));
            wr32be(refList, 0); // reserved handle
        }
    }

    // Build map section
    uint32_t dataOff = 256;
    uint32_t mapOff  = dataOff + static_cast<uint32_t>(dataSec.size());
    uint16_t mapTypeListOff = 28;
    uint16_t mapNameListOff = static_cast<uint16_t>(mapTypeListOff + typeList.size() + refList.size());
    uint32_t mapLen = mapNameListOff + static_cast<uint32_t>(nameList.size());

    std::vector<uint8_t> out;
    out.reserve(mapOff + mapLen);
    // Header (16 bytes + 240 bytes reserved/system)
    wr32be(out, dataOff);
    wr32be(out, mapOff);
    wr32be(out, static_cast<uint32_t>(dataSec.size()));
    wr32be(out, mapLen);
    out.resize(256, 0);

    // Data section
    out.insert(out.end(), dataSec.begin(), dataSec.end());

    // Map header (28 bytes)
    for (int i = 0; i < 16; ++i) out.push_back(out[static_cast<size_t>(i)]); // Copy of header
    wr32be(out, 0); // next map handle
    wr16be(out, 0); // file ref
    wr16be(out, 0); // map attrs
    wr16be(out, mapTypeListOff);
    wr16be(out, mapNameListOff);

    out.insert(out.end(), typeList.begin(), typeList.end());
    out.insert(out.end(), refList.begin(), refList.end());
    out.insert(out.end(), nameList.begin(), nameList.end());
    return out;
}

void ResourceFork::addResource(uint32_t type, int16_t id, const std::vector<uint8_t>& data, const std::string& name) {
    for (auto& e : entries_) {
        if (e.type == type && e.id == id) {
            e.data = data;
            e.name = name;
            return;
        }
    }
    ResourceEntry e;
    e.type = type;
    e.id = id;
    e.name = name;
    e.data = data;
    entries_.push_back(std::move(e));
}

const ResourceEntry* ResourceFork::find(uint32_t type, int16_t id) const {
    for (const auto& e : entries_) {
        if (e.type == type && e.id == id) return &e;
    }
    return nullptr;
}

ResourceEntry* ResourceFork::find(uint32_t type, int16_t id) {
    for (auto& e : entries_) {
        if (e.type == type && e.id == id) return &e;
    }
    return nullptr;
}

const ResourceEntry* ResourceFork::findNamed(uint32_t type, const std::string& name) const {
    for (const auto& e : entries_) {
        if (e.type == type && e.name == name) return &e;
    }
    return nullptr;
}

std::vector<const ResourceEntry*> ResourceFork::listType(uint32_t type) const {
    std::vector<const ResourceEntry*> res;
    for (const auto& e : entries_) {
        if (e.type == type) res.push_back(&e);
    }
    return res;
}

std::vector<uint8_t> HiResHeader::serialize() const {
    std::vector<uint8_t> out;
    out.reserve(16);
    auto put16 = [&](uint16_t v) {
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    put16(static_cast<uint16_t>((MAGIC >> 16) & 0xFFFF));
    put16(static_cast<uint16_t>(MAGIC & 0xFFFF));
    put16(version);
    put16(flags);
    put16(preferredWidth);
    put16(preferredHeight);
    put16(minWidth);
    put16(minHeight);
    return out;
}

bool HiResHeader::parse(const uint8_t* data, size_t len, HiResHeader& out) {
    if (!data || len < 16) return false;
    auto rd16 = [&](size_t o) -> uint16_t {
        return static_cast<uint16_t>((static_cast<uint16_t>(data[o]) << 8) | data[o + 1]);
    };
    uint32_t magic = (static_cast<uint32_t>(rd16(0)) << 16) | rd16(2);
    if (magic != MAGIC) return false;
    uint16_t ver = rd16(4);
    if (ver < 1 || ver > 4) return false;
    uint16_t pw = rd16(8);
    uint16_t ph = rd16(10);
    if (pw < 512 || pw > 2048 || ph < 342 || ph > 2048) return false;

    out.version = ver;
    out.flags = rd16(6);
    out.preferredWidth = pw;
    out.preferredHeight = ph;
    out.minWidth = rd16(12);
    out.minHeight = rd16(14);
    return true;
}

bool HiResHeader::detectInResourceFork(const ResourceFork& rsrc, HiResHeader& out) {
    // 1. Check explicit 'HRES' Macintosh resource (ID 0, ID 128, or any ID)
    const ResourceEntry* res = rsrc.find(fourCC("HRES"), 0);
    if (!res) res = rsrc.find(fourCC("HRES"), 128);
    if (!res) {
        auto all = rsrc.listType(fourCC("HRES"));
        if (!all.empty()) res = all.front();
    }
    if (res && parse(res->data.data(), res->data.size(), out)) {
        return true;
    }

    // 2. Fallback: scan CODE 1 for an embedded hidden 16-byte 'HRES' magic header block!
    const ResourceEntry* code1 = rsrc.find(fourCC("CODE"), 1);
    if (code1 && code1->data.size() >= 16) {
        const auto& d = code1->data;
        for (size_t i = 0; i + 16 <= d.size(); i += 2) {
            if (d[i] == 'H' && d[i + 1] == 'R' && d[i + 2] == 'E' && d[i + 3] == 'S') {
                if (parse(d.data() + i, d.size() - i, out)) return true;
            }
        }
    }
    return false;
}

} // namespace mac
