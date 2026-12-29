#include "macpkg.h"
#include "resource_mgr.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace mac::macpkg {

namespace {

inline void w8(std::vector<uint8_t>& b, size_t off, uint8_t v) {
    if (off < b.size()) b[off] = v;
}
inline void w16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
    if (off + 2u <= b.size()) {
        b[off + 0u] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        b[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
    }
}
inline void w32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    if (off + 4u <= b.size()) {
        b[off + 0u] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        b[off + 1u] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        b[off + 2u] = static_cast<uint8_t>((v >> 8)  & 0xFFu);
        b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
    }
}
inline void pushBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}
inline void pushBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8)  & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

uint32_t macNowSeconds() {
    // Seconds between 1904-01-01 and 1970-01-01
    constexpr uint32_t kMacEpochDelta = 2082844800u;
    std::time_t now = std::time(nullptr);
    if (now < 0) return kMacEpochDelta + 852076800u; // 1997 fallback
    return kMacEpochDelta + static_cast<uint32_t>(now);
}

std::string lowerASCII(const std::string& s) {
    std::string out = s;
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

void writeFileBytes(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary);
    if (!data.empty()) {
        f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
}

void setBitmapRange(std::vector<uint8_t>& img, size_t vbmByteOff, uint32_t startBlk, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t blk = startBlk + i;
        size_t byteIdx = vbmByteOff + (blk >> 3);
        uint8_t mask = static_cast<uint8_t>(0x80u >> (blk & 7u));
        if (byteIdx < img.size()) img[byteIdx] |= mask;
    }
}

// Build a clean-room 32x32 Classic Mac 'ICN#' (128B bitmap + 128B mask): rounded Mac diamond badge
std::vector<uint8_t> buildCleanRoomICNHash() {
    std::vector<uint8_t> icn(256u, 0u);
    auto setBit = [&](int plane, int x, int y) {
        if (x < 0 || x >= 32 || y < 0 || y >= 32) return;
        size_t off = static_cast<size_t>(plane * 128 + y * 4 + (x >> 3));
        icn[off] |= static_cast<uint8_t>(0x80u >> (x & 7));
    };
    for (int y = 2; y <= 29; ++y) {
        for (int x = 2; x <= 29; ++x) {
            bool corner = (x < 5 && y < 5 && x + y < 7) ||
                          (x > 26 && y < 5 && (31 - x) + y < 7) ||
                          (x < 5 && y > 26 && x + (31 - y) < 7) ||
                          (x > 26 && y > 26 && (31 - x) + (31 - y) < 7);
            if (corner) continue;
            setBit(1, x, y); // solid mask
            bool border = (x == 2 || x == 29 || y == 2 || y == 29);
            int dx = (x > 15) ? (x - 15) : (15 - x);
            int dy = (y > 15) ? (y - 15) : (15 - y);
            bool diamond = (dx + dy == 9 || dx + dy == 8);
            bool smile = (y == 19 && x >= 12 && x <= 19) || (y == 18 && (x == 11 || x == 20));
            bool eyes = (y == 13 && (x == 12 || x == 19));
            if (border || diamond || smile || eyes) setBit(0, x, y);
        }
    }
    return icn;
}

} // namespace

uint16_t crc16CCITT(const uint8_t* data, size_t len) {
    uint16_t crc = 0u;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000u) crc = static_cast<uint16_t>((crc << 1) ^ 0x1021u);
            else crc = static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

std::vector<uint8_t> writeMacBinaryII(const PackagedFile& file) {
    std::string fname = file.name.empty() ? "Untitled" : file.name;
    if (fname.size() > 63u) fname.resize(63u);

    const uint32_t dataLen = static_cast<uint32_t>(file.dataFork.size());
    const uint32_t rsrcLen = static_cast<uint32_t>(file.resourceFork.size());
    const size_t dataPad = (static_cast<size_t>(dataLen) + 127u) & ~127u;
    const size_t rsrcPad = (static_cast<size_t>(rsrcLen) + 127u) & ~127u;

    std::vector<uint8_t> out(128u + dataPad + rsrcPad, 0u);
    out[0] = 0u; // old version
    out[1] = static_cast<uint8_t>(fname.size());
    std::memcpy(&out[2], fname.data(), fname.size());
    w32(out, 65u, file.fileType);
    w32(out, 69u, file.creator);
    out[73] = static_cast<uint8_t>((file.finderFlags >> 8) & 0xFFu);
    out[74] = 0u;
    w16(out, 75u, static_cast<uint16_t>(file.iconY));
    w16(out, 77u, static_cast<uint16_t>(file.iconX));
    out[82] = 0u;
    w32(out, 83u, dataLen);
    w32(out, 87u, rsrcLen);
    uint32_t now = macNowSeconds();
    w32(out, 91u, now);
    w32(out, 95u, now);
    out[101] = static_cast<uint8_t>(file.finderFlags & 0xFFu);
    out[122] = 129u; // MacBinary II writer version
    out[123] = 129u; // Minimum reader version
    uint16_t crc = crc16CCITT(out.data(), 124u);
    w16(out, 124u, crc);

    if (dataLen > 0u) std::memcpy(&out[128u], file.dataFork.data(), dataLen);
    if (rsrcLen > 0u) std::memcpy(&out[128u + dataPad], file.resourceFork.data(), rsrcLen);
    return out;
}

