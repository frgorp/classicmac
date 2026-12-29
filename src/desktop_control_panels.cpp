#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <queue>

namespace mac {
using namespace desk_internal;

// --- lines 5065..5181 ---
void MacDesktop::seedDefaultExtensions() {
    extensions_.clear();
    extensions_.reserve(19);
    auto addExt = [&](const char* id, const char* name, const char* cat, const char* desc, bool base, int iconKind) {
        SystemExtensionInfo info;
        info.id = id;
        info.name = name;
        info.category = cat;
        info.description = desc;
        info.enabled = true;
        info.baseSet = base;
        info.iconKind = iconKind;
        extensions_.push_back(std::move(info));
    };

    // 10 Authentic Mac OS 7.5.5 System Extensions (marched during Startup Extension Icon Parade)
    addExt("color_qd",      "Color QuickDraw 32-Bit", "System Extension", "32-bit Color QuickDraw graphics engine", true,  0);
    addExt("sound_mgr",     "Sound Manager 3.2",      "System Extension", "Digital audio & classic alert sound synth", true, 1);
    addExt("control_strip", "Control Strip",          "System Extension", "Bottom-left floating quick-control bar", true,  2);
    addExt("windowshade",   "WindowShade 1.3",        "System Extension", "Double-click title bar to roll up windows", true, 3);
    addExt("appletalk",     "AppleTalk Network",      "System Extension", "LocalTalk & Chooser printer networking", true,  4);
    addExt("quicktime",     "QuickTime 2.5",          "System Extension", "Video, PICT & multimedia acceleration", false, 5);
    addExt("opentransport", "Open Transport TCP/IP",  "System Extension", "TCP/IP & HTTPS networking for MacWeb", false, 6);
    addExt("macweb_js",     "QuickJS Web Engine",     "System Extension", "JavaScript & CSS layout for MacWeb 7.5", false, 7);
    addExt("ppc_cfm",       "PowerPC CFM Enabler",    "System Extension", "Code Fragment Manager for PowerPC apps", true,  8);
    addExt("host_bridge",   "Host Shared Volumes",    "System Extension", "Persistent host folder volume bridge", false, 9);

    // 9 Modular Mac OS 7.5.5 Control Strip Modules (Slot 0..3 preserve legacy quick-click coordinates!)
    addExt("csm_depth",     "Monitor Depth Module",   "Control Strip Module", "Switch Color / Black & White depth", true,  0);
    addExt("csm_sound",     "Sound Volume Module",    "Control Strip Module", "Alert volume, mute & test sound popup", true, 1);
    addExt("csm_sticky",    "Stickies Module",        "Control Strip Module", "Open Stickies or create colored notes", true, 2);
    addExt("csm_web",       "MacWeb Module",          "Control Strip Module", "Launch MacWeb 7.5 (OS, PowerPC, or 68k)", true, 7);
    addExt("csm_res",       "Resolution Module",      "Control Strip Module", "Dynamic desktop resolution & Immersive Mode", true, 3);
    addExt("csm_appletalk", "AppleTalk Module",       "Control Strip Module", "Toggle AppleTalk Active/Inactive & Chooser", false, 4);
    addExt("csm_cpu",       "CPU Speed Module",       "Control Strip Module", "Toggle 68k Turbo Speed vs Classic 16 MHz", false, 8);
    addExt("csm_arch",      "Architecture Module",    "Control Strip Module", "Select Auto / PowerPC / 68k preference", false, 8);
    addExt("csm_ext",       "Extensions Module",      "Control Strip Module", "Open Extensions Manager & quick presets", true, 9);
}

bool MacDesktop::isExtensionEnabled(const std::string& id) const {
    for (const auto& ext : extensions_) {
        if (ext.id == id) return ext.enabled;
    }
    return false;
}

void MacDesktop::setExtensionEnabled(const std::string& id, bool enabled) {
    for (auto& ext : extensions_) {
        if (ext.id == id) {
            ext.enabled = enabled;
            if (id == "appletalk") {
                appleTalkActive_ = enabled;
            }
            openStripModuleIdx_ = -1;
            hoverStripPopupItem_ = -1;
            int visCount = static_cast<int>(visibleControlStripModuleIds().size());
            if (controlStripScrollOff_ >= visCount) {
                controlStripScrollOff_ = std::max(0, visCount - 1);
            }
            dirty_ = true;
            return;
        }
    }
}

std::string MacDesktop::serializeDisabledExtensions() const {
    std::string out;
    for (const auto& ext : extensions_) {
        if (!ext.enabled) {
            if (!out.empty()) out += ",";
            out += ext.id;
        }
    }
    return out;
}

void MacDesktop::applyDisabledExtensions(const std::string& csv) {
    if (extensions_.empty()) seedDefaultExtensions();
    std::unordered_set<std::string> disabledSet;
    size_t pos = 0;
    while (pos < csv.size()) {
        size_t comma = csv.find(',', pos);
        std::string tok = (comma == std::string::npos) ? csv.substr(pos) : csv.substr(pos, comma - pos);
        size_t s = 0;
        while (s < tok.size() && std::isspace(static_cast<unsigned char>(tok[s]))) s++;
        size_t e = tok.size();
        while (e > s && std::isspace(static_cast<unsigned char>(tok[e - 1]))) e--;
        tok = tok.substr(s, e - s);
        if (!tok.empty()) disabledSet.insert(tok);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    for (auto& ext : extensions_) {
        ext.enabled = (disabledSet.count(ext.id) == 0);
    }
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    controlStripScrollOff_ = 0;
    dirty_ = true;
}

void MacDesktop::applyExtensionPreset(int preset) {
    if (extensions_.empty()) seedDefaultExtensions();
    for (auto& ext : extensions_) {
        if (preset == 0) ext.enabled = true;             // Mac OS 7.5.5 All
        else if (preset == 1) ext.enabled = ext.baseSet; // Base Set
        else ext.enabled = false;                        // All Off
    }
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    controlStripScrollOff_ = 0;
    if (preset == 0) showToast("Extensions Preset: Mac OS 7.5.5 All enabled.");
    else if (preset == 1) showToast("Extensions Preset: Mac OS 7.5.5 Base Set enabled.");
    else showToast("Extensions Preset: All Extensions Off.");
    dirty_ = true;
}


// --- lines 5496..5614 ---
void MacDesktop::renderExtensionsManager(const DeskWindow& w) {
    int width = w.rect.width() - 16; // Inset for vertical scrollbar
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {244, 245, 250});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header band with title & live enabled count
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 50, static_cast<int16_t>(width)}, {226, 230, 242});
    else qd_.fillRect({0, 0, 50, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 50); qd_.lineTo(static_cast<int16_t>(width), 50);

    int enabledCount = 0;
    for (const auto& ext : extensions_) {
        if (ext.enabled) enabledCount++;
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(10, 17, "Extensions Manager");
    qd_.state().txFont = FONT_GENEVA;
    char countBuf[48];
    std::snprintf(countBuf, sizeof(countBuf), "%d of %d enabled", enabledCount, static_cast<int>(extensions_.size()));
    int cw = BitmapFonts::stringWidth(FONT_GENEVA, countBuf);
    qd_.drawStringAt(static_cast<int16_t>(std::max(150, width - cw - 10)), 16, countBuf);

    // Preset action buttons row (y = 24..44)
    auto drawPresetBtn = [&](int x0, int x1, const char* lbl) {
        MacRect br = {24, static_cast<int16_t>(x0), 44, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, {246, 246, 252});
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(br, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(br, lbl);
    };
    drawPresetBtn(10,  136, "Mac OS 7.5.5 All");
    drawPresetBtn(142, 218, "Base Set");
    drawPresetBtn(224, 290, "All Off");
    drawPresetBtn(298, 380, "Restart...");

    // Column header bar (y = 50..66)
    if (qd_.colorMode()) qd_.fillRectRGB({51, 0, 66, static_cast<int16_t>(width)}, {236, 238, 246});
    else qd_.fillRect({51, 0, 66, static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, 66); qd_.lineTo(static_cast<int16_t>(width), 66);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(8, 61, "On");
    qd_.drawStringAt(34, 61, "Extension / Control Strip Module");
    qd_.drawStringAt(static_cast<int16_t>(std::max(220, width - 118)), 61, "Category");

    // Scrollable checkbox list (y = 67 .. height - 24)
    int listTop = 67;
    int listBot = std::max(listTop + 18, height - 24);
    MacRect listR = {static_cast<int16_t>(listTop), 0, static_cast<int16_t>(listBot), static_cast<int16_t>(width)};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);

    MacRect prevClip = qd_.state().clipRect;
    MacRect listGlobalClip = {
        static_cast<int16_t>(std::max<int>(prevClip.top, w.rect.top + listTop)),
        prevClip.left,
        static_cast<int16_t>(std::min<int>(prevClip.bottom, w.rect.top + listBot)),
        prevClip.right
    };
    qd_.setClipRect(listGlobalClip);

    for (size_t i = 0; i < extensions_.size(); ++i) {
        int ry = listTop + static_cast<int>(i) * 18 - w.scrollY;
        if (ry + 18 < listTop || ry > listBot) continue;

        const auto& ext = extensions_[i];
        bool sel = (static_cast<int>(i) == extMgrSelected_);
        MacRect rowR = {static_cast<int16_t>(ry), 0, static_cast<int16_t>(ry + 18), static_cast<int16_t>(width)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, {51, 102, 204});
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        } else if ((i & 1) == 1 && qd_.colorMode()) {
            qd_.fillRectRGB(rowR, {246, 248, 254});
        }

        // Checkbox at x = 8..20, y = ry + 3..ry + 15
        MacRect cb = {static_cast<int16_t>(ry + 3), 8, static_cast<int16_t>(ry + 15), 20};
        qd_.fillRect(cb, QuickDraw::PAT_WHITE);
        qd_.frameRect(cb);
        if (ext.enabled) {
            qd_.moveTo(10, static_cast<int16_t>(ry + 5)); qd_.lineTo(18, static_cast<int16_t>(ry + 13));
            qd_.moveTo(18, static_cast<int16_t>(ry + 5)); qd_.lineTo(10, static_cast<int16_t>(ry + 13));
        }

        // Category pill color dot
        MacRect dot = {static_cast<int16_t>(ry + 5), 24, static_cast<int16_t>(ry + 13), 30};
        bool isCsm = (ext.category == "Control Strip Module");
        if (qd_.colorMode()) {
            qd_.fillRectRGB(dot, isCsm ? RGBColor{68, 152, 92} : RGBColor{72, 118, 204});
        } else {
            qd_.fillRect(dot, isCsm ? QuickDraw::PAT_GRAY : QuickDraw::PAT_BLACK);
        }
        qd_.frameRect(dot);

        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawStringAt(34, static_cast<int16_t>(ry + 13), ext.name);
        qd_.drawStringAt(static_cast<int16_t>(std::max(220, width - 118)), static_cast<int16_t>(ry + 13),
                         isCsm ? "Control Strip" : "Extension");
        qd_.state().txMode = srcOr;
    }

    qd_.setClipRect(prevClip);

    // Bottom info / description bar
    MacRect botR = {static_cast<int16_t>(listBot), 0, static_cast<int16_t>(height), static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(botR, {232, 234, 244});
    else qd_.fillRect(botR, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, static_cast<int16_t>(listBot)); qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(listBot));
    qd_.state().txFont = FONT_GENEVA;
    std::string desc = "Hold Shift during startup for Extensions Off.";
    if (extMgrSelected_ >= 0 && extMgrSelected_ < static_cast<int>(extensions_.size())) {
        desc = extensions_[static_cast<size_t>(extMgrSelected_)].description;
    }
    qd_.drawStringAt(8, static_cast<int16_t>(height - 8), desc);
}


// --- lines 5705..6085 ---
void MacDesktop::renderControlPanel(const DeskWindow& w) {
    int width = w.rect.width();
    qd_.penNormal();

    // Classic Mac OS 7.5.5 5-Tab Control Panels bar (General | Monitors & Sound | Memory | Views | Date & Time)
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 22, static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, 22, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 22); qd_.lineTo(static_cast<int16_t>(width), 22);

    struct TabDef { int x0, x1; const char* label; };
    static const TabDef kTabs[5] = {
        {6,   96,  "General"},
        {100, 216, "Monitors & Sound"},
        {220, 294, "Memory"},
        {298, 362, "Views"},
        {366, 440, "Date & Time"}
    };
    for (int t = 0; t < 5; ++t) {
        MacRect tr = {3, static_cast<int16_t>(kTabs[t].x0), 21, static_cast<int16_t>(kTabs[t].x1)};
        bool sel = (controlPanelTab_ == t);
        if (qd_.colorMode()) {
            qd_.fillRectRGB(tr, sel ? RGBColor{255, 255, 255} : RGBColor{212, 214, 228});
        } else {
            qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, kTabs[t].label);
        qd_.state().txMode = srcOr;
    }

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            MacRect dot = {static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                           static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)};
            if (qd_.colorMode()) qd_.fillOval(dot, QuickDraw::PAT_BLACK);
            else qd_.fillOval(dot, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    if (controlPanelTab_ == 0) {
        // Tab 0: General Controls (16 Classic System 7.5.5 Presets + Live 8x8 Pattern Editor!)
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 36, "Desktop Pattern Presets:");
        qd_.drawButton({24, 212, 41, 318}, "PC Exchange...", false);
        qd_.drawButton({24, 326, 41, static_cast<int16_t>(std::min(width - 10, 434))}, "AppleTalk...", false);
        for (int i = 0; i < 16; ++i) {
            int col = i % 8;
            int row = i / 8;
            MacRect r = {static_cast<int16_t>(42 + row * 26), static_cast<int16_t>(14 + col * 36),
                         static_cast<int16_t>(62 + row * 26), static_cast<int16_t>(44 + col * 36)};
            if (qd_.colorMode()) {
                RGBColor fg, bg;
                desktopPatternColors(i, fg, bg);
                qd_.fillPatternColor(r, QuickDraw::pattern(i), fg, bg);
            } else {
                qd_.fillRect(r, QuickDraw::pattern(i));
            }
            qd_.frameRect(r);
            if (!useCustomDesktopPattern_ && !useDesktopPatternPreset_ && i == deskPatternIdx_) {
                qd_.frameRect({static_cast<int16_t>(r.top - 2), static_cast<int16_t>(r.left - 2),
                               static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)});
            }
        }

        // Live 8x8 Desktop Pattern Editor (authentic Mac OS 7.5.5 pixel grid + preview + FG/BG colors!)
        qd_.moveTo(10, 96); qd_.lineTo(static_cast<int16_t>(width - 12), 96);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 110, "Edit 8x8:");
        qd_.drawStringAt(110, 110, "Preview:");
        qd_.drawStringAt(196, 110, "Pattern Colors:");

        RGBColor patFg = customPatternPaletteColor(customPatternFgIdx_);
        RGBColor patBg = customPatternPaletteColor(customPatternBgIdx_);

        // 8x8 clickable/draggable magnified pixel grid at (14, 116) size 80x80 (10x10 cells)
        MacRect gridFrame = {115, 13, 197, 95};
        qd_.frameRect(gridFrame);
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                bool bit = (customDesktopPattern_[static_cast<size_t>(r)] & (0x80u >> c)) != 0;
                MacRect cell = {static_cast<int16_t>(116 + r * 10), static_cast<int16_t>(14 + c * 10),
                                static_cast<int16_t>(126 + r * 10), static_cast<int16_t>(24 + c * 10)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(cell, bit ? patFg : patBg);
                    qd_.setForeColor({170, 174, 188});
                    qd_.frameRect(cell);
                    qd_.setForeColor({0, 0, 0});
                } else {
                    qd_.fillRect(cell, bit ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
                    qd_.frameRect(cell);
                }
            }
        }

        // Live tiled desktop preview swatch (110..182, 116..176) + Invert / Clear mini buttons
        MacRect prevR = {116, 110, 176, 182};
        if (qd_.colorMode()) qd_.fillPatternColor(prevR, customDesktopPattern_, patFg, patBg);
        else qd_.fillRect(prevR, customDesktopPattern_);
        qd_.frameRect(prevR);
        if (useCustomDesktopPattern_) {
            qd_.frameRect({114, 108, 178, 184});
        }
        auto drawMiniBtn = [&](int x0, int y0, int x1, int y1, const char* lbl) {
            MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                          static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, {244, 244, 250});
            else qd_.fillRect(br, QuickDraw::PAT_WHITE);
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.drawCenteredString(br, lbl);
        };
        drawMiniBtn(110, 180, 145, 196, "Inv");
        drawMiniBtn(147, 180, 182, 196, "Clr");

        // FG & BG 8-color swatches (x = 196..312)
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(196, 128, "FG:");
        for (int i = 0; i < 8; ++i) {
            MacRect sw = {118, static_cast<int16_t>(216 + i * 12), 130, static_cast<int16_t>(227 + i * 12)};
            if (qd_.colorMode()) qd_.fillRectRGB(sw, customPatternPaletteColor(i));
            else qd_.fillRect(sw, (i == customPatternFgIdx_) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(sw);
            if (i == customPatternFgIdx_) {
                qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                               static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
            }
        }
        qd_.drawStringAt(196, 148, "BG:");
        for (int i = 0; i < 8; ++i) {
            MacRect sw = {138, static_cast<int16_t>(216 + i * 12), 150, static_cast<int16_t>(227 + i * 12)};
            if (qd_.colorMode()) qd_.fillRectRGB(sw, customPatternPaletteColor(i));
            else qd_.fillRect(sw, (i == customPatternBgIdx_) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(sw);
            if (i == customPatternBgIdx_) {
                qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                               static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
            }
        }
        qd_.state().txFont = FONT_MONACO;
        qd_.drawStringAt(196, 170, customDesktopPatternHex());
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(196, 188, isUsingWallpaper() ? ("Picture: " + [&]() -> std::string {
                                     std::string wl = toLowerCopy(wallpaper_);
                                     for (int i = 1; i < wallpaperPresetCount(); ++i) {
                                         if (wl == wallpaperPresetIdAt(i)) return wallpaperPresetNameAt(i);
                                     }
                                     return "Custom";
                                 }())
                                 : (useDesktopPatternPreset_ ? ("Preset: " + desktopPatternPresetName())
                                 : (useCustomDesktopPattern_ ? "Active: Custom 8x8" : ("Preset #" + std::to_string(deskPatternIdx_ + 1)))));
        qd_.drawButton({44, 326, 66, static_cast<int16_t>(std::min(width - 10, 434))}, "Apple Menu...", false);
        qd_.drawButton({70, 326, 92, static_cast<int16_t>(std::min(width - 10, 434))}, "Easy Access...", false);
        qd_.drawButton({98, 326, 120, static_cast<int16_t>(std::min(width - 10, 434))}, "WindowShade...", false);
        qd_.drawButton({130, 326, 152, static_cast<int16_t>(std::min(width - 10, 434))}, "Patterns...", false);
        qd_.drawButton({158, 326, 180, static_cast<int16_t>(std::min(width - 10, 434))}, "Speech...", false);
        qd_.drawButton({183, 326, 200, 378}, "Modem...", false);
        qd_.drawButton({183, 382, 200, static_cast<int16_t>(std::min(width - 10, 434))}, "Text...", false);

        qd_.moveTo(10, 204); qd_.lineTo(static_cast<int16_t>(width - 12), 204);
        qd_.drawCheckbox(14, 212, "Color Macintosh", qd_.colorMode());
        qd_.drawCheckbox(156, 212, "HiRes 1024x684", qd_.hiResMode());
        qd_.drawButton({206, 302, 223, 374}, "Startup...", false);
        qd_.drawButton({206, 378, 223, static_cast<int16_t>(std::min(width - 10, 434))}, "Users...", false);
        qd_.drawCheckbox(14, 230, "Show Balloon Help", balloonHelpEnabled_);
        qd_.drawButton({226, 178, 245, 312}, "Extensions...", false);
        qd_.drawButton({226, 318, 245, static_cast<int16_t>(std::min(width - 10, 436))}, "Screen Saver...", false);

        qd_.state().txFont = FONT_GENEVA;
        char dispInfo[96];
        std::snprintf(dispInfo, sizeof(dispInfo), "%dx%d %s | 8 MB",
                      qd_.screenWidth(), qd_.screenHeight(),
                      qd_.colorMode() ? "Color" : "Mono");
        qd_.drawStringAt(14, 258, dispInfo);
        qd_.drawButton({246, 148, 263, 200}, "Color...", false);
        qd_.drawButton({246, 204, 263, 280}, "Numbers...", false);
        qd_.drawButton({246, 286, 263, 354}, "TCP/IP...", false);
        qd_.drawButton({246, 360, 263, static_cast<int16_t>(std::min(width - 10, 436))}, "Energy...", false);

        // General Controls: Menu Blinking, Insertion Point Blinking & Launcher at startup
        qd_.moveTo(10, 266); qd_.lineTo(static_cast<int16_t>(width - 12), 266);
        auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
            MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y0 + 16), static_cast<int16_t>(x1)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
            else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
            qd_.drawCenteredString(br, lbl);
            qd_.state().txMode = srcOr;
        };
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 285, "Menu Blinking:");
        static const char* kBlink[4] = {"Off", "1", "2", "3"};
        for (int i = 0; i < 4; ++i) drawSeg(96 + i * 26, 120 + i * 26, 274, kBlink[i], menuBlink_ == i);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(214, 285, "Insertion Point:");
        static const char* kRate[3] = {"Slow", "Med", "Fast"};
        for (int i = 0; i < 3; ++i) drawSeg(306 + i * 44, 346 + i * 44, 274, kRate[i], caretBlink_ == i);
        // Live blinking caret sample
        if (caretVisible()) {
            qd_.moveTo(static_cast<int16_t>(std::min(width - 8, 440)), 274);
            qd_.lineTo(static_cast<int16_t>(std::min(width - 8, 440)), 290);
        }
        qd_.drawCheckbox(14, 300, "Show Launcher at startup", showLauncherAtStartup_);
        qd_.drawButton({296, 214, 314, 294}, "Sharing...", false);
        qd_.drawButton({296, 300, 314, static_cast<int16_t>(std::min(width - 10, 436))}, "Mouse & Keys...", false);
        if (w.rect.height() >= 340) {
            qd_.moveTo(10, 319); qd_.lineTo(static_cast<int16_t>(width - 12), 319);
            qd_.drawCheckbox(14, 326, "Protect System Folder", protectSystemFolder_);
            qd_.drawCheckbox(214, 326, "Protect Applications Folder", protectAppsFolder_);
        }
    } else if (controlPanelTab_ == 1) {
        // Tab 1: Monitors & Sound
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "Display Color & Resolution:");
        drawRadio(18, 48, "Color Macintosh (Color QuickDraw / 256c)", qd_.colorMode());
        drawRadio(18, 64, "Black & White (1-bit Monochrome)", !qd_.colorMode());

        qd_.moveTo(10, 82); qd_.lineTo(static_cast<int16_t>(width - 12), 82);
        drawRadio(18, 90, "High-Resolution Desktop (1024 x 684)", qd_.hiResMode());
        drawRadio(18, 106, "Classic Macintosh Plus (512 x 342)", !qd_.hiResMode());
        qd_.drawCheckbox(18, 126, "Force 640x480 256-Color for 68k Apps", force640x480_);

        qd_.moveTo(10, 146); qd_.lineTo(static_cast<int16_t>(width - 12), 146);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 165, "Alert Sound:");
        qd_.drawButton({152, 112, 172, 220}, "Test Sound", false);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(228, 165, alertSoundDisplayName(alertSound_));

        // Interactive Mac OS 7.5.5 Alert Volume (0..7) stepped slider
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 191, "Alert Volume:");
        MacRect track = {184, 104, 192, 276};
        if (qd_.colorMode()) qd_.fillRectRGB(track, {222, 226, 238});
        else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(track);
        // Active fill bar up to current alertVolume_ (0..7)
        int knobX = 108 + (alertVolume_ * 164) / 7;
        if (alertVolume_ > 0) {
            MacRect fill = {185, 105, 191, static_cast<int16_t>(knobX)};
            if (qd_.colorMode()) qd_.fillRectRGB(fill, {68, 128, 220});
            else qd_.fillRect(fill, QuickDraw::PAT_BLACK);
        }
        for (int tick = 0; tick <= 7; ++tick) {
            int tx = 108 + (tick * 164) / 7;
            qd_.moveTo(static_cast<int16_t>(tx), 193);
            qd_.lineTo(static_cast<int16_t>(tx), 196);
        }
        // Slider thumb knob
        MacRect knob = {180, static_cast<int16_t>(knobX - 5), 196, static_cast<int16_t>(knobX + 5)};
        if (qd_.colorMode()) qd_.fillRectRGB(knob, {244, 246, 252});
        else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
        qd_.frameRect(knob);
        char vbuf[16];
        std::snprintf(vbuf, sizeof(vbuf), "%d/7", alertVolume_);
        qd_.drawStringAt(284, 191, vbuf);

        // 6 Classic System 7.5.5 Alert Sound buttons
        struct SoundBtn { const char* id; const char* label; int x0, y0, x1, y1; };
        static const SoundBtn kSounds[6] = {
            {"simple_beep", "Simple Beep", 14,  204, 108, 222},
            {"sosumi",      "Sosumi",      114, 204, 208, 222},
            {"quack",       "Quack",       214, 204, 308, 222},
            {"wild_eep",    "Wild Eep",    14,  226, 108, 244},
            {"droplet",     "Droplet",     114, 226, 208, 244},
            {"indigo",      "Indigo",      214, 226, 308, 244},
        };
        for (const auto& sb : kSounds) {
            MacRect br = {static_cast<int16_t>(sb.y0), static_cast<int16_t>(sb.x0),
                          static_cast<int16_t>(sb.y1), static_cast<int16_t>(sb.x1)};
            bool sel = (alertSound_ == sb.id);
            if (qd_.colorMode()) {
                qd_.fillRectRGB(br, sel ? RGBColor{176, 210, 255} : RGBColor{244, 244, 248});
            } else {
                qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            }
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
            qd_.drawCenteredString(br, sb.label);
            qd_.state().txMode = srcOr;
        }
        qd_.drawButton({226, 318, 244, static_cast<int16_t>(std::min(width - 10, 436))}, "Color...", false);
    } else if (controlPanelTab_ == 2) {
        // Tab 2: Memory & Processor (Turbo vs 16 MHz + Auto / PowerPC / 68k)
        MemoryReport rep = computeMemoryReport();
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "Memory & Processor:");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 54, "Built-in RAM: " + formatWithCommas(rep.builtInK) + " K   |   Unused: " + formatWithCommas(rep.largestUnusedK) + " K");

        qd_.moveTo(10, 62); qd_.lineTo(static_cast<int16_t>(width - 12), 62);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 78, "68000 / 68020 CPU Speed:");
        drawRadio(18, 86, "Turbo Speed (Uncapped Host Performance)", turboSpeed());
        drawRadio(18, 102, "Classic 16 MHz (Vintage Authentic Timing)", !turboSpeed());

        qd_.moveTo(10, 120); qd_.lineTo(static_cast<int16_t>(width - 12), 120);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 136, "Fat Binary CPU Architecture:");
        drawRadio(18, 144, "Auto (Prefer PowerPC G3, fallback 68k)", archPref_ == ArchPref::Auto);
        drawRadio(18, 160, "PowerPC Only (PEF / CFM)", archPref_ == ArchPref::PPC);
        drawRadio(18, 176, "Motorola 68000 / 68020 Only", archPref_ == ArchPref::M68k);

        qd_.moveTo(10, 198); qd_.lineTo(static_cast<int16_t>(width - 12), 198);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 214, "RAM Disk:");
        qd_.drawCheckbox(18, 224, "Enable RAM Disk (1,024 K volume on Desktop)", ramDiskEnabled_);
        qd_.state().txFont = FONT_GENEVA;
        int rdIdx = findRamDiskVolumeIndex();
        if (rdIdx >= 0) {
            const auto& rv = mountedVolumes_[static_cast<size_t>(rdIdx)];
            uint64_t usedB = 0;
            for (const auto& f : rv.files) usedB += f.dataFork.size();
            uint32_t freeK = (rv.totalBytes > usedB) ? static_cast<uint32_t>((rv.totalBytes - usedB) / 1024u) : 0u;
            qd_.drawStringAt(24, 252, "Mounted: RAM Disk  (" + std::to_string(usedB / 1024u) + " K used, " + std::to_string(freeK) + " K free)");
            qd_.drawButton({264, 18, 286, 152}, "Open RAM Disk", false);
        } else {
            qd_.drawStringAt(24, 252, "Off - enable to mount a live 1 MB RAM Disk on Desktop.");
        }
    } else if (controlPanelTab_ == 3) {
        // Tab 3: Mac OS 7.5.5 Views Control Panel
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "List Views:");
        qd_.drawCheckbox(18,  48, "Show size",             viewShowSize_);
        qd_.drawCheckbox(18,  66, "Show kind",             viewShowKind_);
        qd_.drawCheckbox(18,  84, "Show label",            viewShowLabel_);
        qd_.drawCheckbox(18, 102, "Show date",             viewShowDate_);
        qd_.drawCheckbox(172, 48, "Calculate folder sizes", viewCalcFolderSizes_);

        qd_.moveTo(10, 124); qd_.lineTo(static_cast<int16_t>(width - 12), 124);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 140, "Icon Views:");
        qd_.drawCheckbox(18, 150, "Always snap to grid", viewSnapToGrid_);
        qd_.drawCheckbox(172, 150, "Warn before emptying Trash", confirmEmptyTrash_);
        drawRadio(18, 174, "Large Icons (32x32 Classic Finder)", !viewSmallIcons_);
        drawRadio(18, 192, "Small Icons (16x16 Compact Grid)",   viewSmallIcons_);

        qd_.moveTo(10, 214); qd_.lineTo(static_cast<int16_t>(width - 12), 214);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 232, "Changes apply live to open Finder windows.");
        qd_.drawStringAt(14, 248, "Persisted under [views] in classicmac.ini.");
        qd_.drawButton({232, 344, 252, static_cast<int16_t>(std::min(width - 10, 436))}, "Labels...", false);
    } else {
        // Tab 4: Mac OS 7.5.5 Date & Time Control Panel
        MacRect clkBox = {32, 14, 78, static_cast<int16_t>(width - 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(clkBox, {238, 242, 252});
        else qd_.fillRect(clkBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(clkBox);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(24, 52, "Menu Bar Clock: " + formatMenuBarClock());
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(24, 68, menuBarShowDate_
            ? "Display Mode: Date (click Menu Bar Clock to show Time)"
            : "Display Mode: Time (click Menu Bar Clock to show Date)");

        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 96, "Menu Bar Clock Options:");
        qd_.drawCheckbox(18, 104, "24-hour clock (14:30 vs 2:30 PM)", dt24Hour_);
        qd_.drawCheckbox(18, 124, "Show seconds",                     dtShowSeconds_);
        qd_.drawCheckbox(18, 144, "Show day of week",                 dtShowDayOfWeek_);
        qd_.drawCheckbox(18, 164, "Flash time separators",            dtFlashSeparators_);

        qd_.drawButton({190, 18, 212, 224}, "Toggle Time / Date Display", false);

        qd_.moveTo(10, 224); qd_.lineTo(static_cast<int16_t>(width - 12), 224);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 242, "Persisted under [datetime] in classicmac.ini.");
    }
}


