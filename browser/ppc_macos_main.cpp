// =========================================================================
// MacWeb Standalone — Native PowerPC Classic Mac OS 7.5.5 - 9.2.2 Shell
// =========================================================================
// Cross-compiled with Retro68 (`powerpc-apple-macos-g++`) using:
//   - Real Mac OS Toolbox (Windows, Menus, WaitNextEvent, GWorld + CopyBits)
//   - Real Mac OS Control Manager & TextEdit for the browser window chrome
//   - Shared `macweb_core` (litehtml + QuickJS + stb_image + IWidgetFramework)
//   - Open Transport networking configured at build time for either:
//       Mode 1 (Proxy)          : -DMACWEB_NETWORK_MODE=PROXY
//       Mode 3 (Standalone TLS) : -DMACWEB_NETWORK_MODE=STANDALONE -DMACWEB_HAS_MBEDTLS=ON

#if !defined(MACWEB_REAL_MACOS)
#  error "ppc_macos_main.cpp is intended for Retro68 Classic Mac OS (MACWEB_REAL_MACOS) builds."
#endif

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Controls.h>
#include <TextEdit.h>
#include <QDOffscreen.h>
#include <Menus.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <Memory.h>
#include <ToolUtils.h>

#include "memory.h"
#include "quickdraw.h"
#include "macweb_config.h"
#include "ui_widget_adapter.h"
#include "http_client.h"
#include "web_engine.h"

#include <algorithm>
#include <cstring>
#include <string>

static Str255 toPStr(const std::string& s) {
    Str255 out;
    size_t n = std::min<size_t>(s.size(), 255);
    out[0] = static_cast<unsigned char>(n);
    std::memcpy(out + 1, s.data(), n);
    return out;
}

static void copyStrToPStr(const std::string& s, Str255 out) {
    size_t n = std::min<size_t>(s.size(), 255);
    out[0] = static_cast<unsigned char>(n);
    std::memcpy(out + 1, s.data(), n);
}

// Blit our software QuickDraw 24-bit RGB framebuffer into a native 32-bit ARGB GWorld
// and CopyBits it cleanly into the real PowerPC Mac OS window!
static void blitBufferToWindow(WindowPtr win, GWorldPtr gw,
                               const mac::QuickDraw& qd,
                               const Rect& dstRect) {
    PixMapHandle pm = GetGWorldPixMap(gw);
    if (!LockPixels(pm)) return;

    int srcW = qd.screenWidth();
    int srcH = qd.screenHeight();
    int dstW = std::min<int>(srcW, dstRect.right - dstRect.left);
    int dstH = std::min<int>(srcH, dstRect.bottom - dstRect.top);
    int rowBytes = (*pm)->rowBytes & 0x3FFF;
    uint8_t* base = reinterpret_cast<uint8_t*>(GetPixBaseAddr(pm));
    const uint8_t* src = qd.colorFramebuffer();

    // Big-endian PowerPC 32-bit PixMap byte order: [0x00, R, G, B]
    for (int y = 0; y < dstH; ++y) {
        uint8_t* dRow = base + y * rowBytes;
        const uint8_t* sRow = src + static_cast<size_t>(y * srcW) * 3;
        for (int x = 0; x < dstW; ++x) {
            dRow[x * 4 + 0] = 0x00;
            dRow[x * 4 + 1] = sRow[x * 3 + 0];
            dRow[x * 4 + 2] = sRow[x * 3 + 1];
            dRow[x * 4 + 3] = sRow[x * 3 + 2];
        }
    }

    Rect srcR = {0, 0, static_cast<short>(dstH), static_cast<short>(dstW)};
    GrafPtr savedPort = nullptr;
    GetPort(&savedPort);
    SetPort(win);
    CopyBits(reinterpret_cast<BitMap*>(*pm), &win->portBits, &srcR, &dstRect, srcCopy, nullptr);
    SetPort(savedPort);
    UnlockPixels(pm);
}