bool buildHFSDiskImage(const std::string& volumeName,
                       const std::vector<PackagedFile>& files,
                       std::vector<uint8_t>& outImage,
                       std::string& errorMsg,
                       uint32_t totalBytes) {
    if (totalBytes < 800u * 1024u) {
        errorMsg = "HFS volume must be at least 800 KB";
        return false;
    }
    std::string vname = volumeName.empty() ? "ClassicMac Disk" : volumeName;
    if (vname.size() > 27u) vname.resize(27u);

    const uint32_t totalSectors = totalBytes / 512u;
    uint32_t alBlkSiz = 512u;
    while (((totalSectors - 6u) * 512u) / alBlkSiz > 65530u) {
        alBlkSiz += 512u;
    }
    const uint32_t vbmStart = 3u;
    uint32_t vbmBlocks = 1u;
    uint32_t maxAlBlks = ((totalSectors - 2u - (vbmStart + vbmBlocks)) * 512u) / alBlkSiz;
    while (vbmBlocks * 512u * 8u < maxAlBlks) {
        ++vbmBlocks;
        maxAlBlks = ((totalSectors - 2u - (vbmStart + vbmBlocks)) * 512u) / alBlkSiz;
    }
    const uint32_t alBlSt = vbmStart + vbmBlocks;
    const uint32_t numAlBlks = std::min<uint32_t>(maxAlBlks, 65530u);

    auto blksFor = [alBlkSiz](size_t nBytes) -> uint32_t {
        if (nBytes == 0u) return 0u;
        return static_cast<uint32_t>((nBytes + alBlkSiz - 1u) / alBlkSiz);
    };

    // Reserve Extents Overflow B-Tree & Catalog B-Tree at start of allocation pool
    constexpr uint32_t kNodeSize = 512u;
    const uint32_t xtNodes = 8u;
    const uint32_t xtBytes = xtNodes * kNodeSize;
    const uint32_t xtStartBlk = 0u;
    const uint32_t xtBlkCnt = blksFor(xtBytes);

    // Estimate needed Catalog leaf nodes generously
    const uint32_t catNodes = std::max<uint32_t>(16u, static_cast<uint32_t>(files.size() * 2u + 8u));
    const uint32_t catBytes = catNodes * kNodeSize;
    const uint32_t catStartBlk = xtStartBlk + xtBlkCnt;
    const uint32_t catBlkCnt = blksFor(catBytes);

    uint32_t nextBlk = catStartBlk + catBlkCnt;
    struct FileAlloc {
        uint32_t cnid = 0;
        std::string name;
        uint32_t dStart = 0, dCnt = 0, dLog = 0;
        uint32_t rStart = 0, rCnt = 0, rLog = 0;
        const PackagedFile* src = nullptr;
    };
    std::vector<FileAlloc> allocs;
    allocs.reserve(files.size());
    for (size_t i = 0; i < files.size(); ++i) {
        FileAlloc fa;
        fa.cnid = static_cast<uint32_t>(16u + i);
        fa.name = files[i].name.empty() ? ("File" + std::to_string(i + 1)) : files[i].name;
        if (fa.name.size() > 31u) fa.name.resize(31u);
        fa.dLog = static_cast<uint32_t>(files[i].dataFork.size());
        fa.rLog = static_cast<uint32_t>(files[i].resourceFork.size());
        fa.dCnt = blksFor(fa.dLog);
        fa.rCnt = blksFor(fa.rLog);
        if (nextBlk + fa.dCnt + fa.rCnt > numAlBlks) {
            errorMsg = "HFS volume out of space for file: " + fa.name;
            return false;
        }
        fa.dStart = fa.dCnt ? nextBlk : 0u;
        nextBlk += fa.dCnt;
        fa.rStart = fa.rCnt ? nextBlk : 0u;
        nextBlk += fa.rCnt;
        fa.src = &files[i];
        allocs.push_back(std::move(fa));
    }

    outImage.assign(static_cast<size_t>(totalSectors) * 512u, 0u);
    const uint32_t now = macNowSeconds();

    // Helper: write a B-Tree node's records and bottom-up offset table
    auto writeBTreeNode = [&](size_t nodeOff, uint32_t fLink, uint32_t bLink,
                              uint8_t kind, int8_t height,
                              const std::vector<std::vector<uint8_t>>& recs) {
        w32(outImage, nodeOff + 0u, fLink);
        w32(outImage, nodeOff + 4u, bLink);
        outImage[nodeOff + 8u] = kind;
        outImage[nodeOff + 9u] = static_cast<uint8_t>(height);
        w16(outImage, nodeOff + 10u, static_cast<uint16_t>(recs.size()));
        w16(outImage, nodeOff + 12u, 0u);
        size_t cursor = 14u;
        for (size_t i = 0; i < recs.size(); ++i) {
            std::memcpy(&outImage[nodeOff + cursor], recs[i].data(), recs[i].size());
            w16(outImage, nodeOff + kNodeSize - 2u * (i + 1u), static_cast<uint16_t>(cursor));
            cursor += recs[i].size();
        }
        w16(outImage, nodeOff + kNodeSize - 2u * (recs.size() + 1u), static_cast<uint16_t>(cursor));
    };

    auto makeHeaderRec = [&](uint16_t depth, uint32_t root, uint32_t leafRecs,
                             uint32_t fLeaf, uint32_t lLeaf, uint16_t maxKeyLen,
                             uint32_t totalNodes, uint32_t freeNodes) -> std::vector<uint8_t> {
        std::vector<uint8_t> hdr(106u, 0u);
        w16(hdr, 0u, depth);
        w32(hdr, 2u, root);
        w32(hdr, 6u, leafRecs);
        w32(hdr, 10u, fLeaf);
        w32(hdr, 14u, lLeaf);
        w16(hdr, 18u, static_cast<uint16_t>(kNodeSize));
        w16(hdr, 20u, maxKeyLen);
        w32(hdr, 22u, totalNodes);
        w32(hdr, 26u, freeNodes);
        w32(hdr, 30u, alBlkSiz * 2u);
        return hdr;
    };

    // 1. Extents Overflow B-Tree (empty leaf tree, valid header node 0)
    const size_t xtOff = static_cast<size_t>(alBlSt) * 512u + static_cast<size_t>(xtStartBlk) * alBlkSiz;
    {
        std::vector<uint8_t> hdrRec = makeHeaderRec(0u, 0u, 0u, 0u, 0u, 7u, xtNodes, xtNodes - 1u);
        std::vector<uint8_t> resRec(128u, 0u);
        std::vector<uint8_t> mapRec(256u, 0u);
        mapRec[0] = 0x80u; // node 0 in use
        writeBTreeNode(xtOff, 0u, 0u, 0x01u /* ndHdrNode */, 0, {hdrRec, resRec, mapRec});
    }

    // 2. Build Catalog B-Tree leaf records sorted by (parentID, lowerASCII(name))
    struct CatEntry {
        uint32_t parentId = 0;
        std::string name;
        std::vector<uint8_t> rec;
    };
    auto buildKey = [](std::vector<uint8_t>& rec, uint32_t parId, const std::string& name) {
        uint8_t keyLen = static_cast<uint8_t>(6u + name.size());
        rec.push_back(keyLen);
        rec.push_back(0u); // ckrResrv1
        pushBE32(rec, parId);
        rec.push_back(static_cast<uint8_t>(name.size()));
        rec.insert(rec.end(), name.begin(), name.end());
        if (rec.size() & 1u) rec.push_back(0u); // word-align record data
    };

    std::vector<CatEntry> entries;
    // Root directory record (parent=1, name=volumeName, dirID=2)
    {
        std::vector<uint8_t> rec;
        buildKey(rec, 1u, vname);
        size_t d = rec.size();
        rec.resize(d + 70u, 0u);
        rec[d + 0u] = 1u; // cdrDirRec
        w16(rec, d + 4u, static_cast<uint16_t>(allocs.size())); // dirVal
        w32(rec, d + 6u, 2u); // dirDirID = fsRtDirID (2)
        w32(rec, d + 10u, now);
        w32(rec, d + 14u, now);
        w16(rec, d + 22u, 40u);  // frRect top
        w16(rec, d + 24u, 40u);  // frRect left
        w16(rec, d + 26u, 360u); // frRect bottom
        w16(rec, d + 28u, 520u); // frRect right
        entries.push_back({1u, vname, std::move(rec)});
    }
    // Root directory thread record (parent=2, name="")
    {
        std::vector<uint8_t> rec;
        buildKey(rec, 2u, "");
        size_t d = rec.size();
        rec.resize(d + 46u, 0u);
        rec[d + 0u] = 3u; // cdrThdRec
        w32(rec, d + 10u, 1u); // thdParID = fsRtParID (1)
        rec[d + 14u] = static_cast<uint8_t>(vname.size());
        std::memcpy(&rec[d + 15u], vname.data(), vname.size());
        entries.push_back({2u, "", std::move(rec)});
    }
    // File records + file thread records
    for (const auto& fa : allocs) {
        {
            std::vector<uint8_t> rec;
            buildKey(rec, 2u, fa.name);
            size_t d = rec.size();
            rec.resize(d + 102u, 0u);
            rec[d + 0u] = 2u; // cdrFilRec
            w32(rec, d + 4u, fa.src->fileType);
            w32(rec, d + 8u, fa.src->creator);
            w16(rec, d + 12u, fa.src->finderFlags);
            w16(rec, d + 14u, static_cast<uint16_t>(fa.src->iconY));
            w16(rec, d + 16u, static_cast<uint16_t>(fa.src->iconX));
            w32(rec, d + 20u, fa.cnid);
            w32(rec, d + 26u, fa.dLog);
            w32(rec, d + 30u, fa.dCnt * alBlkSiz);
            w32(rec, d + 36u, fa.rLog);
            w32(rec, d + 40u, fa.rCnt * alBlkSiz);
            w32(rec, d + 44u, now);
            w32(rec, d + 48u, now);
            w32(rec, d + 56u, alBlkSiz);
            if (fa.dCnt) {
                w16(rec, d + 74u, static_cast<uint16_t>(fa.dStart));
                w16(rec, d + 76u, static_cast<uint16_t>(fa.dCnt));
            }
            if (fa.rCnt) {
                w16(rec, d + 86u, static_cast<uint16_t>(fa.rStart));
                w16(rec, d + 88u, static_cast<uint16_t>(fa.rCnt));
            }
            entries.push_back({2u, fa.name, std::move(rec)});
        }
        {
            std::vector<uint8_t> rec;
            buildKey(rec, fa.cnid, "");
            size_t d = rec.size();
            rec.resize(d + 46u, 0u);
            rec[d + 0u] = 4u; // cdrFThdRec
            w32(rec, d + 10u, 2u); // fthdParID = root
            rec[d + 14u] = static_cast<uint8_t>(fa.name.size());
            std::memcpy(&rec[d + 15u], fa.name.data(), fa.name.size());
            entries.push_back({fa.cnid, "", std::move(rec)});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const CatEntry& a, const CatEntry& b) {
        if (a.parentId != b.parentId) return a.parentId < b.parentId;
        return lowerASCII(a.name) < lowerASCII(b.name);
    });

    // Pack sorted entries into linked Catalog leaf nodes starting at node 1
    std::vector<std::vector<std::vector<uint8_t>>> leafPages;
    {
        std::vector<std::vector<uint8_t>> cur;
        size_t curUsed = 14u + 2u; // node descriptor + free offset slot
        for (auto& e : entries) {
            size_t need = e.rec.size() + 2u;
            if (!cur.empty() && curUsed + need > kNodeSize) {
                leafPages.push_back(std::move(cur));
                cur.clear();
                curUsed = 14u + 2u;
            }
            cur.push_back(std::move(e.rec));
            curUsed += need;
        }
        if (!cur.empty()) leafPages.push_back(std::move(cur));
    }
    if (leafPages.size() + 1u > catNodes) {
        errorMsg = "Too many catalog entries for allocated B-Tree";
        return false;
    }

    const size_t catOff = static_cast<size_t>(alBlSt) * 512u + static_cast<size_t>(catStartBlk) * alBlkSiz;
    const uint32_t firstLeaf = 1u;
    const uint32_t lastLeaf = static_cast<uint32_t>(leafPages.size());
    {
        std::vector<uint8_t> hdrRec = makeHeaderRec(
            1u, firstLeaf, static_cast<uint32_t>(entries.size()),
            firstLeaf, lastLeaf, 37u, catNodes, catNodes - (lastLeaf + 1u));
        std::vector<uint8_t> resRec(128u, 0u);
        std::vector<uint8_t> mapRec(256u, 0u);
        for (uint32_t n = 0; n <= lastLeaf; ++n) {
            mapRec[n >> 3] |= static_cast<uint8_t>(0x80u >> (n & 7u));
        }
        writeBTreeNode(catOff, 0u, 0u, 0x01u /* ndHdrNode */, 0, {hdrRec, resRec, mapRec});
    }
    for (uint32_t i = 0; i < lastLeaf; ++i) {
        uint32_t nodeIdx = i + 1u;
        uint32_t fLink = (i + 1u < lastLeaf) ? (nodeIdx + 1u) : 0u;
        uint32_t bLink = (i > 0u) ? (nodeIdx - 1u) : 0u;
        writeBTreeNode(catOff + static_cast<size_t>(nodeIdx) * kNodeSize, fLink, bLink, 0xFFu /* ndLeafNode */, 1, leafPages[i]);
    }

    // 3. Copy file data & resource forks into their allocation blocks
    for (const auto& fa : allocs) {
        if (fa.dLog > 0u) {
            size_t dst = static_cast<size_t>(alBlSt) * 512u + static_cast<size_t>(fa.dStart) * alBlkSiz;
            std::memcpy(&outImage[dst], fa.src->dataFork.data(), fa.dLog);
        }
        if (fa.rLog > 0u) {
            size_t dst = static_cast<size_t>(alBlSt) * 512u + static_cast<size_t>(fa.rStart) * alBlkSiz;
            std::memcpy(&outImage[dst], fa.src->resourceFork.data(), fa.rLog);
        }
    }

    // 4. Write Volume Bitmap at block 3
    setBitmapRange(outImage, static_cast<size_t>(vbmStart) * 512u, 0u, nextBlk);

    // 5. Write Master Directory Block (MDB) at block 2 and alternate MDB at totalSectors - 2
    auto writeMDB = [&](size_t mdb) {
        w16(outImage, mdb + 0u,   0x4244u);          // drSigWord = 'BD' (HFS)
        w32(outImage, mdb + 2u,   now);              // drCrDate
        w32(outImage, mdb + 6u,   now);              // drLsMod
        w16(outImage, mdb + 10u,  0x0100u);          // drAtrb (cleanly unmounted)
        w16(outImage, mdb + 12u,  static_cast<uint16_t>(allocs.size())); // drNmFls
        w16(outImage, mdb + 14u,  static_cast<uint16_t>(vbmStart));      // drVBMSt
        w16(outImage, mdb + 16u,  static_cast<uint16_t>(nextBlk));       // drAllocPtr
        w16(outImage, mdb + 18u,  static_cast<uint16_t>(numAlBlks));     // drNmAlBlks
        w32(outImage, mdb + 20u,  alBlkSiz);         // drAlBlkSiz
        w32(outImage, mdb + 24u,  alBlkSiz * 4u);    // drClpSiz
        w16(outImage, mdb + 28u,  static_cast<uint16_t>(alBlSt));        // drAlBlSt
        w32(outImage, mdb + 30u,  static_cast<uint32_t>(16u + allocs.size())); // drNxtCNID
        w16(outImage, mdb + 34u,  static_cast<uint16_t>(numAlBlks - nextBlk)); // drFreeBks
        outImage[mdb + 36u] = static_cast<uint8_t>(vname.size());
        std::memcpy(&outImage[mdb + 37u], vname.data(), vname.size());
        w32(outImage, mdb + 130u, xtBytes);          // drXTFlSize
        w16(outImage, mdb + 134u, static_cast<uint16_t>(xtStartBlk));
        w16(outImage, mdb + 136u, static_cast<uint16_t>(xtBlkCnt));
        w32(outImage, mdb + 146u, catBytes);         // drCTFlSize
        w16(outImage, mdb + 150u, static_cast<uint16_t>(catStartBlk));
        w16(outImage, mdb + 152u, static_cast<uint16_t>(catBlkCnt));
    };
    writeMDB(1024u);
    writeMDB(static_cast<size_t>(totalSectors - 2u) * 512u);
    return true;
}