// --- lines 12329..12354 ---
void MacDesktop::handleExtensionsManagerClick(const DeskWindow& w, int lx, int ly) {
    int height = w.rect.height();
    // Preset buttons row (y = 24..44)
    if (ly >= 24 && ly <= 44) {
        if (lx >= 10 && lx <= 136) { applyExtensionPreset(0); return; }
        if (lx >= 142 && lx <= 218) { applyExtensionPreset(1); return; }
        if (lx >= 224 && lx <= 290) { applyExtensionPreset(2); return; }
        if (lx >= 298 && lx <= 380) {
            openOrFocusWindow(DeskWinKind::RestartConfirm, "Restart", defaultRectForKind(DeskWinKind::RestartConfirm));
            return;
        }
    }

    int listTop = 67;
    int listBot = std::max(listTop + 18, height - 24);
    if (ly >= listTop && ly < listBot) {
        int idx = (ly - listTop + w.scrollY) / 18;
        if (idx >= 0 && idx < static_cast<int>(extensions_.size())) {
            extMgrSelected_ = idx;
            auto& ext = extensions_[static_cast<size_t>(idx)];
            setExtensionEnabled(ext.id, !ext.enabled);
            showToast(ext.name + (ext.enabled ? " enabled." : " disabled."));
        }
    }
}


