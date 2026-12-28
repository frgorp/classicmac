#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace disk_first_aid_app {

struct MDBInfo {
    bool valid = false;
    bool isHFS = false;
    bool isMFS = false;
    uint16_t sigWord = 0;
    uint32_t crDate = 0;
    uint32_t lsMod = 0;
    uint16_t atrb = 0;
    bool dirtyUnmount = false;
    uint16_t nmFls = 0;
    uint16_t vbmSt = 0;
    uint16_t nmAlBlks = 0;
    uint32_t alBlkSiz = 0;
    uint16_t alBlSt = 0;
    uint32_t nxtCNID = 0;
    uint16_t freeBks = 0;
    uint16_t actualFreeBks = 0;
    bool bitmapChecked = false;
    bool bitmapMismatch = false;
    std::string volumeName;
    uint32_t xtFlSize = 0;
    uint16_t xtStartBlk = 0;
    uint16_t xtBlkCnt = 0;
    uint32_t ctFlSize = 0;
    uint16_t ctStartBlk = 0;
    uint16_t ctBlkCnt = 0;
};

struct BTreeHeaderInfo {
    bool present = false;
    bool valid = false;
    int8_t nodeKind = 0;
    uint16_t treeDepth = 0;
    uint32_t rootNode = 0;
    uint32_t leafRecords = 0;
    uint16_t nodeSize = 0;
    uint32_t totalNodes = 0;
    uint32_t freeNodes = 0;
    std::string error;
};

struct VerifyReport {
    bool ok = false;
    bool needsRepair = false;
    MDBInfo mdb;
    BTreeHeaderInfo extentsBT;
    BTreeHeaderInfo catalogBT;
    std::vector<std::string> issues;
    std::vector<std::string> logLines;
};

struct VolumeEntry {
    std::string name;
    std::string subtitle;
    std::vector<uint8_t> image;
    bool isFloppy = false;
    bool isRamDisk = false;
    VerifyReport lastReport;
};

class DiskFirstAidEngine {
public:
    static constexpr int kWinW = 600;
    static constexpr int kWinH = 420;
    static constexpr size_t kMDBOffset = 1024;
    static constexpr uint16_t kHFSSig = 0x4244u;
    static constexpr uint16_t kMFSSig = 0xD2D7u;
    static constexpr uint16_t kHFSCleanUnmountBit = 0x0100u;

    DiskFirstAidEngine() = default;

    static uint16_t readBE16(const std::vector<uint8_t>& img, size_t off) {
        if (off + 2 > img.size()) return 0;
        return static_cast<uint16_t>((static_cast<uint16_t>(img[off]) << 8) | img[off + 1]);
    }

    static uint32_t readBE32(const std::vector<uint8_t>& img, size_t off) {
        if (off + 4 > img.size()) return 0;
        return (static_cast<uint32_t>(img[off]) << 24) |
               (static_cast<uint32_t>(img[off + 1]) << 16) |
               (static_cast<uint32_t>(img[off + 2]) << 8) |
               static_cast<uint32_t>(img[off + 3]);
    }