bool buildSelfContainedPEFApp(const std::string& fragName,
                              uint32_t creator,
                              const std::vector<uint8_t>& ppcCodeBE,
                              const std::vector<uint8_t>& initDataBytes,
                              std::vector<uint8_t>& outDataFork,
                              std::vector<uint8_t>& outRsrcFork,
                              std::string& errorMsg,
                              uint32_t codeEntryOffset,
                              bool includeHiRes) {
    if (ppcCodeBE.empty() || (ppcCodeBE.size() & 3u) != 0u) {
        errorMsg = "PPC code must be non-empty and 4-byte aligned";
        return false;
    }
    if (codeEntryOffset >= ppcCodeBE.size() || (codeEntryOffset & 3u) != 0u) {
        errorMsg = "codeEntryOffset out of range or unaligned";
        return false;
    }

    // Data section layout: [main TVector: codeAddr(4), tocAddr(4)] followed by initDataBytes
    std::vector<uint8_t> dataSec;
    dataSec.reserve(8u + initDataBytes.size());
    pushBE32(dataSec, codeEntryOffset);
    pushBE32(dataSec, 0u);
    dataSec.insert(dataSec.end(), initDataBytes.begin(), initDataBytes.end());

    // Relocation instructions for section 1 (dataSec):
    //   0x4000 = kPEFRelocBySectC (add section 0 base to data[0] = codeAddr)
    //   0x4200 = kPEFRelocBySectD (add section 1 base to data[4] = tocAddr)
    std::vector<uint16_t> relocs = {0x4000u, 0x4200u};
    const uint32_t relocInstrOff = 56u + 12u; // loader header (56) + 1 reloc header (12)
    const uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushBE32(ldr, 1u); pushBE32(ldr, 0u);              // mainSection = 1, mainOffset = 0 (TVector)
    pushBE32(ldr, 0xFFFFFFFFu); pushBE32(ldr, 0u);     // initSection = none
    pushBE32(ldr, 0xFFFFFFFFu); pushBE32(ldr, 0u);     // termSection = none
    pushBE32(ldr, 0u); pushBE32(ldr, 0u);              // 0 imported libs / 0 symbols
    pushBE32(ldr, 1u); pushBE32(ldr, relocInstrOff); pushBE32(ldr, loaderStrOff);
    pushBE32(ldr, 0u); pushBE32(ldr, 0u); pushBE32(ldr, 0u); // 0 exports
    // Reloc header (12 bytes) for section 1
    pushBE16(ldr, 1u); pushBE16(ldr, 0u);
    pushBE32(ldr, static_cast<uint32_t>(relocs.size()));
    pushBE32(ldr, 0u);
    for (uint16_t r : relocs) pushBE16(ldr, r);
    ldr.push_back(0u); // empty loader string table

    const uint32_t codeOff = 128u;
    const uint32_t dataOff = codeOff + ((static_cast<uint32_t>(ppcCodeBE.size()) + 15u) & ~15u);
    const uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(dataSec.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushBE32(outDataFork, fourCC('J', 'o', 'y', '!'));
    pushBE32(outDataFork, fourCC('p', 'e', 'f', 'f'));
    pushBE32(outDataFork, fourCC('p', 'w', 'p', 'c'));
    pushBE32(outDataFork, 1u);
    pushBE32(outDataFork, 0u); pushBE32(outDataFork, 0u);
    pushBE32(outDataFork, 0u); pushBE32(outDataFork, 0u);
    pushBE16(outDataFork, 3u); pushBE16(outDataFork, 2u); pushBE32(outDataFork, 0u);

    auto pushSec = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushBE32(outDataFork, 0xFFFFFFFFu); pushBE32(outDataFork, 0u);
        pushBE32(outDataFork, sz); pushBE32(outDataFork, sz); pushBE32(outDataFork, sz);
        pushBE32(outDataFork, off);
        outDataFork.push_back(kind); outDataFork.push_back(1u); outDataFork.push_back(4u); outDataFork.push_back(0u);
    };
    pushSec(static_cast<uint32_t>(ppcCodeBE.size()), codeOff, 0u /* code */);
    pushSec(static_cast<uint32_t>(dataSec.size()),   dataOff, 1u /* unpacked data */);
    pushSec(static_cast<uint32_t>(ldr.size()),       ldrOff,  4u /* loader */);

    outDataFork.resize(codeOff, 0u);
    outDataFork.insert(outDataFork.end(), ppcCodeBE.begin(), ppcCodeBE.end());
    outDataFork.resize(dataOff, 0u);
    outDataFork.insert(outDataFork.end(), dataSec.begin(), dataSec.end());
    outDataFork.resize(ldrOff, 0u);
    outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    // Build authentic Macintosh ResourceFork
    ResourceFork rf;
    std::string fn = fragName.empty() ? "ClassicMacPPCApp" : fragName;
    if (fn.size() > 63u) fn.resize(63u);

    // 'cfrg' ID 0
    std::vector<uint8_t> cfrg;
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 1u);
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u);
    pushBE32(cfrg, 1u);
    uint16_t mSz = static_cast<uint16_t>((43u + fn.size() + 3u) & ~3u);
    pushBE32(cfrg, fourCC('p', 'w', 'p', 'c'));
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u);
    pushBE32(cfrg, 65536u); pushBE16(cfrg, 0u);
    cfrg.push_back(1u); cfrg.push_back(1u);
    pushBE32(cfrg, 0u); pushBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushBE32(cfrg, 0u); pushBE16(cfrg, 0u); pushBE16(cfrg, 0u);
    pushBE16(cfrg, mSz);
    cfrg.push_back(static_cast<uint8_t>(fn.size()));
    cfrg.insert(cfrg.end(), fn.begin(), fn.end());
    while (cfrg.size() < 32u + mSz) cfrg.push_back(0u);
    rf.addResource(fourCC('c', 'f', 'r', 'g'), 0, cfrg, fn);

    // 'SIZE' ID -1 (32-bit clean, MultiFinder aware)
    std::vector<uint8_t> sizeRes;
    pushBE16(sizeRes, 0x5880u);
    pushBE32(sizeRes, 2u * 1024u * 1024u);
    pushBE32(sizeRes, 1u * 1024u * 1024u);
    rf.addResource(fourCC('S', 'I', 'Z', 'E'), -1, sizeRes, "SIZE");

    if (includeHiRes) {
        rf.addResource(fourCC('H', 'R', 'E', 'S'), 0, {0x00u, 0x01u}, "HiRes");
    }

    // 'BNDL' ID 128, 'FREF' ID 128, 'ICN#' ID 128, 'vers' ID 1
    std::vector<uint8_t> bndl;
    pushBE32(bndl, creator); pushBE16(bndl, 0u); pushBE16(bndl, 1u); // 2 types
    pushBE32(bndl, fourCC('F', 'R', 'E', 'F')); pushBE16(bndl, 0u); pushBE16(bndl, 0u); pushBE16(bndl, 128u);
    pushBE32(bndl, fourCC('I', 'C', 'N', '#')); pushBE16(bndl, 0u); pushBE16(bndl, 0u); pushBE16(bndl, 128u);
    rf.addResource(fourCC('B', 'N', 'D', 'L'), 128, bndl, "");

    std::vector<uint8_t> fref;
    pushBE32(fref, fourCC('A', 'P', 'P', 'L')); pushBE16(fref, 0u); fref.push_back(0u);
    rf.addResource(fourCC('F', 'R', 'E', 'F'), 128, fref, "");

    rf.addResource(fourCC('I', 'C', 'N', '#'), 128, buildCleanRoomICNHash(), fn);

    std::vector<uint8_t> vers = {0x01u, 0x00u, 0x80u, 0x00u, 0x00u, 0x00u};
    const std::string shortVer = "1.0";
    const std::string longVer  = "1.0, Packaged by ClassicMac macpkg";
    vers.push_back(static_cast<uint8_t>(shortVer.size()));
    vers.insert(vers.end(), shortVer.begin(), shortVer.end());
    vers.push_back(static_cast<uint8_t>(longVer.size()));
    vers.insert(vers.end(), longVer.begin(), longVer.end());
    rf.addResource(fourCC('v', 'e', 'r', 's'), 1, vers, "");

    outRsrcFork = rf.serialize();
    return !outRsrcFork.empty();
}