// --- lines 12417..12769 ---
void MacDesktop::handleControlPanelClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Tab bar click (y = 0..22)
    if (ly >= 0 && ly <= 22) {
        if (lx >= 6 && lx <= 96) controlPanelTab_ = 0;
        else if (lx >= 100 && lx <= 216) controlPanelTab_ = 1;
        else if (lx >= 220 && lx <= 294) controlPanelTab_ = 2;
        else if (lx >= 298 && lx <= 362) controlPanelTab_ = 3;
        else if (lx >= 366 && lx <= 440) controlPanelTab_ = 4;
        return;
    }

    if (controlPanelTab_ == 0) {
        // 16 Classic Preset Pattern Swatches (y = 42..90)
        for (int i = 0; i < 16; ++i) {
            int col = i % 8, row = i / 8;
            if (lx >= 14 + col * 36 && lx <= 44 + col * 36 && ly >= 42 + row * 26 && ly <= 62 + row * 26) {
                deskPatternIdx_ = i;
                useCustomDesktopPattern_ = false;
                useDesktopPatternPreset_ = false;
                customDesktopPattern_ = QuickDraw::pattern(i);
                mem_.writeBytes(lm::DeskPattern, QuickDraw::pattern(i).data(), 8);
                return;
            }
        }
        // Live 8x8 Magnified Pixel Editor Grid (x = 14..94, y = 116..196, 10x10 cells)
        if (lx >= 14 && lx < 94 && ly >= 116 && ly < 196) {
            int col = (lx - 14) / 10;
            int row = (ly - 116) / 10;
            bool curBit = (customDesktopPattern_[static_cast<size_t>(row)] & (0x80u >> col)) != 0;
            dragPatternDrawBit_ = !curBit;
            dragPatternEditor_ = true;
            toggleCustomDesktopPatternPixel(row, col);
            return;
        }
        // Invert / Clear mini buttons below live preview (y = 180..196)
        if (ly >= 180 && ly <= 196 && lx >= 110 && lx <= 145) {
            for (auto& b : customDesktopPattern_) b = static_cast<uint8_t>(~b);
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            return;
        }
        if (ly >= 180 && ly <= 196 && lx >= 147 && lx <= 182) {
            customDesktopPattern_.fill(0);
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            return;
        }
        // Click Live Preview Swatch to activate custom 8x8 pattern directly
        if (lx >= 110 && lx <= 182 && ly >= 116 && ly <= 176) {
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            showToast("Custom 8x8 desktop pattern activated.");
            return;
        }
        // FG color swatches (y = 118..130, x = 216 + i*12)
        if (ly >= 116 && ly <= 132) {
            for (int i = 0; i < 8; ++i) {
                if (lx >= 216 + i * 12 && lx <= 227 + i * 12) {
                    setCustomPatternColors(i, customPatternBgIdx_);
                    return;
                }
            }
        }
        // BG color swatches (y = 138..150, x = 216 + i*12)
        if (ly >= 136 && ly <= 152) {
            for (int i = 0; i < 8; ++i) {
                if (lx >= 216 + i * 12 && lx <= 227 + i * 12) {
                    setCustomPatternColors(customPatternFgIdx_, i);
                    return;
                }
            }
        }
        // Bottom checkboxes
        if (lx >= 14 && lx <= 150 && ly >= 208 && ly <= 224) {
            qd_.setColorMode(!qd_.colorMode());
            return;
        }
        if (lx >= 156 && lx <= 300 && ly >= 208 && ly <= 224) {
            setHiResMode(!qd_.hiResMode());
            return;
        }
        if (lx >= 302 && lx <= 374 && ly >= 206 && ly <= 223) {
            openStartupDiskPanel();
            return;
        }
        if (lx >= 378 && lx <= 434 && ly >= 206 && ly <= 223) {
            openUsersGroupsPanel();
            return;
        }
        if (lx >= 14 && lx <= 168 && ly >= 226 && ly <= 244) {
            balloonHelpEnabled_ = !balloonHelpEnabled_;
            showToast(balloonHelpEnabled_ ? "Balloon Help enabled." : "Balloon Help disabled.");
            return;
        }
        if (lx >= 178 && lx <= 312 && ly >= 226 && ly <= 245) {
            openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            return;
        }
        if (lx >= 318 && lx <= 436 && ly >= 226 && ly <= 245) {
            openScreenSaverControlPanel();
            return;
        }
        if (ly >= 274 && ly <= 290) {
            for (int i = 0; i < 4; ++i) {
                if (lx >= 96 + i * 26 && lx <= 120 + i * 26) { setMenuBlinkCount(i); return; }
            }
            for (int i = 0; i < 3; ++i) {
                if (lx >= 306 + i * 44 && lx <= 346 + i * 44) { setCaretBlinkRate(i); return; }
            }
            return;
        }
        if (lx >= 212 && lx <= 318 && ly >= 24 && ly <= 41) {
            openPCExchangePanel();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 24 && ly <= 41) {
            openAppleTalkPanel();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 44 && ly <= 66) {
            openAppleMenuOptions();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 70 && ly <= 92) {
            openEasyAccessPanel();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 98 && ly <= 120) {
            openWindowShadePanel();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 130 && ly <= 152) {
            openDesktopPatterns();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 158 && ly <= 180) {
            openSpeechPanel();
            return;
        }
        if (lx >= 326 && lx <= 378 && ly >= 183 && ly <= 200) {
            openModemPanel();
            return;
        }
        if (lx >= 382 && lx <= 434 && ly >= 183 && ly <= 200) {
            openTextPanel();
            return;
        }
        if (lx >= 148 && lx <= 200 && ly >= 246 && ly <= 263) {
            openColorPanel();
            return;
        }
        if (lx >= 204 && lx <= 280 && ly >= 246 && ly <= 263) {
            openNumbersPanel();
            return;
        }
        if (lx >= 286 && lx <= 354 && ly >= 246 && ly <= 263) {
            openTcpIp();
            return;
        }
        if (lx >= 360 && lx <= 436 && ly >= 246 && ly <= 263) {
            openEnergySaver();
            return;
        }
        if (lx >= 214 && lx <= 294 && ly >= 296 && ly <= 314) {
            openSharingSetup();
            return;
        }
        if (lx >= 300 && lx <= 436 && ly >= 296 && ly <= 314) {
            openMouseKeyboardPanel();
            return;
        }
        if (lx >= 14 && lx <= 206 && ly >= 296 && ly <= 314) {
            showLauncherAtStartup_ = !showLauncherAtStartup_;
            showToast(showLauncherAtStartup_ ? "Launcher will open at startup." : "Launcher will not open at startup.");
            return;
        }
        if (w.rect.height() >= 340 && ly >= 322 && ly <= 344) {
            if (lx >= 14 && lx <= 206) {
                protectSystemFolder_ = !protectSystemFolder_;
                showToast(protectSystemFolder_ ? "System Folder protection enabled." : "System Folder protection disabled.");
                return;
            }
            if (lx >= 214 && lx <= 436) {
                protectAppsFolder_ = !protectAppsFolder_;
                showToast(protectAppsFolder_ ? "Applications Folder protection enabled." : "Applications Folder protection disabled.");
                return;
            }
        }
    } else if (controlPanelTab_ == 1) {
        if (lx >= 16 && lx <= 290 && ly >= 46 && ly <= 61) { qd_.setColorMode(true); return; }
        if (lx >= 16 && lx <= 290 && ly >= 62 && ly <= 77) { qd_.setColorMode(false); return; }
        if (lx >= 16 && lx <= 290 && ly >= 88 && ly <= 103) { setHiResMode(true); return; }
        if (lx >= 16 && lx <= 290 && ly >= 104 && ly <= 119) { setHiResMode(false); return; }
        if (lx >= 16 && lx <= 290 && ly >= 124 && ly <= 142) {
            setForce640x480(!force640x480_);
            showToast(force640x480_ ? "Forced 640x480 256-color mode enabled." : "Forced 640x480 mode disabled.");
            return;
        }
        if (lx >= 112 && lx <= 220 && ly >= 152 && ly <= 172) {
            playAlertSound();
            showToast(std::string(alertSoundDisplayName(alertSound_)) + " alert sound played.");
            return;
        }
        // Alert Volume (0..7) stepped slider click/drag
        if (lx >= 100 && lx <= 282 && ly >= 178 && ly <= 198) {
            dragAlertVolSlider_ = true;
            updateControlPanelAlertVolumeAt(lx);
            playAlertSound();
            return;
        }
        // 6 Classic System 7.5.5 Alert Sound buttons
        struct SoundHit { const char* id; int x0, y0, x1, y1; };
        static const SoundHit kSoundHits[6] = {
            {"simple_beep", 14,  204, 108, 222},
            {"sosumi",      114, 204, 208, 222},
            {"quack",       214, 204, 308, 222},
            {"wild_eep",    14,  226, 108, 244},
            {"droplet",     114, 226, 208, 244},
            {"indigo",      214, 226, 308, 244},
        };
        if (lx >= 318 && lx <= 436 && ly >= 226 && ly <= 244) {
            openColorPanel();
            return;
        }
        for (const auto& sh : kSoundHits) {
            if (lx >= sh.x0 && lx <= sh.x1 && ly >= sh.y0 && ly <= sh.y1) {
                setAlertSound(sh.id);
                playAlertSound();
                showToast(std::string("Alert sound set to ") + alertSoundDisplayName(alertSound_) + ".");
                return;
            }
        }
    } else if (controlPanelTab_ == 2) {
        if (lx >= 16 && lx <= 300 && ly >= 84 && ly <= 99) {
            setTurboSpeed(true);
            showToast("68k CPU speed set to Turbo.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 100 && ly <= 115) {
            setTurboSpeed(false);
            showToast("68k CPU speed capped to Classic 16 MHz.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 142 && ly <= 157) {
            setArchPref(ArchPref::Auto);
            showToast("CPU architecture preference: Auto (Prefer PowerPC).");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 158 && ly <= 173) {
            setArchPref(ArchPref::PPC);
            showToast("CPU architecture preference: PowerPC Only.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 174 && ly <= 189) {
            setArchPref(ArchPref::M68k);
            showToast("CPU architecture preference: Motorola 68000 Only.");
            return;
        }
        if (lx >= 16 && lx <= 360 && ly >= 220 && ly <= 242) {
            setRamDiskEnabled(!ramDiskEnabled_);
            return;
        }
        if (ramDiskEnabled_ && lx >= 18 && lx <= 152 && ly >= 264 && ly <= 286) {
            openRamDisk();
            return;
        }
    } else if (controlPanelTab_ == 3) {
        // Tab 3: Views Control Panel
        if (lx >= 16 && lx <= 150 && ly >= 44 && ly <= 61) {
            viewShowSize_ = !viewShowSize_;
            showToast(viewShowSize_ ? "Views: Show size enabled." : "Views: Show size hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 62 && ly <= 79) {
            viewShowKind_ = !viewShowKind_;
            showToast(viewShowKind_ ? "Views: Show kind enabled." : "Views: Show kind hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 80 && ly <= 97) {
            viewShowLabel_ = !viewShowLabel_;
            showToast(viewShowLabel_ ? "Views: Show label enabled." : "Views: Show label hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 98 && ly <= 116) {
            viewShowDate_ = !viewShowDate_;
            for (auto& win : windows_) {
                if (win.kind == DeskWinKind::FinderHD || win.kind == DeskWinKind::FinderVolume || win.kind == DeskWinKind::FinderTrash) {
                    setWindowScrollX(win, win.scrollX);
                }
            }
            showToast(viewShowDate_ ? "Views: Show date column enabled." : "Views: Show date column hidden.");
            return;
        }
        if (lx >= 168 && lx <= 354 && ly >= 44 && ly <= 62) {
            viewCalcFolderSizes_ = !viewCalcFolderSizes_;
            showToast(viewCalcFolderSizes_ ? "Views: Calculate folder sizes enabled." : "Views: Calculate folder sizes disabled.");
            return;
        }
        if (lx >= 16 && lx <= 165 && ly >= 146 && ly <= 165) {
            viewSnapToGrid_ = !viewSnapToGrid_;
            showToast(viewSnapToGrid_ ? "Views: Always snap to grid enabled." : "Views: Free icon placement enabled.");
            return;
        }
        if (lx >= 168 && lx <= 370 && ly >= 146 && ly <= 165) {
            confirmEmptyTrash_ = !confirmEmptyTrash_;
            showToast(confirmEmptyTrash_ ? "Views: Warn before emptying Trash enabled." : "Views: Empty Trash warning disabled.");
            return;
        }
        if (lx >= 16 && lx <= 280 && ly >= 170 && ly <= 187) {
            viewSmallIcons_ = false;
            showToast("Views: Large Icons (32x32) selected.");
            return;
        }
        if (lx >= 16 && lx <= 280 && ly >= 188 && ly <= 206) {
            viewSmallIcons_ = true;
            showToast("Views: Small Icons (16x16) selected.");
            return;
        }
        if (lx >= 344 && lx <= 436 && ly >= 232 && ly <= 252) {
            openLabelsPanel();
            return;
        }
    } else {
        // Tab 4: Date & Time Control Panel
        if (lx >= 16 && lx <= 290 && ly >= 100 && ly <= 119) {
            dt24Hour_ = !dt24Hour_;
            showToast(dt24Hour_ ? "Clock set to 24-hour format." : "Clock set to 12-hour AM/PM format.");
            return;
        }
        if (lx >= 16 && lx <= 220 && ly >= 120 && ly <= 139) {
            dtShowSeconds_ = !dtShowSeconds_;
            showToast(dtShowSeconds_ ? "Menu Bar Clock: showing seconds." : "Menu Bar Clock: seconds hidden.");
            return;
        }
        if (lx >= 16 && lx <= 220 && ly >= 140 && ly <= 159) {
            dtShowDayOfWeek_ = !dtShowDayOfWeek_;
            showToast(dtShowDayOfWeek_ ? "Menu Bar Clock: showing day of week." : "Menu Bar Clock: day of week hidden.");
            return;
        }
        if (lx >= 16 && lx <= 240 && ly >= 160 && ly <= 179) {
            dtFlashSeparators_ = !dtFlashSeparators_;
            showToast(dtFlashSeparators_ ? "Menu Bar Clock: flashing separators enabled." : "Menu Bar Clock: steady separators.");
            return;
        }
        if (lx >= 18 && lx <= 224 && ly >= 190 && ly <= 212) {
            menuBarShowDate_ = !menuBarShowDate_;
            showToast(menuBarShowDate_ ? "Menu Bar Clock: showing Date." : "Menu Bar Clock: showing Time.");
            return;
        }
    }
}


// --- lines 14814..14825 ---
void MacDesktop::updateControlPanelAlertVolumeAt(int lx) {
    // Slider spans x = 108 .. 272 (width 164 across 7 intervals)
    int rel = std::clamp(lx - 108, 0, 164);
    int lvl = (rel * 7 + 82) / 164;
    setAlertVolume(lvl);
}

// =========================================================================
// Sprint 5: Chooser Desk Accessory, Finder Marquee / Shift+Click Multi-Select,
// and Stickies 6 Classic Pastel Colors & Multi-Note Management
// =========================================================================


// --- lines 18212..18285 ---
namespace {

uint32_t ssHash(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

double ssUnit(uint32_t h) { return static_cast<double>(h & 0xFFFFu) / 65535.0; }

double ssTriangle(double t, double len) {
    if (len <= 1.0) return 0.0;
    double m = std::fmod(t, 2.0 * len);
    if (m < 0) m += 2.0 * len;
    return len - std::fabs(m - len);
}

} // namespace

const char* MacDesktop::screenSaverModeName(int mode) {
    static const char* kNames[3] = {"Paper Planes", "Starfield Warp", "Bouncing Macs"};
    return kNames[std::clamp(mode, 0, 2)];
}

const char* MacDesktop::screenSaverModeId(int mode) {
    static const char* kIds[3] = {"paper_planes", "starfield", "bouncing_macs"};
    return kIds[std::clamp(mode, 0, 2)];
}

bool MacDesktop::setScreenSaverModeById(const std::string& id) {
    for (int m = 0; m < 3; ++m) {
        if (id == screenSaverModeId(m)) {
            setScreenSaverMode(m);
            return true;
        }
    }
    return false;
}

void MacDesktop::setScreenSaverMode(int mode) {
    screenSaverMode_ = std::clamp(mode, 0, 2);
    dirty_ = true;
}

void MacDesktop::setScreenSaverTimeoutMin(int minutes) {
    screenSaverTimeoutMin_ = std::clamp(minutes, 0, 120);
    idleTicks_ = 0;
    dirty_ = true;
}

void MacDesktop::startScreenSaver() {
    if (screenSaverActive_ || tb_.isAppRunning() || ppcTb_.isAppRunning() || bootPhase_ < 2) return;
    screenSaverActive_ = true;
    screenSaverFrame_ = 0;
    screenSaverGrace_ = 20;
    screenSaverAnchor_ = mousePos_;
    openMenu_ = -1;
    hoverMenuItem_ = -1;
    openSubmenu_ = -1;
    dirty_ = true;
}

void MacDesktop::stopScreenSaver() {
    if (!screenSaverActive_) return;
    screenSaverActive_ = false;
    idleTicks_ = 0;
    dirty_ = true;
}

void MacDesktop::openScreenSaverControlPanel() {
    openOrFocusWindow(DeskWinKind::ScreenSaverCP, "Screen Saver", defaultRectForKind(DeskWinKind::ScreenSaverCP));
}


// --- lines 18289..18541 ---
void MacDesktop::renderScreenSaverScene(const MacRect& area, int frame, int mode, double scale) {
    const bool color = qd_.colorMode();
    const int L = area.left, T = area.top;
    const int W = std::max(1, area.width()), H = std::max(1, area.height());
    const double s = std::max(0.25, scale);

    auto rect = [&](int x0, int y0, int x1, int y1, RGBColor c) {
        if (x1 <= x0 || y1 <= y0) return;
        MacRect r = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (color) qd_.fillRectRGB(r, c);
        else qd_.fillRect(r, (c.r + c.g + c.b) >= 300 ? QuickDraw::PAT_WHITE
                             : ((c.r + c.g + c.b) >= 150 ? QuickDraw::PAT_GRAY : QuickDraw::PAT_BLACK));
    };
    auto plot = [&](int x, int y, RGBColor c) { rect(x, y, x + 1, y + 1, c); };
    auto line = [&](double x0, double y0, double x1, double y1, RGBColor c) {
        int steps = static_cast<int>(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
        steps = std::min(steps, 400);
        for (int k = 0; k <= steps; ++k) {
            double t = static_cast<double>(k) / steps;
            plot(static_cast<int>(std::lround(x0 + (x1 - x0) * t)), static_cast<int>(std::lround(y0 + (y1 - y0) * t)), c);
        }
    };
    auto fillTri = [&](double ax, double ay, double bx, double by, double cx, double cy, RGBColor c) {
        if (ay > by) { std::swap(ax, bx); std::swap(ay, by); }
        if (ay > cy) { std::swap(ax, cx); std::swap(ay, cy); }
        if (by > cy) { std::swap(bx, cx); std::swap(by, cy); }
        int y0 = static_cast<int>(std::ceil(ay)), y2 = static_cast<int>(std::floor(cy));
        for (int y = y0; y <= y2; ++y) {
            double yc = y + 0.0;
            double xa = (cy != ay) ? ax + (cx - ax) * (yc - ay) / (cy - ay) : ax;
            double xb;
            if (yc < by) xb = (by != ay) ? ax + (bx - ax) * (yc - ay) / (by - ay) : ax;
            else xb = (cy != by) ? bx + (cx - bx) * (yc - by) / (cy - by) : bx;
            if (xa > xb) std::swap(xa, xb);
            rect(static_cast<int>(std::lround(xa)), y, static_cast<int>(std::lround(xb)) + 1, y + 1, c);
        }
    };
    auto disc = [&](double cx, double cy, double r, RGBColor c) {
        for (int dy = static_cast<int>(-r); dy <= static_cast<int>(r); ++dy) {
            double hw = std::sqrt(std::max(0.0, r * r - dy * dy));
            rect(static_cast<int>(std::lround(cx - hw)), static_cast<int>(std::lround(cy)) + dy,
                 static_cast<int>(std::lround(cx + hw)) + 1, static_cast<int>(std::lround(cy)) + dy + 1, c);
        }
    };
    auto stars = [&](int count, uint32_t seed, bool twinkle) {
        for (int i = 0; i < count; ++i) {
            uint32_t h = ssHash(seed + static_cast<uint32_t>(i) * 2654435761u);
            int x = L + static_cast<int>(ssUnit(h) * (W - 1));
            int y = T + static_cast<int>(ssUnit(h >> 16) * (H - 1));
            double b = twinkle ? 0.55 + 0.45 * std::sin(frame * 0.09 + i * 1.3) : 1.0;
            uint8_t v = static_cast<uint8_t>(110 + 140 * b);
            plot(x, y, {v, v, static_cast<uint8_t>(std::min(255, v + 20))});
            if ((h & 7) == 0 && s >= 0.9) plot(x + 1, y, {v, v, v});
        }
    };

    if (mode == 0) {
        // --- Paper Planes: origami gliders drifting through a moonlit night sky ---
        if (color) {
            for (int band = 0; band < H; band += 8) {
                double t = static_cast<double>(band) / H;
                rect(L, T + band, L + W, T + std::min(H, band + 8),
                     {static_cast<uint8_t>(14 + 26 * t), static_cast<uint8_t>(20 + 34 * t), static_cast<uint8_t>(52 + 56 * t)});
            }
        } else {
            rect(L, T, L + W, T + H, {0, 0, 0});
        }
        stars(static_cast<int>(70 * s * s) + 20, 0x51A7u, true);
        double mx = L + W * 0.82, my = T + H * 0.18, mr = 22.0 * s;
        disc(mx, my, mr, {244, 236, 200});
        disc(mx - mr * 0.35, my - mr * 0.2, mr * 0.18, {214, 204, 168});
        disc(mx + mr * 0.3, my + mr * 0.3, mr * 0.12, {220, 210, 176});

        static const RGBColor kPaper[4] = {{248, 248, 252}, {255, 244, 200}, {255, 224, 232}, {214, 236, 255}};
        const int planes = 8;
        for (int i = 0; i < planes; ++i) {
            uint32_t h = ssHash(0xC0FFEEu + static_cast<uint32_t>(i) * 977u);
            double speed = (0.8 + 1.4 * ssUnit(h)) * s;
            double span = W + 120.0 * s;
            double x = L - 60.0 * s + std::fmod(ssUnit(h >> 8) * span + frame * speed, span);
            double baseY = T + H * (0.12 + 0.76 * ssUnit(h >> 16));
            double phase = frame * 0.04 + i * 1.7;
            double y = baseY + std::sin(phase) * 14.0 * s;
            double tilt = std::cos(phase) * 0.18;
            double len = (22.0 + static_cast<double>((h >> 4) % 14)) * s;
            RGBColor paper = kPaper[i % 4];
            RGBColor shade = {static_cast<uint8_t>(paper.r * 0.72), static_cast<uint8_t>(paper.g * 0.76), static_cast<uint8_t>(paper.b * 0.86)};

            // Fading dotted contrail
            for (int k = 1; k <= 6; ++k) {
                uint8_t v = static_cast<uint8_t>(150 - k * 18);
                plot(static_cast<int>(x - k * 6 * s), static_cast<int>(y + tilt * k * 4 * s), {v, v, static_cast<uint8_t>(v + 30)});
            }
            double nx = x + len, ny = y + tilt * len;
            double tx = x, ty = y - 0.42 * len;
            double bx = x + 0.12 * len, by = y + 0.22 * len;
            double fx = x + 0.2 * len, fy = y + 0.05 * len + tilt * 0.2 * len;
            fillTri(nx, ny, tx, ty, fx, fy, paper);          // Upper wing
            fillTri(nx, ny, fx, fy, bx, by, shade);          // Keel
            line(nx, ny, fx, fy, {120, 134, 168});            // Center fold
        }
    } else if (mode == 1) {
        // --- Starfield Warp: streaking stars rushing out from the center ---
        rect(L, T, L + W, T + H, {0, 0, 0});
        double cx = L + W / 2.0, cy = T + H / 2.0;
        int count = static_cast<int>(150 * s) + 30;
        const double speed = 0.011;
        for (int i = 0; i < count; ++i) {
            uint32_t h = ssHash(0x5EEDu + static_cast<uint32_t>(i) * 7919u);
            double sx = ssUnit(h) * 2.0 - 1.0;
            double sy = ssUnit(h >> 16) * 2.0 - 1.0;
            double z0 = ssUnit(ssHash(h));
            double z = std::fmod(z0 - frame * speed + 100.0, 1.0) * 0.97 + 0.03;
            double zp = std::min(1.0, z + speed * 4.0);
            double px = cx + sx / z * W * 0.18, py = cy + sy / z * H * 0.18;
            double qx = cx + sx / zp * W * 0.18, qy = cy + sy / zp * H * 0.18;
            if (px < L || px >= L + W || py < T || py >= T + H) continue;
            double b = 1.0 - z;
            RGBColor c = {static_cast<uint8_t>(150 + 105 * b), static_cast<uint8_t>(160 + 95 * b), 255};
            line(qx, qy, px, py, c);
            if (z < 0.25) rect(static_cast<int>(px) - 1, static_cast<int>(py) - 1, static_cast<int>(px) + 1, static_cast<int>(py) + 1, {255, 255, 255});
        }
    } else {
        // --- Bouncing Macs: little smiling compact computers ricocheting around ---
        rect(L, T, L + W, T + H, color ? RGBColor{18, 34, 52} : RGBColor{0, 0, 0});
        stars(static_cast<int>(30 * s) + 10, 0xBEEFu, false);
        static const RGBColor kScreens[5] = {{40, 128, 148}, {52, 84, 176}, {112, 72, 164}, {48, 136, 84}, {176, 96, 52}};
        int cw = static_cast<int>(30 * s), ch = static_cast<int>(38 * s);
        for (int i = 0; i < 5; ++i) {
            uint32_t h = ssHash(0xFACEu + static_cast<uint32_t>(i) * 131u);
            double vx = (1.3 + i * 0.37) * s, vy = (1.0 + i * 0.29) * s;
            int x = L + static_cast<int>(ssTriangle(ssUnit(h) * 1000.0 + frame * vx, std::max(1, W - cw)));
            int y = T + static_cast<int>(ssTriangle(ssUnit(h >> 16) * 1000.0 + frame * vy, std::max(1, H - ch)));
            int bodyB = y + ch * 4 / 5;
            rect(x, y, x + cw, bodyB, {224, 216, 192});                                   // Case
            rect(x + 3, bodyB, x + cw - 3, y + ch, {196, 186, 160});                      // Foot
            int si = std::max(2, static_cast<int>(4 * s));
            int screenB = y + ch / 2;
            rect(x + si, y + si, x + cw - si, screenB, color ? kScreens[i] : RGBColor{0, 0, 0}); // Screen
            RGBColor face = {232, 250, 240};
            int fx = x + cw / 2, fy = y + si + (screenB - y - si) / 2;
            int e = std::max(1, static_cast<int>(2 * s));
            rect(fx - 4 * e, fy - 3 * e, fx - 3 * e, fy - 2 * e, face);                   // Eyes
            rect(fx + 3 * e, fy - 3 * e, fx + 4 * e, fy - 2 * e, face);
            rect(fx - 3 * e, fy + e, fx - 2 * e, fy + 2 * e, face);                       // Smile
            rect(fx - 2 * e, fy + 2 * e, fx + 2 * e, fy + 3 * e, face);
            rect(fx + 2 * e, fy + e, fx + 3 * e, fy + 2 * e, face);
            int slotY = y + ch * 3 / 5;
            rect(x + cw / 2, slotY, x + cw - si, slotY + std::max(1, e / 2 + 1), {96, 88, 72}); // Disk slot
            if (!color) {
                qd_.frameRect({static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(bodyB), static_cast<int16_t>(x + cw)});
            }
        }
    }
}

void MacDesktop::renderScreenSaverCP(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Screen Saver Modules:");
    for (int m = 0; m < 3; ++m) {
        int ry = 30 + m * 20;
        MacRect cr = {static_cast<int16_t>(ry), 18, static_cast<int16_t>(ry + 11), 29};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (m == screenSaverMode_) {
            qd_.fillOval({static_cast<int16_t>(ry + 3), 21, static_cast<int16_t>(ry + 8), 26}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(34, static_cast<int16_t>(ry + 9), screenSaverModeName(m));
    }

    // Live animated preview monitor (x = 206..386, y = 28..148)
    MacRect prev = {28, 206, 148, static_cast<int16_t>(std::min(width - 14, 386))};
    qd_.frameRect({static_cast<int16_t>(prev.top - 3), static_cast<int16_t>(prev.left - 3),
                   static_cast<int16_t>(prev.bottom + 3), static_cast<int16_t>(prev.right + 3)});
    MacRect savedClip = qd_.state().clipRect;
    MacRect pClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + prev.top)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + prev.left)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + prev.bottom)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + prev.right))
    };
    qd_.setClipRect(pClip);
    renderScreenSaverScene(prev, frameCount_, screenSaverMode_, 0.5);
    qd_.setClipRect(savedClip);
    qd_.frameRect(prev);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString({152, prev.left, 166, prev.right}, std::string("Preview: ") + screenSaverModeName(screenSaverMode_));

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 104, "Start after idle:");
    struct TOpt { int minutes; int x0, x1; const char* lbl; };
    static const TOpt kOpts[5] = {{0, 14, 62, "Never"}, {1, 66, 94, "1"}, {5, 98, 126, "5"}, {10, 130, 162, "10"}, {30, 166, 198, "30"}};
    for (const auto& o : kOpts) {
        MacRect br = {112, static_cast<int16_t>(o.x0), 130, static_cast<int16_t>(o.x1)};
        bool sel = (screenSaverTimeoutMin_ == o.minutes);
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, o.lbl);
        qd_.state().txMode = srcOr;
    }
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 146, "minutes of inactivity");

    qd_.moveTo(10, 176); qd_.lineTo(static_cast<int16_t>(width - 12), 176);
    qd_.drawStringAt(14, 196, "Move the mouse, click, or press any key to wake.");
    qd_.drawStringAt(14, 212, "Saved under [screensaver] in classicmac.ini.");
    qd_.drawButton({static_cast<int16_t>(height - 36), 14, static_cast<int16_t>(height - 14), 120}, "Test", true);
    qd_.drawButton({static_cast<int16_t>(height - 36), 128, static_cast<int16_t>(height - 14), 234}, "Done", false);
}

void MacDesktop::handleScreenSaverCPClick(const DeskWindow& w, int lx, int ly) {
    int height = w.rect.height();
    if (lx >= 14 && lx <= 200 && ly >= 28 && ly < 88) {
        setScreenSaverMode((ly - 28) / 20);
        return;
    }
    if (lx >= 206 && lx <= 386 && ly >= 28 && ly <= 148) {
        startScreenSaver();
        return;
    }
    if (ly >= 112 && ly <= 130) {
        static const int kMin[5] = {0, 1, 5, 10, 30};
        static const int kX0[5] = {14, 66, 98, 130, 166};
        static const int kX1[5] = {62, 94, 126, 162, 198};
        for (int i = 0; i < 5; ++i) {
            if (lx >= kX0[i] && lx <= kX1[i]) {
                setScreenSaverTimeoutMin(kMin[i]);
                return;
            }
        }
        return;
    }
    if (ly >= height - 36 && ly <= height - 14) {
        if (lx >= 14 && lx <= 120) startScreenSaver();
        else if (lx >= 128 && lx <= 234) closeWindow(w.id);
    }
}

// =========================================================================
// Finder inline rename, user folder windows & embedded MacWeb Dark Mode
// =========================================================================


// --- lines 20672..20772 ---
void MacDesktop::openMouseKeyboardPanel() {
    openOrFocusWindow(DeskWinKind::MouseKeyboardCP, "Mouse & Keyboard", defaultRectForKind(DeskWinKind::MouseKeyboardCP));
}

bool MacDesktop::registerClickAndCheckDouble(int x, int y) {
    bool dbl = lastClickValid_ && (frameCount_ - lastClickFrame_) <= static_cast<uint32_t>(doubleClickTicks()) &&
               std::abs(x - lastClickX_) <= 4 && std::abs(y - lastClickY_) <= 4;
    if (dbl) {
        lastClickValid_ = false;
    } else {
        lastClickValid_ = true;
        lastClickFrame_ = frameCount_;
        lastClickX_ = x;
        lastClickY_ = y;
    }
    return dbl;
}

void MacDesktop::renderMouseKeyboard(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto seg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y0 + 18), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };
    static const int kX0[3] = {14, 84, 154};
    static const int kX1[3] = {80, 150, 220};
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Mouse");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 42, "Double-Click Speed:");
    static const char* kSpeed[3] = {"Slow", "Medium", "Fast"};
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 48, kSpeed[i], dblClickSpeed_ == i);
    qd_.drawStringAt(14, 84, std::to_string(doubleClickTicks()) + " ticks between clicks");

    MacRect target = {40, 240, 104, static_cast<int16_t>(width - 14)};
    if (dblTestFlash_ > 0) {
        if (qd_.colorMode()) qd_.fillRectRGB(target, {198, 240, 208});
        else qd_.fillRect(target, QuickDraw::PAT_LTGRAY);
    } else {
        qd_.fillRect(target, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(target);
    qd_.drawCenteredString({static_cast<int16_t>(target.top + 8), target.left, static_cast<int16_t>(target.top + 30), target.right},
                           dblTestFlash_ > 0 ? "Double-click!" : "Double-click here");
    qd_.drawCenteredString({static_cast<int16_t>(target.top + 34), target.left, static_cast<int16_t>(target.top + 56), target.right},
                           "Detected: " + std::to_string(dblTestCount_));

    qd_.moveTo(10, 120); qd_.lineTo(static_cast<int16_t>(width - 10), 120);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 140, "Keyboard");
    qd_.drawButton({126, static_cast<int16_t>(width - 96), 146, static_cast<int16_t>(width - 14)}, "Layouts...", false);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 160, "Key Repeat Rate:");
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 166, kSpeed[i], keyRepeatRate_ == i);
    qd_.drawStringAt(232, 179, std::to_string(keyRepeatIntervalMs()) + " ms");
    qd_.drawStringAt(14, 204, "Delay Until Repeat:");
    static const char* kDelay[3] = {"Long", "Medium", "Short"};
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 210, kDelay[i], keyRepeatDelay_ == i);
    qd_.drawStringAt(232, 223, std::to_string(keyRepeatDelayMs()) + " ms");
    qd_.drawStringAt(14, 248, "Type here to test:");
    MacRect field = {254, 14, 272, static_cast<int16_t>(width - 14)};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    std::string shown = keyTestText_;
    if (active && caretVisible()) shown += "|";
    qd_.drawStringAt(19, 267, shown);
}

