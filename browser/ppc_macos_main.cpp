// =========================================================================
// MacWeb Standalone — Native PowerPC & 68k Classic Mac OS 7.5.5 - 9.2.2 Shell
// =========================================================================
// Cross-compiled with Retro68 (`powerpc-apple-macos-g++` / `m68k-apple-macos-g++`) using:
//   - Real Mac OS Toolbox (Windows, Menus, GrowWindow/SizeWindow/DrawGrowIcon,
//     WaitNextEvent, GWorld + CopyBits, Control Manager, and TextEdit)
//   - Shared `macweb_core` (litehtml + QuickJS + stb_image + IWidgetFramework)
//   - Built-in `about:console` DevTools Console/Network/DOM inspector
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
#include <Scrap.h>
#include <ToolUtils.h>
#if defined(__has_include)
#  if __has_include(<StandardFile.h>) && __has_include(<Files.h>)
#    include <Files.h>
#    include <StandardFile.h>
#    define MACWEB_HAS_CLASSIC_STDFILE 1
#  endif
#endif
#if !defined(MACWEB_HAS_CLASSIC_STDFILE)
#  define MACWEB_HAS_CLASSIC_STDFILE 0
struct FSSpec {
    short vRefNum;
    long parID;
    Str255 name;
};
struct StandardFileReply {
    unsigned char sfGood;
    unsigned char sfReplacing;
    unsigned long sfType;
    FSSpec sfFile;
    short sfScript;
    short sfFlags;
    unsigned char sfIsFolder;
    unsigned char sfIsVolume;
    long sfReserved1;
    short sfReserved2;
};
static inline void StandardPutFile(ConstStr255Param, ConstStr255Param, StandardFileReply* reply) {
    if (reply) reply->sfGood = 0;
}
static inline short FSpCreate(const FSSpec*, unsigned long, unsigned long, short) { return 0; }
static inline short FSpOpenDF(const FSSpec*, signed char, short*) { return -43; }
static inline short FSWrite(short, long*, const void*) { return 0; }
static inline short FSClose(short) { return 0; }
#  ifndef fsWrPerm
#    define fsWrPerm 2
#  endif
#endif

#include "memory.h"
#include "quickdraw.h"
#include "macweb_config.h"
#include "ui_widget_adapter.h"
#include "http_client.h"
#include "web_engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

enum {
    kMenuFile      = 128,
    kMenuEdit      = 129,
    kMenuView      = 130,
    kMenuGo        = 131,
    kMenuBookmarks = 132,
    kMenuHistory   = 133,
    kMenuDebug     = 134
};

static void copyStrToPStr(const std::string& s, Str255 out) {
    size_t n = std::min<size_t>(s.size(), 255);
    out[0] = static_cast<unsigned char>(n);
    std::memcpy(out + 1, s.data(), n);
}

static void addMenuStr(MenuHandle m, const char* items) {
    if (!m) return;
    Str255 ps;
    copyStrToPStr(items, ps);
    AppendMenu(m, ps);
}

static std::string sanitizeMenuLabel(const std::string& raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 52));
    for (char ch : raw) {
        if (out.size() >= 52) break;
        if (ch == ';' || ch == '(' || ch == '^' || ch == '!' || ch == '<' || ch == '/') {
            out.push_back(' ');
        } else if (static_cast<unsigned char>(ch) >= 32 && static_cast<unsigned char>(ch) < 127) {
            out.push_back(ch);
        }
    }
    return out.empty() ? std::string("Page") : out;
}

struct ClassicMenus {
    MenuHandle bookmarks = nullptr;
    MenuHandle history = nullptr;
};

