#include "memory.h"
#include "quickdraw.h"
#include "fonts.h"
#include "macweb_config.h"
#include "mac_toolbox_ui.h"
#include "ui_widget_adapter.h"
#include "http_client.h"
#include "web_engine.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

static void printUsage(const char* argv0) {
    mac::MacWebBuildInfo info;
    std::printf("%s\n\n", info.bannerLine().c_str());
    std::printf("Usage: %s [options] [url]\n\n", argv0);
    std::printf("Options:\n");
    std::printf("  --version                Print build mode, widget framework, and target arch\n");
    std::printf("  --mode proxy|standalone  Select Mode 1 (Companion Proxy) or Mode 3 (Standalone TLS)\n");
    std::printf("  --proxy <url>            Set Mode 1 companion proxy URL (e.g. http://192.168.1.5:8080)\n");
    std::printf("  --widgets toolbox|flat   Select UI widget framework adapter at startup\n");
    std::printf("  --mono                   Start in 1-bit Classic Monochrome mode\n");
    std::printf("  --classic-res            Start in Classic 512x342 resolution (default: 1024x684 Hi-Res)\n");
    std::printf("  --help                   Show this help message\n");
}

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

struct MacWebToolbar {
    mac::toolbox_ui::ControlRef btnBack;
    mac::toolbox_ui::ControlRef btnFwd;
    mac::toolbox_ui::ControlRef btnReload;
    mac::toolbox_ui::ControlRef btnHome;
    mac::toolbox_ui::ControlRef btnAbout;
    mac::toolbox_ui::ControlRef btnJs;
    mac::toolbox_ui::ControlRef btnWidgets;
    mac::toolbox_ui::ControlRef btnMode;
    mac::toolbox_ui::ControlRef btnGo;
    mac::toolbox_ui::TERef urlEdit;

    void layout(int screenW, bool jsOn, const std::string& widgetLabel, const std::string& modeLabel) {
        using namespace mac::toolbox_ui;
        btnBack    = NewControl({4,   6, 22,  52}, "Back",   true, 0, 0, 1, pushButProc);
        btnFwd     = NewControl({4,  56, 22,  96}, "Fwd",    true, 0, 0, 1, pushButProc);
        btnReload  = NewControl({4, 100, 22, 154}, "Reload", true, 0, 0, 1, pushButProc);
        btnHome    = NewControl({4, 158, 22, 206}, "Home",   true, 0, 0, 1, pushButProc);
        btnAbout   = NewControl({4, 210, 22, 268}, "About",  true, 0, 0, 1, pushButProc);
        btnJs      = NewControl({4, 272, 22, 326}, jsOn ? "JS:On" : "JS:Off", true, 0, 0, 1, pushButProc);

        int rightX = screenW - 6;
        int modeW = 136;
        int widW = 112;
        if (screenW >= 640) {
            btnMode    = NewControl({4, static_cast<int16_t>(rightX - modeW), 22, static_cast<int16_t>(rightX)},
                                    modeLabel, true, 0, 0, 1, pushButProc);
            rightX -= modeW + 4;
            btnWidgets = NewControl({4, static_cast<int16_t>(rightX - widW), 22, static_cast<int16_t>(rightX)},
                                    widgetLabel, true, 0, 0, 1, pushButProc);
        } else {
            btnMode.reset();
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

} // namespace

int main(int argc, char** argv) {
    mac::MacWebNetMode startMode =
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
        mac::MacWebNetMode::Proxy;
#else
        mac::MacWebNetMode::Standalone;
#endif
    std::string startProxy = MACWEB_DEFAULT_PROXY_URL;
    mac::MacWebWidgetBackend startWidgets =
#if MACWEB_WIDGET_BACKEND == MACWEB_WIDGET_QD_FLAT
        mac::MacWebWidgetBackend::QuickDrawFlat;
#else
        mac::MacWebWidgetBackend::MacToolboxEmu;
#endif
    bool colorMode = true;
    bool hiRes = true;
    std::string startUrl = "about:home";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        }
        if (arg == "--version" || arg == "-v") {
            mac::HttpClient::setNetworkMode(startMode, startProxy);
            mac::MacWebBuildInfo info;
            info.activeNetMode = startMode;
            info.proxyUrl = startProxy;
            auto fw = mac::createWidgetFramework(startWidgets);
            info.activeWidgetBackend = fw->backendName();
            std::printf("%s\n", info.bannerLine().c_str());
            std::printf("  Compiled default mode : Mode %d (%s)\n", info.compiledModeNumber, MACWEB_MODE_SHORT_NAME);
            std::printf("  Active network mode   : %s\n", info.modeDetailLabel().c_str());
            std::printf("  Widget framework      : %s\n", info.activeWidgetBackend.c_str());
            std::printf("  Target architecture   : %s\n", info.targetArch.c_str());
            return 0;
        }
        if (arg == "--mode" && i + 1 < argc) {
            std::string m = argv[++i];
            if (m == "proxy" || m == "1") startMode = mac::MacWebNetMode::Proxy;
            else if (m == "standalone" || m == "3") startMode = mac::MacWebNetMode::Standalone;
        } else if (arg == "--proxy" && i + 1 < argc) {
            startProxy = argv[++i];
            startMode = mac::MacWebNetMode::Proxy;
        } else if (arg == "--widgets" && i + 1 < argc) {
            mac::parseWidgetBackend(argv[++i], startWidgets);
        } else if (arg == "--mono") {
            colorMode = false;
        } else if (arg == "--classic-res") {
            hiRes = false;
        } else if (!arg.empty() && arg[0] != '-') {
            startUrl = arg;
        }
    }