void MacDesktop::handleMouseKeyboardClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    static const int kX0[3] = {14, 84, 154};
    static const int kX1[3] = {80, 150, 220};
    for (int i = 0; i < 3; ++i) {
        if (lx < kX0[i] || lx > kX1[i]) continue;
        if (ly >= 48 && ly <= 66) { setDoubleClickSpeed(i); return; }
        if (ly >= 166 && ly <= 184) { setKeyRepeatRate(i); return; }
        if (ly >= 210 && ly <= 228) { setKeyRepeatDelay(i); return; }
    }
    if (lx >= width - 96 && lx <= width - 14 && ly >= 126 && ly <= 146) {
        openKeyboardPanel();
        return;
    }
    if (lx >= 240 && lx <= width - 14 && ly >= 40 && ly <= 104) {
        if (registerClickAndCheckDouble(w.rect.left + lx, w.rect.top + ly)) {
            dblTestCount_++;
            dblTestFlash_ = 30;
        }
    }
}


// --- lines 21401..21569 ---
void MacDesktop::openSharingSetup() {
    openOrFocusWindow(DeskWinKind::SharingSetup, "Sharing Setup", defaultRectForKind(DeskWinKind::SharingSetup));
}

void MacDesktop::setOwnerName(const std::string& name) {
    chooserUserName_ = name;
    chooserUserCursor_ = chooserUserName_.size();
    dirty_ = true;
}

void MacDesktop::setMacintoshName(const std::string& name) {
    sharingMacName_ = name;
    dirty_ = true;
}

void MacDesktop::setFileSharingActive(bool on) {
    fileSharingActive_ = on;
    if (auto* aud = tb_.audio()) aud->playTone(on ? 520.0f : 330.0f, 0.04f, 0.12f);
    showToast(on ? ("File Sharing is now on for '" + sharingMacName_ + "'.")
                 : "File Sharing has been stopped.");
    dirty_ = true;
}

void MacDesktop::setProgramLinkingActive(bool on) {
    programLinkingActive_ = on;
    showToast(on ? "Program Linking is now on." : "Program Linking has been stopped.");
    dirty_ = true;
}

void MacDesktop::renderSharingSetup(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge + title
    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), 14, 7, false);
    else qd_.drawIcon32(iconFolder().img, iconFolder().mask, 14, 7, false);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Sharing Setup");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Network Identity, File Sharing & Program Linking");

    // 1. Network Identity card (y=46..136)
    MacRect idBox = {46, 12, 136, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(idBox, {248, 249, 255});
    else qd_.fillRect(idBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(idBox);

    auto drawField = [&](int idx, int y, const char* label, const std::string& val, bool masked) {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(22, static_cast<int16_t>(y + 12), label);
        MacRect fr = {static_cast<int16_t>(y), 134, static_cast<int16_t>(y + 18), static_cast<int16_t>(width - 22)};
        qd_.fillRect(fr, QuickDraw::PAT_WHITE);
        qd_.frameRect(fr);
        bool foc = active && (sharingFocusField_ == idx);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(fr.top - 1), static_cast<int16_t>(fr.left - 1),
                           static_cast<int16_t>(fr.bottom + 1), static_cast<int16_t>(fr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = masked ? std::string(val.size(), static_cast<char>(0xA5)) : val;
        if (foc && caretVisible()) shown.push_back('|');
        int maxW = (fr.right - fr.left) - 10;
        while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > maxW) shown.erase(shown.begin());
        qd_.drawStringAt(static_cast<int16_t>(fr.left + 5), static_cast<int16_t>(y + 12), shown);
    };

    drawField(0, 56,  "Owner Name:",     chooserUserName_,     false);
    drawField(1, 82,  "Owner Password:", sharingOwnerPassword_, true);
    drawField(2, 108, "Macintosh Name:", sharingMacName_,       false);

    // 2. File Sharing card (y=146..210)
    MacRect fsBox = {146, 12, 210, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(fsBox, {248, 249, 255});
    else qd_.fillRect(fsBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(fsBox);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 164, "File Sharing");
    MacRect fsDot = {174, 22, 184, 32};
    if (qd_.colorMode()) {
        qd_.setForeColor(fileSharingActive_ ? RGBColor{40, 176, 72} : RGBColor{164, 168, 178});
        qd_.fillOval(fsDot, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(fsDot, fileSharingActive_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameOval(fsDot);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(38, 183, fileSharingActive_
        ? "File sharing is on. Others can access shared items."
        : "File sharing is off. Click Start to enable sharing.");
    qd_.drawButton({168, static_cast<int16_t>(width - 98), 188, static_cast<int16_t>(width - 22)},
                   fileSharingActive_ ? "Stop" : "Start", false);

    // 3. Program Linking card (y=220..284)
    MacRect plBox = {220, 12, 284, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(plBox, {248, 249, 255});
    else qd_.fillRect(plBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(plBox);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 238, "Program Linking");
    MacRect plDot = {248, 22, 258, 32};
    if (qd_.colorMode()) {
        qd_.setForeColor(programLinkingActive_ ? RGBColor{40, 176, 72} : RGBColor{164, 168, 178});
        qd_.fillOval(plDot, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(plDot, programLinkingActive_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameOval(plDot);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(38, 257, programLinkingActive_
        ? "Program linking is on. Remote apps can link."
        : "Program linking is off.");
    qd_.drawButton({242, static_cast<int16_t>(width - 98), 262, static_cast<int16_t>(width - 22)},
                   programLinkingActive_ ? "Stop" : "Start", false);
}

void MacDesktop::handleSharingSetupClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    if (lx >= 134 && lx <= width - 22) {
        if (ly >= 56 && ly <= 74) { sharingFocusField_ = 0; return; }
        if (ly >= 82 && ly <= 100) { sharingFocusField_ = 1; return; }
        if (ly >= 108 && ly <= 126) { sharingFocusField_ = 2; return; }
    }
    if (lx >= width - 98 && lx <= width - 22) {
        if (ly >= 168 && ly <= 188) {
            setFileSharingActive(!fileSharingActive_);
            return;
        }
        if (ly >= 242 && ly <= 262) {
            setProgramLinkingActive(!programLinkingActive_);
            return;
        }
    }
}

void MacDesktop::handleSharingSetupKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::SharingSetup) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        sharingFocusField_ = (sharingFocusField_ + 1) % 3;
        dirty_ = true;
        return;
    }
    std::string* target = (sharingFocusField_ == 0) ? &chooserUserName_
                        : (sharingFocusField_ == 1) ? &sharingOwnerPassword_
                        : &sharingMacName_;
    if (ascii == 8) {
        if (!target->empty()) target->pop_back();
    } else if (ascii >= 32 && ascii < 127 && target->size() < 31) {
        target->push_back(static_cast<char>(ascii));
    }
    if (sharingFocusField_ == 0) chooserUserCursor_ = chooserUserName_.size();
    dirty_ = true;
}

// =========================================================================
// Sprint 18: Energy Saver, Sleep Screen, SimpleText Save & App Menu Hide
// =========================================================================


// --- lines 21585..21801 ---
void MacDesktop::openEnergySaver() {
    openOrFocusWindow(DeskWinKind::EnergySaver, "Energy Saver", defaultRectForKind(DeskWinKind::EnergySaver));
}

void MacDesktop::setSystemSleepMin(int m) {
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int best = kSteps[0];
    int bestDiff = std::abs(m - best);
    for (int s : kSteps) {
        if (std::abs(m - s) < bestDiff) { best = s; bestDiff = std::abs(m - s); }
    }
    sysSleepMin_ = best;
    if (!separateDispSleep_) dispSleepMin_ = best;
    dirty_ = true;
}

void MacDesktop::setDisplaySleepMin(int m) {
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int best = kSteps[0];
    int bestDiff = std::abs(m - best);
    for (int s : kSteps) {
        if (std::abs(m - s) < bestDiff) { best = s; bestDiff = std::abs(m - s); }
    }
    dispSleepMin_ = best;
    dirty_ = true;
}

void MacDesktop::setSeparateDisplaySleep(bool on) {
    separateDispSleep_ = on;
    if (!on) dispSleepMin_ = sysSleepMin_;
    dirty_ = true;
}

void MacDesktop::enterSleep() {
    if (sleeping_ || shutDownScreen_ || tb_.isAppRunning() || ppcTb_.isAppRunning()) return;
    screenSaverActive_ = false;
    sleeping_ = true;
    sleepFrame_ = 0;
    openMenu_ = -1;
    openSubmenu_ = -1;
    if (auto* aud = tb_.audio()) aud->playTone(330.0f, 0.05f, 0.10f);
    dirty_ = true;
    render();
}

void MacDesktop::wakeFromSleep() {
    if (!sleeping_) return;
    sleeping_ = false;
    sleepFrame_ = 0;
    idleTicks_ = 0;
    if (auto* aud = tb_.audio()) aud->playTone(520.0f, 0.05f, 0.10f);
    showToast("Macintosh woke from sleep.");
    dirty_ = true;
    render();
}

void MacDesktop::renderSleepScreen() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(sh), static_cast<int16_t>(sw)}, {6, 8, 12});
    else qd_.fillRect({0, 0, static_cast<int16_t>(sh), static_cast<int16_t>(sw)}, QuickDraw::PAT_BLACK);

    // Subtle breathing power LED in bottom-right corner
    double phase = 0.5 + 0.5 * std::sin(static_cast<double>(sleepFrame_) * 0.08);
    int16_t cx = static_cast<int16_t>(sw - 26);
    int16_t cy = static_cast<int16_t>(sh - 22);
    MacRect led = {static_cast<int16_t>(cy - 5), static_cast<int16_t>(cx - 5),
                   static_cast<int16_t>(cy + 5), static_cast<int16_t>(cx + 5)};
    if (qd_.colorMode()) {
        uint8_t g = static_cast<uint8_t>(48 + phase * 192.0);
        uint8_t r = static_cast<uint8_t>(12 + phase * 36.0);
        qd_.setForeColor({r, g, static_cast<uint8_t>(r + 24)});
        qd_.fillOval(led, QuickDraw::PAT_BLACK);
        qd_.setForeColor({92, 100, 118});
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(sh / 2 - 10), 0, static_cast<int16_t>(sh / 2 + 12), static_cast<int16_t>(sw)},
                               "System Sleeping  -  Press any key or click to wake");
        qd_.setForeColor({0, 0, 0});
    } else {
        if (phase > 0.35) qd_.fillOval(led, QuickDraw::PAT_WHITE);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcBic;
        qd_.drawCenteredString({static_cast<int16_t>(sh / 2 - 10), 0, static_cast<int16_t>(sh / 2 + 12), static_cast<int16_t>(sw)},
                               "System Sleeping  -  Press any key or click to wake");
        qd_.state().txMode = srcOr;
    }
}

void MacDesktop::renderEnergySaver(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge: glowing green energy circle
    MacRect badge = {10, 16, 36, 42};
    if (qd_.colorMode()) {
        qd_.setForeColor({44, 152, 76});
        qd_.fillOval(badge, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(badge, QuickDraw::PAT_BLACK);
    }
    qd_.frameOval(badge);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({255, 255, 255});
    else qd_.state().txMode = srcBic;
    qd_.drawCenteredString(badge, "E");
    qd_.state().txMode = srcOr;
    qd_.setForeColor({0, 0, 0});

    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Energy Saver");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 36, "System & Display Sleep Schedule");

    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    static const char* kLabels[5] = {"Never", "5 min", "15 min", "30 min", "1 hr"};
    auto stepIdx = [&](int mins) {
        for (int i = 0; i < 5; ++i) if (kSteps[i] == mins) return i;
        return 0;
    };

    auto drawSlider = [&](int topY, const char* title, int mins, bool enabled) {
        int idx = stepIdx(mins);
        qd_.state().txFont = FONT_CHICAGO;
        if (!enabled && qd_.colorMode()) qd_.setForeColor({132, 136, 148});
        qd_.drawStringAt(20, static_cast<int16_t>(topY + 12), title);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(width - 70), static_cast<int16_t>(topY + 12), kLabels[idx]);

        int x0 = 24;
        int x1 = width - 84;
        int trackY = topY + 26;
        MacRect track = {static_cast<int16_t>(trackY - 3), static_cast<int16_t>(x0),
                         static_cast<int16_t>(trackY + 3), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(track, enabled ? RGBColor{202, 206, 222} : RGBColor{228, 230, 236});
        else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(track);

        for (int i = 0; i < 5; ++i) {
            int tx = x0 + (i * (x1 - x0)) / 4;
            qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY + 5));
            qd_.lineTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY + 9));
            int lw = BitmapFonts::stringWidth(FONT_GENEVA, kLabels[i]);
            int lx = std::clamp(tx - lw / 2, 16, width - 16 - lw);
            qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(trackY + 19), kLabels[i]);
        }

        int kx = x0 + (idx * (x1 - x0)) / 4;
        MacRect knob = {static_cast<int16_t>(trackY - 8), static_cast<int16_t>(kx - 6),
                        static_cast<int16_t>(trackY + 8), static_cast<int16_t>(kx + 6)};
        if (qd_.colorMode()) qd_.fillRectRGB(knob, enabled ? RGBColor{66, 114, 206} : RGBColor{180, 184, 196});
        else qd_.fillRect(knob, enabled ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
        qd_.frameRect(knob);
        qd_.setForeColor({0, 0, 0});
    };

    MacRect card = {48, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    drawSlider(60, "System Sleep:", sysSleepMin_, true);
    qd_.drawCheckbox(22, 122, "Separate timing for display sleep", separateDispSleep_);
    drawSlider(146, "Display Sleep:", separateDispSleep_ ? dispSleepMin_ : sysSleepMin_, separateDispSleep_);

    // Footer status + Sleep Now default button
    qd_.state().txFont = FONT_GENEVA;
    std::string summary = (sysSleepMin_ == 0 && (!separateDispSleep_ || dispSleepMin_ == 0))
        ? "Auto-sleep: Never"
        : ("System: " + std::string(kLabels[stepIdx(sysSleepMin_)]) +
           "  |  Display: " + std::string(kLabels[stepIdx(separateDispSleep_ ? dispSleepMin_ : sysSleepMin_)]));
    qd_.drawStringAt(16, static_cast<int16_t>(height - 19), summary);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 114),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 16)}, "Sleep Now", true);
}

void MacDesktop::handleEnergySaverClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int x0 = 24;
    int x1 = width - 84;
    auto pickStep = [&](int px) {
        int span = std::max(1, x1 - x0);
        int t = std::clamp(static_cast<int>(std::lround(static_cast<double>(px - x0) * 4.0 / span)), 0, 4);
        return kSteps[t];
    };

    // System Sleep slider (y = 74..108)
    if (lx >= x0 - 10 && lx <= x1 + 10 && ly >= 74 && ly <= 108) {
        setSystemSleepMin(pickStep(lx));
        return;
    }
    // Separate display sleep checkbox (y = 118..138)
    if (lx >= 18 && lx <= width - 20 && ly >= 118 && ly <= 138) {
        setSeparateDisplaySleep(!separateDispSleep_);
        return;
    }
    // Display Sleep slider (y = 160..194)
    if (separateDispSleep_ && lx >= x0 - 10 && lx <= x1 + 10 && ly >= 160 && ly <= 194) {
        setDisplaySleepMin(pickStep(lx));
        return;
    }
    // Sleep Now button
    if (ly >= height - 34 && ly <= height - 12 && lx >= width - 114 && lx <= width - 16) {
        enterSleep();
    }
}


// --- lines 21896..22056 ---
void MacDesktop::openTcpIp() {
    openOrFocusWindow(DeskWinKind::TcpIp, "TCP/IP", defaultRectForKind(DeskWinKind::TcpIp));
}

static bool isValidIPv4(const std::string& ip) {
    int parts = 0;
    size_t i = 0;
    while (i < ip.size()) {
        if (!std::isdigit(static_cast<unsigned char>(ip[i]))) return false;
        int val = 0, digits = 0;
        while (i < ip.size() && std::isdigit(static_cast<unsigned char>(ip[i]))) {
            val = val * 10 + (ip[i++] - '0');
            if (++digits > 3 || val > 255) return false;
        }
        parts++;
        if (i < ip.size()) {
            if (ip[i++] != '.' || i == ip.size()) return false;
        }
    }
    return parts == 4;
}

std::string MacDesktop::testTcpIpConnection() {
    if (tcpConfigure_ == "Manually" && !isValidIPv4(tcpIpAddress_)) {
        tcpStatusMsg_ = "Error: Invalid manual IPv4 address '" + tcpIpAddress_ + "'.";
    } else if (tcpConfigure_ == "Manually" && !isValidIPv4(tcpSubnetMask_)) {
        tcpStatusMsg_ = "Error: Invalid subnet mask '" + tcpSubnetMask_ + "'.";
    } else {
        std::string shownIp = tcpIpAddress_.empty() ? "192.168.1.42" : tcpIpAddress_;
        tcpStatusMsg_ = "Connected via " + tcpConnectVia_ + " (" + tcpConfigure_ + ") - " + shownIp + " [Online]";
    }
    showToast(tcpStatusMsg_);
    dirty_ = true;
    return tcpStatusMsg_;
}

void MacDesktop::renderTcpIp(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge
    MacRect badge = {10, 14, 36, 42};
    if (qd_.colorMode()) {
        qd_.setForeColor({42, 102, 186});
        qd_.fillRoundRect(badge, 6, 6, QuickDraw::PAT_BLACK);
        qd_.setForeColor({255, 255, 255});
    } else {
        qd_.fillRoundRect(badge, 6, 6, QuickDraw::PAT_BLACK);
        qd_.state().txMode = srcBic;
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(badge, "IP");
    qd_.state().txMode = srcOr;
    qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "TCP/IP  (Open Transport)");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 36, "Network Interface, Addressing & Diagnostics");

    MacRect card = {46, 12, static_cast<int16_t>(height - 46), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // Connect via & Configure selectors (pop-up style buttons)
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(22, 70, "Connect via:");
    qd_.drawButton({56, 142, 76, static_cast<int16_t>(width - 26)}, tcpConnectVia_ + "  v", false);

    qd_.drawStringAt(22, 98, "Configure:");
    qd_.drawButton({84, 142, 104, static_cast<int16_t>(width - 26)}, tcpConfigure_ + "  v", false);

    qd_.moveTo(20, 114); qd_.lineTo(static_cast<int16_t>(width - 22), 114);

    auto drawField = [&](int idx, int y, const char* lbl, const std::string& val) {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(22, static_cast<int16_t>(y + 13), lbl);
        MacRect fr = {static_cast<int16_t>(y), 142, static_cast<int16_t>(y + 19), static_cast<int16_t>(width - 26)};
        qd_.fillRect(fr, QuickDraw::PAT_WHITE);
        qd_.frameRect(fr);
        bool foc = active && (tcpFocusField_ == idx);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(fr.top - 1), static_cast<int16_t>(fr.left - 1),
                           static_cast<int16_t>(fr.bottom + 1), static_cast<int16_t>(fr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = val + ((foc && caretVisible()) ? "|" : "");
        qd_.drawStringAt(static_cast<int16_t>(fr.left + 6), static_cast<int16_t>(y + 13), shown);
    };

    drawField(0, 124, "IP Address:",       tcpIpAddress_);
    drawField(1, 150, "Subnet Mask:",      tcpSubnetMask_);
    drawField(2, 176, "Router Address:",   tcpRouter_);
    drawField(3, 202, "Name Server Addr:", tcpNameServers_);

    // Live status readout strip
    MacRect stBox = {230, 22, 252, static_cast<int16_t>(width - 24)};
    if (qd_.colorMode()) qd_.fillRectRGB(stBox, {236, 240, 250});
    else qd_.fillRect(stBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(stBox);
    std::string statusShown = tcpStatusMsg_;
    int maxSW = (stBox.right - stBox.left) - 12;
    while (statusShown.size() > 6 && BitmapFonts::stringWidth(FONT_GENEVA, statusShown) > maxSW) statusShown.pop_back();
    qd_.drawStringAt(28, 244, statusShown);

    // Footer buttons
    qd_.drawButton({static_cast<int16_t>(height - 34), 14, static_cast<int16_t>(height - 12), 146}, "Test Connection", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 96), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleTcpIpClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (lx >= 142 && lx <= width - 26) {
        if (ly >= 56 && ly <= 76) {
            setTcpConnectVia(tcpConnectVia_ == "Ethernet" ? "PPP" : "Ethernet");
            return;
        }
        if (ly >= 84 && ly <= 104) {
            setTcpConfigure(tcpConfigure_ == "Using DHCP Server" ? "Manually" : "Using DHCP Server");
            return;
        }
        if (ly >= 124 && ly <= 143) { tcpFocusField_ = 0; return; }
        if (ly >= 150 && ly <= 169) { tcpFocusField_ = 1; return; }
        if (ly >= 176 && ly <= 195) { tcpFocusField_ = 2; return; }
        if (ly >= 202 && ly <= 221) { tcpFocusField_ = 3; return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= 14 && lx <= 146) { testTcpIpConnection(); return; }
        if (lx >= width - 96 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}

void MacDesktop::handleTcpIpKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TcpIp) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        tcpFocusField_ = (tcpFocusField_ + 1) % 4;
        dirty_ = true;
        return;
    }
    std::string* target = (tcpFocusField_ == 0) ? &tcpIpAddress_
                        : (tcpFocusField_ == 1) ? &tcpSubnetMask_
                        : (tcpFocusField_ == 2) ? &tcpRouter_
                        : &tcpNameServers_;
    if (ascii == 8) {
        if (!target->empty()) target->pop_back();
    } else if (ascii >= 32 && ascii < 127 && target->size() < 40) {
        target->push_back(static_cast<char>(ascii));
    }
    dirty_ = true;
}


// --- lines 22057..22188 ---
void MacDesktop::openLabelsPanel() {
    openOrFocusWindow(DeskWinKind::LabelsCP, "Labels", defaultRectForKind(DeskWinKind::LabelsCP));
}

std::string MacDesktop::customLabelName(int idx) const {
    if (idx < 0 || idx >= 7) return "None";
    return labelNames_[static_cast<size_t>(idx)];
}

void MacDesktop::setCustomLabelName(int idx, const std::string& name) {
    if (idx < 0 || idx >= 7 || name.empty()) return;
    labelNames_[static_cast<size_t>(idx)] = name;
    gLiveLabelNames[static_cast<size_t>(idx)] = name;
    dirty_ = true;
}

uint8_t MacDesktop::customLabelColorIdx(int idx) const {
    if (idx < 0 || idx >= 7) return 0;
    return labelColorIdx_[static_cast<size_t>(idx)];
}

void MacDesktop::setCustomLabelColorIdx(int idx, uint8_t colorIdx) {
    if (idx < 0 || idx >= 7) return;
    uint8_t c = static_cast<uint8_t>(colorIdx & 7u);
    labelColorIdx_[static_cast<size_t>(idx)] = c;
    gLiveLabelColors[static_cast<size_t>(idx)] = c;
    dirty_ = true;
}

void MacDesktop::renderLabelsPanel(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(16, 20, "Labels");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 34, "Click a swatch to cycle colors, or click text to rename:");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    for (int i = 0; i < 7; ++i) {
        int ry = 54 + i * 29;
        // Color swatch
        MacRect sw = {static_cast<int16_t>(ry), 22, static_cast<int16_t>(ry + 18), 54};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kLabelSwatchPalette[labelColorIdx_[static_cast<size_t>(i)] & 7u]);
        else qd_.fillRect(sw, QuickDraw::PAT_DKGRAY);
        qd_.frameRect(sw);

        // Editable name box
        MacRect nr = {static_cast<int16_t>(ry), 64, static_cast<int16_t>(ry + 18), static_cast<int16_t>(width - 24)};
        qd_.fillRect(nr, QuickDraw::PAT_WHITE);
        qd_.frameRect(nr);
        bool foc = active && (labelsFocusIdx_ == i);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(nr.top - 1), static_cast<int16_t>(nr.left - 1),
                           static_cast<int16_t>(nr.bottom + 1), static_cast<int16_t>(nr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = labelNames_[static_cast<size_t>(i)] + ((foc && caretVisible()) ? "|" : "");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(70, static_cast<int16_t>(ry + 13), shown);
    }

    qd_.drawButton({static_cast<int16_t>(height - 32), 14, static_cast<int16_t>(height - 10), 126}, "Reset Defaults", false);
    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88), static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleLabelsPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    for (int i = 0; i < 7; ++i) {
        int ry = 54 + i * 29;
        if (ly >= ry && ly <= ry + 18) {
            if (lx >= 22 && lx <= 54) {
                setCustomLabelColorIdx(i, static_cast<uint8_t>((labelColorIdx_[static_cast<size_t>(i)] + 1) & 7u));
                return;
            }
            if (lx >= 64 && lx <= width - 24) {
                labelsFocusIdx_ = i;
                return;
            }
        }
    }
    if (ly >= height - 32 && ly <= height - 10) {
        if (lx >= 14 && lx <= 126) {
            static const char* kDefs[7] = {"Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"};
            for (int i = 0; i < 7; ++i) {
                setCustomLabelName(i, kDefs[i]);
                setCustomLabelColorIdx(i, static_cast<uint8_t>(i));
            }
            showToast("Labels reset to Mac OS 7.5.5 defaults.");
            return;
        }
        if (lx >= width - 88 && lx <= width - 14) {
            closeWindow(w.id);
        }
    }
}

