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

struct MacWebToolbar {
    mac::toolbox_ui::ControlRef btnBack;
    mac::toolbox_ui::ControlRef btnFwd;
    mac::toolbox_ui::ControlRef btnReload;
    mac::toolbox_ui::ControlRef btnHome;
    mac::toolbox_ui::ControlRef btnAbout;
    mac::toolbox_ui::ControlRef btnJs;
    mac::toolbox_ui::ControlRef btnDev;
    mac::toolbox_ui::ControlRef btnWidgets;
    mac::toolbox_ui::ControlRef btnGo;
    mac::toolbox_ui::TERef urlEdit;

    void layout(int screenW, bool jsOn, bool devOpen, const std::string& widgetLabel) {
        using namespace mac::toolbox_ui;
        btnBack    = NewControl({4,   6, 22,  52}, "Back",   true, 0, 0, 1, pushButProc);
        btnFwd     = NewControl({4,  56, 22,  96}, "Fwd",    true, 0, 0, 1, pushButProc);
        btnReload  = NewControl({4, 100, 22, 154}, "Reload", true, 0, 0, 1, pushButProc);
        btnHome    = NewControl({4, 158, 22, 206}, "Home",   true, 0, 0, 1, pushButProc);
        btnAbout   = NewControl({4, 210, 22, 268}, "About",  true, 0, 0, 1, pushButProc);
        btnJs      = NewControl({4, 272, 22, 326}, jsOn ? "JS:On" : "JS:Off", true, 0, 0, 1, pushButProc);
        btnDev     = NewControl({4, 330, 22, 376}, devOpen ? "Dev-" : "Dev", true, 0, 0, 1, pushButProc);

        int rightX = screenW - 6;
        int widW = 116;
        if (screenW >= 512) {
            btnWidgets = NewControl({4, static_cast<int16_t>(rightX - widW), 22, static_cast<int16_t>(rightX)},
                                    widgetLabel, true, 0, 0, 1, pushButProc);
        } else {
            btnWidgets.reset();
        }

        int goLeft = screenW - 44;
        btnGo = NewControl({26, static_cast<int16_t>(goLeft), 44, static_cast<int16_t>(screenW - 6)},
                           "Go", true, 0, 0, 1, pushButProc);
        btnGo->isDefault = true;

        mac::MacRect urlR = {26, 40, 44, static_cast<int16_t>(goLeft - 6)};
        if (!urlEdit) {
            urlEdit = TENew(urlR, urlR, false, false);
        } else {
            urlEdit->destRect = urlR;
            urlEdit->viewRect = urlR;
        }
    }
};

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
                        int fbW, int fbH, int toolbarH, int statusH, const mac::MacRect& vp) {
    qd.resetClip();
    qd.setOrigin(0, 0);
    qd.penNormal();
    qd.clearScreen(false);

    mac::MacRect topR = {0, 0, static_cast<int16_t>(toolbarH), static_cast<int16_t>(fbW)};
    if (qd.colorMode()) qd.fillRectRGB(topR, {226, 228, 238});
    else qd.fillRect(topR, mac::QuickDraw::PAT_WHITE);
    qd.setForeColor({0, 0, 0});
    qd.moveTo(0, static_cast<int16_t>(toolbarH - 1));
    qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(toolbarH - 1));

    using namespace mac::toolbox_ui;
    Draw1Control(qd, bar.btnBack);
    Draw1Control(qd, bar.btnFwd);
    Draw1Control(qd, bar.btnReload);
    Draw1Control(qd, bar.btnHome);
    Draw1Control(qd, bar.btnAbout);
    Draw1Control(qd, bar.btnJs);
    Draw1Control(qd, bar.btnDev);
    if (bar.btnWidgets) Draw1Control(qd, bar.btnWidgets);
    Draw1Control(qd, bar.btnGo);

    qd.state().txFont = mac::FONT_CHICAGO;
    qd.state().txFace = mac::STYLE_PLAIN;
    qd.state().txMode = mac::srcOr;
    qd.drawStringAt(8, 39, "URL:");
    TEUpdate(qd, bar.urlEdit, "Enter URL (e.g. https://www.google.ca/)");

    if (findBar.open) {
        findBar.layout(fbW, toolbarH);
        findBar.paint(qd, web);
    }

    web.render(vp, true);
    // Chrome-style bottom-left hover link URL preview pill when hovering over an anchor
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

    mac::MacRect stR = {static_cast<int16_t>(fbH - statusH), 0,
                        static_cast<int16_t>(fbH), static_cast<int16_t>(fbW)};
    if (qd.colorMode()) qd.fillRectRGB(stR, {226, 228, 238});
    else qd.fillRect(stR, mac::QuickDraw::PAT_WHITE);
    qd.setForeColor({0, 0, 0});
    qd.moveTo(0, static_cast<int16_t>(fbH - statusH));
    qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(fbH - statusH));
    qd.state().txFont = mac::FONT_GENEVA;
    auto info = web.buildInfo();
    std::string statusLine = !web.hoveredUrl().empty()
        ? ("Link: " + web.hoveredUrl())
        : (web.statusText() + "   |   " + info.modeShortLabel() +
           "   |   Widgets: " + info.activeWidgetBackend);
    qd.drawStringAt(6, static_cast<int16_t>(fbH - 5), statusLine);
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

        const int TOOLBAR_H = 48;
        const int STATUS_H  = 18;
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
    const int TOOLBAR_H = 48;
    const int STATUS_H  = 18;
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

                if (TestControl(bar.btnBack, hx, hy) != kControlNoPart) {
                    web.goBack();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnFwd, hx, hy) != kControlNoPart) {
                    web.goForward();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnReload, hx, hy) != kControlNoPart) {
                    web.reload();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                } else if (TestControl(bar.btnHome, hx, hy) != kControlNoPart) {
                    web.goHome();
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnAbout, hx, hy) != kControlNoPart) {
                    web.navigate("about:version", true);
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnJs, hx, hy) != kControlNoPart) {
                    web.setJsEnabled(!web.jsEnabled());
                    relayoutBar();
                    web.reload();
                } else if (TestControl(bar.btnDev, hx, hy) != kControlNoPart) {
                    devtools.open = !devtools.open;
                    if (!devtools.open && devtools.replEdit) TEDeactivate(devtools.replEdit);
                    relayoutBar();
                } else if (TestControl(bar.btnWidgets, hx, hy) != kControlNoPart) {
                    auto next = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                    ? mac::MacWebWidgetBackend::MacToolboxEmu
                                    : mac::MacWebWidgetBackend::QuickDrawFlat;
                    web.setWidgetBackend(next);
                    relayoutBar();
                    SDL_SetWindowTitle(win, makeWindowTitle().c_str());
                    if (web.currentUrl() == "about:home" || web.currentUrl() == "about:version") {
                        web.reload();
                    }
                } else if (TestControl(bar.btnGo, hx, hy) != kControlNoPart) {
                    TEDeactivate(bar.urlEdit);
                    if (devtools.replEdit) TEDeactivate(devtools.replEdit);
                    web.navigate(TEGetText(bar.urlEdit), true);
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

        if (dirty) {
            dirty = false;
            paintChrome(qd, bar, findBar, devtools, web, fbW, fbH, TOOLBAR_H, STATUS_H, pageViewport());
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