std::vector<uint8_t> sampleHelloPPCCodeBE() {
    // .text section (0x94 bytes) compiled from apps/ppc_sdk/hello_ppc.cpp
    // via powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding -nostdlib -static
    return {
        0x2C, 0x03, 0x00, 0x00, 0x41, 0x82, 0x00, 0x84, 0x70, 0x67, 0x00, 0x03,
        0x39, 0x20, 0x00, 0x01, 0x39, 0x40, 0x00, 0x00, 0x38, 0xC3, 0xFF, 0xFF,
        0x7C, 0x68, 0x1B, 0x78, 0x41, 0x82, 0x00, 0x40, 0x2C, 0x07, 0x00, 0x01,
        0x41, 0x82, 0x00, 0x24, 0x2C, 0x07, 0x00, 0x02, 0x41, 0x82, 0x00, 0x0C,
        0x7C, 0xC3, 0x33, 0x78, 0x39, 0x40, 0x00, 0x01, 0x7D, 0x27, 0x4B, 0x78,
        0x38, 0x63, 0xFF, 0xFF, 0x7D, 0x29, 0x52, 0x14, 0x7C, 0xEA, 0x3B, 0x78,
        0x2C, 0x03, 0x00, 0x01, 0x7D, 0x23, 0x4B, 0x78, 0x7D, 0x29, 0x52, 0x14,
        0x7C, 0x6A, 0x1B, 0x78, 0x41, 0x82, 0x00, 0x24, 0x55, 0x08, 0xF0, 0xBE,
        0x7D, 0x09, 0x03, 0xA6, 0x7D, 0x49, 0x52, 0x14, 0x7D, 0x2A, 0x4A, 0x14,
        0x7C, 0x69, 0x52, 0x14, 0x7D, 0x23, 0x4A, 0x14, 0x7C, 0x6A, 0x1B, 0x78,
        0x42, 0x00, 0xFF, 0xEC, 0x3C, 0x63, 0x42, 0x8F, 0x38, 0x63, 0x50, 0xB3,
        0x4E, 0x80, 0x00, 0x20, 0x3C, 0x60, 0x42, 0x8F, 0x60, 0x63, 0x50, 0xB3,
        0x4E, 0x80, 0x00, 0x20,
    };
}