static ClassicMenus setupClassicMenus() {
    Str255 tFile, tEdit, tView, tGo, tBook, tHist, tDebug;
    copyStrToPStr("File",      tFile);
    copyStrToPStr("Edit",      tEdit);
    copyStrToPStr("View",      tView);
    copyStrToPStr("Go",        tGo);
    copyStrToPStr("Bookmarks", tBook);
    copyStrToPStr("History",   tHist);
    copyStrToPStr("Debug",     tDebug);

    MenuHandle mFile = NewMenu(kMenuFile, tFile);
    addMenuStr(mFile, "Open Location.../L;Save Page As HTML.../S;Reload/R;(-;Quit/Q");
    InsertMenu(mFile, 0);

    MenuHandle mEdit = NewMenu(kMenuEdit, tEdit);
    addMenuStr(mEdit, "Cut/X;Copy/C;Paste/V;Select All/A;(-;Find.../F;Find Again/G;Find Previous");
    InsertMenu(mEdit, 0);

    MenuHandle mView = NewMenu(kMenuView, tView);
    addMenuStr(mView, "Zoom In/=;Zoom Out/-;Actual Size/0");
    InsertMenu(mView, 0);

    MenuHandle mGo = NewMenu(kMenuGo, tGo);
    addMenuStr(mGo, "Back/[;Forward/];Home/H;(-;About MacWeb");
    InsertMenu(mGo, 0);

    MenuHandle mBook = NewMenu(kMenuBookmarks, tBook);
    addMenuStr(mBook, "Add Bookmark.../D;(-;Macintosh Repository;Wikipedia (Macintosh);Hacker News;Google Search;QuickJS Demo");
    InsertMenu(mBook, 0);

    MenuHandle mHistory = NewMenu(kMenuHistory, tHist);
    InsertMenu(mHistory, 0);

    MenuHandle mDebug = NewMenu(kMenuDebug, tDebug);
    addMenuStr(mDebug, "DevTools Console (about:console)/K;Toggle JavaScript;Clear Console;(-;UA: Classic Mac PPC;UA: Classic Mac 68k");
    InsertMenu(mDebug, 0);

    DrawMenuBar();
    return {mBook, mHistory};
}

