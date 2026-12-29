#include "memory.h"
#include "quickdraw.h"
#include "fonts.h"
#include "macweb_config.h"
#include "mac_toolbox_ui.h"
#include "ui_widget_adapter.h"
#include "http_client.h"
#include "web_engine.h"
#include "macweb_icon.h"

#if !defined(MACWEB_HEADLESS_ONLY)
#  include <SDL.h>
#  include <SDL_opengl.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

static void printUsage(const char* argv0) {
    mac::MacWebBuildInfo info;
    std::printf("%s\n\n", info.bannerLine().c_str());
    std::printf("Usage: %s [options] [url]\n\n", argv0);
    std::printf("Options:\n");
    std::printf("  --version                Print build mode (Mode 1 or Mode 3), widget framework, and target arch\n");
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
    std::printf("  --proxy <url>            Override Mode 1 companion proxy URL (default: %s)\n", MACWEB_DEFAULT_PROXY_URL);
#endif
    std::printf("  --url <url>              Initial URL to navigate to\n");
    std::printf("  --width <px>             Viewport / window width (default: 1024)\n");
    std::printf("  --height <px>            Viewport / window height (default: 768 headless, 684 GUI)\n");
    std::printf("  --wait-ms <ms>           Headless wait budget for page/images/media (default: 4000)\n");
    std::printf("  --screenshot <file>      Headless mode: render page and save PNG or PPM screenshot\n");
    std::printf("  --chrome                 Include MacWeb toolbar & status bar in headless screenshot\n");
    std::printf("  --devtools               Open Chrome-style bottom DevTools panel (Console/Network/Elements)\n");
    std::printf("  --scroll <px>            Scroll vertically by <px> before capturing headless screenshot\n");
    std::printf("  --click <x,y>            Click at viewport coordinate (x,y) before final screenshot\n");
    std::printf("  --type <text>            Type text into focused input before final screenshot\n");
    std::printf("  --enter                  Press Enter and wait for navigation\n");
    std::printf("  --find <query>           Open Find-in-Page and highlight matches for <query>\n");
    std::printf("  --play-video             Start playback of first <video> and wait for decoded frames\n");
    std::printf("  --widgets toolbox|flat   Select UI widget framework adapter at startup\n");
    std::printf("  --mono                   Start in 1-bit Classic Monochrome mode\n");
    std::printf("  --dark                   Prefer dark color scheme (prefers-color-scheme: dark, light-dark())\n");
    std::printf("  --classic-res            Start in Classic 512x342 resolution (default: 1024x684 Hi-Res)\n");
    std::printf("  --no-js                  Disable embedded QuickJS JavaScript engine\n");
    std::printf("  --help                   Show this help message\n");
}

#if !defined(MACWEB_HEADLESS_ONLY)
static uint8_t sdlKeyToMacAscii(SDL_Keycode sym) {
    switch (sym) {
        case SDLK_BACKSPACE: return 8;
        case SDLK_DELETE:    return 127;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:  return '\r';
        case SDLK_ESCAPE:    return 27;
        case SDLK_TAB:       return '\t';
        case SDLK_HOME:      return 1;
        case SDLK_END:       return 4;
        case SDLK_PAGEUP:    return 11;
        case SDLK_PAGEDOWN:  return 12;
        case SDLK_LEFT:      return 28;
        case SDLK_RIGHT:     return 29;
        case SDLK_UP:        return 30;
        case SDLK_DOWN:      return 31;
        default:             return 0;
    }
}
#endif

struct DirLink {
    const char* label;
    const char* url;
    mac::MacRect rect{};
};

struct MacWebToolbar {
    mac::MacRect btnBack{};
    mac::MacRect btnFwd{};
    mac::MacRect btnHome{};
    mac::MacRect btnReload{};
    mac::MacRect btnImages{};
    mac::MacRect btnPrint{};
    mac::MacRect btnFind{};
    mac::MacRect btnStop{};
    mac::MacRect btnJs{};
    mac::MacRect btnDev{};
    mac::MacRect btnWidgets{};
    mac::MacRect btnBookmarks{};
    mac::MacRect btnGo{};
    mac::MacRect throbberRect{};
    std::vector<DirLink> dirLinks;
    mac::toolbox_ui::TERef urlEdit;

    void layout(int screenW, bool jsOn, bool devOpen, const std::string& widgetLabel) {
        (void)jsOn;
        (void)devOpen;
        (void)widgetLabel;
        using namespace mac::toolbox_ui;
        // Row 1 (y=0..46): classic 1996 sculpted icon+label buttons + top-right 36x36 starry throbber
        const int16_t bTop = 4, bBot = 42;
        int16_t x = 6;
        auto addBtn = [&](int16_t w) -> mac::MacRect {
            mac::MacRect r{bTop, x, bBot, static_cast<int16_t>(x + w)};
            x = static_cast<int16_t>(x + w + 3);
            return r;
        };
        btnBack   = addBtn(46);
        btnFwd    = addBtn(50);
        btnHome   = addBtn(46);
        btnReload = addBtn(48);
        btnImages = addBtn(48);
        btnPrint  = addBtn(44);
        btnFind   = addBtn(44);
        btnStop   = addBtn(44);

        throbberRect = {5, static_cast<int16_t>(screenW - 42), 41, static_cast<int16_t>(screenW - 6)};

        int16_t pillRight = static_cast<int16_t>(throbberRect.left - 8);
        if (screenW >= 620) {
            btnWidgets = {12, static_cast<int16_t>(pillRight - 84), 34, pillRight};
            pillRight = static_cast<int16_t>(btnWidgets.left - 4);
        } else {
            btnWidgets = {};
        }
        if (screenW >= 510) {
            btnDev = {12, static_cast<int16_t>(pillRight - 42), 34, pillRight};
            pillRight = static_cast<int16_t>(btnDev.left - 4);
            btnJs = {12, static_cast<int16_t>(pillRight - 48), 34, pillRight};
        } else {
            btnDev = {};
            btnJs = {};
        }

        // Row 2 (y=46..70): sunken 3D Location: bar + Bookmarks + Go
        btnGo = {49, static_cast<int16_t>(screenW - 44), 67, static_cast<int16_t>(screenW - 6)};
        int16_t urlRight = static_cast<int16_t>(btnGo.left - 4);
        if (screenW >= 540) {
            btnBookmarks = {49, static_cast<int16_t>(urlRight - 72), 67, urlRight};
            urlRight = static_cast<int16_t>(btnBookmarks.left - 4);
        } else {
            btnBookmarks = {};
        }
        mac::MacRect urlR = {49, 86, 67, urlRight};
        if (!urlEdit) {
            urlEdit = TENew(urlR, urlR, false, false);
        } else {
            urlEdit->destRect = urlR;
            urlEdit->viewRect = urlR;
        }

        // Row 3 (y=70..90): thin sculpted Directory quick-links bar
        dirLinks = {
            {"What's Cool", "about:home", {}},
            {"MacRepo",     "https://www.macintoshrepository.org/", {}},
            {"Wikipedia",   "https://en.wikipedia.org/wiki/Macintosh", {}},
            {"Hacker News", "https://news.ycombinator.com/", {}},
            {"YouTube",     "https://www.youtube.ca/results?search_query=macintosh", {}},
            {"About",       "about:version", {}}
        };
        int gap = 4;
        int usable = std::max(120, screenW - 12 - gap * (static_cast<int>(dirLinks.size()) - 1));
        int bw = std::max(44, usable / static_cast<int>(dirLinks.size()));
        int16_t dx = 6;
        for (size_t i = 0; i < dirLinks.size(); ++i) {
            int16_t right = (i + 1 == dirLinks.size())
                ? static_cast<int16_t>(screenW - 6)
                : static_cast<int16_t>(std::min<int>(screenW - 6, dx + bw));
            dirLinks[i].rect = {72, dx, 88, right};
            dx = static_cast<int16_t>(right + gap);
        }
    }
};

static void drawBevelBox(mac::QuickDraw& qd, const mac::MacRect& r, bool sunken,
                         mac::RGBColor fill = {208, 208, 208}) {
    if (qd.colorMode()) {
        qd.fillRectRGB(r, fill);
        mac::RGBColor hi = sunken ? mac::RGBColor{112, 112, 118} : mac::RGBColor{248, 248, 250};
        mac::RGBColor lo = sunken ? mac::RGBColor{248, 248, 250} : mac::RGBColor{104, 104, 112};
        qd.setForeColor(hi);
        qd.moveTo(r.left, static_cast<int16_t>(r.bottom - 1));
        qd.lineTo(r.left, r.top);
        qd.lineTo(static_cast<int16_t>(r.right - 1), r.top);
        qd.setForeColor(lo);
        qd.moveTo(static_cast<int16_t>(r.right - 1), r.top);
        qd.lineTo(static_cast<int16_t>(r.right - 1), static_cast<int16_t>(r.bottom - 1));
        qd.lineTo(r.left, static_cast<int16_t>(r.bottom - 1));
    } else {
        qd.fillRect(r, mac::QuickDraw::PAT_WHITE);
        qd.setForeColor({0, 0, 0});
        qd.frameRect(r);
    }
}