void MacDesktop::handleLabelsPanelKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::LabelsCP) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        labelsFocusIdx_ = (labelsFocusIdx_ < 0) ? 0 : ((labelsFocusIdx_ + 1) % 7);
        dirty_ = true;
        return;
    }
    if (labelsFocusIdx_ < 0 || labelsFocusIdx_ >= 7) return;
    std::string cur = labelNames_[static_cast<size_t>(labelsFocusIdx_)];
    if (ascii == 8) {
        if (!cur.empty()) cur.pop_back();
    } else if (ascii >= 32 && ascii < 127 && cur.size() < 20) {
        cur.push_back(static_cast<char>(ascii));
    }
    labelNames_[static_cast<size_t>(labelsFocusIdx_)] = cur;
    gLiveLabelNames[static_cast<size_t>(labelsFocusIdx_)] = cur.empty() ? "Label" : cur;
    dirty_ = true;
}


// --- lines 22282..22503 ---
void MacDesktop::openNumbersPanel() {
    openOrFocusWindow(DeskWinKind::NumbersCP, "Numbers", defaultRectForKind(DeskWinKind::NumbersCP));
}

void MacDesktop::applyNumberRegionPreset(const std::string& region) {
    numFormatRegion_ = region;
    if (region == "U.S.") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "$"; numCurrencyPrefix_ = true; numMetricUnits_ = false;
    } else if (region == "U.K.") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "\xA3"; numCurrencyPrefix_ = true; numMetricUnits_ = true;
    } else if (region == "France") {
        numDecimalSep_ = ','; numThousandsSep_ = ' '; numCurrencySym_ = "\xDB"; numCurrencyPrefix_ = false; numMetricUnits_ = true;
    } else if (region == "Germany") {
        numDecimalSep_ = ','; numThousandsSep_ = '.'; numCurrencySym_ = "\xDB"; numCurrencyPrefix_ = false; numMetricUnits_ = true;
    } else if (region == "Japan") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "\xB4"; numCurrencyPrefix_ = true; numMetricUnits_ = true;
    }
    dirty_ = true;
}

void MacDesktop::setNumberFormat(const std::string& region, char decSep, char thouSep,
                                 const std::string& currSym, bool prefix, bool metric) {
    numFormatRegion_ = region.empty() ? "Custom" : region;
    numDecimalSep_ = decSep;
    numThousandsSep_ = thouSep;
    numCurrencySym_ = currSym.empty() ? "$" : currSym;
    numCurrencyPrefix_ = prefix;
    numMetricUnits_ = metric;
    dirty_ = true;
}

std::string MacDesktop::formatLocalizedNumber(double value, int decimals) const {
    bool neg = value < 0.0;
    double absV = std::fabs(value);
    decimals = std::clamp(decimals, 0, 6);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, absV);
    std::string raw(buf);
    size_t dot = raw.find('.');
    std::string intPart = (dot == std::string::npos) ? raw : raw.substr(0, dot);
    std::string fracPart = (dot == std::string::npos) ? std::string() : raw.substr(dot + 1);

    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(intPart.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && (cnt % 3) == 0 && numThousandsSep_ != '\0') {
            grouped.push_back(numThousandsSep_);
        }
        grouped.push_back(intPart[static_cast<size_t>(i)]);
        cnt++;
    }
    std::reverse(grouped.begin(), grouped.end());
    std::string out = neg ? "-" : "";
    out += grouped;
    if (!fracPart.empty()) {
        out.push_back(numDecimalSep_);
        out += fracPart;
    }
    return out;
}

std::string MacDesktop::formatLocalizedCurrency(double value) const {
    std::string num = formatLocalizedNumber(std::fabs(value), 2);
    std::string neg = (value < 0.0) ? "-" : "";
    if (numCurrencyPrefix_) return neg + numCurrencySym_ + num;
    return neg + num + " " + numCurrencySym_;
}

std::string MacDesktop::formatCalcDisplayLocalized() const {
    if (calcDisplay_.empty()) return "0";
    bool neg = (!calcDisplay_.empty() && calcDisplay_[0] == '-');
    std::string body = neg ? calcDisplay_.substr(1) : calcDisplay_;
    size_t dot = body.find('.');
    std::string intPart = (dot == std::string::npos) ? body : body.substr(0, dot);
    std::string fracPart = (dot == std::string::npos) ? std::string() : body.substr(dot + 1);
    bool trailingDot = (dot != std::string::npos && fracPart.empty());
    // Format integer grouping only when all digits
    bool allDigits = !intPart.empty();
    for (char c : intPart) if (!std::isdigit(static_cast<unsigned char>(c))) allDigits = false;
    if (!allDigits) return calcDisplay_;

    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(intPart.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && (cnt % 3) == 0 && numThousandsSep_ != '\0') grouped.push_back(numThousandsSep_);
        grouped.push_back(intPart[static_cast<size_t>(i)]);
        cnt++;
    }
    std::reverse(grouped.begin(), grouped.end());
    std::string out = (neg ? "-" : "") + grouped;
    if (trailingDot) out.push_back(numDecimalSep_);
    else if (!fracPart.empty()) { out.push_back(numDecimalSep_); out += fracPart; }
    return out;
}