    mac::HttpClient::setNetworkMode(startMode, startProxy);

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    mac::Memory mem;
    mac::QuickDraw qd(mem);
    qd.setColorMode(colorMode);
    qd.setHiResMode(hiRes);

    mac::WebEngine web(qd);
    web.setWidgetBackend(startWidgets);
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

    SDL_GLContext glCtx = SDL_GL_CreateContext(win);
    SDL_GL_SetSwapInterval(1);
    SDL_StartTextInput();

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    MacWebToolbar bar;
    auto relayoutBar = [&]() {
        auto info = web.buildInfo();
        std::string widLbl = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                 ? "UI: Flat QD" : "UI: Toolbox";
        std::string modeLbl = (info.activeNetMode == mac::MacWebNetMode::Proxy)
                                  ? "Mode 1: Proxy" : "Mode 3: TLS";
        bar.layout(fbW, web.jsEnabled(), widLbl, modeLbl);
    };
    relayoutBar();
    mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());

    const int TOOLBAR_H = 48;
    const int STATUS_H  = 18;
    auto pageViewport = [&]() -> mac::MacRect {
        return {static_cast<int16_t>(TOOLBAR_H), 0,
                static_cast<int16_t>(fbH - STATUS_H), static_cast<int16_t>(fbW)};
    };

    bool running = true;
    bool dirty = true;
    std::vector<uint8_t> rgbBuf(static_cast<size_t>(fbW) * fbH * 3, 255);

    auto mapWindowToFB = [&](int wx, int wy, int& fx, int& fy) {
        int ww = fbW, wh = fbH;
        SDL_GetWindowSize(win, &ww, &wh);
        fx = (ww > 0) ? (wx * fbW) / ww : wx;
        fy = (wh > 0) ? (wy * fbH) / wh : wy;
    };

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_EXPOSED) {
                dirty = true;
            } else if (ev.type == SDL_MOUSEWHEEL) {
                web.scrollBy(-ev.wheel.y * 36);
                dirty = true;
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int fx = 0, fy = 0;
                mapWindowToFB(ev.button.x, ev.button.y, fx, fy);
                using namespace mac::toolbox_ui;
                int16_t hx = static_cast<int16_t>(fx), hy = static_cast<int16_t>(fy);

                if (TestControl(bar.btnBack, hx, hy) != kControlNoPart) {
                    web.goBack();
                    TEDeactivate(bar.urlEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnFwd, hx, hy) != kControlNoPart) {
                    web.goForward();
                    TEDeactivate(bar.urlEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnReload, hx, hy) != kControlNoPart) {
                    web.reload();
                    TEDeactivate(bar.urlEdit);
                } else if (TestControl(bar.btnHome, hx, hy) != kControlNoPart) {
                    web.goHome();
                    TEDeactivate(bar.urlEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnAbout, hx, hy) != kControlNoPart) {
                    web.navigate("about:version", true);
                    TEDeactivate(bar.urlEdit);
                    TESetText(bar.urlEdit, web.currentUrl());
                } else if (TestControl(bar.btnJs, hx, hy) != kControlNoPart) {
                    web.setJsEnabled(!web.jsEnabled());
                    relayoutBar();
                    web.reload();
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
                } else if (TestControl(bar.btnMode, hx, hy) != kControlNoPart) {
                    auto cur = web.buildInfo().activeNetMode;
                    auto next = (cur == mac::MacWebNetMode::Proxy)
                                    ? mac::MacWebNetMode::Standalone
                                    : mac::MacWebNetMode::Proxy;
                    web.setNetworkMode(next, startProxy);
                    relayoutBar();
                    SDL_SetWindowTitle(win, makeWindowTitle().c_str());
                    if (web.currentUrl() == "about:home" || web.currentUrl() == "about:version") {
                        web.reload();
                    }
                } else if (TestControl(bar.btnGo, hx, hy) != kControlNoPart) {
                    TEDeactivate(bar.urlEdit);
                    web.navigate(TEGetText(bar.urlEdit), true);
                } else if (bar.urlEdit && bar.urlEdit->viewRect.contains(fx, fy)) {
                    web.blurFocusedInput();
                    TEActivate(bar.urlEdit);
                    TEClick(bar.urlEdit, hx, hy);
                } else {
                    TEDeactivate(bar.urlEdit);
                    auto vp = pageViewport();
                    if (vp.contains(fx, fy)) {
                        if (web.handleClick(fx - vp.left, fy - vp.top, vp, true)) {
                            TESetText(bar.urlEdit, web.currentUrl());
                        }
                    }
                }
                dirty = true;
            } else if (ev.type == SDL_MOUSEMOTION && (ev.motion.state & SDL_BUTTON_LMASK)) {
                if (web.isDraggingScrollbar()) {
                    int fx = 0, fy = 0;
                    mapWindowToFB(ev.motion.x, ev.motion.y, fx, fy);
                    if (web.handleScrollbarDrag(fy)) dirty = true;
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                web.endScrollbarDrag();
            } else if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode sym = ev.key.keysym.sym;
                bool shift = (ev.key.keysym.mod & KMOD_SHIFT) != 0;
                bool cmd   = (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
                if (cmd && sym == SDLK_q) { running = false; break; }
                if (cmd && sym == SDLK_l) {
                    web.blurFocusedInput();
                    mac::toolbox_ui::TEActivate(bar.urlEdit);
                    mac::toolbox_ui::TESetSelect(bar.urlEdit, 0, mac::toolbox_ui::TEGetText(bar.urlEdit).size());
                    dirty = true;
                    continue;
                }
                uint8_t ascii = sdlKeyToMacAscii(sym);
                if (ascii != 0) {
                    if (bar.urlEdit && bar.urlEdit->active) {
                        if (ascii == '\r') {
                            mac::toolbox_ui::TEDeactivate(bar.urlEdit);
                            web.navigate(mac::toolbox_ui::TEGetText(bar.urlEdit), true);
                        } else if (ascii == 27) {
                            mac::toolbox_ui::TEDeactivate(bar.urlEdit);
                            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
                        } else {
                            mac::toolbox_ui::TEKey(bar.urlEdit, ascii);
                        }
                    } else if (web.hasFocusedInput()) {
                        if (web.handleKeyDown(ascii, shift, cmd)) {
                            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
                        }
                    } else {
                        if (ascii == 30) web.scrollBy(-36);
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
                    if (bar.urlEdit && bar.urlEdit->active) {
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

        if (web.poll()) {
            if (!bar.urlEdit->active) {
                mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
            }
            dirty = true;
        }

        if (dirty) {
            dirty = false;
            qd.resetClip();
            qd.setOrigin(0, 0);
            qd.penNormal();
            qd.clearScreen(false);

            // Top Classic Mac OS 7.5.5 toolbar strip rendered via MacToolbox UI emulation!
            mac::MacRect topR = {0, 0, static_cast<int16_t>(TOOLBAR_H), static_cast<int16_t>(fbW)};
            if (qd.colorMode()) qd.fillRectRGB(topR, {226, 228, 238});
            else qd.fillRect(topR, mac::QuickDraw::PAT_WHITE);
            qd.setForeColor({0, 0, 0});
            qd.moveTo(0, static_cast<int16_t>(TOOLBAR_H - 1));
            qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(TOOLBAR_H - 1));

            using namespace mac::toolbox_ui;
            Draw1Control(qd, bar.btnBack);
            Draw1Control(qd, bar.btnFwd);
            Draw1Control(qd, bar.btnReload);
            Draw1Control(qd, bar.btnHome);
            Draw1Control(qd, bar.btnAbout);
            Draw1Control(qd, bar.btnJs);
            if (bar.btnWidgets) Draw1Control(qd, bar.btnWidgets);
            if (bar.btnMode)    Draw1Control(qd, bar.btnMode);
            Draw1Control(qd, bar.btnGo);

            qd.state().txFont = mac::FONT_CHICAGO;
            qd.state().txFace = mac::STYLE_PLAIN;
            qd.state().txMode = mac::srcOr;
            qd.drawStringAt(8, 39, "URL:");
            TEUpdate(qd, bar.urlEdit, "Enter URL (e.g. https://www.google.ca/)");

            // Render web page + scrollbar
            web.render(pageViewport(), true);

            // Bottom status strip showing active Mode (1 or 3) & widget adapter
            mac::MacRect stR = {static_cast<int16_t>(fbH - STATUS_H), 0,
                                static_cast<int16_t>(fbH), static_cast<int16_t>(fbW)};
            if (qd.colorMode()) qd.fillRectRGB(stR, {226, 228, 238});
            else qd.fillRect(stR, mac::QuickDraw::PAT_WHITE);
            qd.setForeColor({0, 0, 0});
            qd.moveTo(0, static_cast<int16_t>(fbH - STATUS_H));
            qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(fbH - STATUS_H));
            qd.state().txFont = mac::FONT_GENEVA;
            auto info = web.buildInfo();
            std::string statusLine = web.statusText() + "   |   " + info.modeShortLabel() +
                                     "   |   Widgets: " + info.activeWidgetBackend;
            qd.drawStringAt(6, static_cast<int16_t>(fbH - 5), statusLine);

            // Present framebuffer to OpenGL quad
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
            SDL_Delay(12);
        }
    }

    glDeleteTextures(1, &tex);
    SDL_StopTextInput();
    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