static void drawNavIcon(mac::QuickDraw& qd, int kind, int cx, int cy) {
    // Crisp 100% clean-room 16x16 retro toolbar glyphs
    auto px = [&](int dx, int dy, mac::RGBColor c) {
        qd.setPixelRGBGlobal(cx + dx, cy + dy, c);
    };
    auto hline = [&](int x0, int x1, int y, mac::RGBColor c) {
        for (int x = x0; x <= x1; ++x) px(x, y, c);
    };
    auto rect = [&](int x0, int y0, int x1, int y1, mac::RGBColor c) {
        for (int y = y0; y <= y1; ++y) hline(x0, x1, y, c);
    };
    const mac::RGBColor kBlue{28, 86, 176};
    const mac::RGBColor kTeal{22, 134, 118};
    const mac::RGBColor kRed{196, 36, 32};
    const mac::RGBColor kGold{224, 168, 28};
    const mac::RGBColor kDark{36, 40, 48};
    const mac::RGBColor kWhite{250, 250, 252};
    const mac::RGBColor kPaper{244, 242, 232};
    const mac::RGBColor kGreen{48, 148, 64};

    if (kind == 0) { // Back arrow
        for (int d = 0; d <= 5; ++d) hline(-6 + d, -6 + d + 2, -d, kBlue);
        for (int d = 0; d <= 5; ++d) hline(-6 + d, -6 + d + 2, d, kBlue);
        rect(-5, -2, 6, 2, kBlue);
        hline(-4, 5, -1, {96, 152, 232});
    } else if (kind == 1) { // Forward arrow
        for (int d = 0; d <= 5; ++d) hline(4 - d, 6 - d, -d, kBlue);
        for (int d = 0; d <= 5; ++d) hline(4 - d, 6 - d, d, kBlue);
        rect(-6, -2, 5, 2, kBlue);
        hline(-5, 4, -1, {96, 152, 232});
    } else if (kind == 2) { // Home (little red-roofed house)
        for (int r = 0; r <= 5; ++r) hline(-r - 1, r + 1, -6 + r, kRed);
        rect(-5, 0, 5, 6, kPaper);
        rect(-5, 0, -5, 6, kDark); rect(5, 0, 5, 6, kDark); hline(-5, 5, 6, kDark);
        rect(-1, 2, 1, 6, {128, 72, 36});
        rect(2, 1, 4, 3, {118, 182, 236});
    } else if (kind == 3) { // Reload (dual circular green-teal arrows)
        for (int x = -4; x <= 4; ++x) {
            px(x, -5, kTeal); px(x, -4, kTeal);
            px(x, 4, kTeal); px(x, 5, kTeal);
        }
        rect(-5, -3, -4, 3, kTeal);
        rect(4, -3, 5, 3, kTeal);
        rect(2, -7, 4, -3, kTeal); px(5, -5, kTeal); px(6, -5, kTeal);
        rect(-4, 3, -2, 7, kTeal); px(-5, 5, kTeal); px(-6, 5, kTeal);
    } else if (kind == 4) { // Images (landscape frame)
        rect(-6, -5, 6, 5, kDark);
        rect(-5, -4, 5, 4, {128, 198, 248});
        rect(-3, -3, -1, -1, kGold);
        for (int r = 0; r <= 4; ++r) hline(-5 + r, -5 + r + (4 - r) * 2, 4 - r, kGreen);
        for (int r = 0; r <= 3; ++r) hline(0 + r, 5, 4 - r, {32, 108, 48});
    } else if (kind == 5) { // Print (classic beige printer + sheet)
        rect(-4, -6, 4, -2, kWhite); rect(-4, -6, 4, -6, kDark);
        rect(-6, -2, 6, 3, {192, 190, 178}); rect(-6, -2, 6, -2, kDark); hline(-6, 6, 3, kDark);
        rect(-4, 2, 4, 6, kWhite); hline(-3, 2, 4, kDark);
        px(4, 0, kGreen);
    } else if (kind == 6) { // Find (magnifying glass)
        rect(-5, -5, 1, 1, {198, 228, 250});
        hline(-4, 0, -6, kDark); hline(-4, 0, 2, kDark);
        rect(-6, -4, -6, 0, kDark); rect(2, -4, 2, 0, kDark);
        px(-5, -5, kDark); px(1, -5, kDark); px(-5, 1, kDark); px(1, 1, kDark);
        for (int d = 2; d <= 6; ++d) { px(d, d, {120, 74, 36}); px(d - 1, d, kDark); }
    } else if (kind == 7) { // Stop (red octagon + white X)
        rect(-3, -6, 3, 6, kRed);
        rect(-6, -3, 6, 3, kRed);
        rect(-5, -4, 5, 4, kRed);
        rect(-4, -5, 4, 5, kRed);
        for (int d = -3; d <= 3; ++d) {
            px(d, d, kWhite); px(d, -d, kWhite);
            if (d < 3) { px(d + 1, d, kWhite); px(d + 1, -d, kWhite); }
        }
    }
}

static void drawThrobber(mac::QuickDraw& qd, const mac::MacRect& r, bool animating, int phase) {
    drawBevelBox(qd, r, true, {8, 18, 52});
    const int skyL = r.left + 2;
    const int skyT = r.top + 2;
    const int skyR = r.right - 2;
    const int skyB = r.bottom - 2;
    const int skyW = std::max(1, skyR - skyL);
    const int skyH = std::max(1, skyB - skyT);
    const int cx = skyL + skyW / 2;
    const int cy = skyT + (skyH / 2) - 2;
    const int ph = animating ? (phase & 15) : 0;

    static constexpr const char* kCrestM[9] = {
        "kk.......kk",
        "kfk.....kfk",
        "kffk...kffk",
        "kfgtk.ktgfk",
        "kfk.kgk.kfk",
        "kfk..k..kfk",
        "kfk.....kfk",
        "kfk.....kfk",
        "kkk.....kkk"
    };

    if (!qd.colorMode()) {
        mac::MacRect sky{static_cast<int16_t>(skyT), static_cast<int16_t>(skyL),
                         static_cast<int16_t>(skyB), static_cast<int16_t>(skyR)};
        qd.fillRect(sky, mac::QuickDraw::PAT_BLACK);
        auto putMono = [&](int px, int py) {
            if (px >= skyL && px < skyR && py >= skyT && py < skyB) {
                qd.fillRect({static_cast<int16_t>(py), static_cast<int16_t>(px),
                             static_cast<int16_t>(py + 1), static_cast<int16_t>(px + 1)},
                            mac::QuickDraw::PAT_WHITE);
            }
        };
        for (int rx = 0; rx < skyW; ++rx) {
            int dx = rx - (skyW / 2);
            int hy = (skyH - 8) + (dx * dx) / 42;
            putMono(skyL + rx, skyT + hy);
        }
        if (animating) {
            for (int mi = 0; mi < 3; ++mi) {
                int step = (ph + mi * 5) & 15;
                int hx = skyL + 30 - step * 3;
                int hy = skyT + (mi * 7 - 2) + (step * 3) / 2;
                for (int t = 0; t < 6; ++t) putMono(hx + t, hy - (t / 2));
            }
        }
        int mx0 = cx - 5;
        int my0 = cy - 4;
        for (int row = 0; row < 9; ++row) {
            for (int col = 0; col < 11; ++col) {
                char ch = kCrestM[row][col];
                if (ch == 'f' || ch == 'g' || ch == 't') putMono(mx0 + col, my0 + row);
            }
        }
        return;
    }

    auto putPx = [&](int px, int py, mac::RGBColor c) {
        if (px >= skyL && px < skyR && py >= skyT && py < skyB) {
            qd.setPixelRGBGlobal(px, py, c);
        }
    };
    const int pulse = animating ? (4 - std::abs((ph & 7) - 4)) : 0;

    // 1. Midnight-indigo cosmos + curved glowing cyan/teal planet horizon
    for (int ry = 0; ry < skyH; ++ry) {
        for (int rx = 0; rx < skyW; ++rx) {
            int dx = rx - (skyW / 2);
            int horizonY = (skyH - 9) + (dx * dx) / 40;
            mac::RGBColor rc;
            if (ry < horizonY - 1) {
                rc = {
                    static_cast<uint8_t>(std::min(255, 4 + (ry * 6) / 24)),
                    static_cast<uint8_t>(std::min(255, 10 + (ry * 22) / 24 + (animating ? pulse * 2 : 0))),
                    static_cast<uint8_t>(std::min(255, 34 + (ry * 42) / 24 + (animating ? pulse * 3 : 0)))
                };
            } else if (ry == horizonY - 1) {
                rc = {
                    static_cast<uint8_t>(std::min(255, animating ? (34 + pulse * 12) : 16)),
                    static_cast<uint8_t>(std::min(255, animating ? (96 + pulse * 18) : 64)),
                    static_cast<uint8_t>(std::min(255, animating ? (162 + pulse * 16) : 122))
                };
            } else if (ry == horizonY) {
                rc = {
                    static_cast<uint8_t>(std::min(255, animating ? (96 + pulse * 26) : 56)),
                    static_cast<uint8_t>(std::min(255, animating ? (196 + pulse * 14) : 158)),
                    static_cast<uint8_t>(std::min(255, animating ? (242 + pulse * 3) : 206))
                };
            } else {
                int depth = ry - horizonY;
                rc = {
                    static_cast<uint8_t>(std::max(8, (animating ? (26 + pulse * 4) : 14) - depth * 2)),
                    static_cast<uint8_t>(std::max(28, (animating ? (104 + pulse * 8) : 74) - depth * 8)),
                    static_cast<uint8_t>(std::max(56, (animating ? (156 + pulse * 8) : 122) - depth * 9))
                };
            }
            putPx(skyL + rx, skyT + ry, rc);
        }
    }

    // 2. Sparkling starfield
    static constexpr int kStars[12][2] = {
        {3, 3}, {10, 5}, {21, 3}, {28, 5}, {5, 11}, {27, 10},
        {3, 19}, {28, 18}, {8, 22}, {24, 21}, {15, 2}, {19, 6}
    };
    for (int i = 0; i < 12; ++i) {
        int sx = skyL + (kStars[i][0] % skyW);
        int sy = skyT + (kStars[i][1] % skyH);
        bool flash = animating && (((i * 3 + ph) % 5) == 0);
        if (flash) {
            putPx(sx, sy, {255, 252, 212});
            putPx(sx - 1, sy, {118, 198, 252});
            putPx(sx + 1, sy, {118, 198, 252});
            putPx(sx, sy - 1, {118, 198, 252});
            putPx(sx, sy + 1, {118, 198, 252});
        } else {
            putPx(sx, sy, ((i & 1) == 0) ? mac::RGBColor{232, 242, 255} : mac::RGBColor{140, 174, 222});
        }
    }

    // 3. Classic Netscape diagonal meteor shower streaking top-right -> bottom-left while navigating
    if (animating) {
        struct MeteorDef { int startX; int startY; int phaseOff; int tailLen; bool warm; };
        static constexpr MeteorDef kMeteors[5] = {
            {31, -2,  0, 9, true},
            {36,  4,  3, 8, false},
            {26, -4,  6, 8, true},
            {38, 11, 10, 7, false},
            {33,  1, 13, 9, true}
        };
        for (const auto& m : kMeteors) {
            int step = (ph + m.phaseOff) & 15;
            int hx = skyL + m.startX - step * 3;
            int hy = skyT + m.startY + (step * 3) / 2;
            putPx(hx, hy, {255, 255, 236});
            mac::RGBColor headGlow = m.warm ? mac::RGBColor{255, 238, 160} : mac::RGBColor{196, 246, 255};
            putPx(hx + 1, hy, headGlow);
            putPx(hx, hy - 1, headGlow);
            for (int t = 1; t <= m.tailLen; ++t) {
                int tx = hx + t;
                int ty = hy - (t / 2);
                mac::RGBColor tc;
                if (t <= 2) tc = m.warm ? mac::RGBColor{255, 228, 128} : mac::RGBColor{172, 238, 255};
                else if (t <= 4) tc = m.warm ? mac::RGBColor{246, 186, 88} : mac::RGBColor{104, 212, 255};
                else if (t <= 6) tc = {64, 158, 234};
                else tc = {36, 98, 182};
                putPx(tx, ty, tc);
                if (t <= 3) putPx(tx, ty - 1, m.warm ? mac::RGBColor{180, 146, 84} : mac::RGBColor{76, 164, 224});
            }
        }
    }

    // 4. Pulsing radiant compass starburst + expanding energy ripple ring behind the "M" crest
    if (animating) {
        int rad = 6 + (ph & 7);
        mac::RGBColor ringC = (rad <= 10) ? mac::RGBColor{118, 218, 255} : mac::RGBColor{74, 162, 224};
        for (int dy = -rad; dy <= rad; ++dy) {
            for (int dx = -rad; dx <= rad; ++dx) {
                int err = std::abs(dx * dx + dy * dy - rad * rad);
                if (err <= rad && (((dx + dy + ph) & 1) == 0)) {
                    putPx(cx + dx, cy + dy, ringC);
                }
            }
        }
        bool cardFlare = ((ph & 1) == 0);
        int cardLen = cardFlare ? 12 : 8;
        int diagLen = cardFlare ? 5 : 9;
        for (int d = -cardLen; d <= cardLen; ++d) {
            mac::RGBColor ray = (std::abs(d) <= 5) ? mac::RGBColor{255, 232, 136} : mac::RGBColor{136, 226, 255};
            putPx(cx + d, cy, ray);
            putPx(cx, cy + d, ray);
        }
        for (int d = -diagLen; d <= diagLen; ++d) {
            mac::RGBColor ray = (std::abs(d) <= 3) ? mac::RGBColor{255, 228, 128} : mac::RGBColor{146, 224, 255};
            putPx(cx + d, cy + d, ray);
            putPx(cx + d, cy - d, ray);
        }
    } else {
        for (int d = -9; d <= 9; ++d) {
            mac::RGBColor ray = (std::abs(d) <= 4) ? mac::RGBColor{244, 216, 122} : mac::RGBColor{116, 202, 246};
            putPx(cx + d, cy, ray);
            putPx(cx, cy + d, ray);
        }
        for (int d = -5; d <= 5; ++d) {
            putPx(cx + d, cy + d, {158, 198, 236});
            putPx(cx + d, cy - d, {158, 198, 236});
        }
    }

    // 5. Bold silver-white & gold "M" crest (11x9) with animated specular sheen
    mac::RGBColor mShadow = {16, 28, 72};
    mac::RGBColor mFace = {244, 246, 252};
    mac::RGBColor mTrim = animating ? mac::RGBColor{255, 226, 108} : mac::RGBColor{248, 206, 84};
    int sheenBand = (ph * 2) % 20;
    int mx0 = cx - 5;
    int my0 = cy - 4;
    for (int row = 0; row < 9; ++row) {
        for (int col = 0; col < 11; ++col) {
            char ch = kCrestM[row][col];
            if (ch == '.') continue;
            mac::RGBColor mc;
            if (ch == 'k') mc = mShadow;
            else if (ch == 'f') {
                bool glint = animating && (std::abs((col + row) - sheenBand) <= 1);
                mc = glint ? mac::RGBColor{255, 252, 224} : mFace;
            } else if (ch == 'g') mc = mTrim;
            else mc = {140, 218, 255};
            putPx(mx0 + col, my0 + row, mc);
        }
    }
}