    static void writeBE16(std::vector<uint8_t>& img, size_t off, uint16_t v) {
        if (off + 2 > img.size()) return;
        img[off] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        img[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    }

    static void writeBE32(std::vector<uint8_t>& img, size_t off, uint32_t v) {
        if (off + 4 > img.size()) return;
        img[off] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        img[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        img[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        img[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    }

    static std::vector<uint8_t> makeSyntheticHFSVolume(const std::string& volName,
                                                       uint16_t numAllocBlocks = 32,
                                                       bool corruptFlags = false,
                                                       bool corruptFreeCount = false) {
        constexpr uint32_t kBlkSize = 512;
        constexpr uint16_t kVBMStart = 3;
        constexpr uint16_t kAlBlStart = 4;
        std::vector<uint8_t> img(static_cast<size_t>((kAlBlStart + numAllocBlocks) * kBlkSize), 0u);

        // MDB at byte offset 1024
        writeBE16(img, kMDBOffset + 0, kHFSSig);
        writeBE32(img, kMDBOffset + 2, 0xB0000100u);  // drCrDate
        writeBE32(img, kMDBOffset + 6, 0xB0000200u);  // drLsMod
        uint16_t atrb = corruptFlags ? 0x0000u : kHFSCleanUnmountBit;
        writeBE16(img, kMDBOffset + 10, atrb);
        writeBE16(img, kMDBOffset + 12, 12);          // drNmFls
        writeBE16(img, kMDBOffset + 14, kVBMStart);   // drVBMSt
        writeBE16(img, kMDBOffset + 16, 2);           // drAllocPtr
        writeBE16(img, kMDBOffset + 18, numAllocBlocks);
        writeBE32(img, kMDBOffset + 20, kBlkSize);    // drAlBlkSiz
        writeBE32(img, kMDBOffset + 24, kBlkSize * 4);
        writeBE16(img, kMDBOffset + 28, kAlBlStart);  // drAlBlSt
        writeBE32(img, kMDBOffset + 30, 32);          // drNxtCNID

        // First 2 allocation blocks belong to Extents (0) & Catalog (1) B-Trees
        uint16_t trueFree = numAllocBlocks > 2 ? static_cast<uint16_t>(numAllocBlocks - 2) : 0;
        writeBE16(img, kMDBOffset + 34, corruptFreeCount && trueFree > 0 ? static_cast<uint16_t>(trueFree + 3) : trueFree);

        // Volume name (Str27 at +36)
        size_t n = std::min<size_t>(volName.size(), 27);
        img[kMDBOffset + 36] = static_cast<uint8_t>(n);
        if (n > 0) std::memcpy(img.data() + kMDBOffset + 37, volName.data(), n);

        // Extents overflow file: 1 block at alloc blk 0
        writeBE32(img, kMDBOffset + 134, kBlkSize);
        writeBE16(img, kMDBOffset + 138, 0);
        writeBE16(img, kMDBOffset + 140, 1);

        // Catalog file: 1 block at alloc blk 1
        writeBE32(img, kMDBOffset + 150, kBlkSize);
        writeBE16(img, kMDBOffset + 154, 1);
        writeBE16(img, kMDBOffset + 156, 1);

        // Volume bitmap at block 3 (MSB-first: bit 7 of byte 0 = alloc block 0)
        img[static_cast<size_t>(kVBMStart) * kBlkSize] = 0xC0u;

        // Extents B-Tree header node at alloc block 0
        auto writeBTHeader = [&](size_t off, uint16_t depth, uint32_t root, uint32_t leaves, uint32_t totalNodes, uint32_t freeNodes) {
            img[off + 8] = 1; // kBTHeaderNode
            img[off + 9] = static_cast<uint8_t>(depth);
            writeBE16(img, off + 10, 3); // numRecords
            writeBE16(img, off + 14, depth);
            writeBE32(img, off + 16, root);
            writeBE32(img, off + 20, leaves);
            writeBE32(img, off + 24, root);
            writeBE32(img, off + 28, root);
            writeBE16(img, off + 32, 512); // nodeSize
            writeBE16(img, off + 34, 37);  // maxKeyLength
            writeBE32(img, off + 36, totalNodes);
            writeBE32(img, off + 40, freeNodes);
        };
        writeBTHeader(static_cast<size_t>(kAlBlStart + 0) * kBlkSize, 0, 0, 0, 1, 0);
        writeBTHeader(static_cast<size_t>(kAlBlStart + 1) * kBlkSize, 1, 1, 14, 4, 1);
        return img;
    }

    static std::vector<uint8_t> makeSyntheticMFSVolume(const std::string& volName) {
        std::vector<uint8_t> img(4096, 0u);
        writeBE16(img, kMDBOffset + 0, kMFSSig);
        writeBE32(img, kMDBOffset + 2, 0xA0000100u);
        writeBE32(img, kMDBOffset + 6, 0xA0000200u);
        writeBE16(img, kMDBOffset + 10, kHFSCleanUnmountBit);
        writeBE16(img, kMDBOffset + 12, 4);
        writeBE16(img, kMDBOffset + 18, 400);
        writeBE32(img, kMDBOffset + 20, 1024);
        writeBE16(img, kMDBOffset + 34, 380);
        size_t n = std::min<size_t>(volName.size(), 27);
        img[kMDBOffset + 36] = static_cast<uint8_t>(n);
        if (n > 0) std::memcpy(img.data() + kMDBOffset + 37, volName.data(), n);
        return img;
    }

    static MDBInfo parseMDB(const std::vector<uint8_t>& img) {
        MDBInfo info;
        if (img.size() < kMDBOffset + 160) return info;
        info.sigWord = readBE16(img, kMDBOffset + 0);
        info.isHFS = (info.sigWord == kHFSSig);
        info.isMFS = (info.sigWord == kMFSSig);
        if (!info.isHFS && !info.isMFS) return info;

        info.valid = true;
        info.crDate = readBE32(img, kMDBOffset + 2);
        info.lsMod = readBE32(img, kMDBOffset + 6);
        info.atrb = readBE16(img, kMDBOffset + 10);
        info.dirtyUnmount = info.isHFS && ((info.atrb & kHFSCleanUnmountBit) == 0);
        info.nmFls = readBE16(img, kMDBOffset + 12);
        info.vbmSt = readBE16(img, kMDBOffset + 14);
        info.nmAlBlks = readBE16(img, kMDBOffset + 18);
        info.alBlkSiz = readBE32(img, kMDBOffset + 20);
        info.alBlSt = readBE16(img, kMDBOffset + 28);
        info.nxtCNID = readBE32(img, kMDBOffset + 30);
        info.freeBks = readBE16(img, kMDBOffset + 34);

        uint8_t nlen = std::min<uint8_t>(img[kMDBOffset + 36], 27);
        info.volumeName.assign(reinterpret_cast<const char*>(img.data() + kMDBOffset + 37), nlen);

        if (info.isHFS) {
            info.xtFlSize = readBE32(img, kMDBOffset + 134);
            info.xtStartBlk = readBE16(img, kMDBOffset + 138);
            info.xtBlkCnt = readBE16(img, kMDBOffset + 140);
            info.ctFlSize = readBE32(img, kMDBOffset + 150);
            info.ctStartBlk = readBE16(img, kMDBOffset + 154);
            info.ctBlkCnt = readBE16(img, kMDBOffset + 156);

            // Audit HFS Volume Bitmap if present inside image
            size_t bmOff = static_cast<size_t>(info.vbmSt) * 512u;
            size_t bmBytes = (static_cast<size_t>(info.nmAlBlks) + 7u) / 8u;
            if (info.nmAlBlks > 0 && bmOff + bmBytes <= img.size()) {
                info.bitmapChecked = true;
                uint16_t used = 0;
                for (uint16_t b = 0; b < info.nmAlBlks; ++b) {
                    uint8_t byte = img[bmOff + (b / 8u)];
                    if ((byte >> (7u - (b % 8u))) & 1u) ++used;
                }
                info.actualFreeBks = static_cast<uint16_t>(info.nmAlBlks - used);
                info.bitmapMismatch = (info.actualFreeBks != info.freeBks);
            }
        }
        return info;
    }

    static BTreeHeaderInfo parseBTreeHeader(const std::vector<uint8_t>& img, size_t off) {
        BTreeHeaderInfo bt;
        if (off + 512u > img.size()) {
            bt.error = "OUT OF BOUNDS";
            return bt;
        }
        bt.present = true;
        bt.nodeKind = static_cast<int8_t>(img[off + 8]);
        bt.treeDepth = readBE16(img, off + 14);
        bt.rootNode = readBE32(img, off + 16);
        bt.leafRecords = readBE32(img, off + 20);
        bt.nodeSize = readBE16(img, off + 32);
        bt.totalNodes = readBE32(img, off + 36);
        bt.freeNodes = readBE32(img, off + 40);

        if (bt.nodeKind != 1) {
            bt.error = "INVALID NODE KIND";
            return bt;
        }
        if (bt.nodeSize != 512u) {
            bt.error = "BAD NODE SIZE";
            return bt;
        }
        if (bt.totalNodes == 0 || bt.rootNode >= bt.totalNodes) {
            bt.error = "ROOT NODE OUT OF RANGE";
            return bt;
        }
        if (bt.freeNodes > bt.totalNodes) {
            bt.error = "FREE NODES EXCEED TOTAL";
            return bt;
        }
        bt.valid = true;
        return bt;
    }

    static VerifyReport verifyVolume(const std::vector<uint8_t>& img, const std::string& label = "") {
        VerifyReport rep;
        rep.mdb = parseMDB(img);
        std::string name = !label.empty() ? label : (rep.mdb.volumeName.empty() ? "UNTITLED" : rep.mdb.volumeName);
        rep.logLines.push_back("Checking \"" + name + "\"...");

        if (!rep.mdb.valid) {
            rep.issues.push_back("Missing or invalid HFS/MFS MDB signature");
            rep.logLines.push_back("PROBLEM: INVALID MASTER DIRECTORY BLOCK.");
            return rep;
        }

        if (rep.mdb.isMFS) {
            rep.logLines.push_back("Volume format: MFS (0xD2D7), " + std::to_string(rep.mdb.nmFls) + " files.");
            rep.logLines.push_back("Checking directory & allocation bounds...");
            if (rep.mdb.alBlkSiz == 0 || rep.mdb.alBlkSiz % 512u != 0) {
                rep.issues.push_back("Invalid MFS allocation block size");
                rep.needsRepair = true;
            }
            rep.ok = rep.issues.empty();
            rep.logLines.push_back(rep.ok ? "The volume \"" + name + "\" appears to be OK." : "MFS repair needed.");
            return rep;
        }

        rep.logLines.push_back("Volume format: HFS (0x4244), " + std::to_string(rep.mdb.nmAlBlks) +
                               " blocks x " + std::to_string(rep.mdb.alBlkSiz) + "B.");
        if (rep.mdb.alBlkSiz == 0 || rep.mdb.alBlkSiz % 512u != 0) {
            rep.issues.push_back("Invalid HFS allocation block size");
        }
        if (rep.mdb.dirtyUnmount) {
            rep.issues.push_back("Volume was improperly unmounted (drAtrb bit 8 clear)");
            rep.logLines.push_back("PROBLEM: DIRTY UNMOUNT BIT IN MDB.");
            rep.needsRepair = true;
        }
        if (rep.mdb.bitmapChecked && rep.mdb.bitmapMismatch) {
            rep.issues.push_back("Free block count mismatch (" + std::to_string(rep.mdb.freeBks) +
                                 " vs bitmap " + std::to_string(rep.mdb.actualFreeBks) + ")");
            rep.logLines.push_back("PROBLEM: BITMAP FREE COUNT MISMATCH (" +
                                   std::to_string(rep.mdb.freeBks) + " != " +
                                   std::to_string(rep.mdb.actualFreeBks) + ").");
            rep.needsRepair = true;
        }

        rep.logLines.push_back("Checking Extents B-Tree...");
        size_t xtOff = static_cast<size_t>(rep.mdb.alBlSt) * 512u +
                       static_cast<size_t>(rep.mdb.xtStartBlk) * rep.mdb.alBlkSiz;
        rep.extentsBT = parseBTreeHeader(img, xtOff);
        if (!rep.extentsBT.valid) {
            rep.issues.push_back("Extents B-Tree header error: " + rep.extentsBT.error);
            rep.logLines.push_back("PROBLEM: EXTENTS B-TREE " + rep.extentsBT.error + ".");
            rep.needsRepair = true;
        }

        rep.logLines.push_back("Checking Catalog B-Tree...");
        size_t ctOff = static_cast<size_t>(rep.mdb.alBlSt) * 512u +
                       static_cast<size_t>(rep.mdb.ctStartBlk) * rep.mdb.alBlkSiz;
        rep.catalogBT = parseBTreeHeader(img, ctOff);
        if (!rep.catalogBT.valid) {
            rep.issues.push_back("Catalog B-Tree header error: " + rep.catalogBT.error);
            rep.logLines.push_back("PROBLEM: CATALOG B-TREE " + rep.catalogBT.error + ".");
            rep.needsRepair = true;
        } else {
            rep.logLines.push_back("Catalog B-Tree OK: depth " + std::to_string(rep.catalogBT.treeDepth) +
                                   ", " + std::to_string(rep.catalogBT.leafRecords) + " leaf records.");
        }

        rep.ok = rep.issues.empty();
        rep.logLines.push_back(rep.ok
                                   ? "The volume \"" + name + "\" appears to be OK."
                                   : "Problems found. Click REPAIR to fix.");
        return rep;
    }

    static VerifyReport repairVolume(std::vector<uint8_t>& img, const std::string& label = "") {
        MDBInfo mdb = parseMDB(img);
        std::vector<std::string> repairLog;
        if (mdb.valid && mdb.isHFS) {
            if (mdb.dirtyUnmount) {
                writeBE16(img, kMDBOffset + 10, static_cast<uint16_t>(mdb.atrb | kHFSCleanUnmountBit));
                repairLog.push_back("Fixed MDB clean-unmount flag (0x0100).");
            }
            if (mdb.bitmapChecked && mdb.bitmapMismatch) {
                writeBE16(img, kMDBOffset + 34, mdb.actualFreeBks);
                repairLog.push_back("Updated drFreeBks: " + std::to_string(mdb.freeBks) +
                                    " -> " + std::to_string(mdb.actualFreeBks) + ".");
            }
            auto fixBT = [&](size_t off, const char* nm) {
                BTreeHeaderInfo bt = parseBTreeHeader(img, off);
                if (bt.present && bt.nodeKind == 1 && bt.nodeSize == 512u && bt.freeNodes > bt.totalNodes) {
                    writeBE32(img, off + 40, 0);
                    repairLog.push_back(std::string("Clamped ") + nm + " freeNodes to 0.");
                }
            };
            size_t xtOff = static_cast<size_t>(mdb.alBlSt) * 512u +
                           static_cast<size_t>(mdb.xtStartBlk) * mdb.alBlkSiz;
            size_t ctOff = static_cast<size_t>(mdb.alBlSt) * 512u +
                           static_cast<size_t>(mdb.ctStartBlk) * mdb.alBlkSiz;
            fixBT(xtOff, "Extents B-Tree");
            fixBT(ctOff, "Catalog B-Tree");
            if (!repairLog.empty()) {
                writeBE32(img, kMDBOffset + 6, mdb.lsMod + 1u);
            }
        }
        VerifyReport rep = verifyVolume(img, label);
        if (!repairLog.empty()) {
            std::vector<std::string> combined;
            combined.push_back("Repairing \"" + (label.empty() ? mdb.volumeName : label) + "\"...");
            for (const auto& l : repairLog) combined.push_back(l);
            for (const auto& l : rep.logLines) combined.push_back(l);
            rep.logLines = std::move(combined);
        }
        return rep;
    }

    void populateDemoState() {
        volumes_.clear();
        VolumeEntry hd;
        hd.name = "Macintosh HD";
        hd.subtitle = "HFS 40 MB - 7.5.5";
        hd.image = makeSyntheticHFSVolume("Macintosh HD", 48, true, true);
        hd.lastReport = verifyVolume(hd.image, hd.name);
        volumes_.push_back(std::move(hd));

        VolumeEntry rd;
        rd.name = "RAM Disk";
        rd.subtitle = "HFS 8 MB - Volatile";
        rd.isRamDisk = true;
        rd.image = makeSyntheticHFSVolume("RAM Disk", 24, false, false);
        rd.lastReport = verifyVolume(rd.image, rd.name);
        volumes_.push_back(std::move(rd));

        VolumeEntry fl;
        fl.name = "MacPaint 2.0";
        fl.subtitle = "MFS 400K Floppy";
        fl.isFloppy = true;
        fl.image = makeSyntheticMFSVolume("MacPaint 2.0");
        fl.lastReport = verifyVolume(fl.image, fl.name);
        volumes_.push_back(std::move(fl));

        selectedIdx_ = 0;
        progressPct_ = 100;
        auditLog_ = volumes_[0].lastReport.logLines;
        statusLine_ = volumes_[0].lastReport.ok ? "VOLUME OK" : "NEEDS REPAIR";
    }

    const std::vector<VolumeEntry>& volumes() const { return volumes_; }
    size_t selectedIndex() const { return selectedIdx_; }
    int progressPct() const { return progressPct_; }
    const std::vector<std::string>& auditLog() const { return auditLog_; }
    const std::string& statusLine() const { return statusLine_; }

    void verifySelected() {
        if (selectedIdx_ >= volumes_.size()) return;
        auto& v = volumes_[selectedIdx_];
        v.lastReport = verifyVolume(v.image, v.name);
        auditLog_ = v.lastReport.logLines;
        progressPct_ = 100;
        statusLine_ = v.lastReport.ok ? "VOLUME OK" : "NEEDS REPAIR";
    }

    void repairSelected() {
        if (selectedIdx_ >= volumes_.size()) return;
        auto& v = volumes_[selectedIdx_];
        v.lastReport = repairVolume(v.image, v.name);
        auditLog_ = v.lastReport.logLines;
        progressPct_ = 100;
        statusLine_ = v.lastReport.ok ? "REPAIRED OK" : "CHECK FAILED";
    }

    bool handleUIClick(int ux, int uy) {
        // Drive cards row
        if (uy >= 54 && uy < 130) {
            for (size_t i = 0; i < volumes_.size() && i < 3; ++i) {
                int cx = 18 + static_cast<int>(i) * 190;
                if (ux >= cx && ux < cx + 180) {
                    selectedIdx_ = i;
                    auditLog_ = volumes_[i].lastReport.logLines;
                    statusLine_ = volumes_[i].lastReport.ok ? "VOLUME OK" : "NEEDS REPAIR";
                    progressPct_ = 100;
                    return true;
                }
            }
        }
        // Verify / Repair buttons
        if (uy >= 146 && uy < 172) {
            if (ux >= 18 && ux < 118) { verifySelected(); return true; }
            if (ux >= 128 && ux < 228) { repairSelected(); return true; }
        }
        return false;
    }

    void renderUI(std::vector<uint8_t>& outRGBA, int& outW, int& outH) const {
        outW = kWinW;
        outH = kWinH;
        outRGBA.assign(static_cast<size_t>(outW * outH * 4), 255u);
        auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
            if (x < 0 || y < 0 || x >= outW || y >= outH) return;
            size_t o = static_cast<size_t>((y * outW + x) * 4);
            outRGBA[o + 0] = r; outRGBA[o + 1] = g; outRGBA[o + 2] = b; outRGBA[o + 3] = 255;
        };
        auto fillR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            for (int yy = y; yy < y + rh; ++yy)
                for (int xx = x; xx < x + rw; ++xx) put(xx, yy, r, g, b);
        };
        auto frameR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            fillR(x, y, rw, 1, r, g, b);
            fillR(x, y + rh - 1, rw, 1, r, g, b);
            fillR(x, y, 1, rh, r, g, b);
            fillR(x + rw - 1, y, 1, rh, r, g, b);
        };
        auto drawTxt = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b, bool bold = false) {
            int cx = x;
            for (char c : s) {
                const uint8_t* g5 = macpaint_app::detail::glyph5x7(c);
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if ((g5[row] >> (4 - col)) & 1u) {
                            put(cx + col, y + row, r, g, b);
                            if (bold) put(cx + col + 1, y + row, r, g, b);
                        }
                    }
                }
                cx += 6;
            }
        };
        auto drawBtn = [&](int x, int y, int w, int h, const char* lbl,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t tr = 0, uint8_t tg = 0, uint8_t tb = 0) {
            fillR(x + 1, y + 1, w, h, 84, 86, 96);
            fillR(x, y, w, h, br, bg, bb);
            frameR(x, y, w, h, 0, 0, 0);
            int tw = static_cast<int>(std::strlen(lbl)) * 6;
            drawTxt(x + (w - tw) / 2, y + (h - 7) / 2, lbl, tr, tg, tb, true);
        };
        auto drawDriveIcon = [&](int x, int y, bool floppy, bool ramDisk, bool healthy) {
            if (floppy) {
                fillR(x, y, 26, 26, 72, 96, 152);
                frameR(x, y, 26, 26, 0, 0, 0);
                fillR(x + 6, y + 1, 14, 9, 210, 214, 224);
                fillR(x + 14, y + 3, 3, 5, 60, 64, 72);
                fillR(x + 4, y + 14, 18, 10, 248, 248, 244);
            } else if (ramDisk) {
                fillR(x, y + 6, 26, 14, 92, 118, 110);
                frameR(x, y + 6, 26, 14, 0, 0, 0);
                for (int p = 3; p < 24; p += 5) {
                    fillR(x + p, y + 2, 2, 4, 180, 180, 160);
                    fillR(x + p, y + 20, 2, 4, 180, 180, 160);
                }
            } else {
                fillR(x, y + 4, 26, 18, 218, 220, 226);
                frameR(x, y + 4, 26, 18, 0, 0, 0);
                fillR(x + 1, y + 17, 24, 4, 170, 174, 186);
                fillR(x + 18, y + 18, 4, 2, healthy ? 44 : 210, healthy ? 186 : 48, healthy ? 68 : 48);
            }
        };

        // Classic Platinum background
        fillR(0, 0, outW, outH, 226, 228, 234);

        // Menu bar & title bar
        fillR(0, 0, outW, 20, 242, 242, 242);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  OPTIONS  HELP", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        fillR(8, 24, 12, 12, 255, 255, 255);
        frameR(8, 24, 12, 12, 0, 0, 0);
        std::string title = "DISK FIRST AID 7.5.5";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        fillR((outW - tw) / 2, 22, tw, 16, 232, 232, 238);
        drawTxt((outW - tw) / 2 + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // Volume selector cards
        drawTxt(18, 44, "SELECT A VOLUME TO VERIFY OR REPAIR:", 30, 34, 48, true);
        for (size_t i = 0; i < volumes_.size() && i < 3; ++i) {
            const auto& v = volumes_[i];
            int cx = 18 + static_cast<int>(i) * 190;
            int cy = 58;
            bool sel = (i == selectedIdx_);
            fillR(cx, cy, 180, 70, sel ? 228 : 248, sel ? 238 : 248, sel ? 254 : 250);
            frameR(cx, cy, 180, 70, sel ? 34 : 110, sel ? 78 : 114, sel ? 176 : 126);
            if (sel) frameR(cx + 1, cy + 1, 178, 68, 34, 78, 176);
            drawDriveIcon(cx + 10, cy + 12, v.isFloppy, v.isRamDisk, v.lastReport.ok);
            drawTxt(cx + 44, cy + 14, v.name.substr(0, 20), 0, 0, 0, true);
            drawTxt(cx + 44, cy + 28, v.subtitle.substr(0, 21), 72, 76, 90);
            bool ok = v.lastReport.ok;
            fillR(cx + 10, cy + 48, 160, 15, ok ? 218 : 254, ok ? 244 : 220, ok ? 222 : 218);
            drawTxt(cx + 18, cy + 52, ok ? "STATUS: OK" : "NEEDS REPAIR", ok ? 22 : 172, ok ? 108 : 26, ok ? 40 : 26, true);
        }

        // Action buttons + progress bar
        drawBtn(18, 146, 100, 26, "VERIFY", 42, 86, 182, 255, 255, 255);
        drawBtn(128, 146, 100, 26, "REPAIR", 196, 78, 42, 255, 255, 255);

        drawTxt(250, 145, "PROGRESS:", 40, 44, 58, true);
        int bx = 250, by = 158, bw = 220, bh = 14;
        fillR(bx, by, bw, bh, 255, 255, 255);
        frameR(bx, by, bw, bh, 0, 0, 0);
        int fw = (bw - 2) * std::clamp(progressPct_, 0, 100) / 100;
        for (int x = 0; x < fw; ++x) {
            bool stripe = ((x / 8) % 2) == 0;
            fillR(bx + 1 + x, by + 1, 1, bh - 2, stripe ? 52 : 96, stripe ? 108 : 148, stripe ? 202 : 230);
        }
        bool okStatus = (selectedIdx_ < volumes_.size() && volumes_[selectedIdx_].lastReport.ok);
        fillR(480, 149, 102, 22, okStatus ? 218 : 254, okStatus ? 244 : 220, okStatus ? 222 : 218);
        frameR(480, 149, 102, 22, 60, 68, 78);
        drawTxt(488, 157, statusLine_.substr(0, 14), okStatus ? 22 : 172, okStatus ? 108 : 26, okStatus ? 40 : 26, true);

        // Audit Log Panel
        int lx = 18, ly = 186, lw = outW - 36, lh = outH - ly - 16;
        fillR(lx, ly, lw, lh, 255, 255, 255);
        frameR(lx, ly, lw, lh, 0, 0, 0);
        fillR(lx + 1, ly + 1, lw - 2, 20, 214, 218, 228);
        fillR(lx + 1, ly + 21, lw - 2, 1, 0, 0, 0);
        drawTxt(lx + 10, ly + 7, "VERIFICATION AND REPAIR LOG", 0, 0, 0, true);

        int ry = ly + 30;
        for (size_t i = 0; i < auditLog_.size() && ry + 12 < ly + lh - 22; ++i) {
            const std::string& line = auditLog_[i];
            bool bad = (line.find("PROBLEM") != std::string::npos || line.find("MISMATCH") != std::string::npos);
            bool good = (line.find("OK") != std::string::npos || line.find("Fixed") != std::string::npos);
            drawTxt(lx + 12, ry, line.substr(0, 86), bad ? 176 : (good ? 26 : 30), bad ? 24 : (good ? 112 : 34), bad ? 24 : (good ? 40 : 48));
            ry += 16;
        }

        if (selectedIdx_ < volumes_.size()) {
            const auto& m = volumes_[selectedIdx_].lastReport.mdb;
            char summary[128];
            std::snprintf(summary, sizeof(summary), "SIG: 0x%04X  BLOCKS: %u  FREE: %u  CNID: %u",
                          m.sigWord, m.nmAlBlks, m.freeBks, m.nxtCNID);
            fillR(lx + 1, ly + lh - 22, lw - 2, 21, 236, 240, 248);
            fillR(lx + 1, ly + lh - 22, lw - 2, 1, 140, 150, 170);
            drawTxt(lx + 12, ly + lh - 14, summary, 42, 54, 86, true);
        }
    }

    bool exportUIScreenshotPNG(const std::string& path) const {
        std::vector<uint8_t> rgba;
        int uw = 0, uh = 0;
        renderUI(rgba, uw, uh);
        std::vector<uint8_t> rgb(static_cast<size_t>(uw * uh * 3));
        for (int i = 0; i < uw * uh; ++i) {
            rgb[static_cast<size_t>(i * 3 + 0)] = rgba[static_cast<size_t>(i * 4 + 0)];
            rgb[static_cast<size_t>(i * 3 + 1)] = rgba[static_cast<size_t>(i * 4 + 1)];
            rgb[static_cast<size_t>(i * 3 + 2)] = rgba[static_cast<size_t>(i * 4 + 2)];
        }
        return macpaint_app::detail::writePngRGB(path, rgb.data(), uw, uh);
    }

private:
    std::vector<VolumeEntry> volumes_;
    size_t selectedIdx_ = 0;
    int progressPct_ = 0;
    std::string statusLine_ = "READY";
    std::vector<std::string> auditLog_;
};

} // namespace disk_first_aid_app