void MacDesktop::renderNumbersPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(16, 20, "Numbers");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 34, "Region, Separators, Currency & Measurement Units");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // Region preset buttons (6 pills across row)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(20, 62, "Region:");
    static const char* kRegions[6] = {"U.S.", "U.K.", "France", "Germany", "Japan", "Custom"};
    int rw = (width - 102) / 6;
    for (int i = 0; i < 6; ++i) {
        int x0 = 80 + i * rw;
        int x1 = x0 + rw - 4;
        bool sel = (numFormatRegion_ == kRegions[i]);
        MacRect rb = {49, static_cast<int16_t>(x0), 67, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(rb, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(rb, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(rb);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(rb, kRegions[i]);
        qd_.state().txMode = srcOr;
    }

    auto drawSeg = [&](int x0, int x1, int y0, const std::string& lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 18), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    // Separators
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(20, 94, "Decimal:");
    drawSeg(92, 134, 80, ".", numDecimalSep_ == '.');
    drawSeg(138, 180, 80, ",", numDecimalSep_ == ',');

    qd_.drawStringAt(208, 94, "Thousands:");
    drawSeg(278, 314, 80, ",", numThousandsSep_ == ',');
    drawSeg(318, 354, 80, ".", numThousandsSep_ == '.');
    drawSeg(358, 404, 80, "Space", numThousandsSep_ == ' ');

    // Currency symbol & placement
    qd_.drawStringAt(20, 124, "Currency:");
    static const char* kCurrSyms[4] = {"$", "\xA3", "\xDB", "\xB4"};
    for (int i = 0; i < 4; ++i) {
        drawSeg(92 + i * 38, 126 + i * 38, 110, kCurrSyms[i], numCurrencySym_ == kCurrSyms[i]);
    }
    drawSeg(266, 332, 110, "Prefix", numCurrencyPrefix_);
    drawSeg(336, 404, 110, "Suffix", !numCurrencyPrefix_);

    // Measurement units
    qd_.drawStringAt(20, 154, "Units:");
    drawSeg(92, 200, 140, "U.S. (mi / F)", !numMetricUnits_);
    drawSeg(208, 326, 140, "Metric (km / C)", numMetricUnits_);

    // Live formatted preview card
    MacRect pv = {178, 22, 250, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(pv, {236, 240, 252});
    else qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(32, 196, "Live Preview:");
    qd_.drawStringAt(32, 218, "Number:   " + formatLocalizedNumber(1234567.89, 2));
    qd_.drawStringAt(32, 238, "Currency: " + formatLocalizedCurrency(1234.56));

    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleNumbersPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 49 && ly <= 67) {
        static const char* kRegions[6] = {"U.S.", "U.K.", "France", "Germany", "Japan", "Custom"};
        int rw = (width - 102) / 6;
        for (int i = 0; i < 6; ++i) {
            int x0 = 80 + i * rw;
            int x1 = x0 + rw - 4;
            if (lx >= x0 && lx <= x1) { applyNumberRegionPreset(kRegions[i]); return; }
        }
    }
    if (ly >= 80 && ly <= 98) {
        if (lx >= 92 && lx <= 134) { numDecimalSep_ = '.'; numFormatRegion_ = "Custom"; return; }
        if (lx >= 138 && lx <= 180) { numDecimalSep_ = ','; numFormatRegion_ = "Custom"; return; }
        if (lx >= 278 && lx <= 314) { numThousandsSep_ = ','; numFormatRegion_ = "Custom"; return; }
        if (lx >= 318 && lx <= 354) { numThousandsSep_ = '.'; numFormatRegion_ = "Custom"; return; }
        if (lx >= 358 && lx <= 404) { numThousandsSep_ = ' '; numFormatRegion_ = "Custom"; return; }
    }
    if (ly >= 110 && ly <= 128) {
        static const char* kCurrSyms[4] = {"$", "\xA3", "\xDB", "\xB4"};
        for (int i = 0; i < 4; ++i) {
            if (lx >= 92 + i * 38 && lx <= 126 + i * 38) { numCurrencySym_ = kCurrSyms[i]; numFormatRegion_ = "Custom"; return; }
        }
        if (lx >= 266 && lx <= 332) { numCurrencyPrefix_ = true; numFormatRegion_ = "Custom"; return; }
        if (lx >= 336 && lx <= 404) { numCurrencyPrefix_ = false; numFormatRegion_ = "Custom"; return; }
    }
    if (ly >= 140 && ly <= 158) {
        if (lx >= 92 && lx <= 200) { numMetricUnits_ = false; return; }
        if (lx >= 208 && lx <= 326) { numMetricUnits_ = true; return; }
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 22504..22611 ---
static const std::vector<std::string>& startupCatalog() {
    static const std::vector<std::string> kItems = {
        "Launcher", "Stickies", "Calculator", "AppleCD Audio Player", "SimpleText"
    };
    return kItems;
}

void MacDesktop::openStartupItems() {
    openOrFocusWindow(DeskWinKind::StartupItems, "Startup Items", defaultRectForKind(DeskWinKind::StartupItems));
}

void MacDesktop::setStartupItems(const std::vector<std::string>& items) {
    startupItems_ = items;
    dirty_ = true;
}

bool MacDesktop::isStartupItemEnabled(const std::string& name) const {
    return std::find(startupItems_.begin(), startupItems_.end(), name) != startupItems_.end();
}

void MacDesktop::setStartupItemEnabled(const std::string& name, bool enabled) {
    auto it = std::find(startupItems_.begin(), startupItems_.end(), name);
    if (enabled && it == startupItems_.end()) startupItems_.push_back(name);
    else if (!enabled && it != startupItems_.end()) startupItems_.erase(it);
    dirty_ = true;
}

int MacDesktop::runStartupItemsIfAllowed() {
    if (extensionsOffBoot_) return 0; // Shift held at boot skips Startup Items!
    int launched = 0;
    for (const auto& name : startupItems_) {
        if (name == "Launcher") {
            openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
            launched++;
        } else if (name == "Stickies") {
            openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
            launched++;
        } else if (name == "Calculator") {
            openOrFocusWindow(DeskWinKind::Calculator, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
            launched++;
        } else if (name == "AppleCD Audio Player") {
            openOrFocusWindow(DeskWinKind::AudioCDPlayer, "AppleCD Audio Player", defaultRectForKind(DeskWinKind::AudioCDPlayer));
            launched++;
        } else if (name == "SimpleText") {
            openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
            launched++;
        }
    }
    return launched;
}

void MacDesktop::renderStartupItems(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), 14, 7, false);
    else qd_.drawIcon32(iconFolder().img, iconFolder().mask, 14, 7, false);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Startup Items");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Checked items auto-launch on normal boot (Shift skips).");

    MacRect card = {46, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    const auto& cat = startupCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        int ry = 60 + static_cast<int>(i) * 32;
        qd_.drawCheckbox(24, ry, cat[i], isStartupItemEnabled(cat[i]));
        if (i + 1 < cat.size() && qd_.colorMode()) {
            qd_.setForeColor({226, 230, 242});
            qd_.moveTo(20, static_cast<int16_t>(ry + 22));
            qd_.lineTo(static_cast<int16_t>(width - 22), static_cast<int16_t>(ry + 22));
            qd_.setForeColor({0, 0, 0});
        }
    }

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, static_cast<int16_t>(height - 17),
                     std::to_string(startupItems_.size()) + " item(s) enabled");
    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleStartupItemsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    const auto& cat = startupCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        int ry = 60 + static_cast<int>(i) * 32;
        if (lx >= 20 && lx <= width - 20 && ly >= ry - 4 && ly <= ry + 18) {
            setStartupItemEnabled(cat[i], !isStartupItemEnabled(cat[i]));
            return;
        }
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 22677..22856 ---
// Sprint 21: Color Control Panel (Highlight & Window Tint + WindowShade Sound)
// =========================================================================

struct NamedRGB { const char* name; RGBColor rgb; };

static const NamedRGB kHighlightColors[6] = {
    {"Sky Blue",  {176, 210, 255}},
    {"Lavender",  {214, 192, 255}},
    {"Gold",      {255, 228, 146}},
    {"Mint",      {174, 238, 198}},
    {"Rose",      {255, 192, 208}},
    {"Graphite",  {202, 206, 214}},
};

static const NamedRGB kWindowColors[5] = {
    {"Platinum",     {224, 226, 238}},
    {"Classic Blue", {194, 212, 242}},
    {"Sage",         {198, 224, 204}},
    {"Warm Gold",    {238, 226, 194}},
    {"Lilac",        {224, 208, 242}},
};

void MacDesktop::openColorPanel() {
    openOrFocusWindow(DeskWinKind::ColorCP, "Color", defaultRectForKind(DeskWinKind::ColorCP));
}

void MacDesktop::setHighlightColorName(const std::string& name) {
    for (const auto& c : kHighlightColors) {
        if (name == c.name) { highlightColorName_ = c.name; dirty_ = true; return; }
    }
}

RGBColor MacDesktop::highlightColorRGB() const {
    for (const auto& c : kHighlightColors) {
        if (highlightColorName_ == c.name) return c.rgb;
    }
    return kHighlightColors[0].rgb;
}

void MacDesktop::setWindowColorName(const std::string& name) {
    for (const auto& c : kWindowColors) {
        if (name == c.name) { windowColorName_ = c.name; dirty_ = true; return; }
    }
}

RGBColor MacDesktop::windowColorRGB() const {
    for (const auto& c : kWindowColors) {
        if (windowColorName_ == c.name) return c.rgb;
    }
    return kWindowColors[0].rgb;
}

void MacDesktop::renderColorPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header rainbow badge
    for (int i = 0; i < 6; ++i) {
        MacRect stripe = {static_cast<int16_t>(10 + i * 4), 14, static_cast<int16_t>(14 + i * 4), 42};
        if (qd_.colorMode()) qd_.fillRectRGB(stripe, kHighlightColors[i].rgb);
        else qd_.fillRect(stripe, (i & 1) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameRect({10, 14, 34, 42});
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Color");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Highlight Color, Window Tint & WindowShade Sound");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // 1. Highlight Color swatches (6)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 62, "Highlight Color:  " + highlightColorName_);
    int hw = (width - 54) / 6;
    for (int i = 0; i < 6; ++i) {
        int x0 = 22 + i * (hw + 2);
        MacRect sw = {70, static_cast<int16_t>(x0), 96, static_cast<int16_t>(x0 + hw - 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kHighlightColors[i].rgb);
        else qd_.fillRect(sw, QuickDraw::PAT_LTGRAY);
        bool sel = (highlightColorName_ == kHighlightColors[i].name);
        qd_.frameRect(sw);
        if (sel) {
            qd_.frameRect({68, static_cast<int16_t>(x0 - 2), 98, static_cast<int16_t>(x0 + hw)});
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({98, static_cast<int16_t>(x0 - 4), 112, static_cast<int16_t>(x0 + hw + 2)}, kHighlightColors[i].name);
    }

    // 2. Window Color tint swatches (5)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 130, "Window Color:  " + windowColorName_);
    int ww = (width - 52) / 5;
    for (int i = 0; i < 5; ++i) {
        int x0 = 22 + i * (ww + 2);
        MacRect sw = {138, static_cast<int16_t>(x0), 162, static_cast<int16_t>(x0 + ww - 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kWindowColors[i].rgb);
        else qd_.fillRect(sw, QuickDraw::PAT_WHITE);
        bool sel = (windowColorName_ == kWindowColors[i].name);
        qd_.frameRect(sw);
        if (sel) {
            qd_.frameRect({136, static_cast<int16_t>(x0 - 2), 164, static_cast<int16_t>(x0 + ww)});
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({164, static_cast<int16_t>(x0 - 4), 178, static_cast<int16_t>(x0 + ww + 2)}, kWindowColors[i].name);
    }

    // 3. Live Sample Text Highlight & Mini Window Bar Preview
    MacRect pv = {184, 22, 232, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(pv, windowColorRGB());
    else qd_.fillRect(pv, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(pv);
    // Mini titlebar strip
    qd_.fillRect({185, 23, 198, static_cast<int16_t>(width - 23)}, QuickDraw::PAT_WHITE);
    for (int yy = 187; yy <= 195; yy += 2) {
        qd_.moveTo(26, static_cast<int16_t>(yy)); qd_.lineTo(static_cast<int16_t>(width - 26), static_cast<int16_t>(yy));
    }
    MacRect hlSample = {204, 34, 222, static_cast<int16_t>(width - 34)};
    qd_.fillRect(hlSample, QuickDraw::PAT_WHITE);
    qd_.frameRect(hlSample);
    const char* samplePrefix = "Sample:  ";
    const char* sampleMid = "Highlighted classic text";
    int sx0 = 40 + BitmapFonts::stringWidth(FONT_GENEVA, samplePrefix) - 1;
    int sx1 = sx0 + BitmapFonts::stringWidth(FONT_GENEVA, sampleMid) + 2;
    MacRect selBand = {206, static_cast<int16_t>(sx0), 220, static_cast<int16_t>(sx1)};
    if (qd_.colorMode()) qd_.fillRectRGB(selBand, highlightColorRGB());
    else qd_.fillRect(selBand, QuickDraw::PAT_LTGRAY);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 217, "Sample:  Highlighted classic text  preview");

    // 4. WindowShade mechanical sound toggle
    qd_.drawCheckbox(22, 246, "Play sound on WindowShade collapse/expand", windowShadeSoundEnabled_);

    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleColorPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 68 && ly <= 112) {
        int hw = (width - 54) / 6;
        for (int i = 0; i < 6; ++i) {
            int x0 = 22 + i * (hw + 2);
            if (lx >= x0 && lx <= x0 + hw - 2) {
                setHighlightColorName(kHighlightColors[i].name);
                return;
            }
        }
    }
    if (ly >= 136 && ly <= 178) {
        int ww = (width - 52) / 5;
        for (int i = 0; i < 5; ++i) {
            int x0 = 22 + i * (ww + 2);
            if (lx >= x0 && lx <= x0 + ww - 2) {
                setWindowColorName(kWindowColors[i].name);
                return;
            }
        }
    }
    if (ly >= 242 && ly <= 262 && lx >= 18 && lx <= width - 20) {
        setWindowShadeSoundEnabled(!windowShadeSoundEnabled_);
        return;
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

// =========================================================================
// Sprint 22 & 29: Desktop Patterns & Pictures (12 patterns + 6 wallpapers + custom image)

// --- lines 23898..24069 ---
void MacDesktop::openSpeechPanel() {
    openOrFocusWindow(DeskWinKind::SpeechCP, "Speech", defaultRectForKind(DeskWinKind::SpeechCP));
}

void MacDesktop::setSpeechRateWpm(int wpm) {
    speechRate_ = std::clamp(wpm, 100, 260);
    dirty_ = true;
}

void MacDesktop::setSimpleTextVoiceByName(const std::string& name) {
    std::string target = toLowerCopy(name);
    for (int i = 0; i < 4; ++i) {
        if (toLowerCopy(speechVoiceName(i)) == target) {
            setSimpleTextVoice(i);
            return;
        }
    }
}

bool MacDesktop::testSpeechVoice() {
    static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
    const std::string sample = "Hello from Mac OS 7.5.5 PlainTalk.";
    double wpm = static_cast<double>(std::clamp(speechRate_, 100, 260));
    double secs = 0.0;
    if (auto* aud = tb_.audio()) {
        secs = aud->playSpeech(sample, speechVoice_, wpm, kPitch[std::clamp(speechVoice_, 0, 3)]);
    } else {
        secs = MacAudio::estimateSpeechSeconds(sample, wpm);
    }
    speakingTicks_ = std::max(30, static_cast<int>(secs * 60.0));
    lastSpokenText_ = sample;
    showToast(std::string("Testing voice: ") + speechVoiceName(speechVoice_) + " (" + std::to_string(speechRate_) + " wpm)");
    dirty_ = true;
    return true;
}

void MacDesktop::updateSpeechRateSliderAt(int lx) {
    int rel = std::clamp(lx - 96, 0, 208);
    speechRate_ = 100 + (rel * 160 + 104) / 208;
    dirty_ = true;
}

void MacDesktop::renderSpeechPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge + speaker icon
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {238, 244, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({18, 19, 26, 25}, QuickDraw::PAT_BLACK);
    qd_.moveTo(25, 18); qd_.lineTo(30, 14); qd_.lineTo(30, 30); qd_.lineTo(25, 26);
    qd_.moveTo(33, 18); qd_.lineTo(35, 22); qd_.lineTo(33, 26);
    qd_.moveTo(36, 15); qd_.lineTo(39, 22); qd_.lineTo(36, 29);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Speech");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "PlainTalk Voice, Rate & Talking Alerts");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            MacRect dot = {static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                           static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)};
            qd_.fillOval(dot, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 64, std::string("Voice:  ") + speechVoiceName(speechVoice_));
    drawRadio(24,  74, "Fred (Classic Male)",     speechVoice_ == 0);
    drawRadio(206, 74, "Victoria (Clear Female)", speechVoice_ == 1);
    drawRadio(24,  96, "Zarvox (Robot Synth)",    speechVoice_ == 2);
    drawRadio(206, 96, "Trinoids (Sci-Fi Buzz)",  speechVoice_ == 3);

    qd_.moveTo(22, 120); qd_.lineTo(static_cast<int16_t>(width - 22), 120);

    // Speaking Rate slider (100..260 wpm)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 138, "Speaking Rate:");
    MacRect ratePill = {126, static_cast<int16_t>(width - 96), 144, static_cast<int16_t>(width - 24)};
    if (qd_.colorMode()) qd_.fillRectRGB(ratePill, {232, 238, 252});
    else qd_.fillRect(ratePill, QuickDraw::PAT_WHITE);
    qd_.frameRect(ratePill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(ratePill, std::to_string(speechRate_) + " wpm");

    qd_.drawStringAt(24, 165, "Slow (100)");
    qd_.drawStringAt(312, 165, "Fast (260)");
    MacRect track = {158, 96, 164, 304};
    if (qd_.colorMode()) qd_.fillRectRGB(track, {212, 218, 232});
    else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(track);
    int thumbX = 96 + ((speechRate_ - 100) * 208) / 160;
    MacRect thumb = {151, static_cast<int16_t>(thumbX - 6), 171, static_cast<int16_t>(thumbX + 6)};
    if (qd_.colorMode()) qd_.fillRectRGB(thumb, {244, 246, 252});
    else qd_.fillRect(thumb, QuickDraw::PAT_WHITE);
    qd_.frameRect(thumb);
    qd_.moveTo(static_cast<int16_t>(thumbX), 154); qd_.lineTo(static_cast<int16_t>(thumbX), 168);

    qd_.moveTo(22, 182); qd_.lineTo(static_cast<int16_t>(width - 22), 182);

    // Talking Alerts
    qd_.drawCheckbox(24, 194, "Speak the alert text", speakAlerts_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 222, "Reads system alerts aloud with the active voice.");
    qd_.drawStringAt(40, 236, "Synced live with SimpleText PlainTalk Speech.");

    // Bottom buttons
    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 120}, "Test Voice", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleSpeechPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 70 && ly <= 90) {
        if (lx >= 20 && lx <= 198) { setSimpleTextVoice(0); return; }
        if (lx >= 202 && lx <= width - 16) { setSimpleTextVoice(1); return; }
    }
    if (ly >= 92 && ly <= 112) {
        if (lx >= 20 && lx <= 198) { setSimpleTextVoice(2); return; }
        if (lx >= 202 && lx <= width - 16) { setSimpleTextVoice(3); return; }
    }
    if (ly >= 146 && ly <= 176 && lx >= 88 && lx <= 312) {
        dragSpeechRateSlider_ = true;
        updateSpeechRateSliderAt(lx);
        return;
    }
    if (ly >= 190 && ly <= 212 && lx >= 20 && lx <= width - 20) {
        speakAlerts_ = !speakAlerts_;
        showToast(speakAlerts_ ? "Talking Alerts enabled." : "Talking Alerts disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 120) {
            testSpeechVoice();
            return;
        }
        if (lx >= width - 90 && lx <= width - 14) {
            closeWindow(w.id);
            return;
        }
    }
}

// =========================================================================
// Sprint 23: Apple Menu Options, Easy Access, CloseView 2x & Font Suitcase
// =========================================================================


// --- lines 24070..24201 ---
void MacDesktop::openAppleMenuOptions() {
    openOrFocusWindow(DeskWinKind::AppleMenuOpt, "Apple Menu Options", defaultRectForKind(DeskWinKind::AppleMenuOpt));
}

void MacDesktop::setAppleSubmenusEnabled(bool on) {
    appleSubmenus_ = on;
    if (!on) { openSubmenu_ = -1; hoverSubmenuItem_ = -1; }
    dirty_ = true;
}

void MacDesktop::setRecentAppsMax(int maxItems) {
    recentAppsMax_ = std::clamp(maxItems, 5, 20);
    if (recentApps_.size() > static_cast<size_t>(recentAppsMax_)) {
        recentApps_.resize(static_cast<size_t>(recentAppsMax_));
    }
    dirty_ = true;
}

void MacDesktop::setRecentDocsMax(int maxItems) {
    recentDocsMax_ = std::clamp(maxItems, 5, 20);
    if (recentDocs_.size() > static_cast<size_t>(recentDocsMax_)) {
        recentDocs_.resize(static_cast<size_t>(recentDocsMax_));
    }
    dirty_ = true;
}

void MacDesktop::renderAppleMenuOptions(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {250, 251, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    if (qd_.colorMode()) qd_.drawRainbowApple(22, 16);
    else qd_.drawStringAt(23, 27, "A");

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Apple Menu Options");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Submenus & Recently Used Items");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 66, "Submenus:");
    drawRadio(24, 76, "On  (Cascading menus in Apple menu)", appleSubmenus_);
    drawRadio(24, 96, "Off (Flat Apple menu list)", !appleSubmenus_);

    qd_.moveTo(22, 118); qd_.lineTo(static_cast<int16_t>(width - 22), 118);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 136, "Remember recently used items:");
    auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 20), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    static const int kLimits[4] = {5, 10, 15, 20};
    static const char* kLimitLbls[4] = {"5", "10", "15", "20"};
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(24, 160, "Applications:");
    for (int i = 0; i < 4; ++i) {
        drawSeg(116 + i * 48, 158 + i * 48, 146, kLimitLbls[i], recentAppsMax_ == kLimits[i]);
    }
    qd_.drawStringAt(24, 190, "Documents:");
    for (int i = 0; i < 4; ++i) {
        drawSeg(116 + i * 48, 158 + i * 48, 176, kLimitLbls[i], recentDocsMax_ == kLimits[i]);
    }

    char summary[96];
    std::snprintf(summary, sizeof(summary), "Tracking %zu/%d apps, %zu/%d docs (MRU).",
                  recentApps_.size(), recentAppsMax_, recentDocs_.size(), recentDocsMax_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(24, 222, summary);

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleAppleMenuOptionsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (lx >= 20 && lx <= width - 20 && ly >= 72 && ly <= 92) { setAppleSubmenusEnabled(true); return; }
    if (lx >= 20 && lx <= width - 20 && ly >= 92 && ly <= 112) { setAppleSubmenusEnabled(false); return; }

    static const int kLimits[4] = {5, 10, 15, 20};
    if (ly >= 146 && ly <= 166) {
        for (int i = 0; i < 4; ++i) {
            if (lx >= 116 + i * 48 && lx <= 158 + i * 48) { setRecentAppsMax(kLimits[i]); return; }
        }
    }
    if (ly >= 176 && ly <= 196) {
        for (int i = 0; i < 4; ++i) {
            if (lx >= 116 + i * 48 && lx <= 158 + i * 48) { setRecentDocsMax(kLimits[i]); return; }
        }
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 24202..24359 ---
void MacDesktop::openEasyAccessPanel() {
    openOrFocusWindow(DeskWinKind::EasyAccessCP, "Easy Access", defaultRectForKind(DeskWinKind::EasyAccessCP));
}

void MacDesktop::setStickyKeysEnabled(bool on) {
    stickyKeys_ = on;
    if (!on) { stickyShiftLatched_ = false; stickyCmdLatched_ = false; }
    dirty_ = true;
}

void MacDesktop::renderEasyAccessPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 246, 236});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.frameRect({16, 18, 28, 38});
    qd_.moveTo(21, 20); qd_.lineTo(25, 20);
    qd_.moveTo(28, 20); qd_.lineTo(35, 20);
    qd_.moveTo(21, 24); qd_.lineTo(35, 24);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Easy Access");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Sticky Keys, Slow Keys, Mouse Keys & CloseView");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    qd_.drawCheckbox(24, 62, "Sticky Keys (latch Shift / Cmd)", stickyKeys_);
    std::string latchStr = !stickyKeys_ ? "Off"
                         : (stickyShiftLatched_ && stickyCmdLatched_) ? "Shift+Cmd Latched"
                         : stickyShiftLatched_ ? "Shift Latched"
                         : stickyCmdLatched_ ? "Cmd Latched"
                         : "Ready";
    MacRect latchPill = {59, static_cast<int16_t>(width - 118), 77, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(latchPill, (stickyShiftLatched_ || stickyCmdLatched_) ? RGBColor{255, 224, 112} : RGBColor{232, 238, 250});
    else qd_.fillRect(latchPill, QuickDraw::PAT_WHITE);
    qd_.frameRect(latchPill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(latchPill, latchStr);
    qd_.drawStringAt(40, 90, "Press Shift or Cmd once to latch for the next key.");

    qd_.drawCheckbox(24, 108, "Slow Keys (filter accidental bounce)", slowKeys_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 134, "Ignores rapid duplicate taps on the same key.");

    qd_.drawCheckbox(24, 152, "Mouse Keys (keypad moves pointer)", mouseKeys_);
    char posBuf[64];
    std::snprintf(posBuf, sizeof(posBuf), "Numpad 1-9 steer/click. Pointer: (%d, %d)",
                  static_cast<int>(mousePos_.h), static_cast<int>(mousePos_.v));
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 178, posBuf);

    qd_.moveTo(22, 194); qd_.lineTo(static_cast<int16_t>(width - 22), 194);

    qd_.drawCheckbox(24, 206, "CloseView 2x Magnifier Lens", closeView2x_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 234, "Shows a live 2x pixel loupe centered on cursor.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleEasyAccessPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 58 && ly <= 80 && lx >= 20 && lx <= width - 20) {
        setStickyKeysEnabled(!stickyKeys_);
        showToast(stickyKeys_ ? "Easy Access: Sticky Keys enabled." : "Easy Access: Sticky Keys disabled.");
        return;
    }
    if (ly >= 104 && ly <= 126 && lx >= 20 && lx <= width - 20) {
        slowKeys_ = !slowKeys_;
        showToast(slowKeys_ ? "Easy Access: Slow Keys enabled." : "Easy Access: Slow Keys disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= 148 && ly <= 170 && lx >= 20 && lx <= width - 20) {
        mouseKeys_ = !mouseKeys_;
        showToast(mouseKeys_ ? "Easy Access: Mouse Keys enabled." : "Easy Access: Mouse Keys disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= 202 && ly <= 224 && lx >= 20 && lx <= width - 20) {
        closeView2x_ = !closeView2x_;
        showToast(closeView2x_ ? "Easy Access: CloseView 2x Lens enabled." : "Easy Access: CloseView 2x Lens disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

void MacDesktop::renderCloseViewLens() {
    if (!qd_.colorMode()) return;
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    if (sw < 180 || sh < 140) return;

    const int srcW = 80, srcH = 50;
    const int dstW = srcW * 2, dstH = srcH * 2;
    int sx0 = std::clamp(static_cast<int>(mousePos_.h) - srcW / 2, 0, sw - srcW);
    int sy0 = std::clamp(static_cast<int>(mousePos_.v) - srcH / 2, 0, sh - srcH);

    const uint8_t* fb = qd_.colorFramebuffer();
    std::vector<RGBColor> snap(static_cast<size_t>(srcW * srcH));
    for (int y = 0; y < srcH; ++y) {
        for (int x = 0; x < srcW; ++x) {
            size_t idx = static_cast<size_t>(((sy0 + y) * sw + (sx0 + x)) * 3);
            snap[static_cast<size_t>(y * srcW + x)] = {fb[idx + 0], fb[idx + 1], fb[idx + 2]};
        }
    }

    int dx0 = sw - dstW - 14;
    int dy0 = sh - dstH - 34;
    if (mousePos_.h >= dx0 - 16 && mousePos_.v >= dy0 - 16) {
        dx0 = 12;
        dy0 = 28;
    }
    qd_.penNormal();
    qd_.fillRect({static_cast<int16_t>(dy0 - 12), static_cast<int16_t>(dx0 - 2),
                  static_cast<int16_t>(dy0 + dstH + 2), static_cast<int16_t>(dx0 + dstW + 2)}, QuickDraw::PAT_WHITE);
    qd_.frameRect({static_cast<int16_t>(dy0 - 14), static_cast<int16_t>(dx0 - 2),
                   static_cast<int16_t>(dy0 + dstH + 2), static_cast<int16_t>(dx0 + dstW + 2)});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(dx0 + 2), static_cast<int16_t>(dy0 - 4), "CloseView 2x");

    for (int y = 0; y < srcH; ++y) {
        for (int x = 0; x < srcW; ++x) {
            const RGBColor& c = snap[static_cast<size_t>(y * srcW + x)];
            qd_.fillRectRGB({static_cast<int16_t>(dy0 + y * 2), static_cast<int16_t>(dx0 + x * 2),
                             static_cast<int16_t>(dy0 + y * 2 + 2), static_cast<int16_t>(dx0 + x * 2 + 2)}, c);
        }
    }
    // Crosshair over magnified cursor position
    int cx = dx0 + (static_cast<int>(mousePos_.h) - sx0) * 2;
    int cy = dy0 + (static_cast<int>(mousePos_.v) - sy0) * 2;
    qd_.setForeColor({255, 48, 48});
    qd_.moveTo(static_cast<int16_t>(std::max(dx0, cx - 6)), static_cast<int16_t>(cy));
    qd_.lineTo(static_cast<int16_t>(std::min(dx0 + dstW - 1, cx + 6)), static_cast<int16_t>(cy));
    qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::max(dy0, cy - 6)));
    qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::min(dy0 + dstH - 1, cy + 6)));
    qd_.setForeColor({0, 0, 0});
}


// --- lines 24500..24595 ---
void MacDesktop::openWindowShadePanel() {
    openOrFocusWindow(DeskWinKind::WindowShadeCP, "WindowShade", defaultRectForKind(DeskWinKind::WindowShadeCP));
}

void MacDesktop::renderWindowShadePanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header mini WindowShade title bar icon
    MacRect badge = {10, 14, 34, 42};
    qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({12, 16, 20, 40}, QuickDraw::PAT_LTGRAY);
    for (int yy = 14; yy <= 18; yy += 2) {
        qd_.moveTo(18, static_cast<int16_t>(yy)); qd_.lineTo(38, static_cast<int16_t>(yy));
    }
    qd_.frameRect({12, 16, 20, 40});
    qd_.moveTo(28, 22); qd_.lineTo(28, 30);
    qd_.moveTo(25, 27); qd_.lineTo(28, 30); qd_.lineTo(31, 27);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "WindowShade");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Title-Bar Roll-Up Collapse Preferences");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    qd_.drawCheckbox(24, 62, "Enable WindowShade", wsEnabled_);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 96, "Clicks on title bar to collapse / expand:");
    drawRadio(28, 108, "2 clicks (Double-click)", wsClickCount_ == 2);
    drawRadio(28, 128, "3 clicks (Triple-click)", wsClickCount_ == 3);

    qd_.moveTo(22, 150); qd_.lineTo(static_cast<int16_t>(width - 22), 150);

    qd_.drawCheckbox(24, 162, "Play sound when collapsing / expanding", windowShadeSoundEnabled_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 192, "Synced live with the Color control panel.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleWindowShadePanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 58 && ly <= 80 && lx >= 20 && lx <= width - 20) {
        wsEnabled_ = !wsEnabled_;
        showToast(wsEnabled_ ? "WindowShade enabled." : "WindowShade disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= 104 && ly <= 124 && lx >= 24 && lx <= width - 20) {
        wsClickCount_ = 2;
        wsClickStreak_ = 0;
        dirty_ = true;
        return;
    }
    if (ly >= 124 && ly <= 144 && lx >= 24 && lx <= width - 20) {
        wsClickCount_ = 3;
        wsClickStreak_ = 0;
        dirty_ = true;
        return;
    }
    if (ly >= 158 && ly <= 180 && lx >= 20 && lx <= width - 20) {
        setWindowShadeSoundEnabled(!windowShadeSoundEnabled_);
        return;
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

// --- lines 24910..25065 ---
void MacDesktop::openModemPanel() {
    openOrFocusWindow(DeskWinKind::ModemCP, "Modem", defaultRectForKind(DeskWinKind::ModemCP));
}

void MacDesktop::setModemBaud(int baud) {
    if (baud == 14400 || baud == 28800 || baud == 33600 || baud == 56000) {
        modemBaud_ = baud;
        dirty_ = true;
    }
}

void MacDesktop::startModemDialTest() {
    modemDialStage_ = 1;
    modemDialTicks_ = 0;
    if (modemSpeaker_) {
        if (auto* aud = tb_.audio()) aud->playTone(440.0f, 0.05f, 0.12f);
    }
    showToast("Modem: dialing 555-0199...");
    dirty_ = true;
}

std::string MacDesktop::modemStatusLog() const {
    if (modemDialStage_ <= 0) return "Ready. Click Dial Test to run AT handshake.";
    std::string out = "ATZ";
    if (modemDialStage_ >= 2) out += "\nOK";
    if (modemDialStage_ >= 3) out += std::string("\n") + (modemToneDial_ ? "ATDT 555-0199" : "ATDP 555-0199");
    if (modemDialStage_ >= 4) out += "\nCONNECT " + std::to_string(modemBaud_);
    return out;
}

void MacDesktop::renderModemPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header mini modem icon with LEDs
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 240, 248});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({20, 17, 29, 39}, QuickDraw::PAT_DKGRAY);
    if (qd_.colorMode()) {
        qd_.fillRectRGB({23, 20, 26, 23}, {96, 224, 112});
        qd_.fillRectRGB({23, 26, 26, 29}, (modemDialStage_ >= 3) ? RGBColor{255, 212, 72} : RGBColor{120, 126, 138});
        qd_.fillRectRGB({23, 32, 26, 35}, (modemDialStage_ >= 4) ? RGBColor{96, 224, 112} : RGBColor{224, 72, 72});
    }

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Modem");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Open Transport Serial & AT Dial Settings");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 64, "Connect via:");
    drawRadio(116, 55, "Modem Port", modemPort_ == "Modem Port");
    drawRadio(224, 55, "Printer Port", modemPort_ == "Printer Port");

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 92, "Port Speed:");
    static const int kBauds[4] = {14400, 28800, 33600, 56000};
    for (int i = 0; i < 4; ++i) {
        MacRect br = {79, static_cast<int16_t>(116 + i * 68), 99, static_cast<int16_t>(178 + i * 68)};
        bool sel = (modemBaud_ == kBauds[i]);
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, std::to_string(kBauds[i]));
        qd_.state().txMode = srcOr;
    }

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 122, "Sound:");
    drawRadio(96, 113, "On", modemSpeaker_);
    drawRadio(144, 113, "Off", !modemSpeaker_);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(210, 122, "Dialing:");
    drawRadio(274, 113, "Tone", modemToneDial_);
    drawRadio(334, 113, "Pulse", !modemToneDial_);

    // Live AT handshake monitor box
    MacRect term = {142, 22, 256, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(term, {22, 32, 28});
    else qd_.fillRect(term, QuickDraw::PAT_WHITE);
    qd_.frameRect(term);
    if (qd_.colorMode()) qd_.setForeColor({118, 242, 138});
    qd_.state().txFont = FONT_MONACO;
    std::string log = modemStatusLog();
    int ty = 160;
    size_t pos = 0;
    while (pos <= log.size()) {
        size_t nl = log.find('\n', pos);
        std::string line = (nl == std::string::npos) ? log.substr(pos) : log.substr(pos, nl - pos);
        qd_.drawStringAt(32, static_cast<int16_t>(ty), line);
        ty += 18;
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    qd_.setForeColor({0, 0, 0});

    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 118}, "Dial Test", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleModemPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 51 && ly <= 70) {
        if (lx >= 112 && lx <= 216) { modemPort_ = "Modem Port"; dirty_ = true; return; }
        if (lx >= 220 && lx <= 340) { modemPort_ = "Printer Port"; dirty_ = true; return; }
    }
    static const int kBauds[4] = {14400, 28800, 33600, 56000};
    if (ly >= 79 && ly <= 99) {
        for (int i = 0; i < 4; ++i) {
            if (lx >= 116 + i * 68 && lx <= 178 + i * 68) { setModemBaud(kBauds[i]); return; }
        }
    }
    if (ly >= 109 && ly <= 128) {
        if (lx >= 92 && lx <= 136) { modemSpeaker_ = true; dirty_ = true; return; }
        if (lx >= 140 && lx <= 190) { modemSpeaker_ = false; dirty_ = true; return; }
        if (lx >= 270 && lx <= 326) { modemToneDial_ = true; dirty_ = true; return; }
        if (lx >= 330 && lx <= 390) { modemToneDial_ = false; dirty_ = true; return; }
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 118) { startModemDialTest(); return; }
        if (lx >= width - 90 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}