static void drawSecurityKeyIcon(mac::QuickDraw& qd, int x, int y, bool secure) {
    mac::RGBColor badge = secure ? mac::RGBColor{24, 48, 108} : mac::RGBColor{116, 116, 124};
    mac::MacRect br{static_cast<int16_t>(y), static_cast<int16_t>(x),
                    static_cast<int16_t>(y + 14), static_cast<int16_t>(x + 18)};
    if (qd.colorMode()) qd.fillRectRGB(br, badge);
    else qd.frameRect(br);
    mac::RGBColor kcol = secure ? mac::RGBColor{255, 214, 68} : mac::RGBColor{212, 212, 220};
    // Key bow (left circle)
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            if (dx * dx + dy * dy >= 2 && dx * dx + dy * dy <= 5) {
                qd.setPixelRGBGlobal(x + 5 + dx, y + 7 + dy, kcol);
            }
        }
    }
    // Key shaft (broken gap if http:// insecure!)
    for (int dx = 8; dx <= 15; ++dx) {
        if (!secure && (dx == 11 || dx == 12)) continue;
        qd.setPixelRGBGlobal(x + dx, y + 7, kcol);
    }
    qd.setPixelRGBGlobal(x + 13, y + 8, kcol);
    qd.setPixelRGBGlobal(x + 15, y + 8, kcol);
    qd.setPixelRGBGlobal(x + 15, y + 9, kcol);
}

static bool saveScreenshotFile(const std::string& path, int w, int h, const uint8_t* rgb) {
    if (path.size() >= 4 &&
        (path.compare(path.size() - 4, 4, ".ppm") == 0 || path.compare(path.size() - 4, 4, ".PPM") == 0)) {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::fwrite(rgb, 1, static_cast<size_t>(w) * h * 3, f);
        std::fclose(f);
        return true;
    }
    return stbi_write_png(path.c_str(), w, h, 3, rgb, w * 3) != 0;
}

static void extractFramebufferRGB(const mac::Memory& mem, const mac::QuickDraw& qd,
                                  int fbW, int fbH, std::vector<uint8_t>& rgbBuf) {
    rgbBuf.resize(static_cast<size_t>(fbW) * fbH * 3);
    if (qd.colorMode()) {
        std::memcpy(rgbBuf.data(), qd.colorFramebuffer(), rgbBuf.size());
    } else {
        const uint8_t* fb = mem.framebuffer();
        int rb = static_cast<int>(mem.screenRowBytes());
        for (int y = 0; y < fbH; ++y) {
            for (int x = 0; x < fbW; ++x) {
                uint8_t v = (fb[y * rb + (x >> 3)] & (0x80u >> (x & 7))) ? 0 : 255;
                size_t o = static_cast<size_t>((y * fbW + x) * 3);
                rgbBuf[o] = rgbBuf[o + 1] = rgbBuf[o + 2] = v;
            }
        }
    }
}

struct DevToolsPanel {
    enum class Tab { Console = 0, Network = 1, Elements = 2 };
    bool open = false;
    Tab tab = Tab::Console;
    int height = 210;
    int scrollLine = 0;
    mac::toolbox_ui::TERef replEdit;
    mac::MacRect panelRect{};
    mac::MacRect tabConsoleRect{};
    mac::MacRect tabNetworkRect{};
    mac::MacRect tabElementsRect{};
    mac::MacRect clearBtnRect{};
    mac::MacRect closeBtnRect{};
    mac::MacRect replRect{};

    void layout(int fbW, int fbH, int statusH) {
        int h = std::clamp(height, 120, std::max(120, fbH / 2));
        int top = std::max(48 + 80, fbH - statusH - h);
        panelRect = {static_cast<int16_t>(top), 0, static_cast<int16_t>(fbH - statusH), static_cast<int16_t>(fbW)};
        int16_t ty0 = static_cast<int16_t>(top + 2);
        int16_t ty1 = static_cast<int16_t>(top + 20);
        tabConsoleRect  = {ty0, 6,   ty1, 78};
        tabNetworkRect  = {ty0, 82,  ty1, 154};
        tabElementsRect = {ty0, 158, ty1, 234};
        clearBtnRect    = {ty0, static_cast<int16_t>(std::max(244, fbW - 86)), ty1, static_cast<int16_t>(std::max(284, fbW - 34))};
        closeBtnRect    = {ty0, static_cast<int16_t>(std::max(290, fbW - 26)), ty1, static_cast<int16_t>(fbW - 6)};
        replRect = {static_cast<int16_t>(panelRect.bottom - 20), 20,
                    static_cast<int16_t>(panelRect.bottom - 2), static_cast<int16_t>(fbW - 6)};
        if (!replEdit) {
            replEdit = mac::toolbox_ui::TENew(replRect, replRect, false, false);
        } else {
            replEdit->destRect = replRect;
            replEdit->viewRect = replRect;
        }
    }

    static std::string clipToWidth(const std::string& s, int maxChars) {
        if (static_cast<int>(s.size()) <= maxChars) return s;
        if (maxChars <= 3) return s.substr(0, static_cast<size_t>(std::max(0, maxChars)));
        return s.substr(0, static_cast<size_t>(maxChars - 3)) + "...";
    }

    void paint(mac::QuickDraw& qd, const mac::WebEngine& web, int fbW) {
        if (!open) return;
        qd.resetClip();
        qd.setOrigin(0, 0);
        qd.penNormal();

        // Background & top divider
        if (qd.colorMode()) qd.fillRectRGB(panelRect, {245, 246, 250});
        else qd.fillRect(panelRect, mac::QuickDraw::PAT_WHITE);
        qd.setForeColor({64, 72, 92});
        qd.moveTo(panelRect.left, panelRect.top);
        qd.lineTo(panelRect.right, panelRect.top);

        // Header bar
        mac::MacRect hdr = {static_cast<int16_t>(panelRect.top + 1), panelRect.left,
                            static_cast<int16_t>(panelRect.top + 22), panelRect.right};
        if (qd.colorMode()) qd.fillRectRGB(hdr, {226, 229, 238});
        qd.setForeColor({120, 126, 144});
        qd.moveTo(panelRect.left, static_cast<int16_t>(panelRect.top + 22));
        qd.lineTo(panelRect.right, static_cast<int16_t>(panelRect.top + 22));

        auto drawTab = [&](const mac::MacRect& r, const char* label, bool active) {
            if (qd.colorMode()) {
                qd.fillRectRGB(r, active ? mac::RGBColor{255, 255, 255} : mac::RGBColor{212, 216, 228});
            } else {
                qd.fillRect(r, active ? mac::QuickDraw::PAT_WHITE : mac::QuickDraw::PAT_LTGRAY);
            }
            qd.setForeColor(active ? mac::RGBColor{26, 58, 122} : mac::RGBColor{40, 44, 56});
            qd.frameRect(r);
            qd.state().txFont = mac::FONT_GENEVA;
            qd.state().txFace = active ? mac::STYLE_BOLD : mac::STYLE_PLAIN;
            qd.state().txMode = mac::srcOr;
            qd.drawCenteredString(r, label);
        };
        drawTab(tabConsoleRect,  "Console",  tab == Tab::Console);
        drawTab(tabNetworkRect,  "Network",  tab == Tab::Network);
        drawTab(tabElementsRect, "Elements", tab == Tab::Elements);
        drawTab(clearBtnRect,    "Clear",    false);
        drawTab(closeBtnRect,    "X",        false);

        int contentTop = panelRect.top + 25;
        int contentBot = (tab == Tab::Console) ? (panelRect.bottom - 24) : (panelRect.bottom - 3);
        int lineH = 13;
        int visLines = std::max(1, (contentBot - contentTop) / lineH);
        int maxChars = std::max(32, (fbW - 16) / 6);

        qd.setClipRect({static_cast<int16_t>(contentTop), 0,
                        static_cast<int16_t>(contentBot), static_cast<int16_t>(fbW)});
        qd.state().txFont = mac::FONT_MONACO;
        qd.state().txFace = mac::STYLE_PLAIN;
        qd.state().txMode = mac::srcOr;

        if (tab == Tab::Console) {
            const auto& entries = web.consoleEntries();
            int total = static_cast<int>(entries.size());
            int maxSc = std::max(0, total - visLines);
            scrollLine = std::clamp(scrollLine, 0, maxSc);
            int y = contentTop + 10;
            if (entries.empty()) {
                qd.setForeColor({120, 126, 140});
                qd.drawStringAt(8, static_cast<int16_t>(y), "(Console empty - type JS below and press Enter)");
            } else {
                for (int i = scrollLine; i < total && (i - scrollLine) < visLines; ++i) {
                    const auto& e = entries[static_cast<size_t>(i)];
                    const char* prefix = "  ";
                    mac::RGBColor col{32, 36, 44};
                    switch (e.level) {
                        case mac::WebEngine::ConsoleEntry::Level::Info:   prefix = "[i] "; col = {24, 92, 180}; break;
                        case mac::WebEngine::ConsoleEntry::Level::Warn:   prefix = "[!] "; col = {168, 102, 0}; break;
                        case mac::WebEngine::ConsoleEntry::Level::Error:  prefix = "[x] "; col = {196, 28, 28}; break;
                        case mac::WebEngine::ConsoleEntry::Level::Input:  prefix = "> ";   col = {20, 52, 128}; break;
                        case mac::WebEngine::ConsoleEntry::Level::Result: prefix = "< ";   col = {16, 118, 92}; break;
                        default: prefix = "  "; col = {32, 36, 44}; break;
                    }
                    qd.setForeColor(col);
                    qd.drawStringAt(6, static_cast<int16_t>(y), clipToWidth(std::string(prefix) + e.text, maxChars));
                    y += lineH;
                }
            }
            qd.resetClip();
            qd.setForeColor({160, 166, 182});
            qd.moveTo(panelRect.left, static_cast<int16_t>(panelRect.bottom - 22));
            qd.lineTo(panelRect.right, static_cast<int16_t>(panelRect.bottom - 22));
            qd.setForeColor({26, 58, 122});
            qd.state().txFont = mac::FONT_MONACO;
            qd.drawStringAt(6, static_cast<int16_t>(panelRect.bottom - 7), ">");
            mac::toolbox_ui::TEUpdate(qd, replEdit, "Eval JS (e.g. document.title, 1+2, document.querySelectorAll('a').length)");
        } else if (tab == Tab::Network) {
            auto nets = web.networkEntries();
            int total = static_cast<int>(nets.size());
            int maxSc = std::max(0, total - visLines);
            scrollLine = std::clamp(scrollLine, 0, maxSc);
            int y = contentTop + 10;
            if (nets.empty()) {
                qd.setForeColor({120, 126, 140});
                qd.drawStringAt(8, static_cast<int16_t>(y), "(No HTTP requests recorded yet)");
            } else {
                for (int i = scrollLine; i < total && (i - scrollLine) < visLines; ++i) {
                    const auto& n = nets[static_cast<size_t>(i)];
                    bool bad = (n.statusCode == 0 || n.statusCode >= 400 || !n.error.empty());
                    qd.setForeColor(bad ? mac::RGBColor{196, 28, 28}
                                        : (n.cached ? mac::RGBColor{80, 96, 128} : mac::RGBColor{28, 36, 48}));
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "%3d %-4s %5uB %4dms %s ",
                                  n.statusCode, n.method.c_str(),
                                  static_cast<unsigned>(n.bytes), n.durationMs,
                                  n.cached ? "[C]" : "   ");
                    std::string line = std::string(buf) + n.url;
                    if (!n.error.empty()) line += " (" + n.error + ")";
                    qd.drawStringAt(6, static_cast<int16_t>(y), clipToWidth(line, maxChars));
                    y += lineH;
                }
            }
        } else {
            std::string tree = web.domTreeSummary(200);
            std::vector<std::string> lines;
            size_t p = 0;
            while (p < tree.size()) {
                size_t nl = tree.find('\n', p);
                if (nl == std::string::npos) nl = tree.size();
                lines.push_back(tree.substr(p, nl - p));
                p = nl + 1;
            }
            int total = static_cast<int>(lines.size());
            int maxSc = std::max(0, total - visLines);
            scrollLine = std::clamp(scrollLine, 0, maxSc);
            int y = contentTop + 10;
            qd.setForeColor({28, 52, 92});
            for (int i = scrollLine; i < total && (i - scrollLine) < visLines; ++i) {
                qd.drawStringAt(6, static_cast<int16_t>(y), clipToWidth(lines[static_cast<size_t>(i)], maxChars));
                y += lineH;
            }
        }
        qd.resetClip();
        qd.setForeColor({0, 0, 0});
    }
};

