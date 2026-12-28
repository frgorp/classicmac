#include "disk_loader.h"
#include "archive_extractor.h"
#include "resource_mgr.h"
#include <algorithm>
#include <cstring>
#include <fstream>

namespace mac {

static uint16_t r16(const std::vector<uint8_t>& d, size_t off) {
    if (off + 2 > d.size()) return 0;
    return (static_cast<uint16_t>(d[off]) << 8) | d[off + 1];
}

static uint32_t r32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    return (static_cast<uint32_t>(r16(d, off)) << 16) | r16(d, off + 2);
}

static std::string baseFilename(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

bool DiskLoader::parseMacBinary(const std::vector<uint8_t>& raw, MacFileRecord& outFile) {
    if (raw.size() < 128) return false;
    if (raw[0] != 0) return false;
    uint8_t nameLen = raw[1];
    if (nameLen == 0 || nameLen > 63) return false;
    if (raw[74] != 0 || raw[82] != 0) return false;

    uint32_t dataLen = r32(raw, 83);
    uint32_t rsrcLen = r32(raw, 87);
    if (dataLen > 32 * 1024 * 1024 || rsrcLen > 32 * 1024 * 1024) return false;

    size_t dataStart = 128;
    size_t dataPadded = (dataLen + 127u) & ~127u;
    size_t rsrcStart = dataStart + dataPadded;
    if (rsrcStart + rsrcLen > raw.size()) return false;

    outFile = MacFileRecord{};
    outFile.name.assign(reinterpret_cast<const char*>(&raw[2]), nameLen);
    outFile.fileType = r32(raw, 65);
    outFile.creator  = r32(raw, 69);
    if (dataLen > 0) {
        outFile.dataFork.assign(raw.begin() + static_cast<ptrdiff_t>(dataStart),
                                raw.begin() + static_cast<ptrdiff_t>(dataStart + dataLen));
    }
    if (rsrcLen > 0) {
        outFile.resourceFork.assign(raw.begin() + static_cast<ptrdiff_t>(rsrcStart),
                                    raw.begin() + static_cast<ptrdiff_t>(rsrcStart + rsrcLen));
    }
    return true;
}

bool DiskLoader::parseMFS(const std::vector<uint8_t>& raw, MountedVolume& outVol) {
    if (raw.size() < 2048) return false;
    if (r16(raw, 1024) != 0xD2D7) return false; // MFS signature

    outVol = MountedVolume{};
    outVol.format = "MFS";
    uint16_t dirStart = r16(raw, 1024 + 14);
    uint16_t dirBlocks = r16(raw, 1024 + 16);
    uint16_t numAllocBlocks = r16(raw, 1024 + 18);
    uint32_t allocBlockSize = r32(raw, 1024 + 20);
    uint16_t firstAllocBlock = r16(raw, 1024 + 28);
    uint8_t vnameLen = raw[1024 + 36];
    if (vnameLen > 27) vnameLen = 27;
    outVol.name.assign(reinterpret_cast<const char*>(&raw[1024 + 37]), vnameLen);
    if (outVol.name.empty()) outVol.name = "MFS Disk";
    outVol.totalBytes = numAllocBlocks * allocBlockSize;

    // Parse MFS 12-bit allocation map right after MDB (offset 1024 + 64)
    auto getNextBlock = [&](uint16_t blk) -> uint16_t {
        if (blk < 2) return 0xFFF;
        size_t idx = blk - 2;
        size_t byteOff = 1024 + 64 + (idx * 3) / 2;
        if (byteOff + 2 > raw.size()) return 0xFFF;
        if ((idx & 1) == 0) {
            return static_cast<uint16_t>((raw[byteOff] << 4) | (raw[byteOff + 1] >> 4));
        } else {
            return static_cast<uint16_t>(((raw[byteOff] & 0x0F) << 8) | raw[byteOff + 1]);
        }
    };

    auto readFork = [&](uint16_t startBlk, uint32_t logLen) -> std::vector<uint8_t> {
        std::vector<uint8_t> out;
        if (logLen == 0 || startBlk < 2 || allocBlockSize == 0) return out;
        out.reserve(logLen);
        uint16_t cur = startBlk;
        int guard = 0;
        while (cur >= 2 && cur < 0xFF0 && out.size() < logLen && guard++ < 4096) {
            size_t off = static_cast<size_t>(firstAllocBlock) * 512 +
                         static_cast<size_t>(cur - 2) * allocBlockSize;
            if (off >= raw.size()) break;
            size_t take = std::min<size_t>(allocBlockSize, std::min<size_t>(logLen - out.size(), raw.size() - off));
            out.insert(out.end(), raw.begin() + static_cast<ptrdiff_t>(off),
                       raw.begin() + static_cast<ptrdiff_t>(off + take));
            cur = getNextBlock(cur);
        }
        return out;
    };

    for (uint16_t b = 0; b < dirBlocks; ++b) {
        size_t pos = static_cast<size_t>(dirStart + b) * 512;
        size_t end = pos + 512;
        if (end > raw.size()) break;
        while (pos + 52 <= end) {
            uint8_t flags = raw[pos];
            if ((flags & 0x80) == 0) break; // unused entry marks end of block
            MacFileRecord f;
            f.fileType = r32(raw, pos + 2);
            f.creator  = r32(raw, pos + 6);
            uint16_t dStart = r16(raw, pos + 22);
            uint32_t dLen   = r32(raw, pos + 24);
            uint16_t rStart = r16(raw, pos + 32);
            uint32_t rLen   = r32(raw, pos + 34);
            uint8_t nlen    = raw[pos + 50];
            if (pos + 51 + nlen > end) break;
            f.name.assign(reinterpret_cast<const char*>(&raw[pos + 51]), nlen);
            f.dataFork = readFork(dStart, dLen);
            f.resourceFork = readFork(rStart, rLen);
            outVol.files.push_back(std::move(f));

            size_t entrySize = 51 + nlen;
            if (entrySize & 1) entrySize++;
            pos += entrySize;
        }
    }
    return true;
}

bool DiskLoader::parseHFS(const std::vector<uint8_t>& raw, MountedVolume& outVol) {
    if (raw.size() < 2048) return false;
    if (r16(raw, 1024) != 0x4244) return false; // 'BD' HFS signature

    outVol = MountedVolume{};
    outVol.format = "HFS";
    uint16_t numAlBlks = r16(raw, 1024 + 18);
    uint32_t alBlkSiz  = r32(raw, 1024 + 20);
    uint16_t alBlSt    = r16(raw, 1024 + 28);
    uint16_t freeBks   = r16(raw, 1024 + 34);
    uint8_t vlen = raw[1024 + 36];
    if (vlen > 27) vlen = 27;
    outVol.name.assign(reinterpret_cast<const char*>(&raw[1024 + 37]), vlen);
    if (outVol.name.empty()) outVol.name = "HFS Volume";
    outVol.totalBytes = numAlBlks * alBlkSiz;
    outVol.freeBytes  = freeBks * alBlkSiz;

    if (alBlkSiz == 0) return false;

    auto readExtents = [&](size_t extRecOff, uint32_t logLen) -> std::vector<uint8_t> {
        std::vector<uint8_t> out;
        if (logLen == 0) return out;
        out.reserve(logLen);
        for (int i = 0; i < 3 && out.size() < logLen; ++i) {
            uint16_t startBlk = r16(raw, extRecOff + static_cast<size_t>(i) * 4);
            uint16_t blkCnt   = r16(raw, extRecOff + static_cast<size_t>(i) * 4 + 2);
            if (blkCnt == 0) break;
            size_t byteOff = static_cast<size_t>(alBlSt) * 512 + static_cast<size_t>(startBlk) * alBlkSiz;
            size_t avail   = static_cast<size_t>(blkCnt) * alBlkSiz;
            if (byteOff >= raw.size()) break;
            size_t take = std::min<size_t>(avail, std::min<size_t>(logLen - out.size(), raw.size() - byteOff));
            out.insert(out.end(), raw.begin() + static_cast<ptrdiff_t>(byteOff),
                       raw.begin() + static_cast<ptrdiff_t>(byteOff + take));
        }
        return out;
    };

    // Catalog file is described at MDB + 146 (size) and MDB + 150 (3 extent descriptors)
    uint32_t catLen = r32(raw, 1024 + 146);
    std::vector<uint8_t> catalog = readExtents(1024 + 150, catLen);
    if (catalog.size() < 512) return true;

    // B-Tree Header Node is node 0 (512 bytes each)
    uint16_t nodeSize = r16(catalog, 14 + 18); // Header record starts at offset 14
    if (nodeSize == 0) nodeSize = 512;
    uint32_t firstLeaf = r32(catalog, 14 + 10);

    uint32_t curNode = firstLeaf;
    int guard = 0;
    while (curNode != 0 && guard++ < 4096) {
        size_t nodeOff = static_cast<size_t>(curNode) * nodeSize;
        if (nodeOff + nodeSize > catalog.size()) break;

        uint32_t fLink = r32(catalog, nodeOff + 0);
        int8_t kind = static_cast<int8_t>(catalog[nodeOff + 8]);
        uint16_t numRecs = r16(catalog, nodeOff + 10);

        if (kind == static_cast<int8_t>(0xFF)) { // Leaf node
            for (uint16_t r = 0; r < numRecs; ++r) {
                uint16_t recRel = r16(catalog, nodeOff + nodeSize - 2 * (r + 1));
                size_t recPos = nodeOff + recRel;
                if (recPos + 8 > nodeOff + nodeSize) continue;

                uint8_t keyLen = catalog[recPos];
                if (keyLen < 6) continue;
                uint32_t parentId = r32(catalog, recPos + 2);
                uint8_t nameLen = catalog[recPos + 6];
                if (recPos + 7 + nameLen > nodeOff + nodeSize) continue;
                std::string name(reinterpret_cast<const char*>(&catalog[recPos + 7]), nameLen);

                size_t dataPos = recPos + 1 + keyLen;
                if (dataPos & 1) dataPos++;
                if (dataPos + 2 > nodeOff + nodeSize) continue;

                uint8_t recType = catalog[dataPos];
                if (recType == 2 && dataPos + 102 <= nodeOff + nodeSize) { // File record!
                    MacFileRecord f;
                    f.name = name;
                    f.parentId = parentId;
                    f.fileType = r32(catalog, dataPos + 4);
                    f.creator  = r32(catalog, dataPos + 8);
                    f.nodeId   = r32(catalog, dataPos + 20);
                    uint32_t dLogLen = r32(catalog, dataPos + 26);
                    uint32_t rLogLen = r32(catalog, dataPos + 36);

                    // Read extents from disk image using descriptor inside catalog buffer
                    auto readCatExt = [&](size_t extOff, uint32_t logLen) -> std::vector<uint8_t> {
                        std::vector<uint8_t> out;
                        if (logLen == 0) return out;
                        out.reserve(logLen);
                        for (int i = 0; i < 3 && out.size() < logLen; ++i) {
                            uint16_t sb = r16(catalog, extOff + static_cast<size_t>(i) * 4);
                            uint16_t bc = r16(catalog, extOff + static_cast<size_t>(i) * 4 + 2);
                            if (bc == 0) break;
                            size_t bo = static_cast<size_t>(alBlSt) * 512 + static_cast<size_t>(sb) * alBlkSiz;
                            size_t av = static_cast<size_t>(bc) * alBlkSiz;
                            if (bo >= raw.size()) break;
                            size_t take = std::min<size_t>(av, std::min<size_t>(logLen - out.size(), raw.size() - bo));
                            out.insert(out.end(), raw.begin() + static_cast<ptrdiff_t>(bo),
                                       raw.begin() + static_cast<ptrdiff_t>(bo + take));
                        }
                        return out;
                    };

                    f.dataFork = readCatExt(dataPos + 74, dLogLen);
                    f.resourceFork = readCatExt(dataPos + 86, rLogLen);
                    outVol.files.push_back(std::move(f));
                }
            }
        }
        curNode = fLink;
    }
    return true;
}

bool DiskLoader::loadBuffer(const std::vector<uint8_t>& raw, const std::string& filename,
                            MountedVolume& outVol, std::string& errorMsg) {
    if (raw.empty()) {
        errorMsg = "File is empty.";
        return false;
    }

    // 1. Try StuffIt (.sit/.sea) or BinHex 4.0 (.hqx) (including .sit.bin/.sit.hqx wrappers)
    if (ArchiveExtractor::isArchiveBuffer(raw, filename)) {
        std::string archErr;
        if (ArchiveExtractor::extract(raw, filename, outVol, archErr)) {
            return true;
        }
        // If it explicitly had a StuffIt/BinHex signature or extension, surface its error
        if (ArchiveExtractor::isArchiveFilename(filename)) {
            errorMsg = archErr;
            return false;
        }
    }

    // 2. Check for Disk Copy 4.2 header (84 bytes, magic 0x0100 at offset 82)
    if (raw.size() > 84 + 2048 && raw[82] == 0x01 && raw[83] == 0x00) {
        uint32_t dataSize = r32(raw, 64);
        if (84 + dataSize <= raw.size()) {
            std::vector<uint8_t> stripped(raw.begin() + 84, raw.begin() + 84 + static_cast<ptrdiff_t>(dataSize));
            if (parseHFS(stripped, outVol) || parseMFS(stripped, outVol)) {
                return true;
            }
        }
    }

    // 3. Try HFS disk image
    if (parseHFS(raw, outVol)) {
        return true;
    }

    // 4. Try MFS disk image
    if (parseMFS(raw, outVol)) {
        return true;
    }

    // 5. Try MacBinary (.bin)
    MacFileRecord binFile;
    if (parseMacBinary(raw, binFile)) {
        outVol = MountedVolume{};
        outVol.name = binFile.name;
        outVol.format = "MacBinary";
        outVol.totalBytes = static_cast<uint32_t>(raw.size());
        outVol.files.push_back(std::move(binFile));
        return true;
    }

    // 6. Try raw Macintosh Resource Fork (.rsrc)
    ResourceFork rf;
    if (rf.parse(raw)) {
        outVol = MountedVolume{};
        std::string fname = baseFilename(filename);
        outVol.name = fname;
        outVol.format = "ResourceFork";
        outVol.totalBytes = static_cast<uint32_t>(raw.size());
        MacFileRecord f;
        f.name = fname;
        f.fileType = rf.find(fourCC("CODE"), 0) ? fourCC("APPL") : fourCC("rsrc");
        f.creator = fourCC("CMAC");
        f.resourceFork = raw;
        outVol.files.push_back(std::move(f));
        return true;
    }

    errorMsg = "Unrecognized Classic Mac format (supported: StuffIt .sit/.sea, BinHex .hqx, MacBinary .bin, HFS/MFS .dsk/.img, Disk Copy .image, Resource Fork .rsrc).";
    return false;
}

bool DiskLoader::loadFile(const std::string& path, MountedVolume& outVol, std::string& errorMsg) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        errorMsg = "Cannot open file: " + path;
        return false;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!loadBuffer(raw, baseFilename(path), outVol, errorMsg)) {
        return false;
    }
    outVol.sourcePath = path;
    return true;
}

} // namespace mac
