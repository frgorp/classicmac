#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace system_profiler_app {

enum class ProfilerTab : int {
    Overview = 0,
    Memory = 1,
    Volumes = 2,
    Extensions = 3
};

struct InfoRow {
    std::string label;
    std::string value;
};

struct VolumeStat {
    std::string name;
    std::string format;
    uint32_t totalMB = 0;
    uint32_t usedMB = 0;
    std::string status;
};

struct ExtensionEntry {
    std::string name;
    std::string version;
    std::string kind;
    bool enabled = true;
};

class SystemProfilerEngine {
public:
    static constexpr int kWinW = 600;
    static constexpr int kWinH = 420;

    SystemProfilerEngine() = default;

    ProfilerTab activeTab() const { return tab_; }
    void setTab(ProfilerTab t) { tab_ = t; statusToast_.clear(); }
    const std::string& statusToast() const { return statusToast_; }
    bool lastReportCopied() const { return copied_; }

    const std::vector<InfoRow>& overviewRows() const { return overview_; }
    const std::vector<InfoRow>& memoryRows() const { return memoryRows_; }
    const std::vector<VolumeStat>& volumes() const { return volumes_; }
    const std::vector<ExtensionEntry>& extensions() const { return extensions_; }

    void setOverviewRow(const std::string& label, const std::string& value) {
        for (auto& r : overview_) {
            if (r.label == label) { r.value = value; return; }
        }
        overview_.push_back({label, value});
    }

    void populateDemoState() {
        overview_ = {
            {"MACHINE", "POWER MACINTOSH 7500/100"},
            {"PROCESSOR", "POWERPC 601 / 68LC040"},
            {"SYSTEM SOFTWARE", "MAC OS 7.5.5 (BUILD 755)"},
            {"ROM VERSION", "0x067C (NEWWORLD/CLASSIC)"},
            {"QUICKDRAW", "COLOR QUICKDRAW 2.5"},
            {"QUICKTIME", "2.5 (COMPONENTS ACTIVE)"},
            {"APPLESCRIPT", "OSA 1.1.0 (ASCR)"},
            {"NETWORKING", "OPEN TRANSPORT 1.1.2"},
            {"DISPLAY", "1024X684 - 8BPP / 32BPP"},
            {"KEYBOARD", "APPLE EXTENDED II (U.S.)"}
        };

        totalRamKB_ = 32768;
        systemHeapKB_ = 4608;
        appHeapKB_ = 8192;
        largestFreeKB_ = 19968;
        virtualMemOn_ = false;
        memoryRows_ = {
            {"BUILT-IN MEMORY", "32 MB (32768 KB)"},
            {"SYSTEM SOFTWARE", "4.5 MB (4608 KB)"},
            {"OPEN APPLICATIONS", "8.0 MB (8192 KB)"},
            {"LARGEST UNUSED BLOCK", "19.5 MB (19968 KB)"},
            {"VIRTUAL MEMORY", "OFF (32-BIT ADDRESSING)"},
            {"DISK CACHE", "512 KB"}
        };

        volumes_ = {
            {"MACINTOSH HD", "HFS (0x4244)", 500, 184, "OK"},
            {"RAM DISK", "HFS (0x4244)", 8, 2, "OK"},
            {"MACPAINT 2.0", "MFS (0xD2D7)", 1, 1, "READ-ONLY"},
            {"HOST SHARED", "VFS BRIDGE", 2048, 640, "MOUNTED"}
        };

        extensions_ = {
            {"APPLESCRIPT", "1.1.0", "EXT", true},
            {"APPEARANCE", "1.0.2", "EXT", true},
            {"OPEN TRANSPORT", "1.1.2", "EXT", true},
            {"QUICKTIME", "2.5.0", "EXT", true},
            {"SOUND MANAGER", "3.2.1", "EXT", true},
            {"COLOR PICKER", "2.0.1", "EXT", true},
            {"DRAG & DROP", "1.1.0", "EXT", true},
            {"KEYBOARD", "7.5.5", "CP", true},
            {"FILE SHARING", "7.5.5", "CP", true},
            {"ENERGY SAVER", "2.0.0", "CP", false}
        };

        tab_ = ProfilerTab::Overview;
        copied_ = false;
        statusToast_ = "READY";
    }

    std::string formatTextReport() const {
        std::ostringstream oss;
        oss << "=== ClassicMac System Profiler Report ===\n";
        oss << "\n[System Overview]\n";
        for (const auto& r : overview_) oss << r.label << ": " << r.value << "\n";
        oss << "\n[Memory]\n";
        for (const auto& r : memoryRows_) oss << r.label << ": " << r.value << "\n";
        oss << "\n[Volumes]\n";
        for (const auto& v : volumes_) {
            oss << v.name << " (" << v.format << "): " << v.usedMB << "/" << v.totalMB
                << " MB [" << v.status << "]\n";
        }
        oss << "\n[Extensions]\n";
        for (const auto& e : extensions_) {
            oss << e.name << " v" << e.version << " (" << e.kind << ") - "
                << (e.enabled ? "ACTIVE" : "DISABLED") << "\n";
        }
        return oss.str();
    }