struct FindBar {
    static constexpr int kHeight = 24;
    bool open = false;
    mac::toolbox_ui::TERef findEdit;
    mac::toolbox_ui::ControlRef btnPrev;
    mac::toolbox_ui::ControlRef btnNext;
    mac::toolbox_ui::ControlRef btnClose;
    mac::MacRect barRect{};
    int countX = 0;

    void layout(int fbW, int topY) {
        using namespace mac::toolbox_ui;
        barRect = {static_cast<int16_t>(topY), 0,
                   static_cast<int16_t>(topY + kHeight), static_cast<int16_t>(fbW)};
        int editRight = std::clamp(fbW - 190, 140, 340);
        mac::MacRect editR = {static_cast<int16_t>(topY + 3), 44,
                              static_cast<int16_t>(topY + 21), static_cast<int16_t>(editRight)};
        if (!findEdit) {
            findEdit = TENew(editR, editR, false, false);
        } else {
            findEdit->destRect = editR;
            findEdit->viewRect = editR;
        }
        btnPrev  = NewControl({static_cast<int16_t>(topY + 3), static_cast<int16_t>(editRight + 6),
                               static_cast<int16_t>(topY + 21), static_cast<int16_t>(editRight + 32)},
                              "<", true, 0, 0, 1, pushButProc);
        btnNext  = NewControl({static_cast<int16_t>(topY + 3), static_cast<int16_t>(editRight + 36),
                               static_cast<int16_t>(topY + 21), static_cast<int16_t>(editRight + 62)},
                              ">", true, 0, 0, 1, pushButProc);
        countX = editRight + 70;
        btnClose = NewControl({static_cast<int16_t>(topY + 3), static_cast<int16_t>(std::max(editRight + 74, fbW - 26)),
                               static_cast<int16_t>(topY + 21), static_cast<int16_t>(fbW - 6)},
                              "X", true, 0, 0, 1, pushButProc);
    }

    void paint(mac::QuickDraw& qd, const mac::WebEngine& web) {
        if (!open) return;
        qd.resetClip();
        qd.setOrigin(0, 0);
        qd.penNormal();
        if (qd.colorMode()) qd.fillRectRGB(barRect, {236, 238, 246});
        else qd.fillRect(barRect, mac::QuickDraw::PAT_WHITE);
        qd.setForeColor({110, 116, 134});
        qd.moveTo(barRect.left, static_cast<int16_t>(barRect.bottom - 1));
        qd.lineTo(barRect.right, static_cast<int16_t>(barRect.bottom - 1));
        qd.setForeColor({0, 0, 0});
        qd.state().txFont = mac::FONT_CHICAGO;
        qd.state().txFace = mac::STYLE_PLAIN;
        qd.state().txMode = mac::srcOr;
        qd.drawStringAt(8, static_cast<int16_t>(barRect.top + 16), "Find:");
        mac::toolbox_ui::TEUpdate(qd, findEdit, "Find in page...");
        mac::toolbox_ui::Draw1Control(qd, btnPrev);
        mac::toolbox_ui::Draw1Control(qd, btnNext);
        mac::toolbox_ui::Draw1Control(qd, btnClose);

        std::string q = mac::toolbox_ui::TEGetText(findEdit);
        int cnt = web.findMatchCount();
        int cur = web.findCurrentIndex();
        std::string status;
        mac::RGBColor col{48, 54, 72};
        if (cnt > 0) {
            status = std::to_string(cur + 1) + "/" + std::to_string(cnt);
        } else if (!q.empty()) {
            status = "No matches";
            col = {180, 32, 32};
        }
        if (!status.empty()) {
            qd.setForeColor(col);
            qd.state().txFont = mac::FONT_GENEVA;
            qd.drawStringAt(static_cast<int16_t>(countX), static_cast<int16_t>(barRect.top + 16), status);
            qd.setForeColor({0, 0, 0});
        }
    }
};

