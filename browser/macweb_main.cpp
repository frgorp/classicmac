#include "memory.h"
#include "quickdraw.h"
#include "fonts.h"
#include "macweb_config.h"
#include "mac_toolbox_ui.h"
#include "ui_widget_adapter.h"
#include "http_client.h"
#include "web_engine.h"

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
    std::printf("  --scroll <px>            Scroll vertically by <px> before capturing headless screenshot\n");
    std::printf("  --click <x,y>            Click at viewport coordinate (x,y) before final screenshot\n");
    std::printf("  --type <text>            Type text into focused input before final screenshot\n");
    std::printf("  --enter                  Press Enter after --type and wait for navigation\n");
    std::printf("  --play-video             Start playback of first <video> and wait for decoded frames\n");
    std::printf("  --widgets toolbox|flat   Select UI widget framework adapter at startup\n");
    std::printf("  --mono                   Start in 1-bit Classic Monochrome mode\n");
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
    mac::toolbox_ui::ControlRef btnWidgets;
    mac::toolbox_ui::ControlRef btnGo;
    mac::toolbox_ui::TERef urlEdit;

    void layout(int screenW, bool jsOn, const std::string& widgetLabel) {
        using namespace mac::toolbox_ui;
        btnBack    = NewControl({4,   6, 22,  52}, "Back",   true, 0, 0, 1, pushButProc);
        btnFwd     = NewControl({4,  56, 22,  96}, "Fwd",    true, 0, 0, 1, pushButProc);
        btnReload  = NewControl({4, 100, 22, 154}, "Reload", true, 0, 0, 1, pushButProc);
        btnHome    = NewControl({4, 158, 22, 206}, "Home",   true, 0, 0, 1, pushButProc);
        btnAbout   = NewControl({4, 210, 22, 268}, "About",  true, 0, 0, 1, pushButProc);
        btnJs      = NewControl({4, 272, 22, 326}, jsOn ? "JS:On" : "JS:Off", true, 0, 0, 1, pushButProc);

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

static void paintChrome(mac::QuickDraw& qd, MacWebToolbar& bar, mac::WebEngine& web,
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
    if (bar.btnWidgets) Draw1Control(qd, bar.btnWidgets);
    Draw1Control(qd, bar.btnGo);

    qd.state().txFont = mac::FONT_CHICAGO;
    qd.state().txFace = mac::STYLE_PLAIN;
    qd.state().txMode = mac::srcOr;
    qd.drawStringAt(8, 39, "URL:");
    TEUpdate(qd, bar.urlEdit, "Enter URL (e.g. https://www.google.ca/)");

    web.render(vp, true);

    mac::MacRect stR = {static_cast<int16_t>(fbH - statusH), 0,
                        static_cast<int16_t>(fbH), static_cast<int16_t>(fbW)};
    if (qd.colorMode()) qd.fillRectRGB(stR, {226, 228, 238});
    else qd.fillRect(stR, mac::QuickDraw::PAT_WHITE);
    qd.setForeColor({0, 0, 0});
    qd.moveTo(0, static_cast<int16_t>(fbH - statusH));
    qd.lineTo(static_cast<int16_t>(fbW), static_cast<int16_t>(fbH - statusH));
    qd.state().txFont = mac::FONT_GENEVA;
    auto info = web.buildInfo();
    std::string statusLine = web.statusText() + "   |   " + info.modeShortLabel() +
                             "   |   Widgets: " + info.activeWidgetBackend;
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
    std::string startUrl = "about:home";
    std::string screenshotPath;
    bool showChromeInHeadless = false;
    int reqWidth = 0;
    int reqHeight = 0;
    int waitMs = 4000;
    int scrollOffset = 0;
    std::vector<std::pair<int, int>> clicks;
    std::string typeText;
    bool pressEnter = false;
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
        } else if (arg == "--scroll" && i + 1 < argc) {
            scrollOffset = std::max(0, std::atoi(argv[++i]));
        } else if (arg == "--click" && i + 1 < argc) {
            int cx = 0, cy = 0;
            if (std::sscanf(argv[++i], "%d,%d", &cx, &cy) == 2) {
                clicks.push_back({cx, cy});
            }
        } else if (arg == "--type" && i + 1 < argc) {
            typeText = argv[++i];
        } else if (arg == "--enter") {
            pressEnter = true;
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
        web.setWidgetBackend(startWidgets);

        const int TOOLBAR_H = 48;
        const int STATUS_H  = 18;
        mac::MacRect vp = showChromeInHeadless
            ? mac::MacRect{static_cast<int16_t>(TOOLBAR_H), 0,
                           static_cast<int16_t>(fbH - STATUS_H), static_cast<int16_t>(fbW)}
            : mac::MacRect{0, 0, static_cast<int16_t>(fbH), static_cast<int16_t>(fbW)};

        web.navigate(startUrl, true);
        waitForPageAndResources(web, waitMs);

        // Initial render so layout & hitboxes are computed
        qd.resetClip();
        qd.setOrigin(0, 0);
        qd.clearScreen(false);
        web.render(vp, showChromeInHeadless);

        // Replay optional headless interactions (--click / --type / --enter / --scroll)
        for (const auto& pt : clicks) {
            web.handleClick(pt.first, pt.second, vp, showChromeInHeadless);
            waitForPageAndResources(web, std::min(waitMs, 2500));
            web.render(vp, showChromeInHeadless);
        }
        if (!typeText.empty()) {
            for (char ch : typeText) {
                web.handleKeyDown(static_cast<uint8_t>(ch), false, false);
            }
            if (pressEnter) {
                web.handleKeyDown('\r', false, false);
                waitForPageAndResources(web, waitMs);
            }
        }
        if (scrollOffset > 0) {
            web.scrollTo(scrollOffset);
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
            bar.layout(fbW, web.jsEnabled(), widLbl);
            mac::toolbox_ui::TESetText(bar.urlEdit, web.currentUrl());
            paintChrome(qd, bar, web, fbW, fbH, TOOLBAR_H, STATUS_H, vp);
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
        std::printf("Saved %dx%d screenshot: %s | title=\"%s\" | images=%d | contentH=%d | status=\"%s\"\n",
                    fbW, fbH, screenshotPath.c_str(), web.pageTitle().c_str(),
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
        std::string widLbl = (web.widgetFramework().backendKind() == mac::MacWebWidgetBackend::QuickDrawFlat)
                                 ? "UI: Flat QD" : "UI: Toolbox";
        bar.layout(fbW, web.jsEnabled(), widLbl);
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
    bool mouseCaptured = false;
    auto lastLoopTime = std::chrono::steady_clock::now();
    std::vector<uint8_t> rgbBuf(static_cast<size_t>(fbW) * fbH * 3, 255);

    auto releaseCapture = [&]() {
        if (mouseCaptured) {
            SDL_CaptureMouse(SDL_FALSE);
            mouseCaptured = false;
        }
        web.endScrollbarDrag();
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
                            if (web.isDraggingScrollbar() || web.isHoldingScrollbar()) {
                                SDL_CaptureMouse(SDL_TRUE);
                                mouseCaptured = true;
                            }
                        }
                    }
                }
                dirty = true;
            } else if (ev.type == SDL_MOUSEMOTION) {
                bool leftDown = mouseCaptured || ((ev.motion.state & SDL_BUTTON_LMASK) != 0);
                if (leftDown && (web.isDraggingScrollbar() || web.isHoldingScrollbar())) {
                    int fx = 0, fy = 0;
                    mapWindowToFB(ev.motion.x, ev.motion.y, fx, fy);
                    if (web.handleScrollbarDrag(fy)) dirty = true;
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                releaseCapture();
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
                if (cmd && (sym == SDLK_c || sym == SDLK_x || sym == SDLK_v)) {
                    if (sym == SDLK_c) {
                        std::string copied;
                        if (bar.urlEdit && bar.urlEdit->active) copied = mac::toolbox_ui::TEGetText(bar.urlEdit);
                        else if (web.hasFocusedInput()) copied = web.copyFocusedInput();
                        else copied = web.currentUrl();
                        if (!copied.empty()) SDL_SetClipboardText(copied.c_str());
                    } else if (sym == SDLK_x) {
                        std::string cut;
                        if (bar.urlEdit && bar.urlEdit->active) {
                            cut = mac::toolbox_ui::TEGetText(bar.urlEdit);
                            mac::toolbox_ui::TESetText(bar.urlEdit, "");
                        } else if (web.hasFocusedInput()) {
                            cut = web.cutFocusedInput();
                        }
                        if (!cut.empty()) SDL_SetClipboardText(cut.c_str());
                    } else if (sym == SDLK_v) {
                        char* raw = SDL_GetClipboardText();
                        if (raw) {
                            std::string clip(raw);
                            SDL_free(raw);
                            if (bar.urlEdit && bar.urlEdit->active) {
                                for (char ch : clip) {
                                    if (ch >= 32 && ch < 127) {
                                        mac::toolbox_ui::TEKey(bar.urlEdit, static_cast<uint8_t>(ch));
                                    }
                                }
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
            paintChrome(qd, bar, web, fbW, fbH, TOOLBAR_H, STATUS_H, pageViewport());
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
    glDeleteTextures(1, &tex);
    SDL_StopTextInput();
    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
#endif
}