    bool exportTextReport(const std::string& path) const {
        std::ofstream ofs(path, std::ios::binary);
        if (!ofs) return false;
        std::string txt = formatTextReport();
        ofs.write(txt.data(), static_cast<std::streamsize>(txt.size()));
        return ofs.good();
    }

    void markCopied() {
        copied_ = true;
        statusToast_ = "REPORT COPIED";
    }

    bool handleUIClick(int ux, int uy) {
        // 4 tabs across y = 46..72
        if (uy >= 46 && uy < 72) {
            for (int i = 0; i < 4; ++i) {
                int tx = 14 + i * 143;
                if (ux >= tx && ux < tx + 139) {
                    tab_ = static_cast<ProfilerTab>(i);
                    statusToast_ = "TAB " + std::to_string(i + 1) + "/4";
                    return true;
                }
            }
        }
        // Bottom action buttons
        if (uy >= 378 && uy < 406) {
            if (ux >= 14 && ux < 134) {
                markCopied();
                return true;
            }
            if (ux >= 146 && ux < 266) {
                bool ok = exportTextReport("system_profile.txt");
                statusToast_ = ok ? "SAVED .TXT" : "EXPORT FAILED";
                return true;
            }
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
                char uc = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : c;
                const uint8_t* g5 = macpaint_app::detail::glyph5x7(uc);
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

        // Platinum background
        fillR(0, 0, outW, outH, 224, 226, 234);

        // Menu bar & title bar
        fillR(0, 0, outW, 20, 242, 242, 242);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  VIEW  HELP", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        fillR(8, 24, 12, 12, 255, 255, 255);
        frameR(8, 24, 12, 12, 0, 0, 0);
        std::string title = "APPLE SYSTEM PROFILER 7.5.5";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        fillR((outW - tw) / 2, 22, tw, 16, 232, 232, 238);
        drawTxt((outW - tw) / 2 + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // 4 Classic folder-style tabs
        static const char* kTabs[4] = {"SYSTEM OVERVIEW", "MEMORY", "VOLUMES", "EXTENSIONS"};
        for (int i = 0; i < 4; ++i) {
            int tx = 14 + i * 143;
            bool act = (static_cast<int>(tab_) == i);
            fillR(tx, act ? 46 : 50, 139, act ? 27 : 22, act ? 255 : 208, act ? 255 : 210, act ? 255 : 220);
            frameR(tx, act ? 46 : 50, 139, act ? 27 : 22, 0, 0, 0);
            if (act) fillR(tx + 1, 72, 137, 2, 255, 255, 255);
            int lw = static_cast<int>(std::strlen(kTabs[i])) * 6;
            drawTxt(tx + (139 - lw) / 2, act ? 56 : 58, kTabs[i], act ? 20 : 58, act ? 56 : 62, act ? 148 : 74, act);
        }

        // Main content card
        int px = 14, py = 72, pw = outW - 28, ph = 296;
        fillR(px, py, pw, ph, 255, 255, 255);
        frameR(px, py, pw, ph, 0, 0, 0);

        // Classic mini-Mac header banner inside card
        fillR(px + 1, py + 1, pw - 2, 34, 234, 240, 252);
        fillR(px + 1, py + 35, pw - 2, 1, 140, 152, 178);
        // Compact Mac icon
        fillR(px + 12, py + 6, 22, 24, 220, 222, 230);
        frameR(px + 12, py + 6, 22, 24, 0, 0, 0);
        fillR(px + 15, py + 9, 16, 11, 56, 110, 186);
        fillR(px + 22, py + 23, 8, 2, 60, 64, 72);
        drawTxt(px + 44, py + 9, "CLASSICMAC DIAGNOSTIC SNAPSHOT", 18, 44, 116, true);
        drawTxt(px + 44, py + 21, "MAC OS 7.5.5 COMPATIBILITY PROFILE", 72, 78, 96);

        int ry = py + 44;
        if (tab_ == ProfilerTab::Overview) {
            for (size_t i = 0; i < overview_.size() && ry + 18 < py + ph - 4; ++i) {
                if (i % 2 == 1) fillR(px + 8, ry - 3, pw - 16, 20, 244, 246, 252);
                drawTxt(px + 16, ry + 3, overview_[i].label.substr(0, 20), 42, 52, 80, true);
                drawTxt(px + 210, ry + 3, overview_[i].value.substr(0, 56), 16, 20, 30);
                ry += 22;
            }
        } else if (tab_ == ProfilerTab::Memory) {
            // Segmented memory bar
            int bx = px + 16, by = ry + 4, bw = pw - 32, bh = 28;
            fillR(bx, by, bw, bh, 232, 236, 244);
            frameR(bx, by, bw, bh, 0, 0, 0);
            uint32_t tot = std::max<uint32_t>(1, totalRamKB_);
            int wSys = static_cast<int>(static_cast<uint64_t>(bw - 2) * systemHeapKB_ / tot);
            int wApp = static_cast<int>(static_cast<uint64_t>(bw - 2) * appHeapKB_ / tot);
            fillR(bx + 1, by + 1, wSys, bh - 2, 54, 102, 198);
            fillR(bx + 1 + wSys, by + 1, wApp, bh - 2, 58, 162, 92);
            drawTxt(bx + 8, by + bh + 6, "BLUE: SYSTEM   GREEN: APPS   GRAY: FREE", 60, 66, 82);
            ry += 56;
            for (size_t i = 0; i < memoryRows_.size() && ry + 18 < py + ph - 4; ++i) {
                if (i % 2 == 1) fillR(px + 8, ry - 3, pw - 16, 20, 244, 246, 252);
                drawTxt(px + 16, ry + 3, memoryRows_[i].label, 42, 52, 80, true);
                drawTxt(px + 224, ry + 3, memoryRows_[i].value, 16, 20, 30);
                ry += 24;
            }
        } else if (tab_ == ProfilerTab::Volumes) {
            drawTxt(px + 16, ry, "VOLUME", 42, 52, 80, true);
            drawTxt(px + 112, ry, "FORMAT", 42, 52, 80, true);
            drawTxt(px + 206, ry, "USAGE", 42, 52, 80, true);
            drawTxt(px + 480, ry, "STATUS", 42, 52, 80, true);
            ry += 16;
            fillR(px + 12, ry, pw - 24, 1, 160, 166, 184);
            ry += 10;
            for (size_t i = 0; i < volumes_.size(); ++i) {
                const auto& v = volumes_[i];
                drawTxt(px + 16, ry + 4, v.name.substr(0, 14), 0, 0, 0, true);
                drawTxt(px + 112, ry + 4, v.format.substr(0, 12), 68, 72, 88);
                int bx = px + 206, bw = 180, bh = 14;
                fillR(bx, ry + 1, bw, bh, 232, 236, 244);
                frameR(bx, ry + 1, bw, bh, 0, 0, 0);
                uint32_t tot = std::max<uint32_t>(1, v.totalMB);
                int fw = static_cast<int>(static_cast<uint64_t>(bw - 2) * std::min(v.usedMB, tot) / tot);
                fillR(bx + 1, ry + 2, fw, bh - 2, 54, 118, 198);
                drawTxt(bx + bw + 8, ry + 4, std::to_string(v.usedMB) + "/" + std::to_string(v.totalMB) + "M", 30, 36, 52);
                drawTxt(px + 480, ry + 4, v.status.substr(0, 10), 26, 118, 44, true);
                ry += 44;
            }
        } else {
            drawTxt(px + 16, ry, "NAME", 42, 52, 80, true);
            drawTxt(px + 144, ry, "VER", 42, 52, 80, true);
            drawTxt(px + 206, ry, "TYPE", 42, 52, 80, true);
            drawTxt(px + 258, ry, "STATE", 42, 52, 80, true);
            ry += 14;
            fillR(px + 12, ry, pw - 24, 1, 160, 166, 184);
            ry += 8;
            for (size_t i = 0; i < extensions_.size() && ry + 16 < py + ph - 4; ++i) {
                const auto& e = extensions_[i];
                if (i % 2 == 1) fillR(px + 8, ry - 2, pw - 16, 18, 244, 246, 252);
                drawTxt(px + 16, ry + 3, e.name.substr(0, 19), 0, 0, 0, true);
                drawTxt(px + 144, ry + 3, e.version, 50, 56, 72);
                drawTxt(px + 206, ry + 3, e.kind, 60, 66, 90);
                fillR(px + 258, ry + 1, 74, 13, e.enabled ? 218 : 252, e.enabled ? 244 : 222, e.enabled ? 222 : 218);
                drawTxt(px + 266, ry + 4, e.enabled ? "ACTIVE" : "OFF", e.enabled ? 24 : 168, e.enabled ? 110 : 32, e.enabled ? 40 : 32, true);
                ry += 21;
            }
        }

        // Bottom toolbar
        drawBtn(14, 378, 120, 28, "COPY REPORT", 42, 86, 182, 255, 255, 255);
        drawBtn(146, 378, 120, 28, "EXPORT .TXT", 238, 240, 246);
        if (!statusToast_.empty()) {
            fillR(430, 381, 156, 22, copied_ ? 218 : 238, copied_ ? 244 : 240, copied_ ? 222 : 246);
            frameR(430, 381, 156, 22, 80, 90, 108);
            drawTxt(440, 389, statusToast_.substr(0, 22), copied_ ? 22 : 40, copied_ ? 108 : 48, copied_ ? 40 : 68, true);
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
    ProfilerTab tab_ = ProfilerTab::Overview;
    std::vector<InfoRow> overview_;
    std::vector<InfoRow> memoryRows_;
    std::vector<VolumeStat> volumes_;
    std::vector<ExtensionEntry> extensions_;
    uint32_t totalRamKB_ = 32768;
    uint32_t systemHeapKB_ = 4608;
    uint32_t appHeapKB_ = 8192;
    uint32_t largestFreeKB_ = 19968;
    bool virtualMemOn_ = false;
    bool copied_ = false;
    std::string statusToast_;
};

} // namespace system_profiler_app