bool buildPackagedSuite(const std::string& outDir, std::string& errorMsg) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(outDir, ec);
    if (ec) {
        errorMsg = "Failed to create output directory: " + outDir;
        return false;
    }

    PackagedFile helloApp;
    helloApp.name = "HelloPPC";
    helloApp.fileType = fourCC('A', 'P', 'P', 'L');
    helloApp.creator  = fourCC('C', 'M', 'H', 'P');
    helloApp.finderFlags = 0x2000u; // kHasBundle
    helloApp.iconY = 80;
    helloApp.iconX = 96;
    if (!buildSelfContainedPEFApp("HelloPPC", helloApp.creator,
                                  sampleHelloPPCCodeBE(), {},
                                  helloApp.dataFork, helloApp.resourceFork, errorMsg)) {
        return false;
    }

    const std::string readmeText =
        "ClassicMac Clean-Room HFS Disk Image\r"
        "====================================\r"
        "Packaged by tools/macpkg (zero proprietary Apple tools or headers).\r"
        "\r"
        "Contents:\r"
        "  HelloPPC      - Native PowerPC G3 PEF/CFM sample (compiled via GCC 15.2.0)\r"
        "  ReadMe.txt    - This document\r"
        "  About_HFS.txt - Volume layout notes (MDB 'BD', Bitmap, Extents & Catalog B-Trees)\r";
    PackagedFile readme;
    readme.name = "ReadMe.txt";
    readme.fileType = fourCC('T', 'E', 'X', 'T');
    readme.creator  = fourCC('t', 't', 'x', 't');
    readme.iconY = 80;
    readme.iconX = 216;
    readme.dataFork.assign(readmeText.begin(), readmeText.end());

    const std::string aboutText =
        "HFS Volume Format Summary\r"
        "Block 2: Master Directory Block (0x4244 'BD')\r"
        "Block 3: Volume Bitmap (MSB-first allocation bits)\r"
        "Node 0..7: Extents Overflow B-Tree\r"
        "Catalog B-Tree: Sorted Directory, Thread & File Records (data + rsrc forks)\r";
    PackagedFile about;
    about.name = "About_HFS.txt";
    about.fileType = fourCC('T', 'E', 'X', 'T');
    about.creator  = fourCC('t', 't', 'x', 't');
    about.iconY = 80;
    about.iconX = 336;
    about.dataFork.assign(aboutText.begin(), aboutText.end());

    std::vector<uint8_t> macbin = writeMacBinaryII(helloApp);
    std::vector<uint8_t> hfsImg;
    if (!buildHFSDiskImage("ClassicMac Apps", {helloApp, readme, about}, hfsImg, errorMsg, 1474560u)) {
        return false;
    }

    writeFileBytes(fs::path(outDir) / "HelloPPC.bin", macbin);
    writeFileBytes(fs::path(outDir) / "ClassicMac_Apps.dsk", hfsImg);
    return true;
}

} // namespace mac::macpkg