// --- lines 25066..25172 ---
void MacDesktop::openTextPanel() {
    openOrFocusWindow(DeskWinKind::TextCP, "Text", defaultRectForKind(DeskWinKind::TextCP));
}

void MacDesktop::setTabWidthSpaces(int spaces) {
    tabWidthSpaces_ = (spaces <= 2) ? 2 : (spaces >= 8 ? 8 : 4);
    dirty_ = true;
}

void MacDesktop::renderTextPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {255, 248, 224});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(badge, "\xD2" "A\xD3");

    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Text");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Script Behavior, Smart Quotes & Tab Width");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 20), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 66, "Text Behavior:");
    static const char* kBehaviors[5] = {"U.S.", "British", "French", "German", "International"};
    static const char* kBehShort[5] = {"U.S.", "British", "French", "German", "Intl"};
    for (int i = 0; i < 5; ++i) {
        drawSeg(24 + i * 71, 90 + i * 71, 74, kBehShort[i], textBehavior_ == kBehaviors[i]);
    }

    qd_.moveTo(22, 108); qd_.lineTo(static_cast<int16_t>(width - 22), 108);

    qd_.drawCheckbox(24, 120, "Smart Quotes (curly quotes in SimpleText)", smartQuotes_);
    qd_.state().txFont = FONT_GENEVA;
    std::string qSample = smartQuotes_
        ? "Preview:  \xD2" "Hello, \xD4" "ClassicMac\xD5" "!\xD3"
        : "Preview:  \"Hello, 'ClassicMac'!\"";
    qd_.drawStringAt(40, 148, qSample);

    qd_.moveTo(22, 164); qd_.lineTo(static_cast<int16_t>(width - 22), 164);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 184, "Tab Width:");
    static const int kTabs[3] = {2, 4, 8};
    static const char* kTabLbls[3] = {"2 spaces", "4 spaces", "8 spaces"};
    for (int i = 0; i < 3; ++i) {
        drawSeg(112 + i * 86, 190 + i * 86, 172, kTabLbls[i], tabWidthSpaces_ == kTabs[i]);
    }
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(24, 214, "Applies live while typing in SimpleText & Note Pad.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleTextPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    static const char* kBehaviors[5] = {"U.S.", "British", "French", "German", "International"};
    if (ly >= 74 && ly <= 94) {
        for (int i = 0; i < 5; ++i) {
            if (lx >= 24 + i * 71 && lx <= 90 + i * 71) { setTextBehavior(kBehaviors[i]); return; }
        }
    }
    if (ly >= 116 && ly <= 138 && lx >= 20 && lx <= width - 20) {
        smartQuotes_ = !smartQuotes_;
        showToast(smartQuotes_ ? "Text: Smart Quotes enabled." : "Text: Straight quotes enabled.");
        dirty_ = true;
        return;
    }
    static const int kTabs[3] = {2, 4, 8};
    if (ly >= 172 && ly <= 192) {
        for (int i = 0; i < 3; ++i) {
            if (lx >= 112 + i * 86 && lx <= 190 + i * 86) { setTabWidthSpaces(kTabs[i]); return; }
        }
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 25218..25356 ---
void MacDesktop::openPCExchangePanel() {
    openOrFocusWindow(DeskWinKind::PCExchangeCP, "PC Exchange", defaultRectForKind(DeskWinKind::PCExchangeCP));
}

bool MacDesktop::resolvePCExchangeMapping(const std::string& filename, uint32_t& outCreator, uint32_t& outType) const {
    if (!pcExchangeEnabled_) return false;
    size_t dot = filename.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = filename.substr(dot);
    for (char& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& m : pcMappings_) {
        if (!m.enabled) continue;
        std::string me = m.ext;
        for (char& c : me) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (me == ext && m.creator.size() == 4 && m.type.size() == 4) {
            outCreator = fourCC(m.creator.c_str());
            outType = fourCC(m.type.c_str());
            return true;
        }
    }
    return false;
}

void MacDesktop::addPCExchangePreset() {
    static const PCExchangeMapping kPresets[3] = {
        {".BMP", "MPNT", "BMP ", true},
        {".WAV", "SSED", "WAVE", true},
        {".PDF", "CARO", "PDF ", true},
    };
    const auto& p = kPresets[pcNextPresetIdx_ % 3];
    pcNextPresetIdx_++;
    for (const auto& existing : pcMappings_) {
        if (existing.ext == p.ext) return;
    }
    pcMappings_.push_back(p);
    pcSelectedIdx_ = static_cast<int>(pcMappings_.size()) - 1;
    dirty_ = true;
}

void MacDesktop::removePCExchangeSelected() {
    if (pcMappings_.empty() || pcSelectedIdx_ < 0 || pcSelectedIdx_ >= static_cast<int>(pcMappings_.size())) return;
    pcMappings_.erase(pcMappings_.begin() + pcSelectedIdx_);
    if (pcSelectedIdx_ >= static_cast<int>(pcMappings_.size())) {
        pcSelectedIdx_ = std::max(0, static_cast<int>(pcMappings_.size()) - 1);
    }
    dirty_ = true;
}

void MacDesktop::renderPCExchangePanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 244, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(badge, "DOS");

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "PC Exchange");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "DOS/Windows Extension to Mac Type/Creator Map");

    qd_.drawCheckbox(16, 48, "Enable PC Exchange extension mapping", pcExchangeEnabled_);

    // Mapping table
    MacRect tbl = {70, 12, static_cast<int16_t>(height - 46), static_cast<int16_t>(width - 12)};
    qd_.fillRect(tbl, QuickDraw::PAT_WHITE);
    qd_.frameRect(tbl);
    if (qd_.colorMode()) qd_.fillRectRGB({71, 13, 88, static_cast<int16_t>(width - 13)}, {228, 234, 246});
    qd_.moveTo(12, 88); qd_.lineTo(static_cast<int16_t>(width - 12), 88);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 83, "On");
    qd_.drawStringAt(64, 83, "Suffix");
    qd_.drawStringAt(168, 83, "Creator");
    qd_.drawStringAt(268, 83, "Type");

    int maxRows = std::min(static_cast<int>(pcMappings_.size()), 8);
    for (int i = 0; i < maxRows; ++i) {
        const auto& m = pcMappings_[static_cast<size_t>(i)];
        int ry = 90 + i * 22;
        bool sel = (i == pcSelectedIdx_);
        MacRect rowR = {static_cast<int16_t>(ry), 13, static_cast<int16_t>(ry + 21), static_cast<int16_t>(width - 13)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        }
        qd_.drawCheckbox(22, ry + 3, "", m.enabled);
        qd_.state().txFont = FONT_MONACO;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawStringAt(64, static_cast<int16_t>(ry + 14), m.ext);
        qd_.drawStringAt(168, static_cast<int16_t>(ry + 14), m.creator);
        qd_.drawStringAt(268, static_cast<int16_t>(ry + 14), m.type);
        qd_.state().txMode = srcOr;
    }

    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 124}, "Add Preset...", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), 132,
                    static_cast<int16_t>(height - 10), 214}, "Remove", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handlePCExchangePanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 44 && ly <= 64 && lx >= 12 && lx <= width - 16) {
        pcExchangeEnabled_ = !pcExchangeEnabled_;
        dirty_ = true;
        return;
    }
    if (ly >= 90 && ly < 90 + 8 * 22 && lx >= 13 && lx <= width - 13) {
        int idx = (ly - 90) / 22;
        if (idx >= 0 && idx < static_cast<int>(pcMappings_.size())) {
            pcSelectedIdx_ = idx;
            if (lx >= 18 && lx <= 44) {
                pcMappings_[static_cast<size_t>(idx)].enabled = !pcMappings_[static_cast<size_t>(idx)].enabled;
            }
            dirty_ = true;
            return;
        }
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 124) { addPCExchangePreset(); return; }
        if (lx >= 132 && lx <= 214) { removePCExchangeSelected(); return; }
        if (lx >= width - 90 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}


// --- lines 25357..25544 ---
void MacDesktop::openAppleTalkPanel() {
    openOrFocusWindow(DeskWinKind::AppleTalkCP, "AppleTalk", defaultRectForKind(DeskWinKind::AppleTalkCP));
}

void MacDesktop::setAppleTalkActive(bool on) {
    appleTalkActive_ = on;
    for (auto& ext : extensions_) {
        if (ext.id == "appletalk") ext.enabled = on;
    }
    showToast(on ? ("AppleTalk active (" + appleTalkZone_ + ").") : "AppleTalk inactive.");
    dirty_ = true;
}

