#include "disk_loader.h"
#include "archive_extractor.h"
#include "resource_mgr.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace mac {

namespace {

uint16_t r16(const std::vector<uint8_t>& d, size_t off) {
    if (off + 2 > d.size()) return 0;
    return static_cast<uint16_t>((static_cast<uint16_t>(d[off]) << 8) | d[off + 1]);
}

uint32_t r32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) return 0;
    return (static_cast<uint32_t>(r16(d, off)) << 16) | r16(d, off + 2);
}

std::string baseFilename(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

uint16_t crc16CCITT(const uint8_t* data, size_t len) {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000u) crc = static_cast<uint16_t>((crc << 1) ^ 0x1021u);
            else crc = static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

// Locate an Apple_HFS or Apple_MFS partition inside an Apple Partition Map (APM) disk image
bool findAPMPartition(const std::vector<uint8_t>& raw, const char* targetType,
                      size_t& outOffset, size_t& outSize) {
    if (raw.size() < 2048) return false;
    // APM partition map begins at block 1 (offset 512) with signature 'PM' (0x504D).
    // Block 0 optionally has Driver Descriptor Record 'ER' (0x4552) with block size at +2.
    uint16_t blockSize = 512;
    if (r16(raw, 0) == 0x4552u) {
        uint16_t bs = r16(raw, 2);
        if (bs == 512 || bs == 1024 || bs == 2048) blockSize = bs;
    }
    if (blockSize >= raw.size() || r16(raw, blockSize) != 0x504Du) return false;

    uint32_t mapBlkCnt = r32(raw, blockSize + 4);
    if (mapBlkCnt == 0 || mapBlkCnt > 256) mapBlkCnt = 64;

    for (uint32_t i = 0; i < mapBlkCnt; ++i) {
        size_t off = static_cast<size_t>(i + 1) * blockSize;
        if (off + 80 > raw.size()) break;
        if (r16(raw, off) != 0x504Du) break;
        uint32_t partStart = r32(raw, off + 8);
        uint32_t partCnt   = r32(raw, off + 12);
        // Partition type is a NUL-terminated 32-byte ASCII string at off + 48
        std::string ptype;
        for (size_t k = 0; k < 32 && raw[off + 48 + k] != 0; ++k) {
            ptype.push_back(static_cast<char>(raw[off + 48 + k]));
        }
        if (ptype == targetType && partCnt > 0) {
            uint64_t byteOff = static_cast<uint64_t>(partStart) * blockSize;
            uint64_t byteLen = static_cast<uint64_t>(partCnt) * blockSize;
            if (byteOff < raw.size()) {
                outOffset = static_cast<size_t>(byteOff);
                outSize = static_cast<size_t>(std::min<uint64_t>(byteLen, raw.size() - byteOff));
                return outSize >= 2048;
            }
        }
    }
    return false;
}

struct HFSExtent {
    uint16_t startBlk = 0;
    uint16_t blkCnt = 0;
};

using HFSExtentRec = std::array<HFSExtent, 3>;

struct ExtOverflowKey {
    uint32_t fileId = 0;
    uint8_t forkType = 0; // 0x00 = data, 0xFF = resource
    uint16_t startFABN = 0;
    bool operator<(const ExtOverflowKey& o) const {
        if (fileId != o.fileId) return fileId < o.fileId;
        if (forkType != o.forkType) return forkType < o.forkType;
        return startFABN < o.startFABN;
    }
};

HFSExtentRec readExtentRec(const std::vector<uint8_t>& buf, size_t off) {
    HFSExtentRec rec{};
    for (size_t i = 0; i < 3; ++i) {
        rec[i].startBlk = r16(buf, off + i * 4);
        rec[i].blkCnt   = r16(buf, off + i * 4 + 2);
    }
    return rec;
}

bool parseHFSRaw(const std::vector<uint8_t>& raw, size_t volOff, size_t volLen, MountedVolume& outVol) {
    if (volLen < 2048 || volOff + volLen > raw.size()) return false;
    const size_t mdb = volOff + 1024;
    if (r16(raw, mdb) != 0x4244u) return false; // 'BD' HFS signature

    uint16_t numAlBlks = r16(raw, mdb + 18);
    uint32_t alBlkSiz  = r32(raw, mdb + 20);
    uint16_t alBlSt    = r16(raw, mdb + 28);
    uint16_t freeBks   = r16(raw, mdb + 34);
    if (alBlkSiz == 0 || (alBlkSiz & 511u) != 0) return false;

    outVol = MountedVolume{};
    outVol.format = "HFS";
    uint8_t vlen = raw[mdb + 36];
    if (vlen > 27) vlen = 27;
    outVol.name.assign(reinterpret_cast<const char*>(&raw[mdb + 37]), vlen);
    if (outVol.name.empty()) outVol.name = "HFS Volume";
    outVol.totalBytes = numAlBlks * alBlkSiz;
    outVol.freeBytes  = freeBks * alBlkSiz;

    const uint64_t volEnd = static_cast<uint64_t>(volOff) + volLen;

    // Append bytes from one 3-extent descriptor record
    auto appendExtRec = [&](const HFSExtentRec& rec, uint32_t logLen,
                            std::vector<uint8_t>& out, uint32_t& fabn) -> bool {
        bool progressed = false;
        for (const auto& ex : rec) {
            if (ex.blkCnt == 0 || out.size() >= logLen) break;
            uint64_t byteOff = static_cast<uint64_t>(volOff) +
                               static_cast<uint64_t>(alBlSt) * 512ULL +
                               static_cast<uint64_t>(ex.startBlk) * alBlkSiz;
            uint64_t avail = static_cast<uint64_t>(ex.blkCnt) * alBlkSiz;
            if (byteOff >= volEnd) break;
            uint64_t take = std::min<uint64_t>(avail, std::min<uint64_t>(logLen - out.size(), volEnd - byteOff));
            out.insert(out.end(),
                       raw.begin() + static_cast<ptrdiff_t>(byteOff),
                       raw.begin() + static_cast<ptrdiff_t>(byteOff + take));
            fabn += ex.blkCnt;
            progressed = true;
        }
        return progressed;
    };

    // 1. Parse Extents Overflow B-Tree (MDB +130 size, +134 first 3 extents) so fragmented
    //    files (and fragmented Catalog files) with >3 extents reconstruct 100% bit-exact!
    std::map<ExtOverflowKey, HFSExtentRec> extOverflow;
    uint32_t xtLen = r32(raw, mdb + 130);
    if (xtLen >= 512) {
        std::vector<uint8_t> xtBuf;
        xtBuf.reserve(std::min<uint32_t>(xtLen, 16u * 1024u * 1024u));
        uint32_t xtFabn = 0;
        appendExtRec(readExtentRec(raw, mdb + 134), xtLen, xtBuf, xtFabn);

        if (xtBuf.size() >= 512) {
            uint16_t xtNodeSize = r16(xtBuf, 14 + 18);
            if (xtNodeSize == 0 || (xtNodeSize & 511u) != 0) xtNodeSize = 512;
            uint32_t xtFirstLeaf = r32(xtBuf, 14 + 10);
            std::unordered_set<uint32_t> visited;
            uint32_t curNode = xtFirstLeaf;
            while (curNode != 0 && visited.insert(curNode).second) {
                size_t nodeOff = static_cast<size_t>(curNode) * xtNodeSize;
                if (nodeOff + xtNodeSize > xtBuf.size()) break;
                uint32_t fLink = r32(xtBuf, nodeOff + 0);
                uint8_t kind = xtBuf[nodeOff + 8];
                uint16_t numRecs = r16(xtBuf, nodeOff + 10);
                if (kind == 0xFFu) {
                    for (uint16_t r = 0; r < numRecs; ++r) {
                        uint16_t recRel = r16(xtBuf, nodeOff + xtNodeSize - 2u * (r + 1u));
                        size_t recPos = nodeOff + recRel;
                        if (recPos + 8 > nodeOff + xtNodeSize) continue;
                        uint8_t keyLen = xtBuf[recPos];
                        if (keyLen < 7) continue;
                        ExtOverflowKey k;
                        k.forkType  = xtBuf[recPos + 1];
                        k.fileId    = r32(xtBuf, recPos + 2);
                        k.startFABN = r16(xtBuf, recPos + 6);
                        size_t dataPos = recPos + 1 + keyLen;
                        if (dataPos & 1u) dataPos++;
                        if (dataPos + 12 <= nodeOff + xtNodeSize) {
                            extOverflow[k] = readExtentRec(xtBuf, dataPos);
                        }
                    }
                }
                curNode = fLink;
            }
        }
    }

    // Helper: read an entire fork across inline 3 extents + any Extents Overflow B-Tree records
    auto readFullFork = [&](uint32_t fileId, uint8_t forkType,
                            const HFSExtentRec& first3, uint32_t logLen) -> std::vector<uint8_t> {
        std::vector<uint8_t> out;
        if (logLen == 0) return out;
        uint32_t cappedLen = std::min<uint32_t>(logLen, 64u * 1024u * 1024u);
        out.reserve(cappedLen);
        uint32_t fabn = 0;
        appendExtRec(first3, cappedLen, out, fabn);

        int guard = 0;
        while (out.size() < cappedLen && fabn <= 0xFFFFu && guard++ < 4096) {
            ExtOverflowKey key{fileId, forkType, static_cast<uint16_t>(fabn)};
            auto it = extOverflow.find(key);
            if (it == extOverflow.end()) break;
            if (!appendExtRec(it->second, cappedLen, out, fabn)) break;
        }
        return out;
    };

    // 2. Read Catalog B-Tree file (CNID = 4, data fork = 0x00)
    uint32_t catLen = r32(raw, mdb + 146);
    std::vector<uint8_t> catalog = readFullFork(4u, 0x00u, readExtentRec(raw, mdb + 150), catLen);
    if (catalog.size() < 512) return true;

    // B-Tree Header Node is node 0
    uint16_t nodeSize = r16(catalog, 14 + 18);
    if (nodeSize == 0 || (nodeSize & 511u) != 0) nodeSize = 512;
    uint32_t firstLeaf = r32(catalog, 14 + 10);

    // Collect directories (cdrType == 1) and files (cdrType == 2) so nested folder paths are preserved
    struct DirInfo {
        uint32_t parentId = 0;
        std::string name;
    };
    std::unordered_map<uint32_t, DirInfo> dirs;
    std::vector<MacFileRecord> files;

    auto processLeafNode = [&](size_t nodeOff) {
        uint16_t numRecs = r16(catalog, nodeOff + 10);
        for (uint16_t r = 0; r < numRecs; ++r) {
            if (nodeSize < 2u * (r + 1u)) break;
            uint16_t recRel = r16(catalog, nodeOff + nodeSize - 2u * (r + 1u));
            size_t recPos = nodeOff + recRel;
            if (recPos + 8 > nodeOff + nodeSize) continue;

            uint8_t keyLen = catalog[recPos];
            if (keyLen < 6) continue;
            uint32_t parentId = r32(catalog, recPos + 2);
            uint8_t nameLen = catalog[recPos + 6];
            if (recPos + 7 + nameLen > nodeOff + nodeSize) continue;
            std::string name(reinterpret_cast<const char*>(&catalog[recPos + 7]), nameLen);

            size_t dataPos = recPos + 1 + keyLen;
            if (dataPos & 1u) dataPos++;
            if (dataPos + 2 > nodeOff + nodeSize) continue;

            uint8_t recType = catalog[dataPos];
            if (recType == 1 && dataPos + 10 <= nodeOff + nodeSize) {
                // Directory record (CdrDirRec): dirDirID at +6
                uint32_t dirId = r32(catalog, dataPos + 6);
                if (dirId != 0) {
                    dirs[dirId] = {parentId, name};
                }
            } else if (recType == 2 && dataPos + 102 <= nodeOff + nodeSize) {
                // File record (CdrFilRec)
                MacFileRecord f;
                f.name = name;
                f.parentId = parentId;
                f.fileType = r32(catalog, dataPos + 4);
                f.creator  = r32(catalog, dataPos + 8);
                f.executable = (f.fileType == fourCC("APPL"));
                f.nodeId   = r32(catalog, dataPos + 20);
                uint32_t dLogLen = r32(catalog, dataPos + 26);
                uint32_t rLogLen = r32(catalog, dataPos + 36);

                f.dataFork     = readFullFork(f.nodeId, 0x00u, readExtentRec(catalog, dataPos + 74), dLogLen);
                f.resourceFork = readFullFork(f.nodeId, 0xFFu, readExtentRec(catalog, dataPos + 86), rLogLen);
                files.push_back(std::move(f));
            }
        }
    };

    if (firstLeaf != 0) {
        std::unordered_set<uint32_t> visited;
        uint32_t curNode = firstLeaf;
        while (curNode != 0 && visited.insert(curNode).second) {
            size_t nodeOff = static_cast<size_t>(curNode) * nodeSize;
            if (nodeOff + nodeSize > catalog.size()) break;
            uint32_t fLink = r32(catalog, nodeOff + 0);
            if (catalog[nodeOff + 8] == 0xFFu) {
                processLeafNode(nodeOff);
            }
            curNode = fLink;
        }
    } else {
        // Fallback: scan all nodes if header firstLeaf is unset
        size_t totalNodes = catalog.size() / nodeSize;
        for (size_t n = 1; n < totalNodes; ++n) {
            size_t nodeOff = n * nodeSize;
            if (catalog[nodeOff + 8] == 0xFFu) {
                processLeafNode(nodeOff);
            }
        }
    }

    // Reconstruct relative folder prefixes ("Folder/Subfolder/File") for files inside subdirectories
    auto buildPathPrefix = [&](uint32_t parentId) -> std::string {
        std::vector<std::string> parts;
        uint32_t cur = parentId;
        int depth = 0;
        while (cur > 2u && depth++ < 32) {
            auto it = dirs.find(cur);
            if (it == dirs.end()) break;
            if (!it->second.name.empty()) parts.push_back(it->second.name);
            cur = it->second.parentId;
        }
        std::string prefix;
        for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
            prefix += *it;
            prefix.push_back('/');
        }
        return prefix;
    };

    for (auto& f : files) {
        if (f.parentId > 2u) {
            std::string prefix = buildPathPrefix(f.parentId);
            if (!prefix.empty()) f.name = prefix + f.name;
        }
        outVol.files.push_back(std::move(f));
    }
    return true;
}