static void paintChrome(mac::QuickDraw& qd, MacWebToolbar& bar, FindBar& findBar, DevToolsPanel& devtools,
                        mac::WebEngine& web,
                        int fbW, int fbH, int toolbarH, int statusH, const mac::MacRect& vp,
                        int throbberPhase = 0, bool throbberAnimating = false) {
    const bool animating = web.isTransferring() || throbberAnimating;
    qd.resetClip();
    qd.setOrigin(0, 0);
    qd.penNormal();
    qd.clearScreen(false);

    // Classic 1996 raised platinum 3D bevel toolbar (#D0D0D0)
    mac::MacRect topR = {0, 0, static_cast<int16_t>(toolbarH), static_cast<int16_t>(fbW)};
    if (qd.colorMode()) {
        qd.fillRectRGB(topR, {208, 208, 208});
        qd.setForeColor({248, 248, 250});
        qd.moveTo(0, 0); qd.lineTo(static_cast<int16_t>(fbW), 0);
        qd.moveTo(0, 46); qd.lineTo(static_cast<int16_t>(fbW), 46);
        qd.moveTo(0, 70); qd.lineTo(static_cast<int16_t>(fbW), 70);
        qd.setForeColor({128, 128, 136});
        qd.moveTo(0, 45); qd.lineTo(static_cast<int16_t>(fbW), 45);
        qd.moveTo(0, 69); qd.lineTo(static_cast<int16_t>(fbW), 69);
        qd.setForeColor({72, 72, 80});
        qd.moveTo(0, static_cast<int16_t>(toolbarH - 1));
        qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(toolbarH - 1));
    } else {
        qd.fillRect(topR, mac::QuickDraw::PAT_WHITE);
        qd.setForeColor({0, 0, 0});
        qd.moveTo(0, static_cast<int16_t>(toolbarH - 1));
        qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(toolbarH - 1));
    }

    auto drawIconBtn = [&](const mac::MacRect& r, int iconKind, const char* lbl, bool enabled = true) {
        drawBevelBox(qd, r, false, {212, 212, 216});
        int cx = (r.left + r.right) / 2;
        drawNavIcon(qd, iconKind, cx, r.top + 13);
        qd.setForeColor(enabled ? mac::RGBColor{20, 20, 24} : mac::RGBColor{128, 128, 134});
        qd.state().txFont = mac::FONT_GENEVA;
        qd.state().txFace = mac::STYLE_PLAIN;
        qd.state().txMode = mac::srcOr;
        mac::MacRect lblR{static_cast<int16_t>(r.bottom - 13), r.left, static_cast<int16_t>(r.bottom - 2), r.right};
        qd.drawCenteredString(lblR, lbl);
    };
    drawIconBtn(bar.btnBack,   0, "Back",    web.canGoBack());
    drawIconBtn(bar.btnFwd,    1, "Forward", web.canGoForward());
    drawIconBtn(bar.btnHome,   2, "Home",    true);
    drawIconBtn(bar.btnReload, 3, "Reload",  true);
    drawIconBtn(bar.btnImages, 4, web.loadImages() ? "Images" : "Text", true);
    drawIconBtn(bar.btnPrint,  5, "Print",   true);
    drawIconBtn(bar.btnFind,   6, "Find",    true);
    drawIconBtn(bar.btnStop,   7, "Stop",    animating);

    auto drawSmallBtn = [&](const mac::MacRect& r, const char* lbl, bool active = false) {
        if (r.empty()) return;
        drawBevelBox(qd, r, active, active ? mac::RGBColor{188, 196, 216} : mac::RGBColor{216, 216, 220});
        qd.setForeColor({20, 24, 32});
        qd.state().txFont = mac::FONT_GENEVA;
        qd.state().txFace = active ? mac::STYLE_BOLD : mac::STYLE_PLAIN;
        qd.state().txMode = mac::srcOr;
        qd.drawCenteredString(r, lbl);
    };
    drawSmallBtn(bar.btnJs, web.jsEnabled() ? "JS:On" : "JS:Off", web.jsEnabled());
    drawSmallBtn(bar.btnDev, devtools.open ? "Dev-" : "Dev", devtools.open);
    if (!bar.btnWidgets.empty()) {
        std::string widLbl = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                 ? "UI: Flat QD" : "UI: Toolbox";
        drawSmallBtn(bar.btnWidgets, widLbl.c_str(), false);
    }

    drawThrobber(qd, bar.throbberRect, animating, throbberPhase);

    // Row 2: Location: label + mini page badge + recessed white input + Bookmarks + Go
    qd.setForeColor({16, 16, 20});
    qd.state().txFont = mac::FONT_GENEVA;
    qd.state().txFace = mac::STYLE_BOLD;
    qd.state().txMode = mac::srcOr;
    qd.drawStringAt(8, 62, "Location:");
    mac::MacRect docIc{51, 68, 65, 81};
    drawBevelBox(qd, docIc, false, {248, 248, 244});
    qd.setForeColor({48, 92, 168});
    qd.moveTo(71, 55); qd.lineTo(78, 55);
    qd.moveTo(71, 58); qd.lineTo(78, 58);
    qd.moveTo(71, 61); qd.lineTo(76, 61);
    mac::MacRect locFrame{static_cast<int16_t>(bar.urlEdit->viewRect.top - 1),
                          static_cast<int16_t>(bar.urlEdit->viewRect.left - 1),
                          static_cast<int16_t>(bar.urlEdit->viewRect.bottom + 1),
                          static_cast<int16_t>(bar.urlEdit->viewRect.right + 1)};
    drawBevelBox(qd, locFrame, true, {255, 255, 255});
    mac::toolbox_ui::TEUpdate(qd, bar.urlEdit, "Enter URL (e.g. https://www.youtube.ca/)");
    drawSmallBtn(bar.btnBookmarks, "Bookmarks", false);
    drawSmallBtn(bar.btnGo, "Go", false);

    // Row 3: Directory quick-links bar
    for (const auto& dl : bar.dirLinks) {
        drawSmallBtn(dl.rect, dl.label, false);
    }

    if (findBar.open) {
        findBar.layout(fbW, toolbarH);
        findBar.paint(qd, web);
    }

    web.render(vp, true);
    if (!web.hoveredUrl().empty()) {
        std::string tip = DevToolsPanel::clipToWidth(web.hoveredUrl(), std::max(32, (fbW - 40) / 6));
        int tipW = std::min(fbW - 24, mac::BitmapFonts::stringWidth(mac::FONT_GENEVA, tip) + 12);
        int tipH = 16;
        mac::MacRect pill = {
            static_cast<int16_t>(std::max<int>(vp.top + 2, vp.bottom - tipH - 2)),
            static_cast<int16_t>(vp.left + 2),
            static_cast<int16_t>(vp.bottom - 2),
            static_cast<int16_t>(vp.left + 2 + tipW)
        };
        if (qd.colorMode()) qd.fillRectRGB(pill, {242, 244, 250});
        else qd.fillRect(pill, mac::QuickDraw::PAT_WHITE);
        qd.setForeColor({110, 120, 144});
        qd.frameRect(pill);
        qd.setForeColor({26, 58, 122});
        qd.state().txFont = mac::FONT_GENEVA;
        qd.state().txFace = mac::STYLE_PLAIN;
        qd.state().txMode = mac::srcOr;
        qd.drawStringAt(static_cast<int16_t>(pill.left + 5), static_cast<int16_t>(pill.bottom - 4), tip);
        qd.setForeColor({0, 0, 0});
    }
    if (devtools.open) {
        devtools.layout(fbW, fbH, statusH);
        devtools.paint(qd, web, fbW);
    }

    // Classic recessed bottom status bar with Security Key + blue progress meter + status text
    mac::MacRect stR = {static_cast<int16_t>(fbH - statusH), 0,
                        static_cast<int16_t>(fbH), static_cast<int16_t>(fbW)};
    drawBevelBox(qd, stR, false, {208, 208, 208});
    bool isHttps = (web.currentUrl().rfind("https://", 0) == 0);
    drawSecurityKeyIcon(qd, 4, fbH - statusH + 3, isHttps);

    int16_t stTextX = 28;
    if (animating && fbW >= 320) {
        mac::MacRect pTrack{static_cast<int16_t>(fbH - statusH + 4), 26,
                            static_cast<int16_t>(fbH - 4), 130};
        drawBevelBox(qd, pTrack, true, {236, 236, 240});
        int fillW = 24 + ((throbberPhase * 11) % 78);
        mac::MacRect pFill{static_cast<int16_t>(pTrack.top + 1), static_cast<int16_t>(pTrack.left + 1),
                           static_cast<int16_t>(pTrack.bottom - 1),
                           static_cast<int16_t>(std::min<int>(pTrack.right - 1, pTrack.left + 1 + fillW))};
        if (qd.colorMode()) qd.fillRectRGB(pFill, {37, 99, 235});
        else qd.fillRect(pFill, mac::QuickDraw::PAT_BLACK);
        stTextX = 138;
    }
    mac::MacRect txtWell{static_cast<int16_t>(fbH - statusH + 2), stTextX,
                         static_cast<int16_t>(fbH - 2), static_cast<int16_t>(fbW - 4)};
    drawBevelBox(qd, txtWell, true, {214, 214, 218});
    qd.setForeColor({16, 16, 24});
    qd.state().txFont = mac::FONT_GENEVA;
    qd.state().txFace = mac::STYLE_PLAIN;
    qd.state().txMode = mac::srcOr;
    auto info = web.buildInfo();
    std::string statusLine = !web.hoveredUrl().empty()
        ? ("Link: " + web.hoveredUrl())
        : (std::string(isHttps ? "[Secure] " : "") + web.statusText() +
           "   |   " + info.modeShortLabel() + "   |   " + info.activeWidgetBackend);
    qd.drawStringAt(static_cast<int16_t>(txtWell.left + 5), static_cast<int16_t>(fbH - 5), statusLine);
}

static void waitForPageAndResources(mac::WebEngine& web, int maxMs) {
    auto start = std::chrono::steady_clock::now();
    auto deadline = start + std::chrono::milliseconds(std::max(200, maxMs));
    // Phase 1: wait for main document HTTP navigation to finish
    while (web.isLoading() && std::chrono::steady_clock::now() < deadline) {
        web.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    web.poll();
    // Phase 2: wait for images / subresources
    int remaining = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now()).count());
    if (remaining > 50) {
        web.waitForImages(remaining);
    }
    web.poll();
}

} // namespace