// Blit our software QuickDraw 24-bit RGB framebuffer into a native 32-bit ARGB GWorld
// (supporting smooth View -> Zoom scaling) and CopyBits it cleanly into the real Classic Mac OS window!
static void blitBufferToWindow(WindowPtr win, GWorldPtr gw,
                               const mac::QuickDraw& qd,
                               const Rect& dstRect,
                               int renderW, int renderH) {
    PixMapHandle pm = GetGWorldPixMap(gw);
    if (!LockPixels(pm)) return;

    int fbW = qd.screenWidth();
    int fbH = qd.screenHeight();
    int srcW = std::clamp(renderW, 1, fbW);
    int srcH = std::clamp(renderH, 1, fbH);
    int dstW = std::max(1, static_cast<int>(dstRect.right - dstRect.left));
    int dstH = std::max(1, static_cast<int>(dstRect.bottom - dstRect.top));
    int rowBytes = (*pm)->rowBytes & 0x3FFF;
    uint8_t* base = reinterpret_cast<uint8_t*>(GetPixBaseAddr(pm));
    const uint8_t* src = qd.colorFramebuffer();

    // Big-endian PowerPC/68k 32-bit PixMap byte order: [0x00, R, G, B]
    if (srcW == dstW && srcH == dstH) {
        for (int y = 0; y < dstH; ++y) {
            uint8_t* dRow = base + y * rowBytes;
            const uint8_t* sRow = src + static_cast<size_t>(y * fbW) * 3;
            for (int x = 0; x < dstW; ++x) {
                dRow[x * 4 + 0] = 0x00;
                dRow[x * 4 + 1] = sRow[x * 3 + 0];
                dRow[x * 4 + 2] = sRow[x * 3 + 1];
                dRow[x * 4 + 3] = sRow[x * 3 + 2];
            }
        }
    } else {
        for (int y = 0; y < dstH; ++y) {
            int sy = std::min(srcH - 1, (y * srcH) / dstH);
            uint8_t* dRow = base + y * rowBytes;
            const uint8_t* sRow = src + static_cast<size_t>(sy * fbW) * 3;
            for (int x = 0; x < dstW; ++x) {
                int sx = std::min(srcW - 1, (x * srcW) / dstW);
                dRow[x * 4 + 0] = 0x00;
                dRow[x * 4 + 1] = sRow[sx * 3 + 0];
                dRow[x * 4 + 2] = sRow[sx * 3 + 1];
                dRow[x * 4 + 3] = sRow[sx * 3 + 2];
            }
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

static void savePageHtmlViaStandardPutFile(const mac::WebEngine& web) {
    const std::string& html = web.pageHtml();
    if (html.empty()) return;
    Str255 prompt, defName;
    copyStrToPStr("Save Page As HTML:", prompt);
    std::string suggested = sanitizeMenuLabel(web.pageTitle());
    if (suggested.size() > 24) suggested.resize(24);
    suggested += ".html";
    copyStrToPStr(suggested, defName);

    StandardFileReply reply{};
    StandardPutFile(prompt, defName, &reply);
    if (!reply.sfGood) return;
    FSpCreate(&reply.sfFile, 0x4D574542UL /* 'MWEB' */, 0x54455854UL /* 'TEXT' */, reply.sfScript);
    short refNum = 0;
    if (FSpOpenDF(&reply.sfFile, fsWrPerm, &refNum) == 0) {
        long count = static_cast<long>(html.size());
        FSWrite(refNum, &count, html.data());
        FSClose(refNum);
    }
}

int main() {
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();
    ClassicMenus menus = setupClassicMenus();
    MenuHandle mBookmarks = menus.bookmarks;
    MenuHandle mHistory   = menus.history;

    // Offscreen MacWeb rendering engine (Hi-Res 1024x684 backing store for smooth resizing)
    mac::Memory emuMem;
    mac::QuickDraw emuQd(emuMem);
    emuQd.setColorMode(true);
    emuQd.setHiResMode(true);

    mac::WebEngine web(emuQd);
    web.navigate("about:home", true);

    short winW = 720;
    short winH = 520;
    Rect winBounds = {46, 36, static_cast<short>(46 + winH), static_cast<short>(36 + winW)};
    Str255 title;
    copyStrToPStr(web.buildInfo().bannerLine(), title);

    WindowPtr win = NewCWindow(nullptr, &winBounds, title, true,
                               documentProc, reinterpret_cast<WindowPtr>(-1L), true, 0);
    if (!win) return 1;
    SetPort(win);

    // Real Mac OS Control Manager toolbar buttons + real TextEdit URL bar!
    Rect rBack    = {6,   8, 26,  62};
    Rect rFwd     = {6,  66, 26, 114};
    Rect rReload  = {6, 118, 26, 178};
    Rect rHome    = {6, 182, 26, 234};
    Rect rAbout   = {6, 238, 26, 294};
    Rect rConsole = {6, 298, 26, 366};
    Rect rGo      = {32, static_cast<short>(winW - 56), 50, static_cast<short>(winW - 8)};
    Str255 sBack, sFwd, sReload, sHome, sAbout, sConsole, sGo;
    copyStrToPStr("Back",    sBack);
    copyStrToPStr("Fwd",     sFwd);
    copyStrToPStr("Reload",  sReload);
    copyStrToPStr("Home",    sHome);
    copyStrToPStr("About",   sAbout);
    copyStrToPStr("Console", sConsole);
    copyStrToPStr("Go",      sGo);

    ControlHandle cBack    = NewControl(win, &rBack,    sBack,    true, 0, 0, 1, pushButProc, 1);
    ControlHandle cFwd     = NewControl(win, &rFwd,     sFwd,     true, 0, 0, 1, pushButProc, 2);
    ControlHandle cReload  = NewControl(win, &rReload,  sReload,  true, 0, 0, 1, pushButProc, 3);
    ControlHandle cHome    = NewControl(win, &rHome,    sHome,    true, 0, 0, 1, pushButProc, 4);
    ControlHandle cAbout   = NewControl(win, &rAbout,   sAbout,   true, 0, 0, 1, pushButProc, 5);
    ControlHandle cConsole = NewControl(win, &rConsole, sConsole, true, 0, 0, 1, pushButProc, 6);
    ControlHandle cGo      = NewControl(win, &rGo,      sGo,      true, 0, 0, 1, pushButProc, 7);

    Rect rUrl = {34, 42, 48, static_cast<short>(winW - 64)};
    TEHandle teUrl = TENew(&rUrl, &rUrl);
    std::string initUrl = web.currentUrl();
    TESetText(initUrl.data(), static_cast<long>(initUrl.size()), teUrl);
    bool urlActive = false;

    bool findOpen = false;
    bool findActive = false;
    Rect rFind = {59, 42, 73, 240};
    Rect rFindPrev = {57, 246, 75, 270};
    Rect rFindNext = {57, 274, 75, 298};
    Rect rFindClose = {57, static_cast<short>(winW - 28), 75, static_cast<short>(winW - 8)};
    TEHandle teFind = TENew(&rFind, &rFind);

    std::vector<std::string> bookmarkUrls = {
        "https://www.macintoshrepository.org/",
        "https://en.wikipedia.org/wiki/Macintosh",
        "https://news.ycombinator.com/",
        "https://www.google.ca/",
        "about:jstest"
    };
    auto addCurrentBookmark = [&]() {
        const std::string& cur = web.currentUrl();
        if (cur.empty()) return;
        for (const auto& existing : bookmarkUrls) {
            if (existing == cur) return;
        }
        if (bookmarkUrls.size() >= 32) return;
        bookmarkUrls.push_back(cur);
        if (mBookmarks) {
            std::string titleStr = web.pageTitle();
            std::string label = (!titleStr.empty() && titleStr != cur)
                ? (titleStr + " - " + cur) : cur;
            Str255 ps;
            copyStrToPStr(sanitizeMenuLabel(label), ps);
            AppendMenu(mBookmarks, ps);
        }
    };

    std::string uaShortTag = "PPC";
    int loadAnimPhase = 0;
    float zoomLevel = 1.0f;

    std::vector<std::string> visitedHistory;
    auto recordHistory = [&]() {
        const std::string& cur = web.currentUrl();
        if (cur.empty()) return;
        if (!visitedHistory.empty() && visitedHistory.back() == cur) return;
        if (visitedHistory.size() >= 16) {
            visitedHistory.erase(visitedHistory.begin());
            if (mHistory) DeleteMenuItem(mHistory, 1);
        }
        visitedHistory.push_back(cur);
        if (mHistory) {
            std::string titleStr = web.pageTitle();
            std::string label = (!titleStr.empty() && titleStr != cur)
                ? (titleStr + " - " + cur) : cur;
            Str255 ps;
            copyStrToPStr(sanitizeMenuLabel(label), ps);
            AppendMenu(mHistory, ps);
        }
    };
    recordHistory();

    const short basePageTop = 56;
    const short findBarH = 24;
    const short statusH = 18;
    short pageTop = basePageTop;
    short pageH = static_cast<short>(winH - pageTop - statusH);
    Rect pageDst = {pageTop, 0, static_cast<short>(pageTop + pageH), winW};
    GWorldPtr pageGw = nullptr;

    auto scaledPageViewport = [&]() -> mac::MacRect {
        int rw = std::clamp(static_cast<int>(std::lround(static_cast<float>(winW) / zoomLevel)), 240, emuQd.screenWidth());
        int rh = std::clamp(static_cast<int>(std::lround(static_cast<float>(pageH) / zoomLevel)), 120, emuQd.screenHeight());
        return {0, 0, static_cast<int16_t>(rh), static_cast<int16_t>(rw)};
    };

    auto recreateGWorld = [&]() {
        if (pageGw) { DisposeGWorld(pageGw); pageGw = nullptr; }
        short gwW = static_cast<short>(std::clamp<int>(winW, 160, emuQd.screenWidth()));
        short gwH = static_cast<short>(std::clamp<int>(pageH, 80, emuQd.screenHeight()));
        Rect gwRect = {0, 0, gwH, gwW};
        NewGWorld(&pageGw, 32, &gwRect, nullptr, nullptr, 0);
    };
    recreateGWorld();

    auto updateLayout = [&]() {
        pageTop = findOpen ? static_cast<short>(basePageTop + findBarH) : basePageTop;
        pageH = static_cast<short>(std::max<int>(80, winH - pageTop - statusH));
        pageDst = {pageTop, 0, static_cast<short>(pageTop + pageH), winW};
        MoveControl(cGo, static_cast<short>(winW - 56), 32);
        SizeControl(cGo, 48, 18);
        rUrl = {34, 42, 48, static_cast<short>(winW - 64)};
        (*teUrl)->destRect = rUrl;
        (*teUrl)->viewRect = rUrl;
        short findRight = static_cast<short>(std::clamp<int>(winW - 180, 140, 280));
        rFind = {59, 42, 73, findRight};
        (*teFind)->destRect = rFind;
        (*teFind)->viewRect = rFind;
        rFindPrev  = {57, static_cast<short>(findRight + 6), 75, static_cast<short>(findRight + 30)};
        rFindNext  = {57, static_cast<short>(findRight + 34), 75, static_cast<short>(findRight + 58)};
        rFindClose = {57, static_cast<short>(winW - 28), 75, static_cast<short>(winW - 8)};
        recreateGWorld();
        InvalRect(&win->portRect);
    };

    auto applyWindowSize = [&](short newW, short newH) {
        winW = static_cast<short>(std::clamp<int>(newW, 380, emuQd.screenWidth()));
        winH = static_cast<short>(std::clamp<int>(newH, 240, emuQd.screenHeight()));
        SizeWindow(win, winW, winH, true);
        updateLayout();
    };

    auto syncUrlBar = [&]() {
        const std::string& u = web.currentUrl();
        TESetText(u.data(), static_cast<long>(u.size()), teUrl);
        recordHistory();
        InvalRect(&rUrl);
    };

    auto getFindText = [&]() -> std::string {
        Handle h = TEGetText(teFind);
        if (!h || !*h || (*teFind)->teLength <= 0) return {};
        return std::string(*h, static_cast<size_t>((*teFind)->teLength));
    };

    auto openFindBar = [&]() {
        web.blurFocusedInput();
        TEDeactivate(teUrl);
        urlActive = false;
        if (!findOpen) {
            findOpen = true;
            updateLayout();
        }
        TEActivate(teFind);
        TESetSelect(0, (*teFind)->teLength, teFind);
        findActive = true;
        std::string q = getFindText();
        if (!q.empty()) web.findInPage(q);
    };

    auto closeFindBar = [&]() {
        TEDeactivate(teFind);
        findActive = false;
        web.clearFind();
        if (findOpen) {
            findOpen = false;
            updateLayout();
        }
    };

    bool running = true;
    bool needRedraw = true;
    unsigned long lastClickTicks = 0;
    Point lastClickPt = {0, 0};

    auto handleMenuCommand = [&](long menuChoice) {
        short menuId = HiWord(menuChoice);
        short item = LoWord(menuChoice);
        if (menuId == kMenuFile) {
            if (item == 1) {
                web.blurFocusedInput();
                TEDeactivate(teFind);
                findActive = false;
                TEActivate(teUrl);
                TESetSelect(0, (*teUrl)->teLength, teUrl);
                urlActive = true;
            } else if (item == 2) {
                savePageHtmlViaStandardPutFile(web);
            } else if (item == 3) {
                web.reload();
            } else if (item == 5) {
                running = false;
            }
        } else if (menuId == kMenuView) {
            if (item == 1) {
                zoomLevel = std::min(2.0f, zoomLevel + 0.15f);
            } else if (item == 2) {
                zoomLevel = std::max(0.5f, zoomLevel - 0.15f);
            } else if (item == 3) {
                zoomLevel = 1.0f;
            }
        } else if (menuId == kMenuEdit) {
            if (item == 6) {
                openFindBar();
            } else if (item == 7) {
                if (web.findMatchCount() > 0) web.findNext();
                else openFindBar();
            } else if (item == 8) {
                if (web.findMatchCount() > 0) web.findPrev();
                else openFindBar();
            } else if (findActive) {
                if (item == 1) { TECut(teFind); web.findInPage(getFindText()); }
                else if (item == 2) TECopy(teFind);
                else if (item == 3) { TEPaste(teFind); web.findInPage(getFindText()); }
                else if (item == 4) TESetSelect(0, (*teFind)->teLength, teFind);
            } else if (urlActive) {
                if (item == 1) TECut(teUrl);
                else if (item == 2) TECopy(teUrl);
                else if (item == 3) TEPaste(teUrl);
                else if (item == 4) TESetSelect(0, (*teUrl)->teLength, teUrl);
            } else {
                if (item == 1 && web.hasFocusedInput()) {
                    std::string cut = web.cutFocusedInput();
                    if (!cut.empty()) {
                        ZeroScrap();
                        PutScrap(static_cast<long>(cut.size()), 0x54455854UL, cut.data());
                    }
                } else if (item == 2) {
                    std::string copied = web.hasFocusedInput()
                        ? web.copyFocusedInput()
                        : (web.hasTextSelection() ? web.selectedText() : std::string());
                    if (!copied.empty()) {
                        ZeroScrap();
                        PutScrap(static_cast<long>(copied.size()), 0x54455854UL, copied.data());
                    }
                } else if (item == 4) {
                    web.selectAllText();
                }
            }
        } else if (menuId == kMenuGo) {
            if (item == 1) { web.goBack(); syncUrlBar(); }
            else if (item == 2) { web.goForward(); syncUrlBar(); }
            else if (item == 3) { web.goHome(); syncUrlBar(); }
            else if (item == 5) { web.navigate("about:version", true); syncUrlBar(); }
        } else if (menuId == kMenuBookmarks) {
            if (item == 1) {
                addCurrentBookmark();
            } else if (item >= 3) {
                size_t bIdx = static_cast<size_t>(item - 3);
                if (bIdx < bookmarkUrls.size()) {
                    web.navigate(bookmarkUrls[bIdx], true);
                    syncUrlBar();
                }
            }
        } else if (menuId == kMenuHistory) {
            if (item >= 1 && static_cast<size_t>(item) <= visitedHistory.size()) {
                web.navigate(visitedHistory[static_cast<size_t>(item - 1)], true);
                syncUrlBar();
            }
        } else if (menuId == kMenuDebug) {
            if (item == 1) {
                web.navigate("about:console", true);
                syncUrlBar();
            } else if (item == 2) {
                web.setJsEnabled(!web.jsEnabled());
                web.reload();
            } else if (item == 3) {
                web.clearConsole();
                if (web.currentUrl() == "about:console") web.reload();
            } else if (item == 5) {
                mac::HttpClient::setUserAgent("MacWeb/7.5.5 (Macintosh; PPC; Mac OS 7.5.5) litehtml+QuickJS");
                uaShortTag = "PPC";
                web.reload();
            } else if (item == 6) {
                mac::HttpClient::setUserAgent("MacWeb/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS");
                uaShortTag = "68k";
                web.reload();
            }
        }
        HiliteMenu(0);
        needRedraw = true;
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

        if (findOpen) {
            MoveTo(0, 54);
            LineTo(winW, 54);
            MoveTo(8, 70);
            Str255 flbl;
            copyStrToPStr("Find:", flbl);
            DrawString(flbl);
            Rect findFrame = {56, 39, 76, static_cast<short>(rFind.right + 3)};
            FrameRect(&findFrame);
            TEUpdate(&rFind, teFind);

            auto drawBtn = [&](const Rect& r, const char* text) {
                FrameRect(&r);
                MoveTo(static_cast<short>(r.left + 8), static_cast<short>(r.bottom - 5));
                Str255 ps;
                copyStrToPStr(text, ps);
                DrawString(ps);
            };
            drawBtn(rFindPrev, "<");
            drawBtn(rFindNext, ">");
            drawBtn(rFindClose, "X");

            int cnt = web.findMatchCount();
            std::string q = getFindText();
            std::string stat;
            if (cnt > 0) stat = std::to_string(web.findCurrentIndex() + 1) + "/" + std::to_string(cnt);
            else if (!q.empty()) stat = "No matches";
            if (!stat.empty()) {
                MoveTo(static_cast<short>(rFindNext.right + 8), 70);
                Str255 sps;
                copyStrToPStr(stat, sps);
                DrawString(sps);
            }
        }

        // Render HTML page into software QuickDraw buffer & CopyBits to window (with View -> Zoom scaling)
        emuQd.resetClip();
        emuQd.setOrigin(0, 0);
        emuQd.clearScreen(false);
        mac::MacRect vp = scaledPageViewport();
        web.render(vp, true);
        if (pageGw) blitBufferToWindow(win, pageGw, emuQd, pageDst, vp.width(), vp.height());

        // Bottom status bar with hover preview / UA / zoom / loading progress bar + real GrowIcon!
        Rect stRect = {static_cast<short>(winH - statusH), 0, winH, static_cast<short>(winW - 16)};
        MoveTo(0, stRect.top);
        LineTo(winW, stRect.top);
        MoveTo(6, static_cast<short>(winH - 4));
        bool loadingNow = web.isLoading();
        int zoomPct = static_cast<int>(std::lround(zoomLevel * 100.0f));
        std::string zoomTag = (zoomPct != 100) ? (" | " + std::to_string(zoomPct) + "%") : "";
        std::string st = !web.hoveredUrl().empty()
            ? ("Link: " + web.hoveredUrl())
            : (web.statusText() + " | " + uaShortTag + zoomTag + " | " + web.buildInfo().modeShortLabel());
        Str255 stP;
        copyStrToPStr(st, stP);
        DrawString(stP);

        if (loadingNow && winW >= 320) {
            Rect progBox = {static_cast<short>(winH - 13), static_cast<short>(winW - 116),
                            static_cast<short>(winH - 3),  static_cast<short>(winW - 22)};
            EraseRect(&progBox);
            FrameRect(&progBox);
            // Animated Classic Mac OS 7.5.5 diagonal barber-pole loading stripes
            for (short px = static_cast<short>(progBox.left + 2); px < static_cast<short>(progBox.right - 2); ++px) {
                if (((px + loadAnimPhase) & 7) < 4) {
                    MoveTo(px, static_cast<short>(progBox.top + 2));
                    LineTo(px, static_cast<short>(progBox.bottom - 3));
                }
            }
        }
        DrawGrowIcon(win);
    };

    EventRecord ev;
    while (running) {
        if (web.poll()) {
            if (!urlActive) syncUrlBar();
            needRedraw = true;
        }
        if (web.isLoading()) {
            loadAnimPhase = (loadAnimPhase + 1) & 15;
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
                    if (part == inMenuBar) {
                        handleMenuCommand(MenuSelect(ev.where));
                    } else if (part == inGoAway) {
                        if (TrackGoAway(win, ev.where)) running = false;
                    } else if (part == inDrag) {
                        Rect dragBounds = qd.screenBits.bounds;
                        DragWindow(win, ev.where, &dragBounds);
                    } else if (part == inGrow && clickWin == win) {
                        Rect growLimits = {240, 380, static_cast<short>(emuQd.screenHeight()), static_cast<short>(emuQd.screenWidth())};
                        long newSize = GrowWindow(win, ev.where, &growLimits);
                        if (newSize != 0) {
                            applyWindowSize(LoWord(newSize), HiWord(newSize));
                            needRedraw = true;
                        }
                    } else if (part == inContent && clickWin == win) {
                        SetPort(win);
                        Point localPt = ev.where;
                        GlobalToLocal(&localPt);
                        ControlHandle hitCtrl = nullptr;
                        if (FindControl(localPt, win, &hitCtrl) != 0 && hitCtrl) {
                            if (TrackControl(hitCtrl, localPt, nullptr) != 0) {
                                if (hitCtrl == cBack)         { web.goBack(); syncUrlBar(); }
                                else if (hitCtrl == cFwd)     { web.goForward(); syncUrlBar(); }
                                else if (hitCtrl == cReload)  { web.reload(); }
                                else if (hitCtrl == cHome)    { web.goHome(); syncUrlBar(); }
                                else if (hitCtrl == cAbout)   { web.navigate("about:version", true); syncUrlBar(); }
                                else if (hitCtrl == cConsole) { web.navigate("about:console", true); syncUrlBar(); }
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
                            TEDeactivate(teFind);
                            findActive = false;
                            TEActivate(teUrl);
                            urlActive = true;
                            TEClick(localPt, false, teUrl);
                            needRedraw = true;
                        } else if (findOpen && PtInRect(localPt, &rFind)) {
                            web.blurFocusedInput();
                            TEDeactivate(teUrl);
                            urlActive = false;
                            TEActivate(teFind);
                            findActive = true;
                            TEClick(localPt, false, teFind);
                            needRedraw = true;
                        } else if (findOpen && PtInRect(localPt, &rFindPrev)) {
                            web.findPrev();
                            needRedraw = true;
                        } else if (findOpen && PtInRect(localPt, &rFindNext)) {
                            web.findNext();
                            needRedraw = true;
                        } else if (findOpen && PtInRect(localPt, &rFindClose)) {
                            closeFindBar();
                            needRedraw = true;
                        } else if (PtInRect(localPt, &pageDst)) {
                            TEDeactivate(teUrl);
                            urlActive = false;
                            TEDeactivate(teFind);
                            findActive = false;
                            mac::MacRect vp = scaledPageViewport();
                            auto toPageCoord = [&](Point pt, int& outVx, int& outVy) {
                                int dstW = std::max(1, static_cast<int>(pageDst.right - pageDst.left));
                                int dstH = std::max(1, static_cast<int>(pageDst.bottom - pageDst.top));
                                outVx = ((pt.h - pageDst.left) * vp.width()) / dstW;
                                outVy = ((pt.v - pageDst.top) * vp.height()) / dstH;
                            };
                            int vx = 0, vy = 0;
                            toPageCoord(localPt, vx, vy);
                            bool isDbl = (ev.when - lastClickTicks <= GetDblTime()) &&
                                         (std::abs(localPt.h - lastClickPt.h) <= 4) &&
                                         (std::abs(localPt.v - lastClickPt.v) <= 4);
                            lastClickTicks = ev.when;
                            lastClickPt = localPt;
                            if (isDbl && web.beginTextSelection(vx, vy, vp, true, true)) {
                                // Double-click word highlight (works for BOTH HTML inputs and page text!)
                            } else if (web.handleClick(vx, vy, vp, true)) {
                                syncUrlBar();
                                if (web.isSelectingText()) {
                                    while (StillDown()) {
                                        Point curPt;
                                        GetMouse(&curPt);
                                        int dvx = 0, dvy = 0;
                                        toPageCoord(curPt, dvx, dvy);
                                        if (web.updateTextSelection(dvx, dvy)) {
                                            paintAll();
                                        }
                                    }
                                    web.endTextSelection();
                                }
                            } else if (web.beginTextSelection(vx, vy, vp, true, false)) {
                                // Track click-and-drag text highlight cleanly on real Classic Mac OS!
                                while (StillDown()) {
                                    Point curPt;
                                    GetMouse(&curPt);
                                    int dvx = 0, dvy = 0;
                                    toPageCoord(curPt, dvx, dvy);
                                    if (web.updateTextSelection(dvx, dvy)) {
                                        paintAll();
                                    }
                                }
                                web.endTextSelection();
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
                    if (cmd) {
                        if (ch == '+' || ch == '=') {
                            zoomLevel = std::min(2.0f, zoomLevel + 0.15f);
                            needRedraw = true;
                            break;
                        }
                        if (ch == '-') {
                            zoomLevel = std::max(0.5f, zoomLevel - 0.15f);
                            needRedraw = true;
                            break;
                        }
                        if (ch == '0') {
                            zoomLevel = 1.0f;
                            needRedraw = true;
                            break;
                        }
                        if (ch == 's' || ch == 'S') {
                            savePageHtmlViaStandardPutFile(web);
                            needRedraw = true;
                            break;
                        }
                        long mc = MenuKey(ch);
                        if (HiWord(mc) != 0) {
                            handleMenuCommand(mc);
                            break;
                        }
                        if (ch == 'q' || ch == 'Q') { running = false; break; }
                    }
                    if (findActive) {
                        if (ch == '\r' || ch == '\n') {
                            if (web.findMatchCount() > 0) {
                                if ((ev.modifiers & shiftKey) != 0) web.findPrev();
                                else web.findNext();
                            } else {
                                web.findInPage(getFindText());
                            }
                        } else if (ch == 27) {
                            closeFindBar();
                        } else {
                            TEKey(ch, teFind);
                            web.findInPage(getFindText());
                        }
                        needRedraw = true;
                    } else if (urlActive) {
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
                        if (ch == 27 && findOpen) { closeFindBar(); needRedraw = true; }
                        else if (ch == 30) { web.scrollBy(-36); needRedraw = true; }
                        else if (ch == 31) { web.scrollBy(36); needRedraw = true; }
                    }
                    break;
                }
                default:
                    if (urlActive) TEIdle(teUrl);
                    else if (findActive) TEIdle(teFind);
                    break;
            }
        }
    }

    if (pageGw) DisposeGWorld(pageGw);
    TEDispose(teFind);
    TEDispose(teUrl);
    DisposeWindow(win);
    return 0;
}