bool parseMFSRaw(const std::vector<uint8_t>& raw, size_t volOff, size_t volLen, MountedVolume& outVol) {
    if (volLen < 2048 || volOff + volLen > raw.size()) return false;
    const size_t mdb = volOff + 1024;
    if (r16(raw, mdb) != 0xD2D7u) return false; // MFS signature

    uint16_t dirStart        = r16(raw, mdb + 14);
    uint16_t dirBlocks       = r16(raw, mdb + 16);
    uint16_t numAllocBlocks  = r16(raw, mdb + 18);
    uint32_t allocBlockSize  = r32(raw, mdb + 20);
    uint16_t firstAllocBlock = r16(raw, mdb + 28);
    uint16_t freeBlocks      = r16(raw, mdb + 34);
    if (allocBlockSize == 0 || (allocBlockSize & 511u) != 0) return false;

    outVol = MountedVolume{};
    outVol.format = "MFS";
    uint8_t vnameLen = raw[mdb + 36];
    if (vnameLen > 27) vnameLen = 27;
    outVol.name.assign(reinterpret_cast<const char*>(&raw[mdb + 37]), vnameLen);
    if (outVol.name.empty()) outVol.name = "MFS Disk";
    outVol.totalBytes = numAllocBlocks * allocBlockSize;
    outVol.freeBytes  = freeBlocks * allocBlockSize;

    const size_t volEnd = volOff + volLen;

    // MFS 12-bit Volume Allocation Block Map immediately follows the 64-byte MDB header (at mdb + 64)
    auto getNextBlock = [&](uint16_t blk) -> uint16_t {
        if (blk < 2) return 0x001u;
        size_t idx = static_cast<size_t>(blk - 2);
        size_t byteOff = mdb + 64 + (idx * 3) / 2;
        if (byteOff + 2 > volEnd) return 0x001u;
        if ((idx & 1u) == 0) {
            return static_cast<uint16_t>((static_cast<uint16_t>(raw[byteOff]) << 4) | (raw[byteOff + 1] >> 4));
        }
        return static_cast<uint16_t>(((static_cast<uint16_t>(raw[byteOff]) & 0x0Fu) << 8) | raw[byteOff + 1]);
    };

    auto readFork = [&](uint16_t startBlk, uint32_t logLen) -> std::vector<uint8_t> {
        std::vector<uint8_t> out;
        if (logLen == 0 || startBlk < 2) return out;
        uint32_t cappedLen = std::min<uint32_t>(logLen, 16u * 1024u * 1024u);
        out.reserve(cappedLen);
        std::unordered_set<uint16_t> visited;
        uint16_t cur = startBlk;
        // 0x000 = free, 0x001 = EOF (last block), 0x002..0xFFE = next block, 0xFFF = directory/reserved
        while (cur >= 2u && cur < 0xFFFu && out.size() < cappedLen && visited.insert(cur).second) {
            uint64_t off = static_cast<uint64_t>(volOff) +
                           static_cast<uint64_t>(firstAllocBlock) * 512ULL +
                           static_cast<uint64_t>(cur - 2u) * allocBlockSize;
            if (off >= volEnd) break;
            uint64_t take = std::min<uint64_t>(allocBlockSize,
                                               std::min<uint64_t>(cappedLen - out.size(), volEnd - off));
            out.insert(out.end(),
                       raw.begin() + static_cast<ptrdiff_t>(off),
                       raw.begin() + static_cast<ptrdiff_t>(off + take));
            uint16_t nxt = getNextBlock(cur);
            if (nxt == 0x001u || nxt == 0x000u || nxt >= 0xFFFu) break;
            cur = nxt;
        }
        return out;
    };

    for (uint16_t b = 0; b < dirBlocks; ++b) {
        size_t pos = volOff + static_cast<size_t>(dirStart + b) * 512u;
        size_t end = pos + 512u;
        if (end > volEnd) break;
        while (pos + 52 <= end) {
            uint8_t flags = raw[pos];
            if ((flags & 0x80u) == 0) break; // unused entry marks end of block
            MacFileRecord f;
            f.fileType   = r32(raw, pos + 2);
            f.creator    = r32(raw, pos + 6);
            f.executable = (f.fileType == fourCC("APPL"));
            f.nodeId     = r32(raw, pos + 18);
            f.parentId   = 2;
            uint16_t dStart = r16(raw, pos + 22);
            uint32_t dLen   = r32(raw, pos + 24);
            uint16_t rStart = r16(raw, pos + 32);
            uint32_t rLen   = r32(raw, pos + 34);
            uint8_t nlen    = raw[pos + 50];
            if (pos + 51 + nlen > end) break;
            f.name.assign(reinterpret_cast<const char*>(&raw[pos + 51]), nlen);
            f.dataFork     = readFork(dStart, dLen);
            f.resourceFork = readFork(rStart, rLen);
            outVol.files.push_back(std::move(f));

            size_t entrySize = 51u + nlen;
            if (entrySize & 1u) entrySize++;
            pos += entrySize;
        }
    }
    return true;
}

} // namespace