int main(int argc, char** argv) {
    std::string startProxy = MACWEB_DEFAULT_PROXY_URL;
    mac::MacWebWidgetBackend startWidgets =
#if MACWEB_WIDGET_BACKEND == MACWEB_WIDGET_QD_FLAT
        mac::MacWebWidgetBackend::QuickDrawFlat;
#else
        mac::MacWebWidgetBackend::MacToolboxEmu;
#endif
    bool colorMode = true;
    bool hiRes = true;
    bool jsEnabled = true;
    bool preferDark = false;
    std::string startUrl = "about:home";
    std::string screenshotPath;
    bool showChromeInHeadless = false;
    bool startDevTools = false;
    int reqWidth = 0;
    int reqHeight = 0;
    int waitMs = 4000;
    struct HeadlessStep {
        enum class Kind { Click, Type, Enter, Scroll, SelectAll, DragSelect, Find };
        Kind kind = Kind::Click;
        int x = 0;
        int y = 0;
        int x2 = 0;
        int y2 = 0;
        std::string text;
    };
    std::vector<HeadlessStep> steps;
    bool playVideo = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        }
        if (arg == "--version" || arg == "-v") {
            mac::HttpClient::setProxyUrl(startProxy);
            mac::MacWebBuildInfo info;
            info.proxyUrl = mac::HttpClient::proxyUrl();
            auto fw = mac::createWidgetFramework(startWidgets);
            info.activeWidgetBackend = fw->backendName();
            std::printf("%s\n", info.bannerLine().c_str());
            std::printf("  Build network mode  : %s\n", info.modeDetailLabel().c_str());
            std::printf("  Widget framework    : %s\n", info.activeWidgetBackend.c_str());
            std::printf("  Target architecture : %s\n", info.targetArch.c_str());
            return 0;
        }
        if (arg == "--proxy" && i + 1 < argc) {
            startProxy = argv[++i];
        } else if (arg == "--url" && i + 1 < argc) {
            startUrl = argv[++i];
        } else if (arg == "--width" && i + 1 < argc) {
            reqWidth = std::clamp(std::atoi(argv[++i]), 320, 2048);
        } else if (arg == "--height" && i + 1 < argc) {
            reqHeight = std::clamp(std::atoi(argv[++i]), 240, 2048);
        } else if (arg == "--wait-ms" && i + 1 < argc) {
            waitMs = std::clamp(std::atoi(argv[++i]), 100, 60000);
        } else if (arg == "--screenshot" && i + 1 < argc) {
            screenshotPath = argv[++i];
        } else if (arg == "--chrome") {
            showChromeInHeadless = true;
        } else if (arg == "--no-chrome") {
            showChromeInHeadless = false;
        } else if (arg == "--devtools") {
            startDevTools = true;
            showChromeInHeadless = true;
        } else if (arg == "--scroll" && i + 1 < argc) {
            HeadlessStep st;
            st.kind = HeadlessStep::Kind::Scroll;
            st.y = std::max(0, std::atoi(argv[++i]));
            steps.push_back(std::move(st));
        } else if (arg == "--click" && i + 1 < argc) {
            int cx = 0, cy = 0;
            if (std::sscanf(argv[++i], "%d,%d", &cx, &cy) == 2) {
                HeadlessStep st;
                st.kind = HeadlessStep::Kind::Click;
                st.x = cx;
                st.y = cy;
                steps.push_back(std::move(st));
            }
        } else if (arg == "--type" && i + 1 < argc) {
            HeadlessStep st;
            st.kind = HeadlessStep::Kind::Type;
            st.text = argv[++i];
            steps.push_back(std::move(st));
        } else if (arg == "--enter") {
            HeadlessStep st;
            st.kind = HeadlessStep::Kind::Enter;
            steps.push_back(std::move(st));
        } else if (arg == "--find" && i + 1 < argc) {
            HeadlessStep st;
            st.kind = HeadlessStep::Kind::Find;
            st.text = argv[++i];
            steps.push_back(std::move(st));
        } else if (arg == "--select-all") {
            HeadlessStep st;
            st.kind = HeadlessStep::Kind::SelectAll;
            steps.push_back(std::move(st));
        } else if (arg == "--drag-select" && i + 1 < argc) {
            int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (std::sscanf(argv[++i], "%d,%d,%d,%d", &x1, &y1, &x2, &y2) == 4) {
                HeadlessStep st;
                st.kind = HeadlessStep::Kind::DragSelect;
                st.x = x1; st.y = y1; st.x2 = x2; st.y2 = y2;
                steps.push_back(std::move(st));
            }
        } else if (arg == "--play-video") {
            playVideo = true;
        } else if (arg == "--widgets" && i + 1 < argc) {
            mac::parseWidgetBackend(argv[++i], startWidgets);
        } else if (arg == "--mono") {
            colorMode = false;
        } else if (arg == "--classic-res") {
            hiRes = false;
        } else if (arg == "--no-js") {
            jsEnabled = false;
        } else if (arg == "--dark") {
            preferDark = true;
        } else if (!arg.empty() && arg[0] != '-') {
            startUrl = arg;
        }
    }

    mac::HttpClient::setProxyUrl(startProxy);

    // =========================================================================
    // Pure Headless Screenshot Mode (zero SDL2 / OpenGL / X11 required!)
    // =========================================================================
    if (!screenshotPath.empty()) {
        int fbW = (reqWidth > 0) ? reqWidth : (hiRes ? 1024 : 512);
        int fbH = (reqHeight > 0) ? reqHeight : (hiRes ? 768 : 342);

        mac::Memory mem;
        mac::QuickDraw qd(mem);
        qd.setDisplayMode(fbW, fbH, colorMode ? 24 : 1);
        qd.setColorMode(colorMode);

        mac::WebEngine web(qd);
        web.setJsEnabled(jsEnabled);
        web.setPrefersDarkMode(preferDark);
        web.setWidgetBackend(startWidgets);

        const int TOOLBAR_H = 90;
        const int STATUS_H  = 20;
        FindBar findBar;
        DevToolsPanel devtools;
        devtools.open = startDevTools;
        if (devtools.open) devtools.layout(fbW, fbH, STATUS_H);
        auto computeHeadlessVp = [&]() -> mac::MacRect {
            int vpTop = showChromeInHeadless ? (TOOLBAR_H + (findBar.open ? FindBar::kHeight : 0)) : 0;
            int vpBottom = showChromeInHeadless
                ? (devtools.open ? static_cast<int>(devtools.panelRect.top) : (fbH - STATUS_H))
                : fbH;
            return mac::MacRect{static_cast<int16_t>(vpTop), 0,
                                static_cast<int16_t>(vpBottom), static_cast<int16_t>(fbW)};
        };
        mac::MacRect vp = computeHeadlessVp();

        web.navigate(startUrl, true);
        waitForPageAndResources(web, waitMs);

        // Initial render so layout & hitboxes are computed
        qd.resetClip();
        qd.setOrigin(0, 0);
        qd.clearScreen(false);
        web.render(vp, showChromeInHeadless);

        // Replay optional headless interactions in EXACT CLI order (--click / --type / --enter / --scroll / --find)!
        for (const auto& st : steps) {
            if (st.kind == HeadlessStep::Kind::Click) {
                web.handleClick(st.x, st.y, vp, showChromeInHeadless);
                waitForPageAndResources(web, std::min(waitMs, 3500));
                web.render(vp, showChromeInHeadless);
            } else if (st.kind == HeadlessStep::Kind::Type) {
                for (char ch : st.text) {
                    web.handleKeyDown(static_cast<uint8_t>(ch), false, false);
                }
                web.render(vp, showChromeInHeadless);
            } else if (st.kind == HeadlessStep::Kind::Enter) {
                web.handleKeyDown('\r', false, false);
                waitForPageAndResources(web, waitMs);
                web.render(vp, showChromeInHeadless);
            } else if (st.kind == HeadlessStep::Kind::Scroll) {
                web.scrollTo(st.y);
                web.render(vp, showChromeInHeadless);
            } else if (st.kind == HeadlessStep::Kind::SelectAll) {
                web.selectAllText();
            } else if (st.kind == HeadlessStep::Kind::DragSelect) {
                if (web.beginTextSelection(st.x, st.y, vp, showChromeInHeadless, false)) {
                    web.updateTextSelection(st.x2, st.y2);
                    web.endTextSelection();
                }
            } else if (st.kind == HeadlessStep::Kind::Find) {
                findBar.open = true;
                findBar.layout(fbW, TOOLBAR_H);
                mac::toolbox_ui::TESetText(findBar.findEdit, st.text);
                vp = computeHeadlessVp();
                web.render(vp, showChromeInHeadless);
                web.findInPage(st.text);
                web.render(vp, showChromeInHeadless);
            }
        }
        if (playVideo) {
            bool gotFrame = web.playFirstVideo(std::max(waitMs, 5000));
            std::printf("Video playback start: gotFrame=%s (mediaElements=%d)\n",
                        gotFrame ? "true" : "false", web.mediaElementCount());
            // Let a few frames advance so we capture a rich mid-video frame!
            if (gotFrame) {
                std::this_thread::sleep_for(std::chrono::milliseconds(600));
            }
        }

        // Wait one more brief beat if any late images or video frames arrived after click/scroll
        web.poll();
        if (showChromeInHeadless) {
            MacWebToolbar bar;
            std::string widLbl = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                     ? "UI: Flat QD" : "UI: Toolbox";
            bar.layout(fbW, web.jsEnabled(), devtools.open, widLbl);
            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
            paintChrome(qd, bar, findBar, devtools, web, fbW, fbH, TOOLBAR_H, STATUS_H, vp);
        } else {
            qd.resetClip();
            qd.setOrigin(0, 0);
            qd.penNormal();
            qd.clearScreen(false);
            web.render(vp, false);
        }

        std::vector<uint8_t> rgbBuf;
        extractFramebufferRGB(mem, qd, fbW, fbH, rgbBuf);
        if (!saveScreenshotFile(screenshotPath, fbW, fbH, rgbBuf.data())) {
            std::fprintf(stderr, "Failed to save screenshot to %s\n", screenshotPath.c_str());
            return 1;
        }
        std::printf("Saved %dx%d screenshot: %s | url=\"%s\" | title=\"%s\" | images=%d | contentH=%d | status=\"%s\"\n",
                    fbW, fbH, screenshotPath.c_str(), web.currentUrl().c_str(), web.pageTitle().c_str(),
                    web.loadedImageCount(), web.contentHeight(), web.statusText().c_str());
        return 0;
    }

#if defined(MACWEB_HEADLESS_ONLY)
    std::fprintf(stderr, "This MacWeb build was compiled with MACWEB_HEADLESS_ONLY=ON.\n"
                         "Pass --screenshot <out.png> --url <url> or --version.\n");
    return 1;