int main() {
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();

    // Set up offscreen MacWeb rendering engine (512x342 or Hi-Res 1024x684)
    mac::Memory emuMem;
    mac::QuickDraw emuQd(emuMem);
    emuQd.setColorMode(true);
    emuQd.setHiResMode(true);

    mac::WebEngine web(emuQd);
    web.navigate("about:home", true);

    const short winW = 720;
    const short winH = 520;
    Rect winBounds = {46, 36, static_cast<short>(46 + winH), static_cast<short>(36 + winW)};
    Str255 title;
    copyStrToPStr(web.buildInfo().bannerLine(), title);

    WindowPtr win = NewCWindow(nullptr, &winBounds, title, true,
                               documentProc, reinterpret_cast<WindowPtr>(-1L), true, 0);
    if (!win) return 1;
    SetPort(win);

    // Real Mac OS Control Manager toolbar buttons + real TextEdit URL bar!
    Rect rBack   = {6,   8, 26,  64};
    Rect rFwd    = {6,  68, 26, 118};
    Rect rReload = {6, 122, 26, 184};
    Rect rHome   = {6, 188, 26, 244};
    Rect rAbout  = {6, 248, 26, 310};
    Rect rGo     = {32, static_cast<short>(winW - 56), 50, static_cast<short>(winW - 8)};
    Str255 sBack, sFwd, sReload, sHome, sAbout, sGo;
    copyStrToPStr("Back",   sBack);
    copyStrToPStr("Fwd",    sFwd);
    copyStrToPStr("Reload", sReload);
    copyStrToPStr("Home",   sHome);
    copyStrToPStr("About",  sAbout);
    copyStrToPStr("Go",     sGo);

    ControlHandle cBack   = NewControl(win, &rBack,   sBack,   true, 0, 0, 1, pushButProc, 1);
    ControlHandle cFwd    = NewControl(win, &rFwd,    sFwd,    true, 0, 0, 1, pushButProc, 2);
    ControlHandle cReload = NewControl(win, &rReload, sReload, true, 0, 0, 1, pushButProc, 3);
    ControlHandle cHome   = NewControl(win, &rHome,   sHome,   true, 0, 0, 1, pushButProc, 4);
    ControlHandle cAbout  = NewControl(win, &rAbout,  sAbout,  true, 0, 0, 1, pushButProc, 5);
    ControlHandle cGo     = NewControl(win, &rGo,     sGo,     true, 0, 0, 1, pushButProc, 6);

    Rect rUrl = {34, 42, 48, static_cast<short>(winW - 64)};
    TEHandle teUrl = TENew(&rUrl, &rUrl);
    std::string initUrl = web.currentUrl();
    TESetText(initUrl.data(), static_cast<long>(initUrl.size()), teUrl);
    bool urlActive = false;

    const short pageTop = 56;
    const short pageH = static_cast<short>(winH - pageTop - 18);
    Rect pageDst = {pageTop, 0, static_cast<short>(pageTop + pageH), winW};
    Rect gwRect = {0, 0, pageH, winW};
    GWorldPtr pageGw = nullptr;
    NewGWorld(&pageGw, 32, &gwRect, nullptr, nullptr, 0);

    auto syncUrlBar = [&]() {
        const std::string& u = web.currentUrl();
        TESetText(u.data(), static_cast<long>(u.size()), teUrl);
        InvalRect(&rUrl);
    };

    auto paintAll = [&]() {
        SetPort(win);
        Rect full = win->portRect;
        EraseRect(&full);
        DrawControls(win);

        // URL label + native TextEdit box
        MoveTo(8, 45);
        Str255 lbl;
        copyStrToPStr("URL:", lbl);
        DrawString(lbl);
        Rect urlFrame = {31, 39, 51, static_cast<short>(winW - 61)};
        FrameRect(&urlFrame);
        TEUpdate(&rUrl, teUrl);

        // Render HTML page into software QuickDraw buffer & CopyBits to window
        emuQd.resetClip();
        emuQd.setOrigin(0, 0);
        emuQd.clearScreen(false);
        mac::MacRect vp = {0, 0, pageH, winW};
        web.render(vp, true);
        if (pageGw) blitBufferToWindow(win, pageGw, emuQd, pageDst);

        // Bottom status bar with Mode 1 / Mode 3 identification note
        Rect stRect = {static_cast<short>(winH - 18), 0, winH, winW};
        MoveTo(0, stRect.top);
        LineTo(winW, stRect.top);
        MoveTo(6, static_cast<short>(winH - 4));
        std::string st = web.statusText() + " | " + web.buildInfo().modeShortLabel();
        Str255 stP;
        copyStrToPStr(st, stP);
        DrawString(stP);
    };

    bool running = true;
    bool needRedraw = true;
    EventRecord ev;

    while (running) {
        if (web.poll()) {
            if (!urlActive) syncUrlBar();
            needRedraw = true;
        }
        if (needRedraw) {
            paintAll();
            needRedraw = false;
        }

        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            switch (ev.what) {
                case updateEvt:
                    BeginUpdate(win);
                    paintAll();
                    EndUpdate(win);
                    break;
                case mouseDown: {
                    WindowPtr clickWin = nullptr;
                    short part = FindWindow(ev.where, &clickWin);
                    if (part == inGoAway) {
                        if (TrackGoAway(win, ev.where)) running = false;
                    } else if (part == inDrag) {
                        Rect dragBounds = qd.screenBits.bounds;
                        DragWindow(win, ev.where, &dragBounds);
                    } else if (part == inContent && clickWin == win) {
                        SetPort(win);
                        Point localPt = ev.where;
                        GlobalToLocal(&localPt);
                        ControlHandle hitCtrl = nullptr;
                        if (FindControl(localPt, win, &hitCtrl) != 0 && hitCtrl) {
                            if (TrackControl(hitCtrl, localPt, nullptr) != 0) {
                                if (hitCtrl == cBack)        { web.goBack(); syncUrlBar(); }
                                else if (hitCtrl == cFwd)    { web.goForward(); syncUrlBar(); }
                                else if (hitCtrl == cReload) { web.reload(); }
                                else if (hitCtrl == cHome)   { web.goHome(); syncUrlBar(); }
                                else if (hitCtrl == cAbout)  { web.navigate("about:version", true); syncUrlBar(); }
                                else if (hitCtrl == cGo) {
                                    Handle h = TEGetText(teUrl);
                                    std::string target(*h, static_cast<size_t>((*teUrl)->teLength));
                                    TEDeactivate(teUrl);
                                    urlActive = false;
                                    web.navigate(target, true);
                                }
                                needRedraw = true;
                            }
                        } else if (PtInRect(localPt, &rUrl)) {
                            web.blurFocusedInput();
                            TEActivate(teUrl);
                            urlActive = true;
                            TEClick(localPt, false, teUrl);
                            needRedraw = true;
                        } else if (PtInRect(localPt, &pageDst)) {
                            TEDeactivate(teUrl);
                            urlActive = false;
                            mac::MacRect vp = {0, 0, pageH, winW};
                            if (web.handleClick(localPt.h - pageDst.left, localPt.v - pageDst.top, vp, true)) {
                                syncUrlBar();
                            }
                            needRedraw = true;
                        }
                    }
                    break;
                }
                case keyDown:
                case autoKey: {
                    char ch = static_cast<char>(ev.message & charCodeMask);
                    bool cmd = (ev.modifiers & cmdKey) != 0;
                    if (cmd && (ch == 'q' || ch == 'Q')) { running = false; break; }
                    if (urlActive) {
                        if (ch == '\r' || ch == '\n') {
                            Handle h = TEGetText(teUrl);
                            std::string target(*h, static_cast<size_t>((*teUrl)->teLength));
                            TEDeactivate(teUrl);
                            urlActive = false;
                            web.navigate(target, true);
                        } else {
                            TEKey(ch, teUrl);
                        }
                        needRedraw = true;
                    } else if (web.hasFocusedInput()) {
                        if (web.handleKeyDown(static_cast<uint8_t>(ch), (ev.modifiers & shiftKey) != 0, cmd)) {
                            syncUrlBar();
                        }
                        needRedraw = true;
                    } else {
                        if (ch == 30) { web.scrollBy(-36); needRedraw = true; }
                        else if (ch == 31) { web.scrollBy(36); needRedraw = true; }
                    }
                    break;
                }
                default:
                    if (urlActive) TEIdle(teUrl);
                    break;
            }
        }
    }

    if (pageGw) DisposeGWorld(pageGw);
    TEDispose(teUrl);
    DisposeWindow(win);
    return 0;
}