bool DiskLoader::unwrapDiskCopy42(const std::vector<uint8_t>& raw, std::vector<uint8_t>& outDiskData) {
    if (raw.size() <= 84 + 2048) return false;
    if (raw[82] != 0x01 || raw[83] != 0x00) return false;
    if (raw[0] > 63) return false; // Pascal disk name length <= 63
    uint32_t dataSize = r32(raw, 64);
    if (dataSize < 2048 || static_cast<uint64_t>(84) + dataSize > raw.size()) return false;
    outDiskData.assign(raw.begin() + 84, raw.begin() + 84 + static_cast<ptrdiff_t>(dataSize));
    return true;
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

    // MacBinary II/III optional secondary header (only honored when header CRC16 validates)
    size_t dataStart = 128;
    uint16_t secHdrLen = r16(raw, 120);
    if (secHdrLen > 0) {
        uint16_t storedCrc = r16(raw, 124);
        if (storedCrc != 0 && crc16CCITT(raw.data(), 124) == storedCrc) {
            dataStart += (static_cast<size_t>(secHdrLen) + 127u) & ~127u;
        }
    }

    size_t dataPadded = (static_cast<size_t>(dataLen) + 127u) & ~127u;
    size_t rsrcStart = dataStart + dataPadded;
    if (rsrcStart + rsrcLen > raw.size()) return false;

    outFile = MacFileRecord{};
    outFile.name.assign(reinterpret_cast<const char*>(&raw[2]), nameLen);
    outFile.fileType   = r32(raw, 65);
    outFile.creator    = r32(raw, 69);
    outFile.executable = (outFile.fileType == fourCC("APPL"));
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
    if (parseMFSRaw(raw, 0, raw.size(), outVol)) return true;

    // Transparently handle Disk Copy 4.2 wrapped MFS images
    std::vector<uint8_t> unwrapped;
    if (unwrapDiskCopy42(raw, unwrapped)) {
        if (parseMFSRaw(unwrapped, 0, unwrapped.size(), outVol)) return true;
    }

    // Transparently handle APM partitioned MFS images
    size_t partOff = 0, partLen = 0;
    if (findAPMPartition(raw, "Apple_MFS", partOff, partLen)) {
        if (parseMFSRaw(raw, partOff, partLen, outVol)) return true;
    }
    return false;
}