#else
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
            return 1;
        }
    }

    mac::Memory mem;
    mac::QuickDraw qd(mem);
    if (reqWidth > 0 || reqHeight > 0) {
        int w = (reqWidth > 0) ? reqWidth : (hiRes ? 1024 : 512);
        int h = (reqHeight > 0) ? reqHeight : (hiRes ? 684 : 342);
        qd.setDisplayMode(w, h, colorMode ? 24 : 1);
    } else {
        qd.setHiResMode(hiRes);
    }
    qd.setColorMode(colorMode);

    mac::WebEngine web(qd);
    web.setJsEnabled(jsEnabled);
    web.setPrefersDarkMode(preferDark);
    web.setWidgetBackend(startWidgets);

    SDL_AudioDeviceID audioDev = 0;
    if (SDL_WasInit(SDL_INIT_AUDIO) != 0) {
        SDL_AudioSpec want{}, have{};
        want.freq = 44100;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 2048;
        audioDev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (audioDev != 0) {
            SDL_PauseAudioDevice(audioDev, 0);
            web.onAudioPcm = [audioDev](const int16_t* samples, size_t count, int, int) {
                if (samples && count > 0 && SDL_GetQueuedAudioSize(audioDev) < 44100 * 4) {
                    SDL_QueueAudio(audioDev, samples, static_cast<Uint32>(count * sizeof(int16_t)));
                }
            };
        }
    }

    web.navigate(startUrl, true);

    int fbW = qd.screenWidth();
    int fbH = qd.screenHeight();

    auto makeWindowTitle = [&]() {
        return web.buildInfo().bannerLine();
    };

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* win = SDL_CreateWindow(
        makeWindowTitle().c_str(),
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        fbW, fbH,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN);
    if (!win) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    // Apply clean-room Classic MacWeb 64x64 RGBA window icon
    {
        SDL_Surface* iconSurf = SDL_CreateRGBSurfaceFrom(
            const_cast<uint8_t*>(macweb_icon::kRGBA),
            macweb_icon::kWidth, macweb_icon::kHeight, 32,
            macweb_icon::kWidth * 4,
            0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u);
        if (iconSurf) {
            SDL_SetWindowIcon(win, iconSurf);
            SDL_FreeSurface(iconSurf);
        }
    }

    SDL_GLContext glCtx = SDL_GL_CreateContext(win);
    SDL_GL_SetSwapInterval(1);
    SDL_StartTextInput();

    SDL_Cursor* arrowCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    SDL_Cursor* ibeamCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
    SDL_Cursor* handCursor  = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
    SDL_Cursor* activeCursor = arrowCursor;
    auto setHostCursor = [&](SDL_Cursor* cur) {
        if (cur && cur != activeCursor) {
            SDL_SetCursor(cur);
            activeCursor = cur;
        }
    };

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    MacWebToolbar bar;
    FindBar findBar;
    DevToolsPanel devtools;
    devtools.open = startDevTools;
    const int TOOLBAR_H = 90;
    const int STATUS_H  = 20;
    int throbberPhase = 0;
    uint32_t lastNavSeq = web.navigationSeq();
    int throbberHoldMs = web.isTransferring() ? 750 : 0;
    int throbberAccumMs = 0;
    bool wasThrobberAnimating = (throbberHoldMs > 0);
    auto relayoutBar = [&]() {
        std::string widLbl = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                 ? "UI: Flat QD" : "UI: Toolbox";
        bar.layout(fbW, web.jsEnabled(), devtools.open, widLbl);
        findBar.layout(fbW, TOOLBAR_H);
        devtools.layout(fbW, fbH, STATUS_H);
    };
    relayoutBar();
    mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());

    auto pageViewport = [&]() -> mac::MacRect {
        int vpTop = TOOLBAR_H + (findBar.open ? FindBar::kHeight : 0);
        int vpBot = devtools.open ? static_cast<int>(devtools.panelRect.top) : (fbH - STATUS_H);
        return {static_cast<int16_t>(vpTop), 0,
                static_cast<int16_t>(vpBot), static_cast<int16_t>(fbW)};
    };

    bool running = true;
    bool dirty = true;
    bool mouseCaptured = false;
    mac::toolbox_ui::TERef draggingTe;
    auto lastLoopTime = std::chrono::steady_clock::now();
    std::vector<uint8_t> rgbBuf(static_cast<size_t>(fbW) * fbH * 3, 255);

    auto releaseCapture = [&]() {
        if (mouseCaptured) {
            SDL_CaptureMouse(SDL_FALSE);
            mouseCaptured = false;
        }
        draggingTe.reset();
        web.endScrollbarDrag();
        web.endTextSelection();
    };

    auto mapWindowToFB = [&](int wx, int wy, int& fx, int& fy) {
        int ww = fbW, wh = fbH;
        SDL_GetWindowSize(win, &ww, &wh);
        if (ww > 0 && wh > 0) {
            fx = std::clamp(static_cast<int>(((static_cast<double>(wx) + 0.5) * fbW) / ww), 0, fbW - 1);
            fy = std::clamp(static_cast<int>(((static_cast<double>(wy) + 0.5) * fbH) / wh), 0, fbH - 1);
        } else {
            fx = std::clamp(wx, 0, fbW - 1);
            fy = std::clamp(wy, 0, fbH - 1);
        }
    };

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_EXPOSED) {
                dirty = true;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                releaseCapture();
            } else if (ev.type == SDL_MOUSEWHEEL) {
                int mx = 0, my = 0;
                SDL_GetMouseState(&mx, &my);
                int fx = 0, fy = 0;
                mapWindowToFB(mx, my, fx, fy);
                if (devtools.open && devtools.panelRect.contains(fx, fy)) {
                    devtools.scrollLine = std::max(0, devtools.scrollLine - ev.wheel.y * 2);
                } else {
                    web.scrollBy(-ev.wheel.y * 36);
                }
                dirty = true;
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int fx = 0, fy = 0;
                mapWindowToFB(ev.button.x, ev.button.y, fx, fy);
                using namespace mac::toolbox_ui;
                int16_t hx = static_cast<int16_t>(fx), hy = static_cast<int16_t>(fy);

                if (bar.btnBack.contains(hx, hy)) {
                    web.goBack();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (bar.btnFwd.contains(hx, hy)) {
                    web.goForward();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (bar.btnReload.contains(hx, hy)) {
                    web.reload();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                } else if (bar.btnHome.contains(hx, hy)) {
                    web.goHome();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (bar.btnImages.contains(hx, hy)) {
                    web.setLoadImages(!web.loadImages());
                    web.reload();
                } else if (bar.btnPrint.contains(hx, hy)) {
                    web.navigate("about:page-info", true);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (bar.btnFind.contains(hx, hy)) {
                    web.blurFocusedInput();
                    TEDeactivate(bar.urlEdit);
                    findBar.open = !findBar.open;
                    findBar.layout(fbW, TOOLBAR_H);
                    if (findBar.open) TEActivate(findBar.findEdit);
                } else if (bar.btnStop.contains(hx, hy)) {
                    web.stopAllMedia();
                    web.poll();
                    throbberHoldMs = 0;
                    throbberPhase = 0;
                    throbberAccumMs = 0;
                } else if (bar.throbberRect.contains(hx, hy)) {
                    web.goHome();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (!bar.btnJs.empty() && bar.btnJs.contains(hx, hy)) {
                    web.setJsEnabled(!web.jsEnabled());
                    relayoutBar();
                    web.reload();
                } else if (!bar.btnDev.empty() && bar.btnDev.contains(hx, hy)) {
                    devtools.open = !devtools.open;
                    if (!devtools.open && devtools.replEdit) TEDeactivate(devtools.replEdit);
                    relayoutBar();
                } else if (!bar.btnWidgets.empty() && bar.btnWidgets.contains(hx, hy)) {
                    auto next = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                    ? mac::MacWebWidgetBackend::MacToolboxEmu
                                    : mac::MacWebWidgetBackend::QuickDrawFlat;
                    web.setWidgetBackend(next);
                    relayoutBar();
                    SDL_SetWindowTitle(win, makeWindowTitle().c_str());
                    if (web.currentUrl() == "about:home" || web.currentUrl() == "about:version") {
                        web.reload();
                    }
                } else if (!bar.btnBookmarks.empty() && bar.btnBookmarks.contains(hx, hy)) {
                    web.navigate("about:home", true);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (bar.btnGo.contains(hx, hy)) {
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    web.navigate(TEGetText(bar.urlEdit), true);
                } else if (hy >= 70 && hy < TOOLBAR_H) {
                    for (const auto& dl : bar.dirLinks) {
                        if (dl.rect.contains(hx, hy)) {
                            TEDeactivate(bar.urlEdit);
                            if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                            web.navigate(dl.url, true);
                            TESetText(bar.urlEdit, web.currentUrl());
                            break;
                        }
                    }
                } else if (bar.urlEdit && bar.urlEdit->viewRect.contains(fx, fy)) {
                    web.blurFocusedInput();
                    if (findBar.findEdit) TEDeactivate(findBar.findEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TEActivate(bar.urlEdit);
                    if (ev.button.clicks >= 3) {
                        TESetSelect(bar.urlEdit, 0, TEGetText(bar.urlEdit).size());
                    } else if (ev.button.clicks == 2) {
                        TEDoubleClick(bar.urlEdit, hx, hy);
                    } else {
                        TEClick(bar.urlEdit, hx, hy, (SDL_GetModState() & KMOD_SHIFT) != 0);
                        draggingTe = bar.urlEdit;
                        SDL_CaptureMouse(SDL_TRUE);
                        mouseCaptured = true;
                    }
                } else if (findBar.open && findBar.barRect.contains(fx, fy)) {
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    web.blurFocusedInput();
                    if (TestControl(findBar.btnPrev, hx, hy) != kControlNoPart) {
                        web.findPrev();
                    } else if (TestControl(findBar.btnNext, hx, hy) != kControlNoPart) {
                        web.findNext();
                    } else if (TestControl(findBar.btnClose, hx, hy) != kControlNoPart) {
                        findBar.open = false;
                        if (findBar.findEdit) TEDeactivate(findBar.findEdit);
                        web.clearFind();
                    } else if (findBar.findEdit && findBar.findEdit->viewRect.contains(fx, fy)) {
                        TEActivate(findBar.findEdit);
                        if (ev.button.clicks >= 3) {
                            TESetSelect(findBar.findEdit, 0, TEGetText(findBar.findEdit).size());
                        } else if (ev.button.clicks == 2) {
                            TEDoubleClick(findBar.findEdit, hx, hy);
                        } else {
                            TEClick(findBar.findEdit, hx, hy, (SDL_GetModState() & KMOD_SHIFT) != 0);
                            draggingTe = findBar.findEdit;
                            SDL_CaptureMouse(SDL_TRUE);
                            mouseCaptured = true;
                        }
                    }
                } else if (devtools.open && devtools.panelRect.contains(fx, fy)) {
                    TEDeactivate(bar.urlEdit);
                    if (findBar.findEdit) TEDeactivate(findBar.findEdit);
                    web.blurFocusedInput();
                    if (devtools.tabConsoleRect.contains(fx, fy)) {
                        devtools.tab = DevToolsPanel::Tab::Console;
                        devtools.scrollLine = 0;
                    } else if (devtools.tabNetworkRect.contains(fx, fy)) {
                        devtools.tab = DevToolsPanel::Tab::Network;
                        devtools.scrollLine = 0;
                        if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    } else if (devtools.tabElementsRect.contains(fx, fy)) {
                        devtools.tab = DevToolsPanel::Tab::Elements;
                        devtools.scrollLine = 0;
                        if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    } else if (devtools.clearBtnRect.contains(fx, fy)) {
                        if (devtools.tab == DevToolsPanel::Tab::Console) web.clearConsole();
                        else if (devtools.tab == DevToolsPanel::Tab::Network) web.clearNetworkLog();
                        devtools.scrollLine = 0;
                    } else if (devtools.closeBtnRect.contains(fx, fy)) {
                        devtools.open = false;
                        if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                        relayoutBar();
                    } else if (devtools.tab == DevToolsPanel::Tab::Console &&
                               devtools.replEdit && devtools.replRect.contains(fx, fy)) {
                        TEActivate(devtools.replEdit);
                        if (ev.button.clicks >= 3) {
                            TESetSelect(devtools.replEdit, 0, TEGetText(devtools.replEdit).size());
                        } else if (ev.button.clicks == 2) {
                            TEDoubleClick(devtools.replEdit, hx, hy);
                        } else {
                            TEClick(devtools.replEdit, hx, hy, (SDL_GetModState() & KMOD_SHIFT) != 0);
                            draggingTe = devtools.replEdit;
                            SDL_CaptureMouse(SDL_TRUE);
                            mouseCaptured = true;
                        }
                    }
                } else {
                    TEDeactivate(bar.urlEdit);
                    if (findBar.findEdit) TEDeactivate(findBar.findEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    auto vp = pageViewport();
                    if (vp.contains(fx, fy)) {
                        int vx = fx - vp.left;
                        int vy = fy - vp.top;
                        if (ev.button.clicks >= 3 && web.handleClick(vx, vy, vp, true) && web.hasFocusedInput()) {
                            web.selectAllText();
                            web.endTextSelection();
                        } else if (ev.button.clicks == 2 && web.beginTextSelection(vx, vy, vp, true, true)) {
                            // Double-click word selection (works for BOTH HTML inputs and page text!)
                        } else if (web.handleClick(vx, vy, vp, true)) {
                            TESetText(bar.urlEdit, web.currentUrl());
                            if (web.isDraggingScrollbar() || web.isHoldingScrollbar() || web.isSelectingText()) {
                                SDL_CaptureMouse(SDL_TRUE);
                                mouseCaptured = true;
                            }
                        } else if (web.beginTextSelection(vx, vy, vp, true, false)) {
                            SDL_CaptureMouse(SDL_TRUE);
                            mouseCaptured = true;
                        }
                    }
                }
                dirty = true;
            } else if (ev.type == SDL_MOUSEMOTION) {
                int fx = 0, fy = 0;
                mapWindowToFB(ev.motion.x, ev.motion.y, fx, fy);
                bool leftDown = mouseCaptured || ((ev.motion.state & SDL_BUTTON_LMASK) != 0);
                if (leftDown && draggingTe) {
                    mac::toolbox_ui::TEDragSelect(draggingTe, static_cast<int16_t>(fx), static_cast<int16_t>(fy));
                    dirty = true;
                } else if (leftDown && (web.isDraggingScrollbar() || web.isHoldingScrollbar())) {
                    if (web.handleScrollbarDrag(fy)) dirty = true;
                } else if (leftDown && web.isSelectingText()) {
                    auto vp = pageViewport();
                    if (web.updateTextSelection(fx - vp.left, fy - vp.top)) dirty = true;
                } else if (!leftDown) {
                    auto vp = pageViewport();
                    if (vp.contains(fx, fy)) {
                        if (web.handleMouseMove(fx - vp.left, fy - vp.top, vp, true)) dirty = true;
                        if (!web.hoveredUrl().empty()) setHostCursor(handCursor);
                        else if (web.isOverSelectableText()) setHostCursor(ibeamCursor);
                        else setHostCursor(arrowCursor);
                    } else {
                        if (!web.hoveredUrl().empty() || web.isOverSelectableText()) {
                            if (web.handleMouseMove(-1, -1, vp, true)) dirty = true;
                        }
                        bool inTextBar = (bar.urlEdit && bar.urlEdit->viewRect.contains(fx, fy)) ||
                                         (findBar.open && findBar.findEdit && findBar.findEdit->viewRect.contains(fx, fy)) ||
                                         (devtools.open && devtools.replEdit && devtools.replRect.contains(fx, fy));
                        setHostCursor(inTextBar ? ibeamCursor : arrowCursor);
                    }
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                releaseCapture();
                dirty = true;
            } else if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode sym = ev.key.keysym.sym;
                bool shift = (ev.key.keysym.mod & KMOD_SHIFT) != 0;
                bool cmd   = (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
                if (cmd && sym == SDLK_q) { running = false; break; }
                if (sym == SDLK_F12 || (cmd && shift && sym == SDLK_i)) {
                    devtools.open = !devtools.open;
                    if (!devtools.open && devtools.replEdit) mac::toolbox_ui::TEDeactivate(devtools.replEdit);
                    relayoutBar();
                    dirty = true;
                    continue;
                }
                if (cmd && sym == SDLK_l) {
                    web.blurFocusedInput();
                    if (findBar.findEdit) mac::toolbox_ui::TEDeactivate(findBar.findEdit);
                    if (devtools.replEdit) mac::toolbox_ui::TEDeactivate(devtools.replEdit);
                    mac::toolbox_ui::TEActivate(bar.urlEdit);
                    mac::toolbox_ui::TESetSelect(bar.urlEdit, 0, mac::toolbox_ui::TEGetText(bar.urlEdit).size());
                    dirty = true;
                    continue;
                }
                if (cmd && sym == SDLK_f) {
                    web.blurFocusedInput();
                    mac::toolbox_ui::TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) mac::toolbox_ui::TEDeactivate(devtools.replEdit);
                    findBar.open = true;
                    findBar.layout(fbW, TOOLBAR_H);
                    mac::toolbox_ui::TEActivate(findBar.findEdit);
                    mac::toolbox_ui::TESetSelect(findBar.findEdit, 0, mac::toolbox_ui::TEGetText(findBar.findEdit).size());
                    std::string curQ = mac::toolbox_ui::TEGetText(findBar.findEdit);
                    if (!curQ.empty()) web.findInPage(curQ);
                    dirty = true;
                    continue;
                }
                if ((cmd && sym == SDLK_g) || sym == SDLK_F3) {
                    if (web.findMatchCount() > 0) {
                        if (shift) web.findPrev();
                        else web.findNext();
                    } else if (findBar.open && findBar.findEdit) {
                        web.findInPage(mac::toolbox_ui::TEGetText(findBar.findEdit));
                    }
                    dirty = true;
                    continue;
                }
                if ((cmd && sym == SDLK_r) || sym == SDLK_F5) {
                    web.reload();
                    dirty = true;
                    continue;
                }
                if (cmd && sym == SDLK_a) {
                    if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                        mac::toolbox_ui::TESetSelect(findBar.findEdit, 0, mac::toolbox_ui::TEGetText(findBar.findEdit).size());
                    } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                        mac::toolbox_ui::TESetSelect(devtools.replEdit, 0, mac::toolbox_ui::TEGetText(devtools.replEdit).size());
                    } else if (bar.urlEdit && bar.urlEdit->active) {
                        mac::toolbox_ui::TESetSelect(bar.urlEdit, 0, mac::toolbox_ui::TEGetText(bar.urlEdit).size());
                    } else {
                        web.selectAllText();
                    }
                    dirty = true;
                    continue;
                }
                if (cmd && (sym == SDLK_c || sym == SDLK_x || sym == SDLK_v)) {
                    if (sym == SDLK_c) {
                        std::string copied;
                        if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                            copied = mac::toolbox_ui::TECopy(findBar.findEdit);
                        } else if (bar.urlEdit && bar.urlEdit->active) {
                            copied = mac::toolbox_ui::TECopy(bar.urlEdit);
                        } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                            copied = mac::toolbox_ui::TECopy(devtools.replEdit);
                        } else if (web.hasFocusedInput()) {
                            copied = web.copyFocusedInput();
                        } else if (web.hasTextSelection()) {
                            copied = web.selectedText();
                        } else {
                            copied = web.currentUrl();
                        }
                        if (!copied.empty()) SDL_SetClipboardText(copied.c_str());
                    } else if (sym == SDLK_x) {
                        std::string cut;
                        if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                            cut = mac::toolbox_ui::TECut(findBar.findEdit);
                            if (!cut.empty()) {
                                std::string rem = mac::toolbox_ui::TEGetText(findBar.findEdit);
                                if (rem.empty()) web.clearFind();
                                else web.findInPage(rem);
                            }
                        } else if (bar.urlEdit && bar.urlEdit->active) {
                            cut = mac::toolbox_ui::TECut(bar.urlEdit);
                        } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                            cut = mac::toolbox_ui::TECut(devtools.replEdit);
                        } else if (web.hasFocusedInput()) {
                            cut = web.cutFocusedInput();
                        }
                        if (!cut.empty()) SDL_SetClipboardText(cut.c_str());
                    } else if (sym == SDLK_v) {
                        char* raw = SDL_GetClipboardText();
                        if (raw) {
                            std::string clip(raw);
                            SDL_free(raw);
                            if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                                if (mac::toolbox_ui::TEPaste(findBar.findEdit, clip)) {
                                    web.findInPage(mac::toolbox_ui::TEGetText(findBar.findEdit));
                                }
                            } else if (bar.urlEdit && bar.urlEdit->active) {
                                mac::toolbox_ui::TEPaste(bar.urlEdit, clip);
                            } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                                mac::toolbox_ui::TEPaste(devtools.replEdit, clip);
                            } else if (web.hasFocusedInput()) {
                                web.pasteIntoFocusedInput(clip);
                            }
                        }
                    }
                    dirty = true;
                    continue;
                }
                uint8_t ascii = sdlKeyToMacAscii(sym);
                if (ascii != 0) {
                    if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                        if (ascii == '\r') {
                            if (web.findMatchCount() > 0) {
                                if (shift) web.findPrev();
                                else web.findNext();
                            } else {
                                web.findInPage(mac::toolbox_ui::TEGetText(findBar.findEdit));
                            }
                        } else if (ascii == 27) {
                            findBar.open = false;
                            mac::toolbox_ui::TEDeactivate(findBar.findEdit);
                            web.clearFind();
                        } else {
                            std::string beforeQ = mac::toolbox_ui::TEGetText(findBar.findEdit);
                            mac::toolbox_ui::TEKey(findBar.findEdit, ascii, shift);
                            std::string afterQ = mac::toolbox_ui::TEGetText(findBar.findEdit);
                            if (afterQ != beforeQ) {
                                if (afterQ.empty()) web.clearFind();
                                else web.findInPage(afterQ);
                            }
                        }
                    } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                        if (ascii == '\r') {
                            std::string expr = mac::toolbox_ui::TEGetText(devtools.replEdit);
                            if (!expr.empty()) {
                                web.evalConsole(expr);
                                mac::toolbox_ui::TESetText(devtools.replEdit, "");
                                devtools.scrollLine = std::max(0, static_cast<int>(web.consoleEntries().size()) - 6);
                                mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
                            }
                        } else if (ascii == 27) {
                            mac::toolbox_ui::TEDeactivate(devtools.replEdit);
                        } else {
                            mac::toolbox_ui::TEKey(devtools.replEdit, ascii, shift);
                        }
                    } else if (bar.urlEdit && bar.urlEdit->active) {
                        if (ascii == '\r') {
                            mac::toolbox_ui::TEDeactivate(bar.urlEdit);
                            web.navigate(mac::toolbox_ui::TEGetText(bar.urlEdit), true);
                        } else if (ascii == 27) {
                            mac::toolbox_ui::TEDeactivate(bar.urlEdit);
                            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
                        } else {
                            mac::toolbox_ui::TEKey(bar.urlEdit, ascii, shift);
                        }
                    } else if (web.hasFocusedInput()) {
                        if (web.handleKeyDown(ascii, shift, cmd)) {
                            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
                        }
                    } else {
                        if (ascii == 27 && findBar.open) {
                            findBar.open = false;
                            if (findBar.findEdit) mac::toolbox_ui::TEDeactivate(findBar.findEdit);
                            web.clearFind();
                        } else if (ascii == 30) web.scrollBy(-36);
                        else if (ascii == 31) web.scrollBy(36);
                        else if (ascii == 11) web.scrollBy(-(fbH - TOOLBAR_H - STATUS_H - 24));
                        else if (ascii == 12) web.scrollBy(fbH - TOOLBAR_H - STATUS_H - 24);
                        else if (ascii == 1) web.scrollTo(0);
                        else if (ascii == 4) web.scrollTo(web.contentHeight());
                    }
                    dirty = true;
                }
            } else if (ev.type == SDL_TEXTINPUT) {
                for (const char* p = ev.text.text; *p; ++p) {
                    uint8_t ch = static_cast<uint8_t>(*p);
                    if (ch < 32 || ch >= 127) continue;
                    if (findBar.open && findBar.findEdit && findBar.findEdit->active) {
                        mac::toolbox_ui::TEKey(findBar.findEdit, ch);
                        web.findInPage(mac::toolbox_ui::TEGetText(findBar.findEdit));
                    } else if (devtools.open && devtools.replEdit && devtools.replEdit->active) {
                        mac::toolbox_ui::TEKey(devtools.replEdit, ch);
                    } else if (bar.urlEdit && bar.urlEdit->active) {
                        mac::toolbox_ui::TEKey(bar.urlEdit, ch);
                    } else if (web.hasFocusedInput()) {
                        web.handleKeyDown(ch, false, false);
                    } else if (ch == ' ') {
                        web.scrollBy(fbH - TOOLBAR_H - STATUS_H - 24);
                    }
                    dirty = true;
                }
            }
        }

        auto now = std::chrono::steady_clock::now();
        int dtMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - lastLoopTime).count());
        lastLoopTime = now;
        if (web.isHoldingScrollbar() && web.tickScrollbarHold(dtMs)) {
            dirty = true;
        }

        if (web.poll()) {
            if (!bar.urlEdit->active) {
                mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
            }
            dirty = true;
        }
        uint32_t curNavSeq = web.navigationSeq();
        if (curNavSeq != lastNavSeq) {
            lastNavSeq = curNavSeq;
            throbberHoldMs = 750;
            throbberAccumMs = 0;
            dirty = true;
        }
        bool webTransferring = web.isTransferring();
        if (webTransferring) {
            if (throbberHoldMs < 180) throbberHoldMs = 180;
        } else if (throbberHoldMs > 0) {
            throbberHoldMs = std::max(0, throbberHoldMs - std::clamp(dtMs, 1, 100));
        }
        bool throbberAnimating = webTransferring || (throbberHoldMs > 0);
        if (throbberAnimating) {
            throbberAccumMs += std::clamp(dtMs, 1, 100);
            if (throbberAccumMs >= 55) { // ~18 FPS classic Netscape meteor-shower cadence
                throbberAccumMs %= 55;
                throbberPhase = (throbberPhase + 1) & 15;
                dirty = true;
            }
        }
        if (throbberAnimating != wasThrobberAnimating) {
            wasThrobberAnimating = throbberAnimating;
            if (!throbberAnimating) {
                throbberPhase = 0;
                throbberAccumMs = 0;
            }
            dirty = true;
        }

        if (dirty) {
            dirty = false;
            paintChrome(qd, bar, findBar, devtools, web, fbW, fbH, TOOLBAR_H, STATUS_H, pageViewport(),
                        throbberPhase, throbberAnimating);
            extractFramebufferRGB(mem, qd, fbW, fbH, rgbBuf);

            int dw = fbW, dh = fbH;
            SDL_GL_GetDrawableSize(win, &dw, &dh);
            glViewport(0, 0, dw, dh);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fbW, fbH, 0, GL_RGB, GL_UNSIGNED_BYTE, rgbBuf.data());
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glOrtho(0, 1, 1, 0, -1, 1);
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glBegin(GL_QUADS);
            glTexCoord2f(0, 0); glVertex2f(0, 0);
            glTexCoord2f(1, 0); glVertex2f(1, 0);
            glTexCoord2f(1, 1); glVertex2f(1, 1);
            glTexCoord2f(0, 1); glVertex2f(0, 1);
            glEnd();
            SDL_GL_SwapWindow(win);
        } else {
            SDL_Delay(web.isHoldingScrollbar() ? 8 : 12);
        }
    }

    web.stopAllMedia();
    if (audioDev != 0) SDL_CloseAudioDevice(audioDev);
    if (arrowCursor) SDL_FreeCursor(arrowCursor);
    if (ibeamCursor) SDL_FreeCursor(ibeamCursor);
    if (handCursor)  SDL_FreeCursor(handCursor);
    glDeleteTextures(1, &tex);
    SDL_StopTextInput();
    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
#endif
}