void MacDesktop::renderAppleTalkPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge (LocalTalk plug/node motif)
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 248, 240});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillOval({16, 19, 24, 27}, QuickDraw::PAT_BLACK);
    qd_.fillOval({16, 29, 24, 37}, QuickDraw::PAT_BLACK);
    qd_.moveTo(23, 24); qd_.lineTo(23, 29); qd_.lineTo(33, 29); qd_.lineTo(33, 24);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "AppleTalk");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Open Transport Zone, Port & Network ID");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 20), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 66, "Status:");
    drawRadio(96, 57, "Active", appleTalkActive_);
    drawRadio(180, 57, "Inactive", !appleTalkActive_);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 98, "Connect via:");
    static const char* kPorts[3] = {"Ethernet", "Printer Port", "Modem Port"};
    for (int i = 0; i < 3; ++i) {
        drawSeg(24 + i * 116, 134 + i * 116, 108, kPorts[i], appleTalkPort_ == kPorts[i]);
    }

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 152, "Current Zone:");
    static const char* kZones[3] = {"ClassicNet", "Engineering", "LocalTalk"};
    for (int i = 0; i < 3; ++i) {
        drawSeg(24 + i * 116, 134 + i * 116, 162, kZones[i], appleTalkZone_ == kZones[i]);
    }

    MacRect netBox = {198, 24, 236, static_cast<int16_t>(width - 24)};
    if (qd_.colorMode()) qd_.fillRectRGB(netBox, {236, 242, 252});
    else qd_.fillRect(netBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(netBox);
    qd_.state().txFont = FONT_MONACO;
    std::string netTxt = appleTalkActive_
        ? ("Network: " + std::to_string(appleTalkNetworkId()) + ", Node: " + std::to_string(appleTalkNodeId()) + "  [" + appleTalkZone_ + "]")
        : "Network: --, Node: --  [Inactive]";
    qd_.drawCenteredString(netBox, netTxt);

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleAppleTalkPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 53 && ly <= 72) {
        if (lx >= 92 && lx <= 168) { setAppleTalkActive(true); return; }
        if (lx >= 176 && lx <= 264) { setAppleTalkActive(false); return; }
    }
    static const char* kPorts[3] = {"Ethernet", "Printer Port", "Modem Port"};
    if (ly >= 108 && ly <= 128) {
        for (int i = 0; i < 3; ++i) {
            if (lx >= 24 + i * 116 && lx <= 134 + i * 116) { setAppleTalkPort(kPorts[i]); return; }
        }
    }
    static const char* kZones[3] = {"ClassicNet", "Engineering", "LocalTalk"};
    if (ly >= 162 && ly <= 182) {
        for (int i = 0; i < 3; ++i) {
            if (lx >= 24 + i * 116 && lx <= 134 + i * 116) { setAppleTalkZone(kZones[i]); return; }
        }
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

int MacDesktop::findRamDiskVolumeIndex() const {
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        if (mountedVolumes_[i].name == "RAM Disk" && mountedVolumes_[i].format == "RAM Disk") {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void MacDesktop::setRamDiskEnabled(bool on) {
    int idx = findRamDiskVolumeIndex();
    if (on) {
        if (idx < 0) {
            MountedVolume vol;
            vol.name = "RAM Disk";
            vol.format = "RAM Disk";
            vol.totalBytes = 1024u * 1024u;
            MacFileRecord readme;
            readme.name = "Read Me";
            readme.fileType = fourCC("TEXT");
            readme.creator = fourCC("ttxt");
            const std::string body = "RAM Disk (1,024 K volatile storage)\nSave SimpleText docs or create folders here.\n";
            readme.dataFork.assign(body.begin(), body.end());
            vol.files.push_back(std::move(readme));
            int newIdx = static_cast<int>(mountedVolumes_.size());
            mountedVolumes_.push_back(std::move(vol));
            desktopIcons_.push_back({"RAM Disk", qd_.screenWidth() - 56, 98 + newIdx * 62, 2, newIdx, -1, false});
            repositionDesktopIconsForScreen();
        }
        ramDiskEnabled_ = true;
        showToast("RAM Disk (1,024 K) mounted on Desktop.");
    } else {
        if (idx >= 0) ejectVolume(idx);
        ramDiskEnabled_ = false;
    startupVolume_ = "Macintosh HD";
    playBootChime_ = true;
    guestAccessEnabled_ = true;
    extraUsers_.clear();
    usersSelectedIdx_ = -2;
    nextUserNum_ = 1;
    fsDisconnectedUsers_.clear();
    fsSelectedUserIdx_ = 0;
    fsActivityBars_ = {8, 12, 18, 14, 24, 20, 16, 28, 34, 22, 18, 30, 26, 20, 14, 22};
    fsActivityTick_ = 0;
    qtAudioCDAutoPlay_ = true;
    qtCdRomAutoPlay_ = true;
    qtMusicSynth_ = "QuickTime Musical Instruments";
        showToast("RAM Disk unmounted.");
    }
    dirty_ = true;
}

void MacDesktop::openRamDisk() {
    int idx = findRamDiskVolumeIndex();
    if (idx < 0) return;
    openOrFocusWindow(DeskWinKind::FinderVolume, "RAM Disk",
                      {120, 520, 340, 880}, idx);
}

// =========================================================================
// Sprint 27: Startup Disk CP & Users & Groups CP
// =========================================================================


// --- lines 25545..25659 ---
void MacDesktop::openStartupDiskPanel() {
    openOrFocusWindow(DeskWinKind::StartupDiskCP, "Startup Disk", defaultRectForKind(DeskWinKind::StartupDiskCP));
}

void MacDesktop::renderStartupDiskPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 240, 248});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({18, 17, 26, 39}, QuickDraw::PAT_LTGRAY);
    qd_.frameRect({18, 17, 26, 39});
    if (qd_.colorMode()) qd_.fillRectRGB({21, 33, 24, 36}, {82, 208, 96});

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Startup Disk");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Select a volume to use at the next Restart");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    struct DiskEntry { std::string name; std::string idTag; bool isRam; };
    std::vector<DiskEntry> disks;
    disks.push_back({"Macintosh HD", "SCSI ID 0", false});
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        const auto& mv = mountedVolumes_[i];
        bool isRam = (mv.format == "RAM Disk");
        disks.push_back({mv.name, isRam ? "RAM" : ("Ext " + std::to_string(i + 1)), isRam});
    }

    int maxShow = std::min(static_cast<int>(disks.size()), 4);
    for (int i = 0; i < maxShow; ++i) {
        int dx = 24 + i * 92;
        int dy = 60;
        bool sel = (startupVolume_ == disks[static_cast<size_t>(i)].name);
        MacRect tile = {static_cast<int16_t>(dy), static_cast<int16_t>(dx),
                        static_cast<int16_t>(dy + 86), static_cast<int16_t>(dx + 84)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(tile, highlightColorRGB());
            else qd_.fillRect(tile, QuickDraw::PAT_LTGRAY);
            qd_.frameRect({static_cast<int16_t>(dy - 2), static_cast<int16_t>(dx - 2),
                           static_cast<int16_t>(dy + 88), static_cast<int16_t>(dx + 86)});
        }
        qd_.frameRect(tile);

        // Mini drive icon
        if (qd_.colorMode()) {
            qd_.drawColorIcon32(disks[static_cast<size_t>(i)].isRam ? colorArtFloppy() : colorArtHardDisk(),
                                dx + 26, dy + 10, sel);
        } else {
            qd_.drawIcon32(iconHardDisk().img, iconHardDisk().mask, dx + 26, dy + 10, sel);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(dy + 46), static_cast<int16_t>(dx + 2),
                                static_cast<int16_t>(dy + 60), static_cast<int16_t>(dx + 82)},
                               disks[static_cast<size_t>(i)].name);
        MacRect pill = {static_cast<int16_t>(dy + 63), static_cast<int16_t>(dx + 12),
                        static_cast<int16_t>(dy + 79), static_cast<int16_t>(dx + 72)};
        if (qd_.colorMode()) qd_.fillRectRGB(pill, {230, 236, 248});
        else qd_.fillRect(pill, QuickDraw::PAT_WHITE);
        qd_.frameRect(pill);
        qd_.drawCenteredString(pill, disks[static_cast<size_t>(i)].idTag);
    }

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 174, "Selected:  " + startupVolume_);
    qd_.moveTo(22, 188); qd_.lineTo(static_cast<int16_t>(width - 22), 188);

    qd_.drawCheckbox(24, 204, "Play startup chime on Restart", playBootChime_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 232, "Changes take effect on the next Restart.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleStartupDiskPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    std::vector<std::string> names;
    names.push_back("Macintosh HD");
    for (const auto& mv : mountedVolumes_) names.push_back(mv.name);
    int maxShow = std::min(static_cast<int>(names.size()), 4);

    if (ly >= 58 && ly <= 150) {
        for (int i = 0; i < maxShow; ++i) {
            int dx = 24 + i * 92;
            if (lx >= dx && lx <= dx + 84) {
                setStartupVolume(names[static_cast<size_t>(i)]);
                showToast("Startup disk set to " + startupVolume_ + ".");
                return;
            }
        }
    }
    if (ly >= 200 && ly <= 222 && lx >= 20 && lx <= width - 20) {
        setPlayBootChimeEnabled(!playBootChime_);
        return;
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 25660..25801 ---
void MacDesktop::openUsersGroupsPanel() {
    openOrFocusWindow(DeskWinKind::UsersGroupsCP, "Users & Groups", defaultRectForKind(DeskWinKind::UsersGroupsCP));
}

void MacDesktop::addExtraUser(const std::string& name) {
    std::string nm = name.empty() ? ("User " + std::to_string(nextUserNum_++)) : name;
    extraUsers_.push_back(nm);
    usersSelectedIdx_ = static_cast<int>(extraUsers_.size()) - 1;
    dirty_ = true;
}

void MacDesktop::removeExtraUser(int idx) {
    if (idx < 0 || idx >= static_cast<int>(extraUsers_.size())) return;
    extraUsers_.erase(extraUsers_.begin() + idx);
    if (extraUsers_.empty()) usersSelectedIdx_ = -1;
    else if (usersSelectedIdx_ >= static_cast<int>(extraUsers_.size())) {
        usersSelectedIdx_ = static_cast<int>(extraUsers_.size()) - 1;
    }
    dirty_ = true;
}

void MacDesktop::renderUsersGroupsPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge (two-face motif)
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {244, 240, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillOval({14, 18, 22, 26}, QuickDraw::PAT_BLACK);
    qd_.fillOval({16, 28, 24, 36}, QuickDraw::PAT_DKGRAY);
    qd_.frameRect({23, 17, 31, 27});
    qd_.frameRect({25, 27, 32, 37});

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Users & Groups");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Owner, Guest & Shared Access Accounts");

    MacRect grid = {48, 12, 232, static_cast<int16_t>(width - 12)};
    qd_.fillRect(grid, QuickDraw::PAT_WHITE);
    qd_.frameRect(grid);

    auto drawUserIcon = [&](int x, int y, const std::string& label, const std::string& sub, bool sel, bool dim, bool isOwner) {
        MacRect tr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 72), static_cast<int16_t>(x + 86)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(tr, highlightColorRGB());
            else qd_.fillRect(tr, QuickDraw::PAT_LTGRAY);
        }
        // Simple clean-room user head & shoulders portrait
        int cx = x + 43;
        MacRect head = {static_cast<int16_t>(y + 8), static_cast<int16_t>(cx - 9),
                        static_cast<int16_t>(y + 26), static_cast<int16_t>(cx + 9)};
        MacRect body = {static_cast<int16_t>(y + 28), static_cast<int16_t>(cx - 14),
                        static_cast<int16_t>(y + 42), static_cast<int16_t>(cx + 14)};
        if (qd_.colorMode()) {
            RGBColor col = dim ? RGBColor{190, 194, 206} : (isOwner ? RGBColor{72, 126, 212} : RGBColor{116, 178, 132});
            qd_.setForeColor(col);
        }
        qd_.fillOval(head, dim ? QuickDraw::PAT_LTGRAY : QuickDraw::PAT_BLACK);
        qd_.fillRect(body, dim ? QuickDraw::PAT_LTGRAY : QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
        qd_.frameOval(head);
        qd_.frameRect(body);

        qd_.state().txFont = FONT_GENEVA;
        std::string shown = label;
        if (shown.size() > 14) shown = shown.substr(0, 13) + ".";
        qd_.drawCenteredString({static_cast<int16_t>(y + 46), static_cast<int16_t>(x + 2),
                                static_cast<int16_t>(y + 59), static_cast<int16_t>(x + 84)}, shown);
        qd_.drawCenteredString({static_cast<int16_t>(y + 59), static_cast<int16_t>(x + 2),
                                static_cast<int16_t>(y + 71), static_cast<int16_t>(x + 84)}, sub);
    };

    drawUserIcon(22, 58, ownerName().empty() ? "Owner" : ownerName(), "<Owner>", usersSelectedIdx_ == -2, false, true);
    drawUserIcon(118, 58, "Guest", guestAccessEnabled_ ? "<Guest>" : "<Off>", usersSelectedIdx_ == -1, !guestAccessEnabled_, false);

    int maxExtra = std::min(static_cast<int>(extraUsers_.size()), 6);
    for (int i = 0; i < maxExtra; ++i) {
        int slot = i + 2;
        int col = slot % 4;
        int row = slot / 4;
        drawUserIcon(22 + col * 96, 58 + row * 82, extraUsers_[static_cast<size_t>(i)], "User", usersSelectedIdx_ == i, false, false);
    }

    qd_.drawCheckbox(16, 244, "Allow guests to connect", guestAccessEnabled_);

    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 108}, "New User", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), 116,
                    static_cast<int16_t>(height - 10), 218}, "Remove User", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleUsersGroupsPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 56 && ly <= 226 && lx >= 16 && lx <= width - 16) {
        int maxExtra = std::min(static_cast<int>(extraUsers_.size()), 6);
        int total = 2 + maxExtra;
        for (int slot = 0; slot < total; ++slot) {
            int col = slot % 4;
            int row = slot / 4;
            int ix = 22 + col * 96;
            int iy = 58 + row * 82;
            if (lx >= ix && lx <= ix + 86 && ly >= iy && ly <= iy + 72) {
                usersSelectedIdx_ = slot - 2;
                dirty_ = true;
                return;
            }
        }
    }
    if (ly >= 240 && ly <= 262 && lx >= 12 && lx <= width - 16) {
        guestAccessEnabled_ = !guestAccessEnabled_;
        showToast(guestAccessEnabled_ ? "Guest access enabled." : "Guest access disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 108) { addExtraUser(""); return; }
        if (lx >= 116 && lx <= 218) {
            if (usersSelectedIdx_ >= 0) removeExtraUser(usersSelectedIdx_);
            return;
        }
        if (lx >= width - 90 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}

// =========================================================================
// Sprint 28: File Sharing Monitor CP & QuickTime Settings CP
// =========================================================================


// --- lines 25802..25963 ---
void MacDesktop::openFileSharingMonitor() {
    openOrFocusWindow(DeskWinKind::FileSharingMon, "File Sharing Monitor", defaultRectForKind(DeskWinKind::FileSharingMon));
}

std::vector<std::string> MacDesktop::connectedFileSharingUsers() const {
    std::vector<std::string> out;
    auto isDisc = [&](const std::string& name) {
        return std::find(fsDisconnectedUsers_.begin(), fsDisconnectedUsers_.end(), name) != fsDisconnectedUsers_.end();
    };
    std::string owner = ownerName().empty() ? "Macintosh User" : ownerName();
    if (!isDisc(owner)) out.push_back(owner + " (Owner)");
    if (guestAccessEnabled_ && !isDisc("Guest")) out.push_back("Guest");
    for (const auto& u : extraUsers_) {
        if (!isDisc(u)) out.push_back(u);
    }
    return out;
}

void MacDesktop::disconnectSelectedSharingUser() {
    auto users = connectedFileSharingUsers();
    if (users.empty() || fsSelectedUserIdx_ < 0 || fsSelectedUserIdx_ >= static_cast<int>(users.size())) return;
    std::string raw = users[static_cast<size_t>(fsSelectedUserIdx_)];
    const std::string suffix = " (Owner)";
    if (raw.size() > suffix.size() && raw.compare(raw.size() - suffix.size(), suffix.size(), suffix) == 0) {
        raw = raw.substr(0, raw.size() - suffix.size());
    }
    fsDisconnectedUsers_.push_back(raw);
    if (fsSelectedUserIdx_ >= static_cast<int>(users.size()) - 1) {
        fsSelectedUserIdx_ = std::max(0, static_cast<int>(users.size()) - 2);
    }
    showToast("Disconnected " + raw + " from File Sharing.");
    dirty_ = true;
}

void MacDesktop::renderFileSharingMonitor(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 246, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({16, 18, 28, 38}, QuickDraw::PAT_LTGRAY);
    qd_.frameRect({16, 18, 28, 38});
    if (qd_.colorMode()) qd_.fillRectRGB({19, 21, 25, 29}, fileSharingActive_ ? RGBColor{76, 198, 96} : RGBColor{180, 184, 196});

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "File Sharing Monitor");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, fileSharingActive_ ? "File Sharing is On  -  Monitoring activity" : "File Sharing is Off  -  Start in Sharing Setup");

    // Two-column panes: Shared Items (left) | Connected Users (right)
    int paneW = (width - 34) / 2;
    MacRect leftPane = {62, 12, 196, static_cast<int16_t>(12 + paneW)};
    MacRect rightPane = {62, static_cast<int16_t>(22 + paneW), 196, static_cast<int16_t>(width - 12)};
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 57, "Shared Items:");
    qd_.drawStringAt(static_cast<int16_t>(24 + paneW), 57, "Connected Users:");

    qd_.fillRect(leftPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(leftPane);
    std::vector<std::string> shared = {"Macintosh HD", "Public Drop Box"};
    if (findRamDiskVolumeIndex() >= 0) shared.push_back("RAM Disk");
    qd_.state().txFont = FONT_GENEVA;
    for (size_t i = 0; i < shared.size(); ++i) {
        int ry = 70 + static_cast<int>(i) * 22;
        if (qd_.colorMode()) qd_.fillRectRGB({static_cast<int16_t>(ry + 1), 18, static_cast<int16_t>(ry + 11), 30}, {198, 214, 240});
        qd_.frameRect({static_cast<int16_t>(ry + 1), 18, static_cast<int16_t>(ry + 11), 30});
        qd_.drawStringAt(36, static_cast<int16_t>(ry + 10), shared[i]);
    }

    qd_.fillRect(rightPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(rightPane);
    auto users = connectedFileSharingUsers();
    if (users.empty()) {
        qd_.drawCenteredString(rightPane, "(No connected users)");
    } else {
        int maxU = std::min(static_cast<int>(users.size()), 5);
        for (int i = 0; i < maxU; ++i) {
            int ry = 66 + i * 22;
            bool sel = (i == fsSelectedUserIdx_);
            MacRect rowR = {static_cast<int16_t>(ry), static_cast<int16_t>(rightPane.left + 2),
                            static_cast<int16_t>(ry + 20), static_cast<int16_t>(rightPane.right - 2)};
            if (sel) {
                if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
                else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            }
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
            qd_.drawStringAt(static_cast<int16_t>(rightPane.left + 8), static_cast<int16_t>(ry + 14), users[static_cast<size_t>(i)]);
            qd_.state().txMode = srcOr;
        }
    }

    // Disconnect button under Connected Users
    qd_.drawButton({202, static_cast<int16_t>(22 + paneW), 224, static_cast<int16_t>(22 + paneW + 96)}, "Disconnect", false);
    qd_.drawButton({202, static_cast<int16_t>(width - 98), 224, static_cast<int16_t>(width - 12)}, "Reconnect", false);

    // Live File Sharing Activity bar graph
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 240, "File Sharing Activity:");
    MacRect graph = {246, 12, 294, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(graph, {24, 30, 44});
    else qd_.fillRect(graph, QuickDraw::PAT_WHITE);
    qd_.frameRect(graph);
    int nBars = static_cast<int>(fsActivityBars_.size());
    if (nBars > 0) {
        int bw = (graph.width() - 16) / nBars;
        for (int i = 0; i < nBars; ++i) {
            int bh = std::clamp(fsActivityBars_[static_cast<size_t>(i)], 2, 42);
            int bx = graph.left + 8 + i * bw;
            MacRect bar = {static_cast<int16_t>(graph.bottom - 3 - bh), static_cast<int16_t>(bx + 1),
                           static_cast<int16_t>(graph.bottom - 3), static_cast<int16_t>(bx + bw - 2)};
            if (qd_.colorMode()) {
                RGBColor bc = fileSharingActive_ ? RGBColor{84, 212, 134} : RGBColor{110, 120, 138};
                qd_.fillRectRGB(bar, bc);
            } else {
                qd_.fillRect(bar, QuickDraw::PAT_BLACK);
            }
        }
    }

    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleFileSharingMonitorClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    int paneW = (width - 34) / 2;

    if (ly >= 66 && ly < 66 + 5 * 22 && lx >= 22 + paneW && lx <= width - 12) {
        int idx = (ly - 66) / 22;
        auto users = connectedFileSharingUsers();
        if (idx >= 0 && idx < static_cast<int>(users.size())) {
            fsSelectedUserIdx_ = idx;
            dirty_ = true;
            return;
        }
    }
    if (ly >= 202 && ly <= 224) {
        if (lx >= 22 + paneW && lx <= 22 + paneW + 96) { disconnectSelectedSharingUser(); return; }
        if (lx >= width - 98 && lx <= width - 12) {
            fsDisconnectedUsers_.clear();
            fsSelectedUserIdx_ = 0;
            showToast("All File Sharing users reconnected.");
            dirty_ = true;
            return;
        }
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}


// --- lines 25964..26089 ---
void MacDesktop::openQuickTimeSettings() {
    openOrFocusWindow(DeskWinKind::QuickTimeCP, "QuickTime Settings", defaultRectForKind(DeskWinKind::QuickTimeCP));
}

void MacDesktop::renderQuickTimeSettings(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge (classic "Q" emblem)
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 246, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({42, 118, 212});
    qd_.drawCenteredString(badge, "Q");
    qd_.setForeColor({0, 0, 0});

    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "QuickTime Settings");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "AutoPlay, Music Synth & MoviePlayer Quality");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 66, "AutoPlay:");
    qd_.drawCheckbox(24, 74, "Enable Audio CD AutoPlay", qtAudioCDAutoPlay_);
    qd_.drawCheckbox(24, 96, "Enable CD-ROM AutoPlay", qtCdRomAutoPlay_);

    qd_.moveTo(22, 120); qd_.lineTo(static_cast<int16_t>(width - 22), 120);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 138, "Music Synthesizer:");
    drawRadio(28, 148, "QuickTime Musical Instruments", qtMusicSynth_ == "QuickTime Musical Instruments");
    drawRadio(28, 168, "General MIDI", qtMusicSynth_ == "General MIDI");

    qd_.moveTo(22, 190); qd_.lineTo(static_cast<int16_t>(width - 22), 190);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 210, "Playback Quality:");
    static const char* kQuals[3] = {"Normal", "High", "Best"};
    for (int i = 0; i < 3; ++i) {
        MacRect br = {198, static_cast<int16_t>(142 + i * 78), 218, static_cast<int16_t>(214 + i * 78)};
        bool sel = (qtQuality_ == i);
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, kQuals[i]);
        qd_.state().txMode = srcOr;
    }
    qd_.drawCheckbox(24, 232, "Loop Movies Automatically", qtLoopMovies_);

    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 146}, "Open MoviePlayer", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleQuickTimeSettingsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 70 && ly <= 92 && lx >= 20 && lx <= width - 20) {
        qtAudioCDAutoPlay_ = !qtAudioCDAutoPlay_;
        dirty_ = true;
        return;
    }
    if (ly >= 92 && ly <= 114 && lx >= 20 && lx <= width - 20) {
        qtCdRomAutoPlay_ = !qtCdRomAutoPlay_;
        dirty_ = true;
        return;
    }
    if (ly >= 144 && ly <= 164 && lx >= 24 && lx <= width - 20) {
        qtMusicSynth_ = "QuickTime Musical Instruments";
        dirty_ = true;
        return;
    }
    if (ly >= 164 && ly <= 184 && lx >= 24 && lx <= width - 20) {
        qtMusicSynth_ = "General MIDI";
        dirty_ = true;
        return;
    }
    if (ly >= 198 && ly <= 218) {
        for (int i = 0; i < 3; ++i) {
            if (lx >= 142 + i * 78 && lx <= 214 + i * 78) {
                setMovieQuality(i);
                return;
            }
        }
    }
    if (ly >= 228 && ly <= 250 && lx >= 20 && lx <= width - 20) {
        setMovieLoopEnabled(!qtLoopMovies_);
        return;
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 146) { openMoviePlayer(); return; }
        if (lx >= width - 90 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}

// =========================================================================
// Sprint 31: Mac OS 7.5.5 Keyboard Control Panel (Layouts synced with Key Caps)
// =========================================================================


// --- lines 26090..26301 ---
static const char* kKeyboardLayouts[6] = {
    "U.S.", "British", "French", "German", "Canadian - CSA", "Dvorak"
};

static const char* kKeyboardRowPreview[6] = {
    "QWERTYUIOP",
    "QWERTYUIOP  (Shift+3 = \xA3)",
    "AZERTYUIOP",
    "QWERTZUIOP",
    "QWERTYUIOP  (CSA)",
    "',.PYFGCRL"
};

static int findKeyboardLayoutIdx(const std::string& name) {
    for (int i = 0; i < 6; ++i) {
        if (name == kKeyboardLayouts[i]) return i;
    }
    return 0;
}

const char* MacDesktop::keyboardLayoutNameAt(int idx) {
    return kKeyboardLayouts[std::clamp(idx, 0, 5)];
}

void MacDesktop::openKeyboardPanel() {
    openOrFocusWindow(DeskWinKind::KeyboardCP, "Keyboard", defaultRectForKind(DeskWinKind::KeyboardCP));
}

void MacDesktop::setKeyboardLayout(const std::string& layout) {
    for (int i = 0; i < 6; ++i) {
        if (layout == kKeyboardLayouts[i]) {
            keyboardLayout_ = kKeyboardLayouts[i];
            dirty_ = true;
            return;
        }
    }
}

void MacDesktop::setKbRepeatRate(int rate) {
    kbRepeatRate_ = std::clamp(rate, 0, 5);
    keyRepeatRate_ = (kbRepeatRate_ <= 1) ? 0 : (kbRepeatRate_ <= 3 ? 1 : 2);
    dirty_ = true;
}

void MacDesktop::setKbRepeatDelay(int delay) {
    kbRepeatDelay_ = std::clamp(delay, 0, 3);
    keyRepeatDelay_ = (kbRepeatDelay_ == 0) ? 0 : (kbRepeatDelay_ <= 2 ? 1 : 2);
    dirty_ = true;
}

void MacDesktop::renderKeyboardPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect ic = {10, 14, 30, 44};
    if (qd_.colorMode()) qd_.fillRectRGB(ic, {236, 240, 248});
    else qd_.fillRect(ic, QuickDraw::PAT_WHITE);
    qd_.frameRect(ic);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 6; ++c) {
            MacRect k = {static_cast<int16_t>(13 + r * 5), static_cast<int16_t>(17 + c * 4),
                         static_cast<int16_t>(16 + r * 5), static_cast<int16_t>(20 + c * 4)};
            qd_.frameRect(k);
        }
    }
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 21, "Keyboard");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 33, "Layouts, Key Repeat Rate & Delay");

    MacRect card = {42, 12, static_cast<int16_t>(height - 42), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 60, "Keyboard Layout:");
    MacRect listBox = {66, 22, 198, 178};
    if (qd_.colorMode()) qd_.fillRectRGB(listBox, {255, 255, 255});
    else qd_.fillRect(listBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(listBox);
    int curIdx = findKeyboardLayoutIdx(keyboardLayout_);
    for (int i = 0; i < 6; ++i) {
        int ry0 = 66 + i * 22;
        MacRect rowR = {static_cast<int16_t>(ry0 + 1), 23, static_cast<int16_t>(ry0 + 21), 177};
        if (i == curIdx) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            qd_.setForeColor(qd_.colorMode() ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255});
        } else {
            qd_.setForeColor({0, 0, 0});
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(30, static_cast<int16_t>(ry0 + 15), kKeyboardLayouts[i]);
    }
    qd_.setForeColor({0, 0, 0});

    int rx = 194;
    int rw = (width - 22) - rx;
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(static_cast<int16_t>(rx), 60, "Key Repeat Rate:");
    int trackY = 78;
    qd_.moveTo(static_cast<int16_t>(rx + 8), static_cast<int16_t>(trackY));
    qd_.lineTo(static_cast<int16_t>(rx + rw - 8), static_cast<int16_t>(trackY));
    for (int i = 0; i <= 5; ++i) {
        int tx = rx + 8 + (i * (rw - 16)) / 5;
        qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY - 4));
        qd_.lineTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY + 4));
    }
    int knobX = rx + 8 + (kbRepeatRate_ * (rw - 16)) / 5;
    MacRect rKnob = {static_cast<int16_t>(trackY - 7), static_cast<int16_t>(knobX - 5),
                     static_cast<int16_t>(trackY + 7), static_cast<int16_t>(knobX + 5)};
    if (qd_.colorMode()) qd_.fillRectRGB(rKnob, {72, 118, 204});
    else qd_.fillRect(rKnob, QuickDraw::PAT_BLACK);
    qd_.frameRect(rKnob);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(rx), 96, "Off");
    qd_.drawStringAt(static_cast<int16_t>(rx + rw - 24), 96, "Fast");
    static const char* kRateNames[6] = {"Off", "Very Slow", "Slow", "Medium", "Quick", "Fast"};
    qd_.drawCenteredString({88, static_cast<int16_t>(rx + 26), 102, static_cast<int16_t>(rx + rw - 26)},
                           kRateNames[std::clamp(kbRepeatRate_, 0, 5)]);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(static_cast<int16_t>(rx), 128, "Delay Until Repeat:");
    int dTrackY = 146;
    qd_.moveTo(static_cast<int16_t>(rx + 8), static_cast<int16_t>(dTrackY));
    qd_.lineTo(static_cast<int16_t>(rx + rw - 8), static_cast<int16_t>(dTrackY));
    for (int i = 0; i <= 3; ++i) {
        int tx = rx + 8 + (i * (rw - 16)) / 3;
        qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(dTrackY - 4));
        qd_.lineTo(static_cast<int16_t>(tx), static_cast<int16_t>(dTrackY + 4));
    }
    int dKnobX = rx + 8 + (kbRepeatDelay_ * (rw - 16)) / 3;
    MacRect dKnob = {static_cast<int16_t>(dTrackY - 7), static_cast<int16_t>(dKnobX - 5),
                     static_cast<int16_t>(dTrackY + 7), static_cast<int16_t>(dKnobX + 5)};
    if (qd_.colorMode()) qd_.fillRectRGB(dKnob, {72, 118, 204});
    else qd_.fillRect(dKnob, QuickDraw::PAT_BLACK);
    qd_.frameRect(dKnob);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(rx), 164, "Long");
    qd_.drawStringAt(static_cast<int16_t>(rx + rw - 28), 164, "Short");
    static const char* kDelayNames[4] = {"Long", "Medium", "Normal", "Short"};
    qd_.drawCenteredString({156, static_cast<int16_t>(rx + 32), 170, static_cast<int16_t>(rx + rw - 32)},
                           kDelayNames[std::clamp(kbRepeatDelay_, 0, 3)]);

    MacRect prevBox = {206, 22, 228, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(prevBox, {242, 246, 255});
    else qd_.fillRect(prevBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(prevBox);
    qd_.state().txFont = FONT_MONACO;
    qd_.drawCenteredString(prevBox, std::string("Top row: ") + kKeyboardRowPreview[curIdx]);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 140}, "Open Key Caps", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "Close", true);
}

void MacDesktop::handleKeyboardPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (lx >= 22 && lx <= 178 && ly >= 66 && ly < 66 + 6 * 22) {
        int idx = (ly - 66) / 22;
        setKeyboardLayout(kKeyboardLayouts[idx]);
        showToast(std::string("Keyboard layout: ") + keyboardLayout_);
        return;
    }

    int rx = 194;
    int rw = (width - 22) - rx;
    if (lx >= rx && lx <= rx + rw && ly >= 68 && ly <= 92) {
        int step = static_cast<int>((static_cast<float>(lx - (rx + 8)) / std::max(1, rw - 16)) * 5.0f + 0.5f);
        setKbRepeatRate(step);
        return;
    }
    if (lx >= rx && lx <= rx + rw && ly >= 136 && ly <= 160) {
        int step = static_cast<int>((static_cast<float>(lx - (rx + 8)) / std::max(1, rw - 16)) * 3.0f + 0.5f);
        setKbRepeatDelay(step);
        return;
    }

    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 140) {
            openOrFocusWindow(DeskWinKind::KeyCaps, "Key Caps", defaultRectForKind(DeskWinKind::KeyCaps));
            return;
        }
        if (lx >= width - 90 && lx <= width - 14) {
            closeWindow(w.id);
            return;
        }
    }
}

void MacDesktop::handleKeyboardPanelKey(uint8_t ascii, int keyCode) {
    int cur = findKeyboardLayoutIdx(keyboardLayout_);
    if (keyCode == 0x7E || ascii == 30) {
        setKeyboardLayout(kKeyboardLayouts[(cur + 5) % 6]);
    } else if (keyCode == 0x7D || ascii == 31) {
        setKeyboardLayout(kKeyboardLayouts[(cur + 1) % 6]);
    } else if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::KeyboardCP) closeWindow(tw->id);
    }
}


} // namespace mac