bool DiskLoader::parseHFS(const std::vector<uint8_t>& raw, MountedVolume& outVol) {
    if (parseHFSRaw(raw, 0, raw.size(), outVol)) return true;

    // Transparently handle Disk Copy 4.2 wrapped HFS images
    std::vector<uint8_t> unwrapped;
    if (unwrapDiskCopy42(raw, unwrapped)) {
        if (parseHFSRaw(unwrapped, 0, unwrapped.size(), outVol)) return true;
        size_t partOff = 0, partLen = 0;
        if (findAPMPartition(unwrapped, "Apple_HFS", partOff, partLen)) {
            if (parseHFSRaw(unwrapped, partOff, partLen, outVol)) return true;
        }
    }

    // Transparently handle Apple Partition Map (APM) hard disk images
    size_t partOff = 0, partLen = 0;
    if (findAPMPartition(raw, "Apple_HFS", partOff, partLen)) {
        if (parseHFSRaw(raw, partOff, partLen, outVol)) return true;
    }
    return false;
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

    // 2. Try HFS disk image (raw, Disk Copy 4.2, or Apple Partition Map)
    if (parseHFS(raw, outVol)) {
        return true;
    }

    // 3. Try MFS disk image (raw 400K/800K, Disk Copy 4.2, or APM)
    if (parseMFS(raw, outVol)) {
        return true;
    }

    // 4. Try MacBinary (.bin) — including MacBinary-wrapped HFS/MFS/DC42 disk images!
    MacFileRecord binFile;
    if (parseMacBinary(raw, binFile)) {
        if (binFile.resourceFork.empty() && !binFile.dataFork.empty()) {
            if (parseHFS(binFile.dataFork, outVol) || parseMFS(binFile.dataFork, outVol)) {
                return true;
            }
        }
        outVol = MountedVolume{};
        outVol.name = binFile.name;
        outVol.format = "MacBinary";
        outVol.totalBytes = static_cast<uint32_t>(raw.size());
        outVol.files.push_back(std::move(binFile));
        return true;
    }

    // 5. Try raw Macintosh Resource Fork (.rsrc)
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
        f.executable = (f.fileType == fourCC("APPL"));
        f.resourceFork = raw;
        outVol.files.push_back(std::move(f));
        return true;
    }

    errorMsg = "Unrecognized Classic Mac format (supported: StuffIt .sit/.sea, BinHex .hqx, MacBinary .bin, HFS/MFS/APM .dsk/.img, Disk Copy .image, Resource Fork .rsrc).";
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
