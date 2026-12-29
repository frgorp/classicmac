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
#include <Printing.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <Memory.h>
#include <Scrap.h>
#include <ToolUtils.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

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
static inline short FSRead(short, long*, void*) { return -39; }
static inline short SetEOF(short, long) { return 0; }
static inline short FSClose(short) { return 0; }
static inline short FSMakeFSSpec(short vRefNum, long dirID, ConstStr255Param fileName, FSSpec* spec) {
    if (!spec) return -50;
    spec->vRefNum = vRefNum;
    spec->parID = dirID;
    if (fileName) {
        std::memcpy(spec->name, fileName, static_cast<size_t>(fileName[0]) + 1u);
    } else {
        spec->name[0] = 0;
    }
    return 0;
}
#  ifndef fsRdPerm
#    define fsRdPerm 1
#  endif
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
#include <cctype>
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
    kMenuDebug     = 134,
    kMenuWindow    = 135
};

// Normalize what the user typed into the URL bar: bare hostnames ("wikipedia.org", "localhost:8080/x")
// get https:// (http:// for localhost / LAN IPs), free text becomes a FrogFind search, and explicit
// schemes (http, https, about, view-source, data, file, javascript) pass through untouched.
static std::string normalizeTypedUrl(const std::string& raw) {
    size_t b = 0, e = raw.size();
    while (b < e && std::isspace(static_cast<unsigned char>(raw[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(raw[e - 1]))) --e;
    std::string s = raw.substr(b, e - b);
    if (s.empty()) return s;
    std::string low = s;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const char* kSchemes[] = {"http://", "https://", "about:", "view-source:", "data:", "file:",
                                     "javascript:", "blob:", "ftp://", "gopher://"};
    for (const char* sc : kSchemes) {
        if (low.rfind(sc, 0) == 0) return s;
    }
    if (low.rfind("//", 0) == 0) return "https:" + s;
    bool hasSpace = s.find(' ') != std::string::npos;
    size_t hostEnd = s.find_first_of("/?#");
    std::string host = low.substr(0, hostEnd);
    bool looksLikeHost = !hasSpace && (host.find('.') != std::string::npos || host.rfind("localhost", 0) == 0);
    if (!looksLikeHost) {
        std::string q;
        for (unsigned char c : s) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') q.push_back(static_cast<char>(c));
            else if (c == ' ') q.push_back('+');
            else { char buf[4]; std::snprintf(buf, sizeof(buf), "%%%02X", c); q += buf; }
        }
        return "http://frogfind.com/?q=" + q;
    }
    bool lan = host.rfind("localhost", 0) == 0 || host.rfind("127.", 0) == 0 || host.rfind("192.168.", 0) == 0 ||
               host.rfind("10.", 0) == 0;
    return (lan ? "http://" : "https://") + s;
}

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
    MenuHandle window = nullptr;
};

static ClassicMenus setupClassicMenus() {
    Str255 tFile, tEdit, tView, tGo, tBook, tHist, tDebug, tWindow;
    copyStrToPStr("File",      tFile);
    copyStrToPStr("Edit",      tEdit);
    copyStrToPStr("View",      tView);
    copyStrToPStr("Window",    tWindow);
    copyStrToPStr("Go",        tGo);
    copyStrToPStr("Bookmarks", tBook);
    copyStrToPStr("History",   tHist);
    copyStrToPStr("Debug",     tDebug);

    MenuHandle mFile = NewMenu(kMenuFile, tFile);
    addMenuStr(mFile, "New Tab/T;Duplicate Tab/D;Reopen Closed Tab;Close Tab/W;Next Tab/];Prev Tab/[;(-;Open Location.../O;Save Page As HTML.../S;Export Bookmarks HTML...;Print Page.../P;Reload/R;(-;Quit/Q");
    InsertMenu(mFile, 0);

    MenuHandle mEdit = NewMenu(kMenuEdit, tEdit);
    addMenuStr(mEdit, "Cut/X;Copy/C;Paste/V;Select All/A;(-;Find.../F;Find Next/G;Find Previous;(-;Copy Page URL");
    InsertMenu(mEdit, 0);

    MenuHandle mView = NewMenu(kMenuView, tView);
    addMenuStr(mView, "Zoom In/=;Zoom Out/-;Actual Size/0;(-;Reader Mode;View Page Source/U;Page Info/I;(-;Prefer Dark Mode;Reload Fresh/E;Load Images;Show Status Bar");
    InsertMenu(mView, 0);

    MenuHandle mGo = NewMenu(kMenuGo, tGo);
    addMenuStr(mGo, "Back;Forward;Home/H;Set Home Page to Current;(-;About MacWeb;Cookies & Storage...");
    InsertMenu(mGo, 0);

    MenuHandle mBook = NewMenu(kMenuBookmarks, tBook);
    addMenuStr(mBook, "Add Bookmark.../D;(-;Macintosh Repository;Wikipedia (Macintosh);Hacker News;Google Search;QuickJS Demo");
    InsertMenu(mBook, 0);

    MenuHandle mHistory = NewMenu(kMenuHistory, tHist);
    addMenuStr(mHistory, "Clear History;(-");
    InsertMenu(mHistory, 0);

    MenuHandle mDebug = NewMenu(kMenuDebug, tDebug);
    addMenuStr(mDebug, "DevTools Console (about:console)/K;Toggle JavaScript;Clear Console;Save Preferences;(-;UA: Classic Mac PPC;UA: Classic Mac 68k");
    InsertMenu(mDebug, 0);

    MenuHandle mWindow = NewMenu(kMenuWindow, tWindow);
    addMenuStr(mWindow, "Zoom Window/M;Standard Size");
    InsertMenu(mWindow, 0);

    DrawMenuBar();
    return {mBook, mHistory, mWindow};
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

struct MacWebPrefs {
    std::string homeUrl = "about:home";
    bool jsEnabled = true;
    std::string uaTag = "PPC";
    float zoomLevel = 1.0f;
    bool darkMode = false;  // View -> Prefer Dark Mode (prefers-color-scheme: dark / light-dark())
    bool loadImages = true; // View -> Load Images (off = Text-Only mode)
    std::vector<std::pair<std::string, std::string>> savedBookmarks; // (title, url)
};

static bool openLocationModalDialog(const std::string& initialUrl, std::string& outUrl) {
    short sw = static_cast<short>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    short sh = static_cast<short>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    const short dw = 380;
    const short dh = 112;
    short dl = static_cast<short>(std::max<int>(16, (sw - dw) / 2));
    short dt = static_cast<short>(std::max<int>(40, (sh - dh) / 3));
    Rect dBounds = {dt, dl, static_cast<short>(dt + dh), static_cast<short>(dl + dw)};
    Str255 dTitle;
    copyStrToPStr("Open Location", dTitle);
    short procId = documentProc;
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
    procId = dBoxProc;
#endif
    WindowPtr dlg = NewCWindow(nullptr, &dBounds, dTitle, true, procId,
                               reinterpret_cast<WindowPtr>(-1L), false, 0);
    if (!dlg) return false;

    GrafPtr savedPort = nullptr;
    GetPort(&savedPort);
    SetPort(dlg);

    Rect rField = {42, 16, 58, static_cast<short>(dw - 16)};
    Rect rFieldFrame = {40, 14, 60, static_cast<short>(dw - 14)};
    TEHandle te = TENew(&rField, &rField);
    if (te && !initialUrl.empty()) {
        TESetText(initialUrl.data(), static_cast<long>(initialUrl.size()), te);
        TESetSelect(0, (*te)->teLength, te);
    }
    if (te) TEActivate(te);

    Rect rCancel = {76, static_cast<short>(dw - 170), 96, static_cast<short>(dw - 96)};
    Rect rOpen   = {76, static_cast<short>(dw - 84),  96, static_cast<short>(dw - 14)};
    Str255 tCancel, tOpen;
    copyStrToPStr("Cancel", tCancel);
    copyStrToPStr("Open", tOpen);
    ControlHandle cCancel = NewControl(dlg, &rCancel, tCancel, true, 0, 0, 1, pushButProc, 0);
    ControlHandle cOpen   = NewControl(dlg, &rOpen,   tOpen,   true, 0, 0, 1, pushButProc, 0);

    auto drawDlg = [&]() {
        SetPort(dlg);
        Rect full = dlg->portRect;
        EraseRect(&full);
        Str255 prompt;
        copyStrToPStr("Enter URL to open:", prompt);
        MoveTo(16, 26);
        DrawString(prompt);
        FrameRect(&rFieldFrame);
        if (te) TEUpdate(&rField, te);
        DrawControls(dlg);
        // Classic Mac OS default button ring around Open
        Rect ring = {static_cast<short>(rOpen.top - 3), static_cast<short>(rOpen.left - 3),
                     static_cast<short>(rOpen.bottom + 3), static_cast<short>(rOpen.right + 3)};
        FrameRect(&ring);
    };
    drawDlg();

    bool accepted = false;
    bool done = false;
    EventRecord dev;
    while (!done) {
        if (WaitNextEvent(everyEvent, &dev, 2, nullptr)) {
            if (dev.what == updateEvt) {
                WindowPtr uw = reinterpret_cast<WindowPtr>(dev.message);
                BeginUpdate(uw);
                if (uw == dlg) drawDlg();
                EndUpdate(uw);
            } else if (dev.what == mouseDown) {
                WindowPtr hitW = nullptr;
                short part = FindWindow(dev.where, &hitW);
                if (hitW == dlg && part == inContent) {
                    Point local = dev.where;
                    SetPort(dlg);
                    GlobalToLocal(&local);
                    ControlHandle hitC = nullptr;
                    if (FindControl(local, dlg, &hitC)) {
                        if (TrackControl(hitC, local, nullptr)) {
                            if (hitC == cOpen) { accepted = true; done = true; }
                            else if (hitC == cCancel) { accepted = false; done = true; }
                        }
                    } else if (te && PtInRect(local, &rFieldFrame)) {
                        TEClick(local, (dev.modifiers & shiftKey) != 0, te);
                    }
                }
            } else if (dev.what == keyDown || dev.what == autoKey) {
                char ch = static_cast<char>(dev.message & charCodeMask);
                if (ch == '\r' || ch == '\n' || ch == 3) {
                    accepted = true;
                    done = true;
                } else if (ch == 27 || ((dev.modifiers & cmdKey) != 0 && ch == '.')) {
                    accepted = false;
                    done = true;
                } else if (te) {
                    SetPort(dlg);
                    TEKey(ch, te);
                    EraseRect(&rField);
                    TEUpdate(&rField, te);
                }
            }
        }
    }

    if (accepted && te) {
        Handle ch = TEGetText(te);
        short len = (*te)->teLength;
        if (ch && *ch && len > 0) outUrl.assign(*ch, static_cast<size_t>(len));
        else outUrl.clear();
    }
    if (te) TEDispose(te);
    DisposeWindow(dlg);
    if (savedPort) SetPort(savedPort);
    return accepted;
}

static void applyUserAgentByTag(const std::string& uaTag) {
    if (uaTag == "68k") {
        mac::HttpClient::setUserAgent("MacWeb/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS");
    } else {
        mac::HttpClient::setUserAgent("MacWeb/7.5.5 (Macintosh; PPC; Mac OS 7.5.5) litehtml+QuickJS");
    }
}

static bool loadClassicPrefs(MacWebPrefs& prefs) {
    Str255 prefName;
    copyStrToPStr("MacWeb Preferences", prefName);
    FSSpec spec{};
    FSMakeFSSpec(0, 0, prefName, &spec);
    short refNum = 0;
    if (FSpOpenDF(&spec, fsRdPerm, &refNum) != 0) return false;
    char buf[4096];
    long count = static_cast<long>(sizeof(buf) - 1);
    short err = FSRead(refNum, &count, buf);
    FSClose(refNum);
    if ((err != 0 && err != -39 /* eofErr */) || count <= 0) return false;
    buf[count] = '\0';
    std::string data(buf, static_cast<size_t>(count));
    size_t pos = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        if (nl == std::string::npos) nl = data.size();
        std::string line = data.substr(pos, nl - pos);
        pos = nl + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "home" && !v.empty()) prefs.homeUrl = v;
        else if (k == "js") prefs.jsEnabled = (v != "0" && v != "false");
        else if (k == "ua" && (v == "PPC" || v == "68k")) prefs.uaTag = v;
        else if (k == "dark") prefs.darkMode = (v == "1" || v == "true");
        else if (k == "images") prefs.loadImages = !(v == "0" || v == "false");
        else if (k == "zoom") {
            float z = static_cast<float>(std::atof(v.c_str()));
            if (z >= 0.5f && z <= 2.0f) prefs.zoomLevel = z;
        } else if (k == "bookmark" && !v.empty()) {
            size_t tab = v.find('\t');
            std::string bTitle = (tab != std::string::npos) ? v.substr(0, tab) : v;
            std::string bUrl = (tab != std::string::npos) ? v.substr(tab + 1) : v;
            if (!bUrl.empty() && prefs.savedBookmarks.size() < 32) {
                prefs.savedBookmarks.push_back({bTitle.empty() ? bUrl : bTitle, bUrl});
            }
        }
    }
    return true;
}

static std::string stripPrefDelims(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == '\t' || ch == '\r' || ch == '\n') out.push_back(' ');
        else out.push_back(ch);
    }
    return out;
}

static void saveClassicPrefs(const MacWebPrefs& prefs) {
    Str255 prefName;
    copyStrToPStr("MacWeb Preferences", prefName);
    FSSpec spec{};
    FSMakeFSSpec(0, 0, prefName, &spec);
    FSpCreate(&spec, 0x4D574542UL /* 'MWEB' */, 0x50524546UL /* 'PREF' */, 0);
    short refNum = 0;
    if (FSpOpenDF(&spec, fsWrPerm, &refNum) == 0) {
        char zbuf[24];
        std::snprintf(zbuf, sizeof(zbuf), "%.2f", static_cast<double>(prefs.zoomLevel));
        std::string body = "home=" + stripPrefDelims(prefs.homeUrl) + "\n"
                         + "js=" + (prefs.jsEnabled ? "1" : "0") + "\n"
                         + "ua=" + prefs.uaTag + "\n"
                         + "zoom=" + zbuf + "\n"
                         + "dark=" + (prefs.darkMode ? "1" : "0") + "\n"
                         + "images=" + (prefs.loadImages ? "1" : "0") + "\n";
        for (const auto& bm : prefs.savedBookmarks) {
            body += "bookmark=" + stripPrefDelims(bm.first) + "\t" + stripPrefDelims(bm.second) + "\n";
        }
        SetEOF(refNum, 0);
        long count = static_cast<long>(body.size());
        FSWrite(refNum, &count, body.data());
        FSClose(refNum);
    }
}

struct BrowserTab {
    std::string url = "about:home";
    std::string title = "Home";
    int scrollY = 0;
    float zoom = 1.0f;
    std::string customHtml;
};

// Standard File "Save" dialog + write a TEXT file (creator 'MWEB')
static bool saveTextViaStandardPutFile(const std::string& promptText, const std::string& suggestedName,
                                       const std::string& content) {
    if (content.empty()) return false;
    Str255 prompt, defName;
    copyStrToPStr(promptText, prompt);
    copyStrToPStr(suggestedName, defName);
    StandardFileReply reply{};
    StandardPutFile(prompt, defName, &reply);
    if (!reply.sfGood) return false;
    FSpCreate(&reply.sfFile, 0x4D574542UL /* 'MWEB' */, 0x54455854UL /* 'TEXT' */, reply.sfScript);
    short refNum = 0;
    if (FSpOpenDF(&reply.sfFile, fsWrPerm, &refNum) != 0) return false;
    long count = static_cast<long>(content.size());
    FSWrite(refNum, &count, content.data());
    FSClose(refNum);
    return true;
}

static bool openFindModalDialog(const std::string& initialQuery, std::string& outQuery, bool& matchCase) {
    short sw = static_cast<short>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    short sh = static_cast<short>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    const short dw = 380;
    const short dh = 128;
    short dl = static_cast<short>(std::max<int>(16, (sw - dw) / 2));
    short dt = static_cast<short>(std::max<int>(40, (sh - dh) / 3));
    Rect dBounds = {dt, dl, static_cast<short>(dt + dh), static_cast<short>(dl + dw)};
    Str255 dTitle;
    copyStrToPStr("Find", dTitle);
    short procId = documentProc;
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
    procId = dBoxProc;
#endif
    WindowPtr dlg = NewCWindow(nullptr, &dBounds, dTitle, true, procId,
                               reinterpret_cast<WindowPtr>(-1L), false, 0);
    if (!dlg) return false;

    GrafPtr savedPort = nullptr;
    GetPort(&savedPort);
    SetPort(dlg);

    Rect rField = {38, 16, 54, static_cast<short>(dw - 16)};
    Rect rFieldFrame = {36, 14, 56, static_cast<short>(dw - 14)};
    TEHandle te = TENew(&rField, &rField);
    if (te && !initialQuery.empty()) {
        TESetText(initialQuery.data(), static_cast<long>(initialQuery.size()), te);
        TESetSelect(0, (*te)->teLength, te);
    }
    if (te) TEActivate(te);

    Rect rCase   = {64, 14, 80, 140};
    Rect rCancel = {92, static_cast<short>(dw - 170), 112, static_cast<short>(dw - 96)};
    Rect rFind   = {92, static_cast<short>(dw - 84),  112, static_cast<short>(dw - 14)};
    Str255 tCase, tCancel, tFind;
    copyStrToPStr("Match Case", tCase);
    copyStrToPStr("Cancel", tCancel);
    copyStrToPStr("Find", tFind);
    ControlHandle cCase   = NewControl(dlg, &rCase,   tCase,   true, matchCase ? 1 : 0, 0, 1, checkBoxProc, 0);
    ControlHandle cCancel = NewControl(dlg, &rCancel, tCancel, true, 0, 0, 1, pushButProc, 0);
    ControlHandle cFind   = NewControl(dlg, &rFind,   tFind,   true, 0, 0, 1, pushButProc, 0);

    auto drawDlg = [&]() {
        SetPort(dlg);
        Rect full = dlg->portRect;
        EraseRect(&full);
        Str255 prompt;
        copyStrToPStr("Find text on page:", prompt);
        MoveTo(16, 24);
        DrawString(prompt);
        FrameRect(&rFieldFrame);
        if (te) TEUpdate(&rField, te);
        DrawControls(dlg);
        Rect ring = {static_cast<short>(rFind.top - 3), static_cast<short>(rFind.left - 3),
                     static_cast<short>(rFind.bottom + 3), static_cast<short>(rFind.right + 3)};
        FrameRect(&ring);
    };
    drawDlg();

    bool accepted = false;
    bool done = false;
    EventRecord dev;
    while (!done) {
        if (WaitNextEvent(everyEvent, &dev, 2, nullptr)) {
            if (dev.what == updateEvt) {
                WindowPtr uw = reinterpret_cast<WindowPtr>(dev.message);
                BeginUpdate(uw);
                if (uw == dlg) drawDlg();
                EndUpdate(uw);
            } else if (dev.what == mouseDown) {
                WindowPtr hitW = nullptr;
                short part = FindWindow(dev.where, &hitW);
                if (hitW == dlg && part == inContent) {
                    Point local = dev.where;
                    SetPort(dlg);
                    GlobalToLocal(&local);
                    ControlHandle hitC = nullptr;
                    if (FindControl(local, dlg, &hitC)) {
                        if (TrackControl(hitC, local, nullptr)) {
                            if (hitC == cCase) {
                                short nv = GetControlValue(cCase) ? 0 : 1;
                                SetControlValue(cCase, nv);
                                matchCase = (nv != 0);
                            } else if (hitC == cFind) {
                                accepted = true;
                                done = true;
                            } else if (hitC == cCancel) {
                                accepted = false;
                                done = true;
                            }
                        }
                    } else if (te && PtInRect(local, &rFieldFrame)) {
                        TEClick(local, (dev.modifiers & shiftKey) != 0, te);
                    }
                }
            } else if (dev.what == keyDown || dev.what == autoKey) {
                char ch = static_cast<char>(dev.message & charCodeMask);
                if (ch == '\r' || ch == '\n' || ch == 3) {
                    accepted = true;
                    done = true;
                } else if (ch == 27 || ((dev.modifiers & cmdKey) != 0 && ch == '.')) {
                    accepted = false;
                    done = true;
                } else if (te) {
                    SetPort(dlg);
                    TEKey(ch, te);
                    EraseRect(&rField);
                    TEUpdate(&rField, te);
                }
            }
        }
    }

    if (accepted && te) {
        Handle ch = TEGetText(te);
        short len = (*te)->teLength;
        if (ch && *ch && len > 0) outQuery.assign(*ch, static_cast<size_t>(len));
        else outQuery.clear();
    }
    if (te) TEDispose(te);
    DisposeWindow(dlg);
    if (savedPort) SetPort(savedPort);
    return accepted;
}

static bool openAddBookmarkModalDialog(const std::string& initialTitle, const std::string& initialUrl,
                                       std::string& outTitle, std::string& outUrl) {
    short sw = static_cast<short>(qd.screenBits.bounds.right - qd.screenBits.bounds.left);
    short sh = static_cast<short>(qd.screenBits.bounds.bottom - qd.screenBits.bounds.top);
    const short dw = 400;
    const short dh = 160;
    short dl = static_cast<short>(std::max<int>(16, (sw - dw) / 2));
    short dt = static_cast<short>(std::max<int>(40, (sh - dh) / 3));
    Rect dBounds = {dt, dl, static_cast<short>(dt + dh), static_cast<short>(dl + dw)};
    Str255 dTitle;
    copyStrToPStr("Add Bookmark", dTitle);
    short procId = documentProc;
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
    procId = dBoxProc;
#endif
    WindowPtr dlg = NewCWindow(nullptr, &dBounds, dTitle, true, procId,
                               reinterpret_cast<WindowPtr>(-1L), false, 0);
    if (!dlg) return false;

    GrafPtr savedPort = nullptr;
    GetPort(&savedPort);
    SetPort(dlg);

    Rect rTitleField = {34, 62, 50, static_cast<short>(dw - 16)};
    Rect rTitleFrame = {32, 60, 52, static_cast<short>(dw - 14)};
    Rect rUrlField   = {70, 62, 86, static_cast<short>(dw - 16)};
    Rect rUrlFrame   = {68, 60, 88, static_cast<short>(dw - 14)};
    TEHandle teTitle = TENew(&rTitleField, &rTitleField);
    TEHandle teUrl   = TENew(&rUrlField, &rUrlField);
    if (teTitle && !initialTitle.empty()) {
        TESetText(initialTitle.data(), static_cast<long>(initialTitle.size()), teTitle);
        TESetSelect(0, (*teTitle)->teLength, teTitle);
    }
    if (teUrl && !initialUrl.empty()) {
        TESetText(initialUrl.data(), static_cast<long>(initialUrl.size()), teUrl);
    }
    int activeField = 0; // 0 = Title, 1 = URL
    if (teTitle) TEActivate(teTitle);

    Rect rCancel = {118, static_cast<short>(dw - 170), 138, static_cast<short>(dw - 96)};
    Rect rAdd    = {118, static_cast<short>(dw - 84),  138, static_cast<short>(dw - 14)};
    Str255 tCancel, tAdd;
    copyStrToPStr("Cancel", tCancel);
    copyStrToPStr("Add", tAdd);
    ControlHandle cCancel = NewControl(dlg, &rCancel, tCancel, true, 0, 0, 1, pushButProc, 0);
    ControlHandle cAdd    = NewControl(dlg, &rAdd,    tAdd,    true, 0, 0, 1, pushButProc, 0);

    auto drawDlg = [&]() {
        SetPort(dlg);
        Rect full = dlg->portRect;
        EraseRect(&full);
        Str255 lblTitle, lblUrl;
        copyStrToPStr("Title:", lblTitle);
        copyStrToPStr("URL:", lblUrl);
        MoveTo(16, 46);
        DrawString(lblTitle);
        MoveTo(16, 82);
        DrawString(lblUrl);
        FrameRect(&rTitleFrame);
        FrameRect(&rUrlFrame);
        if (teTitle) TEUpdate(&rTitleField, teTitle);
        if (teUrl) TEUpdate(&rUrlField, teUrl);
        DrawControls(dlg);
        Rect ring = {static_cast<short>(rAdd.top - 3), static_cast<short>(rAdd.left - 3),
                     static_cast<short>(rAdd.bottom + 3), static_cast<short>(rAdd.right + 3)};
        FrameRect(&ring);
    };
    drawDlg();

    auto setFocus = [&](int idx) {
        if (idx == activeField) return;
        if (activeField == 0 && teTitle) TEDeactivate(teTitle);
        if (activeField == 1 && teUrl) TEDeactivate(teUrl);
        activeField = idx;
        if (activeField == 0 && teTitle) {
            TEActivate(teTitle);
            TESetSelect(0, (*teTitle)->teLength, teTitle);
        } else if (activeField == 1 && teUrl) {
            TEActivate(teUrl);
            TESetSelect(0, (*teUrl)->teLength, teUrl);
        }
        drawDlg();
    };

    bool accepted = false;
    bool done = false;
    EventRecord dev;
    while (!done) {
        if (WaitNextEvent(everyEvent, &dev, 2, nullptr)) {
            if (dev.what == updateEvt) {
                WindowPtr uw = reinterpret_cast<WindowPtr>(dev.message);
                BeginUpdate(uw);
                if (uw == dlg) drawDlg();
                EndUpdate(uw);
            } else if (dev.what == mouseDown) {
                WindowPtr hitW = nullptr;
                short part = FindWindow(dev.where, &hitW);
                if (hitW == dlg && part == inContent) {
                    Point local = dev.where;
                    SetPort(dlg);
                    GlobalToLocal(&local);
                    ControlHandle hitC = nullptr;
                    if (FindControl(local, dlg, &hitC)) {
                        if (TrackControl(hitC, local, nullptr)) {
                            if (hitC == cAdd) { accepted = true; done = true; }
                            else if (hitC == cCancel) { accepted = false; done = true; }
                        }
                    } else if (teTitle && PtInRect(local, &rTitleFrame)) {
                        if (activeField != 0) setFocus(0);
                        TEClick(local, (dev.modifiers & shiftKey) != 0, teTitle);
                    } else if (teUrl && PtInRect(local, &rUrlFrame)) {
                        if (activeField != 1) setFocus(1);
                        TEClick(local, (dev.modifiers & shiftKey) != 0, teUrl);
                    }
                }
            } else if (dev.what == keyDown || dev.what == autoKey) {
                char ch = static_cast<char>(dev.message & charCodeMask);
                if (ch == '\r' || ch == '\n' || ch == 3) {
                    accepted = true;
                    done = true;
                } else if (ch == 27 || ((dev.modifiers & cmdKey) != 0 && ch == '.')) {
                    accepted = false;
                    done = true;
                } else if (ch == '\t') {
                    setFocus(activeField == 0 ? 1 : 0);
                } else {
                    SetPort(dlg);
                    TEHandle curTe = (activeField == 0) ? teTitle : teUrl;
                    Rect& curR = (activeField == 0) ? rTitleField : rUrlField;
                    if (curTe) {
                        TEKey(ch, curTe);
                        EraseRect(&curR);
                        TEUpdate(&curR, curTe);
                    }
                }
            }
        }
    }

    if (accepted) {
        if (teTitle) {
            Handle ch = TEGetText(teTitle);
            short len = (*teTitle)->teLength;
            if (ch && *ch && len > 0) outTitle.assign(*ch, static_cast<size_t>(len));
            else outTitle.clear();
        }
        if (teUrl) {
            Handle ch = TEGetText(teUrl);
            short len = (*teUrl)->teLength;
            if (ch && *ch && len > 0) outUrl.assign(*ch, static_cast<size_t>(len));
            else outUrl.clear();
        }
    }
    if (teTitle) TEDispose(teTitle);
    if (teUrl) TEDispose(teUrl);
    DisposeWindow(dlg);
    if (savedPort) SetPort(savedPort);
    return accepted;
}

static void printCurrentPage(GWorldPtr pageGw, int renderW, int renderH) {
    if (!pageGw || renderW <= 0 || renderH <= 0) return;
    PrOpen();
    if (PrError() != noErr) { PrClose(); return; }
    THPrint hPrint = reinterpret_cast<THPrint>(NewHandleClear(sizeof(TPrint)));
    if (hPrint) {
        PrintDefault(hPrint);
        PrValidate(hPrint);
        if (PrStlDialog(hPrint) && PrJobDialog(hPrint)) {
            TPPrPort pPort = PrOpenDoc(hPrint, nullptr, nullptr);
            if (pPort && PrError() == noErr) {
                PrOpenPage(pPort, nullptr);
                if (PrError() == noErr) {
                    PixMapHandle pm = GetGWorldPixMap(pageGw);
                    if (pm && LockPixels(pm)) {
                        Rect srcR = {0, 0, static_cast<short>(renderH), static_cast<short>(renderW)};
                        Rect dstR = (*hPrint)->prInfo.rPage;
                        CopyBits(reinterpret_cast<BitMap*>(*pm),
                                 &reinterpret_cast<GrafPtr>(pPort)->portBits,
                                 &srcR, &dstR, srcCopy, nullptr);
                        UnlockPixels(pm);
                    }
                    PrClosePage(pPort);
                }
                PrCloseDoc(pPort);
            }
        }
        DisposeHandle(reinterpret_cast<Handle>(hPrint));
    }
    PrClose();
}

static void savePageHtmlViaStandardPutFile(const mac::WebEngine& web) {
    std::string suggested = sanitizeMenuLabel(web.pageTitle());
    if (suggested.size() > 24) suggested.resize(24);
    suggested += ".html";
    saveTextViaStandardPutFile("Save Page As HTML:", suggested, web.pageHtml());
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
    MenuHandle mWindow    = menus.window;

    // Offscreen MacWeb rendering engine (Hi-Res 1024x684 backing store for smooth resizing)
    mac::Memory emuMem;
    mac::QuickDraw emuQd(emuMem);
    emuQd.setColorMode(true);
    emuQd.setHiResMode(true);

    MacWebPrefs prefs;
    loadClassicPrefs(prefs);
    applyUserAgentByTag(prefs.uaTag);

    mac::WebEngine web(emuQd);
    web.setJsEnabled(prefs.jsEnabled);
    web.setPrefersDarkMode(prefs.darkMode);
    web.setLoadImages(prefs.loadImages);
    web.navigate(prefs.homeUrl, true);

    short winW = 720;
    short winH = 520;
    Rect winBounds = {46, 36, static_cast<short>(46 + winH), static_cast<short>(36 + winW)};
    Str255 title;
    copyStrToPStr(web.buildInfo().bannerLine(), title);

    WindowPtr win = NewCWindow(nullptr, &winBounds, title, true,
                               documentProc, reinterpret_cast<WindowPtr>(-1L), true, 0);
    if (!win) return 1;
    SetPort(win);

    // Real Mac OS 1996 Navigator 3.0 toolbar: sculpted 16x16 QuickDraw pixel-art icon+label buttons + Go Control
    Rect rGo = {47, static_cast<short>(winW - 56), 65, static_cast<short>(winW - 8)};
    Str255 sGo;
    copyStrToPStr("Go", sGo);
    ControlHandle cGo = NewControl(win, &rGo, sGo, true, 0, 0, 1, pushButProc, 7);

    struct NavIconBtn {
        Rect r;
        int kind;
        const char* label;
    };
    auto navBtnAt = [&](int idx) -> NavIconBtn {
        static const char* kLabels[7] = {"Back", "Fwd", "Home", "Reload", "Img", "Find", "Stop"};
        short bw = 50;
        short gap = 2;
        short left = static_cast<short>(8 + idx * (bw + gap));
        return {{3, left, 41, static_cast<short>(left + bw)}, idx, kLabels[idx]};
    };
    auto devPillRect = [&]() -> Rect {
        return {11, static_cast<short>(winW - 92), 33, static_cast<short>(winW - 50)};
    };

    Rect rUrl = {49, 42, 63, static_cast<short>(winW - 64)};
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
    std::vector<std::string> bookmarkTitles = {
        "Macintosh Repository", "Wikipedia (Macintosh)", "Hacker News", "Google Search", "QuickJS Demo"
    };
    auto appendBookmarkEntry = [&](const std::string& rawTitle, const std::string& rawUrl, bool persist) {
        if (rawUrl.empty()) return;
        for (const auto& existing : bookmarkUrls) {
            if (existing == rawUrl) return;
        }
        if (bookmarkUrls.size() >= 32) return;
        std::string titleStr = rawTitle.empty() ? rawUrl : rawTitle;
        bookmarkUrls.push_back(rawUrl);
        bookmarkTitles.push_back(titleStr);
        if (mBookmarks) {
            std::string label = (titleStr != rawUrl) ? (titleStr + " - " + rawUrl) : rawUrl;
            Str255 ps;
            copyStrToPStr(sanitizeMenuLabel(label), ps);
            AppendMenu(mBookmarks, ps);
        }
        if (persist) {
            prefs.savedBookmarks.push_back({titleStr, rawUrl});
            saveClassicPrefs(prefs);
        }
    };
    for (const auto& bm : prefs.savedBookmarks) {
        appendBookmarkEntry(bm.first, bm.second, false);
    }
    auto addCurrentBookmark = [&]() {
        const std::string& cur = web.currentUrl();
        std::string initTitle = web.pageTitle().empty() ? cur : web.pageTitle();
        std::string chosenTitle, chosenUrl;
        web.blurFocusedInput();
        TEDeactivate(teFind);
        findActive = false;
        TEDeactivate(teUrl);
        urlActive = false;
        if (openAddBookmarkModalDialog(initTitle, cur, chosenTitle, chosenUrl)) {
            std::string finalUrl = normalizeTypedUrl(chosenUrl);
            if (!finalUrl.empty()) {
                appendBookmarkEntry(chosenTitle.empty() ? finalUrl : chosenTitle, finalUrl, true);
            }
        }
    };

    // File -> Export Bookmarks HTML... (Netscape bookmark format, importable by any browser)
    auto exportBookmarks = [&]() {
        std::vector<std::pair<std::string, std::string>> list;
        for (size_t i = 0; i < bookmarkUrls.size(); ++i) {
            list.push_back({i < bookmarkTitles.size() ? bookmarkTitles[i] : bookmarkUrls[i], bookmarkUrls[i]});
        }
        saveTextViaStandardPutFile("Export Bookmarks As:", "MacWeb Bookmarks.html", mac::WebEngine::buildBookmarksHtml(list));
    };
    // View -> Load Images (Cmd+Shift+I): Text-Only mode skips remote image downloads (big win on 68k/PPC)
    auto toggleLoadImages = [&]() {
        web.setLoadImages(!web.loadImages());
        prefs.loadImages = web.loadImages();
        saveClassicPrefs(prefs);
    };

    std::string uaShortTag = prefs.uaTag;
    int loadAnimPhase = 0;
    uint32_t lastNavSeq = web.navigationSeq();
    int throbberHoldTicks = 0;
    float zoomLevel = prefs.zoomLevel;
    int zoomStatusFlash = 0;
    int historyStatusFlash = 0;
    bool showStatusBar = true; // View -> Show Status Bar

    std::vector<BrowserTab> tabs;
    tabs.push_back({web.currentUrl(), web.pageTitle().empty() ? "Home" : web.pageTitle(), 0, zoomLevel, {}});
    int activeTab = 0;

    std::vector<std::string> visitedHistory;
    auto recordHistory = [&]() {
        const std::string& cur = web.currentUrl();
        if (cur.empty()) return;
        if (!visitedHistory.empty() && visitedHistory.back() == cur) return;
        if (visitedHistory.size() >= 16) {
            visitedHistory.erase(visitedHistory.begin());
            if (mHistory) DeleteMenuItem(mHistory, 3);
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
    auto clearVisitedHistory = [&]() {
        if (mHistory) {
            for (size_t i = 0; i < visitedHistory.size(); ++i) {
                DeleteMenuItem(mHistory, 3);
            }
        }
        visitedHistory.clear();
        web.clearHistory();
        historyStatusFlash = 3;
    };
    recordHistory();

    const short tabBarTop = 70;
    const short tabBarH = 22;
    const short basePageTop = static_cast<short>(tabBarTop + tabBarH);
    const short findBarH = 24;
    const short statusH = 18;
    short pageTop = basePageTop;
    short pageH = static_cast<short>(winH - pageTop - (showStatusBar ? statusH : 0));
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
        pageH = static_cast<short>(std::max<int>(80, winH - pageTop - (showStatusBar ? statusH : 0)));
        pageDst = {pageTop, 0, static_cast<short>(pageTop + pageH), winW};
        MoveControl(cGo, static_cast<short>(winW - 56), 47);
        SizeControl(cGo, 48, 18);
        rUrl = {49, 42, 63, static_cast<short>(winW - 64)};
        (*teUrl)->destRect = rUrl;
        (*teUrl)->viewRect = rUrl;
        short findTop = static_cast<short>(basePageTop + 3);
        short findRight = static_cast<short>(std::clamp<int>(winW - 180, 140, 280));
        rFind = {static_cast<short>(findTop + 2), 42, static_cast<short>(findTop + 16), findRight};
        (*teFind)->destRect = rFind;
        (*teFind)->viewRect = rFind;
        rFindPrev  = {findTop, static_cast<short>(findRight + 6), static_cast<short>(findTop + 18), static_cast<short>(findRight + 30)};
        rFindNext  = {findTop, static_cast<short>(findRight + 34), static_cast<short>(findTop + 18), static_cast<short>(findRight + 58)};
        rFindClose = {findTop, static_cast<short>(winW - 28), static_cast<short>(findTop + 18), static_cast<short>(winW - 8)};
        recreateGWorld();
        InvalRect(&win->portRect);
    };

    auto applyWindowSize = [&](short newW, short newH) {
        winW = static_cast<short>(std::clamp<int>(newW, 380, emuQd.screenWidth()));
        winH = static_cast<short>(std::clamp<int>(newH, 240, emuQd.screenHeight()));
        SizeWindow(win, winW, winH, true);
        updateLayout();
    };

    bool windowZoomed = false;
    short unzoomedW = winW;
    short unzoomedH = winH;

    int windowTabMenuItems = 0;
    auto rebuildWindowMenu = [&]() {
        if (!mWindow) return;
        for (int i = 0; i < windowTabMenuItems; ++i) {
            DeleteMenuItem(mWindow, 3);
        }
        windowTabMenuItems = 0;
        if (tabs.empty()) return;
        Str255 sep;
        copyStrToPStr("(-", sep);
        AppendMenu(mWindow, sep);
        ++windowTabMenuItems;
        for (size_t i = 0; i < tabs.size(); ++i) {
            std::string prefix = (static_cast<int>(i) == activeTab) ? "* " : "  ";
            std::string label = prefix + std::to_string(i + 1) + ". " + tabs[i].title;
            Str255 ps;
            copyStrToPStr(sanitizeMenuLabel(label), ps);
            AppendMenu(mWindow, ps);
            ++windowTabMenuItems;
        }
    };

    auto syncCurrentTabMeta = [&]() {
        if (activeTab >= 0 && activeTab < static_cast<int>(tabs.size())) {
            tabs[static_cast<size_t>(activeTab)].url = web.currentUrl();
            std::string t = web.pageTitle();
            if (t.empty()) t = web.currentUrl();
            tabs[static_cast<size_t>(activeTab)].title = t;
            tabs[static_cast<size_t>(activeTab)].scrollY = web.scrollY();
            tabs[static_cast<size_t>(activeTab)].zoom = zoomLevel;
        }
        rebuildWindowMenu();
    };
    rebuildWindowMenu();

    auto syncUrlBar = [&]() {
        const std::string& u = web.currentUrl();
        TESetText(u.data(), static_cast<long>(u.size()), teUrl);
        syncCurrentTabMeta();
        recordHistory();
        InvalRect(&rUrl);
    };

    auto switchToTab = [&](int idx) {
        if (tabs.empty()) return;
        idx = std::clamp(idx, 0, static_cast<int>(tabs.size()) - 1);
        if (idx == activeTab) return;
        syncCurrentTabMeta();
        activeTab = idx;
        const BrowserTab& dst = tabs[static_cast<size_t>(activeTab)];
        zoomLevel = dst.zoom;
        if (!dst.customHtml.empty()) {
            web.loadHtml(dst.url, dst.customHtml, false);
        } else {
            web.navigate(dst.url, false);
        }
        web.scrollTo(dst.scrollY);
        syncUrlBar();
    };

    auto openNewTab = [&](const std::string& url) {
        if (tabs.size() >= 8) return;
        syncCurrentTabMeta();
        tabs.push_back({url, "New Tab", 0, prefs.zoomLevel, {}});
        activeTab = static_cast<int>(tabs.size()) - 1;
        zoomLevel = prefs.zoomLevel;
        web.navigate(url, true);
        syncUrlBar();
    };

    auto openNewTabWithHtml = [&](const std::string& url, const std::string& tabTitle, const std::string& html) {
        syncCurrentTabMeta();
        if (tabs.size() < 8) {
            tabs.push_back({url, tabTitle, 0, prefs.zoomLevel, html});
            activeTab = static_cast<int>(tabs.size()) - 1;
        } else {
            tabs[static_cast<size_t>(activeTab)] = {url, tabTitle, 0, prefs.zoomLevel, html};
        }
        zoomLevel = prefs.zoomLevel;
        web.loadHtml(url, html, false);
        syncUrlBar();
    };

    std::vector<BrowserTab> closedTabs;

    auto closeTabAt = [&](int idx) {
        if (tabs.empty() || idx < 0 || idx >= static_cast<int>(tabs.size())) return;
        syncCurrentTabMeta();
        if (closedTabs.size() >= 16) closedTabs.erase(closedTabs.begin());
        closedTabs.push_back(tabs[static_cast<size_t>(idx)]);
        if (tabs.size() == 1) {
            tabs[0] = {prefs.homeUrl, "Home", 0, prefs.zoomLevel, {}};
            zoomLevel = prefs.zoomLevel;
            web.navigate(prefs.homeUrl, true);
            syncUrlBar();
            return;
        }
        tabs.erase(tabs.begin() + idx);
        if (activeTab >= static_cast<int>(tabs.size())) activeTab = static_cast<int>(tabs.size()) - 1;
        else if (idx < activeTab) --activeTab;
        const BrowserTab& dst = tabs[static_cast<size_t>(activeTab)];
        zoomLevel = dst.zoom;
        if (!dst.customHtml.empty()) {
            web.loadHtml(dst.url, dst.customHtml, false);
        } else {
            web.navigate(dst.url, false);
        }
        web.scrollTo(dst.scrollY);
        syncUrlBar();
    };

    auto reopenClosedTab = [&]() {
        if (closedTabs.empty() || tabs.size() >= 8) return;
        syncCurrentTabMeta();
        BrowserTab t = std::move(closedTabs.back());
        closedTabs.pop_back();
        tabs.push_back(t);
        activeTab = static_cast<int>(tabs.size()) - 1;
        zoomLevel = t.zoom;
        if (!t.customHtml.empty()) {
            web.loadHtml(t.url, t.customHtml, false);
        } else {
            web.navigate(t.url, true);
        }
        web.scrollTo(t.scrollY);
        syncUrlBar();
    };

    auto tabWidthPx = [&]() -> short {
        int n = std::max(1, static_cast<int>(tabs.size()));
        int avail = std::max(120, static_cast<int>(winW) - 34);
        return static_cast<short>(std::clamp(avail / n, 72, 160));
    };

    auto tabRectAt = [&](int idx) -> Rect {
        short tw = tabWidthPx();
        short left = static_cast<short>(4 + idx * (tw + 2));
        return {static_cast<short>(tabBarTop + 2), left,
                static_cast<short>(tabBarTop + tabBarH), static_cast<short>(left + tw)};
    };

    auto newTabBtnRect = [&]() -> Rect {
        short tw = tabWidthPx();
        short left = static_cast<short>(4 + static_cast<int>(tabs.size()) * (tw + 2) + 2);
        return {static_cast<short>(tabBarTop + 3), left,
                static_cast<short>(tabBarTop + tabBarH - 2), static_cast<short>(left + 20)};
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
                openNewTab(prefs.homeUrl);
            } else if (item == 2) {
                if (tabs.size() < 8) openNewTab(web.currentUrl());
            } else if (item == 3) {
                reopenClosedTab();
            } else if (item == 4) {
                closeTabAt(activeTab);
            } else if (item == 5) {
                if (tabs.size() > 1) switchToTab((activeTab + 1) % static_cast<int>(tabs.size()));
            } else if (item == 6) {
                if (tabs.size() > 1) switchToTab((activeTab - 1 + static_cast<int>(tabs.size())) % static_cast<int>(tabs.size()));
            } else if (item == 8) {
                web.blurFocusedInput();
                TEDeactivate(teFind);
                findActive = false;
                TEDeactivate(teUrl);
                urlActive = false;
                std::string targetUrl;
                if (openLocationModalDialog(web.currentUrl(), targetUrl) && !targetUrl.empty()) {
                    if (targetUrl.find("://") == std::string::npos && targetUrl.rfind("about:", 0) != 0) {
                        targetUrl = "https://" + targetUrl;
                    }
                    web.navigate(targetUrl, true);
                    syncUrlBar();
                    recordHistory();
                }
                needRedraw = true;
            } else if (item == 9) {
                savePageHtmlViaStandardPutFile(web);
            } else if (item == 10) {
                exportBookmarks();
            } else if (item == 11) {
                printCurrentPage(pageGw, std::max(1, static_cast<int>(pageDst.right - pageDst.left)),
                                 std::max(1, static_cast<int>(pageDst.bottom - pageDst.top)));
            } else if (item == 12) {
                web.reload();
            } else if (item == 14) {
                running = false;
            }
        } else if (menuId == kMenuView) {
            if (item == 1) {
                zoomLevel = std::min(2.0f, zoomLevel + 0.15f);
                prefs.zoomLevel = zoomLevel;
                zoomStatusFlash = 3;
                saveClassicPrefs(prefs);
            } else if (item == 2) {
                zoomLevel = std::max(0.5f, zoomLevel - 0.15f);
                prefs.zoomLevel = zoomLevel;
                zoomStatusFlash = 3;
                saveClassicPrefs(prefs);
            } else if (item == 3) {
                zoomLevel = 1.0f;
                prefs.zoomLevel = zoomLevel;
                zoomStatusFlash = 3;
                saveClassicPrefs(prefs);
            } else if (item == 5) {
                web.toggleReaderMode();
                syncCurrentTabMeta();
            } else if (item == 6) {
                std::string vsUrl = "view-source:" + web.currentUrl();
                openNewTabWithHtml(vsUrl, "Source", web.buildViewSourceHtml());
            } else if (item == 7) {
                openNewTabWithHtml("about:page-info", "Page Info", web.buildPageInfoHtml());
            } else if (item == 9) {
                // Prefer Dark Mode: re-evaluates @media (prefers-color-scheme), light-dark() & matchMedia listeners
                web.setPrefersDarkMode(!web.prefersDarkMode());
                prefs.darkMode = web.prefersDarkMode();
                saveClassicPrefs(prefs);
            } else if (item == 10) {
                // Reload Fresh: drop cached responses so every resource is refetched from the network
                mac::HttpClient::clearCache();
                web.reload();
            } else if (item == 11) {
                toggleLoadImages();
            } else if (item == 12) {
                showStatusBar = !showStatusBar;
                updateLayout();
                recreateGWorld();
            }
        } else if (menuId == kMenuEdit) {
            if (item == 6) {
                std::string q;
                bool matchCase = false;
                if (openFindModalDialog(getFindText(), q, matchCase) && !q.empty()) {
                    if (teFind) TESetText(q.data(), static_cast<long>(q.size()), teFind);
                    web.findInPage(q);
                    needRedraw = true;
                }
            } else if (item == 7) {
                if (web.findMatchCount() > 0) web.findNext();
                else openFindBar();
            } else if (item == 8) {
                if (web.findMatchCount() > 0) web.findPrev();
                else openFindBar();
            } else if (item == 10) {
                const std::string& curUrl = web.currentUrl();
                if (!curUrl.empty()) {
                    ZeroScrap();
                    PutScrap(static_cast<long>(curUrl.size()), 0x54455854UL, curUrl.data());
                }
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
            else if (item == 3) { web.navigate(prefs.homeUrl, true); syncUrlBar(); }
            else if (item == 4) { prefs.homeUrl = web.currentUrl(); saveClassicPrefs(prefs); }
            else if (item == 6) { web.navigate("about:version", true); syncUrlBar(); }
            else if (item == 7) {
                // Cookies & Storage inspector for the current page's origin, opened in a new tab
                openNewTabWithHtml("about:storage", "Storage", web.buildStorageInspectorHtml());
            }
        } else if (menuId == kMenuBookmarks) {
            if (item == 1) {
                addCurrentBookmark();
                needRedraw = true;
            } else if (item >= 3) {
                size_t bIdx = static_cast<size_t>(item - 3);
                if (bIdx < bookmarkUrls.size()) {
                    web.navigate(bookmarkUrls[bIdx], true);
                    syncUrlBar();
                }
            }
        } else if (menuId == kMenuHistory) {
            if (item == 1) {
                clearVisitedHistory();
            } else if (item >= 3) {
                size_t hIdx = static_cast<size_t>(item - 3);
                if (hIdx < visitedHistory.size()) {
                    web.navigate(visitedHistory[hIdx], true);
                    syncUrlBar();
                }
            }
        } else if (menuId == kMenuDebug) {
            if (item == 1) {
                web.navigate("about:console", true);
                syncUrlBar();
            } else if (item == 2) {
                web.setJsEnabled(!web.jsEnabled());
                prefs.jsEnabled = web.jsEnabled();
                saveClassicPrefs(prefs);
                web.reload();
            } else if (item == 3) {
                web.clearConsole();
                if (web.currentUrl() == "about:console") web.reload();
            } else if (item == 4) {
                prefs.zoomLevel = zoomLevel;
                prefs.jsEnabled = web.jsEnabled();
                prefs.uaTag = uaShortTag;
                saveClassicPrefs(prefs);
            } else if (item == 6) {
                uaShortTag = "PPC";
                prefs.uaTag = uaShortTag;
                applyUserAgentByTag(uaShortTag);
                saveClassicPrefs(prefs);
                web.reload();
            } else if (item == 7) {
                uaShortTag = "68k";
                prefs.uaTag = uaShortTag;
                applyUserAgentByTag(uaShortTag);
                saveClassicPrefs(prefs);
                web.reload();
            }
        } else if (menuId == kMenuWindow) {
            if (item == 1) {
                // Zoom Window: toggle between the user size and the largest size fitting the screen
                if (!windowZoomed) {
                    unzoomedW = winW;
                    unzoomedH = winH;
                    applyWindowSize(static_cast<short>(emuQd.screenWidth() - 8), static_cast<short>(emuQd.screenHeight() - 44));
                    windowZoomed = true;
                } else {
                    applyWindowSize(unzoomedW, unzoomedH);
                    windowZoomed = false;
                }
            } else if (item == 2) {
                applyWindowSize(720, 520);
                windowZoomed = false;
            } else if (item >= 4) {
                int tabIdx = static_cast<int>(item) - 4;
                if (tabIdx >= 0 && tabIdx < static_cast<int>(tabs.size())) {
                    switchToTab(tabIdx);
                }
            }
        }
        HiliteMenu(0);
        needRedraw = true;
    };

    auto paintAll = [&]() {
        SetPort(win);
        Rect full = win->portRect;
        EraseRect(&full);

        // Sculpted 1996 Navigator-style platinum bevel toolbar backdrop (16-bit Mac OS RGBColor 0..65535!)
        auto macRgb = [](unsigned r, unsigned g, unsigned b) -> ::RGBColor {
            ::RGBColor c{static_cast<unsigned short>(r * 257u),
                         static_cast<unsigned short>(g * 257u),
                         static_cast<unsigned short>(b * 257u)};
            return c;
        };
        Rect tbRect = {0, 0, tabBarTop, winW};
        ::RGBColor plat = macRgb(208, 208, 208);
        ::RGBColor hi   = macRgb(248, 248, 250);
        ::RGBColor lo   = macRgb(112, 112, 120);
        ::RGBColor black = macRgb(0, 0, 0);
        RGBForeColor(&plat);
        PaintRect(&tbRect);
        RGBForeColor(&hi);
        MoveTo(0, 0); LineTo(winW, 0);
        MoveTo(0, 44); LineTo(winW, 44);
        RGBForeColor(&lo);
        MoveTo(0, 43); LineTo(winW, 43);
        MoveTo(0, static_cast<short>(tabBarTop - 1)); LineTo(winW, static_cast<short>(tabBarTop - 1));
        RGBForeColor(&black);

        auto drawBevel = [&](const Rect& br, bool sunken, const ::RGBColor& fill) {
            RGBForeColor(&fill);
            PaintRect(&br);
            RGBForeColor(sunken ? &lo : &hi);
            MoveTo(br.left, br.bottom); LineTo(br.left, br.top); LineTo(br.right, br.top);
            RGBForeColor(sunken ? &hi : &lo);
            MoveTo(br.right, br.top); LineTo(br.right, br.bottom); LineTo(br.left, br.bottom);
            RGBForeColor(&black);
        };
        auto qdRect = [&](int x0, int y0, int x1, int y1, const ::RGBColor& c) {
            Rect pr{static_cast<short>(y0), static_cast<short>(x0),
                    static_cast<short>(y1 + 1), static_cast<short>(x1 + 1)};
            RGBForeColor(&c);
            PaintRect(&pr);
        };
        auto drawClassicNavIcon = [&](int kind, int cx, int cy, bool enabled) {
            ::RGBColor cBlue  = enabled ? macRgb(28, 86, 176)  : macRgb(144, 148, 156);
            ::RGBColor cLight = enabled ? macRgb(96, 156, 232) : macRgb(176, 180, 188);
            ::RGBColor cTeal  = enabled ? macRgb(22, 134, 118) : macRgb(144, 148, 156);
            ::RGBColor cRed   = enabled ? macRgb(196, 36, 32)  : macRgb(152, 144, 144);
            ::RGBColor cGold  = enabled ? macRgb(228, 176, 32) : macRgb(176, 176, 176);
            ::RGBColor cGreen = enabled ? macRgb(44, 148, 64)  : macRgb(144, 156, 144);
            ::RGBColor cDark  = macRgb(36, 40, 48);
            ::RGBColor cWhite = macRgb(250, 250, 252);
            ::RGBColor cPaper = macRgb(244, 240, 224);
            ::RGBColor cWood  = macRgb(128, 72, 36);
            if (kind == 0) { // Back arrow
                for (int d = 0; d <= 5; ++d) {
                    qdRect(cx - 6 + d, cy - d, cx - 4 + d, cy - d, cBlue);
                    qdRect(cx - 6 + d, cy + d, cx - 4 + d, cy + d, cBlue);
                }
                qdRect(cx - 5, cy - 2, cx + 6, cy + 2, cBlue);
                qdRect(cx - 4, cy - 1, cx + 5, cy - 1, cLight);
            } else if (kind == 1) { // Forward arrow
                for (int d = 0; d <= 5; ++d) {
                    qdRect(cx + 4 - d, cy - d, cx + 6 - d, cy - d, cBlue);
                    qdRect(cx + 4 - d, cy + d, cx + 6 - d, cy + d, cBlue);
                }
                qdRect(cx - 6, cy - 2, cx + 5, cy + 2, cBlue);
                qdRect(cx - 5, cy - 1, cx + 4, cy - 1, cLight);
            } else if (kind == 2) { // Home cottage
                for (int r = 0; r <= 5; ++r) {
                    qdRect(cx - r - 1, cy - 6 + r, cx + r + 1, cy - 6 + r, cRed);
                }
                qdRect(cx - 5, cy, cx + 5, cy + 6, cPaper);
                qdRect(cx - 5, cy, cx - 5, cy + 6, cDark);
                qdRect(cx + 5, cy, cx + 5, cy + 6, cDark);
                qdRect(cx - 5, cy + 6, cx + 5, cy + 6, cDark);
                qdRect(cx - 1, cy + 2, cx + 1, cy + 6, cWood);
                qdRect(cx + 2, cy + 1, cx + 4, cy + 3, macRgb(118, 182, 236));
            } else if (kind == 3) { // Reload circular arrows
                qdRect(cx - 4, cy - 5, cx + 4, cy - 4, cTeal);
                qdRect(cx - 4, cy + 4, cx + 4, cy + 5, cTeal);
                qdRect(cx - 5, cy - 3, cx - 4, cy + 3, cTeal);
                qdRect(cx + 4, cy - 3, cx + 5, cy + 3, cTeal);
                qdRect(cx + 2, cy - 7, cx + 4, cy - 3, cTeal);
                qdRect(cx + 5, cy - 5, cx + 6, cy - 5, cTeal);
                qdRect(cx - 4, cy + 3, cx - 2, cy + 7, cTeal);
                qdRect(cx - 6, cy + 5, cx - 5, cy + 5, cTeal);
            } else if (kind == 4) { // Images framed landscape
                qdRect(cx - 6, cy - 5, cx + 6, cy + 5, cDark);
                qdRect(cx - 5, cy - 4, cx + 5, cy + 4, macRgb(128, 198, 248));
                qdRect(cx - 3, cy - 3, cx - 1, cy - 1, cGold);
                for (int r = 0; r <= 4; ++r) {
                    qdRect(cx - 5 + r, cy + 4 - r, cx + 3 - r, cy + 4 - r, cGreen);
                }
                for (int r = 0; r <= 3; ++r) {
                    qdRect(cx + r, cy + 4 - r, cx + 5, cy + 4 - r, macRgb(32, 108, 48));
                }
            } else if (kind == 5) { // Find magnifying glass
                qdRect(cx - 5, cy - 5, cx + 1, cy + 1, macRgb(198, 228, 250));
                qdRect(cx - 4, cy - 6, cx, cy - 6, cDark);
                qdRect(cx - 4, cy + 2, cx, cy + 2, cDark);
                qdRect(cx - 6, cy - 4, cx - 6, cy, cDark);
                qdRect(cx + 2, cy - 4, cx + 2, cy, cDark);
                for (int d = 2; d <= 6; ++d) {
                    qdRect(cx + d, cy + d, cx + d, cy + d, cWood);
                    qdRect(cx + d - 1, cy + d, cx + d - 1, cy + d, cDark);
                }
            } else if (kind == 6) { // Stop octagon
                qdRect(cx - 3, cy - 6, cx + 3, cy + 6, cRed);
                qdRect(cx - 6, cy - 3, cx + 6, cy + 3, cRed);
                qdRect(cx - 5, cy - 4, cx + 5, cy + 4, cRed);
                qdRect(cx - 4, cy - 5, cx + 4, cy + 5, cRed);
                for (int d = -3; d <= 3; ++d) {
                    qdRect(cx + d, cy + d, cx + d + (d < 3 ? 1 : 0), cy + d, cWhite);
                    qdRect(cx + d, cy - d, cx + d + (d < 3 ? 1 : 0), cy - d, cWhite);
                }
            }
            RGBForeColor(&black);
        };

        // Draw 7 colorful 16x16 pixel-art icon + label Navigator buttons
        bool throbberAnimating = web.isTransferring() || throbberHoldTicks > 0 ||
                                 (web.navigationSeq() != lastNavSeq);
        int throbPhase = throbberAnimating ? (loadAnimPhase & 15) : 0;
        short maxBtnRight = static_cast<short>(winW >= 440 ? (winW - 48) : (winW - 6));
        for (int bi = 0; bi < 7; ++bi) {
            NavIconBtn btn = navBtnAt(bi);
            if (btn.r.right > maxBtnRight) break;
            bool enabled = true;
            if (bi == 0) enabled = web.canGoBack();
            else if (bi == 1) enabled = web.canGoForward();
            else if (bi == 6) enabled = throbberAnimating;
            bool pressed = (bi == 4 && web.loadImages());
            drawBevel(btn.r, pressed, pressed ? macRgb(192, 198, 212) : plat);
            int cx = (btn.r.left + btn.r.right) / 2;
            drawClassicNavIcon(btn.kind, cx, btn.r.top + 13, enabled);
            const char* lblText = (bi == 4) ? (web.loadImages() ? "Img" : "Text") : btn.label;
            int lw = static_cast<int>(std::strlen(lblText)) * 6;
            ::RGBColor txtC = enabled ? black : macRgb(120, 120, 128);
            RGBForeColor(&txtC);
            MoveTo(static_cast<short>(cx - lw / 2), static_cast<short>(btn.r.bottom - 5));
            Str255 lps;
            copyStrToPStr(lblText, lps);
            DrawString(lps);
            RGBForeColor(&black);
        }
        if (winW >= 468) {
            Rect dp = devPillRect();
            drawBevel(dp, false, plat);
            MoveTo(static_cast<short>(dp.left + 9), static_cast<short>(dp.bottom - 6));
            Str255 dps;
            copyStrToPStr("Dev", dps);
            DrawString(dps);
        }

        DrawControls(win);

        // Top-right 36x36 starry midnight-navy Throbber box (classic 1996 Netscape meteor shower while navigating!)
        if (winW >= 440) {
            Rect thR = {4, static_cast<short>(winW - 44), 40, static_cast<short>(winW - 8)};
            ::RGBColor navy = macRgb(8, 16, 48);
            RGBForeColor(&navy);
            PaintRect(&thR);
            RGBForeColor(&lo);
            MoveTo(thR.left, thR.bottom); LineTo(thR.left, thR.top); LineTo(thR.right, thR.top);
            RGBForeColor(&hi);
            MoveTo(thR.right, thR.top); LineTo(thR.right, thR.bottom); LineTo(thR.left, thR.bottom);

            const int skyL = thR.left + 2;
            const int skyT = thR.top + 2;
            const int skyR = thR.right - 2;
            const int skyB = thR.bottom - 2;
            const int pulse = throbberAnimating ? (4 - std::abs((throbPhase & 7) - 4)) : 0;
            auto putMacPx = [&](int px, int py, const ::RGBColor& c) {
                if (px >= skyL && px < skyR && py >= skyT && py < skyB) {
                    RGBForeColor(&c);
                    MoveTo(static_cast<short>(px), static_cast<short>(py));
                    LineTo(static_cast<short>(px), static_cast<short>(py));
                }
            };

            // Curved glowing teal planet horizon at bottom of sky
            ::RGBColor horizonBody = macRgb(static_cast<uint8_t>(throbberAnimating ? (22 + pulse * 4) : 14),
                                            static_cast<uint8_t>(throbberAnimating ? (92 + pulse * 8) : 68),
                                            static_cast<uint8_t>(throbberAnimating ? (142 + pulse * 8) : 114));
            ::RGBColor horizonRim = macRgb(static_cast<uint8_t>(std::min(255, throbberAnimating ? (96 + pulse * 26) : 58)),
                                           static_cast<uint8_t>(std::min(255, throbberAnimating ? (196 + pulse * 14) : 158)),
                                           static_cast<uint8_t>(std::min(255, throbberAnimating ? (242 + pulse * 3) : 206)));
            for (int rx = 0; rx < 32; ++rx) {
                int dx = rx - 16;
                int hy = 23 + (dx * dx) / 40;
                if (skyT + hy < skyB) {
                    RGBForeColor(&horizonBody);
                    MoveTo(static_cast<short>(skyL + rx), static_cast<short>(skyT + hy + 1));
                    LineTo(static_cast<short>(skyL + rx), static_cast<short>(skyB - 1));
                    putMacPx(skyL + rx, skyT + hy, horizonRim);
                }
            }

            // Sparkling starfield
            ::RGBColor starHi = macRgb(255, 250, 208);
            ::RGBColor starDim = macRgb(152, 186, 230);
            ::RGBColor cyan = macRgb(122, 220, 255);
            ::RGBColor gold = macRgb(255, 226, 112);
            ::RGBColor tailBlue = macRgb(62, 152, 232);
            static const int kStars[10][2] = {
                {3, 3}, {10, 5}, {21, 3}, {28, 5}, {5, 11},
                {27, 10}, {3, 19}, {28, 18}, {8, 22}, {24, 21}
            };
            for (int si = 0; si < 10; ++si) {
                bool flash = throbberAnimating && (((si * 3 + throbPhase) % 5) == 0);
                putMacPx(skyL + kStars[si][0], skyT + kStars[si][1], flash ? starHi : starDim);
                if (flash) {
                    putMacPx(skyL + kStars[si][0] - 1, skyT + kStars[si][1], cyan);
                    putMacPx(skyL + kStars[si][0] + 1, skyT + kStars[si][1], cyan);
                }
            }

            // Animated diagonal Netscape meteor streaks (top-right -> bottom-left)
            if (throbberAnimating) {
                static const int kMeteors[4][3] = {
                    {31, -2, 0}, {36, 4, 4}, {26, -4, 8}, {38, 10, 12}
                };
                for (int mi = 0; mi < 4; ++mi) {
                    int step = (throbPhase + kMeteors[mi][2]) & 15;
                    int hx = skyL + kMeteors[mi][0] - step * 3;
                    int hy = skyT + kMeteors[mi][1] + (step * 3) / 2;
                    putMacPx(hx, hy, starHi);
                    putMacPx(hx + 1, hy, gold);
                    for (int t = 1; t <= 7; ++t) {
                        putMacPx(hx + t, hy - (t / 2), (t <= 2) ? gold : ((t <= 4) ? cyan : tailBlue));
                    }
                }
            }

            // Alternating pulsing compass starburst + clean-room silver-white "M" crest
            int cx = skyL + 16;
            int cy = skyT + 14;
            bool cardFlare = !throbberAnimating || ((throbPhase & 1) == 0);
            int cardLen = throbberAnimating ? (cardFlare ? 11 : 7) : 8;
            int diagLen = throbberAnimating ? (cardFlare ? 4 : 8) : 4;
            RGBForeColor(&cyan);
            MoveTo(static_cast<short>(cx - cardLen), static_cast<short>(cy));
            LineTo(static_cast<short>(cx + cardLen), static_cast<short>(cy));
            MoveTo(static_cast<short>(cx), static_cast<short>(cy - cardLen));
            LineTo(static_cast<short>(cx), static_cast<short>(cy + cardLen));
            RGBForeColor(throbberAnimating && !cardFlare ? &gold : &tailBlue);
            MoveTo(static_cast<short>(cx - diagLen), static_cast<short>(cy - diagLen));
            LineTo(static_cast<short>(cx + diagLen), static_cast<short>(cy + diagLen));
            MoveTo(static_cast<short>(cx - diagLen), static_cast<short>(cy + diagLen));
            LineTo(static_cast<short>(cx + diagLen), static_cast<short>(cy - diagLen));

            ::RGBColor crestW = macRgb(244, 248, 255);
            RGBForeColor(&crestW);
            MoveTo(static_cast<short>(cx - 4), static_cast<short>(cy + 3));
            LineTo(static_cast<short>(cx - 4), static_cast<short>(cy - 3));
            LineTo(static_cast<short>(cx),     static_cast<short>(cy + 1));
            LineTo(static_cast<short>(cx + 4), static_cast<short>(cy - 3));
            LineTo(static_cast<short>(cx + 4), static_cast<short>(cy + 3));
            RGBForeColor(&gold);
            MoveTo(static_cast<short>(cx - 3), static_cast<short>(cy - 2));
            LineTo(static_cast<short>(cx),     static_cast<short>(cy + 1));
            LineTo(static_cast<short>(cx + 3), static_cast<short>(cy - 2));
            RGBForeColor(&black);
        }

        // Location: label + sunken 3D white TextEdit box
        MoveTo(6, 60);
        Str255 lbl;
        copyStrToPStr("Loc:", lbl);
        DrawString(lbl);
        Rect urlFrame = {46, 39, 66, static_cast<short>(winW - 61)};
        ::RGBColor white = macRgb(255, 255, 255);
        RGBForeColor(&white);
        PaintRect(&urlFrame);
        RGBForeColor(&lo);
        MoveTo(urlFrame.left, urlFrame.bottom); LineTo(urlFrame.left, urlFrame.top); LineTo(urlFrame.right, urlFrame.top);
        RGBForeColor(&hi);
        MoveTo(urlFrame.right, urlFrame.top); LineTo(urlFrame.right, urlFrame.bottom); LineTo(urlFrame.left, urlFrame.bottom);
        RGBForeColor(&black);
        TEUpdate(&rUrl, teUrl);

        // Authentic Classic Mac OS 7.5.5 folder-tab strip above the viewport!
        MoveTo(0, tabBarTop);
        LineTo(winW, tabBarTop);
        MoveTo(0, basePageTop);
        LineTo(winW, basePageTop);
        for (int ti = 0; ti < static_cast<int>(tabs.size()); ++ti) {
            Rect tr = tabRectAt(ti);
            bool isAct = (ti == activeTab);
            // Draw beveled Classic Mac folder-tab outline (open at bottom for active tab!)
            MoveTo(tr.left, tr.bottom);
            LineTo(tr.left, static_cast<short>(tr.top + 3));
            LineTo(static_cast<short>(tr.left + 3), tr.top);
            LineTo(static_cast<short>(tr.right - 3), tr.top);
            LineTo(tr.right, static_cast<short>(tr.top + 3));
            LineTo(tr.right, tr.bottom);
            if (isAct) {
                // Erase bottom baseline under active tab so it merges seamlessly into the page!
                Rect openBase = {static_cast<short>(basePageTop - 1), static_cast<short>(tr.left + 1),
                                 static_cast<short>(basePageTop + 1), static_cast<short>(tr.right - 1)};
                EraseRect(&openBase);
            }
            std::string lbl = sanitizeMenuLabel(tabs[static_cast<size_t>(ti)].title);
            size_t maxChars = static_cast<size_t>(std::max<int>(4, (tr.right - tr.left - 24) / 7));
            if (lbl.size() > maxChars) lbl = lbl.substr(0, maxChars - 1) + ".";
            MoveTo(static_cast<short>(tr.left + 6), static_cast<short>(tr.bottom - 6));
            Str255 tps;
            copyStrToPStr(lbl, tps);
            DrawString(tps);
            if (tabs.size() > 1) {
                MoveTo(static_cast<short>(tr.right - 12), static_cast<short>(tr.bottom - 6));
                Str255 xps;
                copyStrToPStr("x", xps);
                DrawString(xps);
            }
        }
        if (tabs.size() < 8) {
            Rect nr = newTabBtnRect();
            FrameRect(&nr);
            MoveTo(static_cast<short>(nr.left + 6), static_cast<short>(nr.bottom - 4));
            Str255 pps;
            copyStrToPStr("+", pps);
            DrawString(pps);
        }

        if (findOpen) {
            MoveTo(0, basePageTop);
            LineTo(winW, basePageTop);
            short fTextY = static_cast<short>(rFind.bottom - 3);
            MoveTo(8, fTextY);
            Str255 flbl;
            copyStrToPStr("Find:", flbl);
            DrawString(flbl);
            Rect findFrame = {static_cast<short>(rFind.top - 3), 39, static_cast<short>(rFind.bottom + 3), static_cast<short>(rFind.right + 3)};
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
                MoveTo(static_cast<short>(rFindNext.right + 8), fTextY);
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

        // Bottom status bar with Security Key + hover preview / UA / zoom / loading progress bar + real GrowIcon!
        if (showStatusBar) {
            Rect stRect = {static_cast<short>(winH - statusH), 0, winH, static_cast<short>(winW - 16)};
            ::RGBColor platS  = macRgb(208, 208, 208);
            ::RGBColor blackS = macRgb(0, 0, 0);
            RGBForeColor(&platS);
            PaintRect(&stRect);
            RGBForeColor(&blackS);
            MoveTo(0, stRect.top);
            LineTo(winW, stRect.top);
            // Security Key badge (intact gold key for https://, broken silver for http://)
            bool isHttps = (web.currentUrl().rfind("https://", 0) == 0);
            Rect keyBox = {static_cast<short>(winH - 14), 4, static_cast<short>(winH - 3), 20};
            ::RGBColor badgeC = isHttps ? macRgb(24, 48, 108) : macRgb(116, 116, 124);
            ::RGBColor keyC   = isHttps ? macRgb(255, 214, 68) : macRgb(216, 216, 224);
            RGBForeColor(&badgeC);
            PaintRect(&keyBox);
            RGBForeColor(&keyC);
            MoveTo(8, static_cast<short>(winH - 9)); LineTo(11, static_cast<short>(winH - 9));
            if (isHttps) {
                MoveTo(11, static_cast<short>(winH - 8)); LineTo(17, static_cast<short>(winH - 8));
            } else {
                MoveTo(11, static_cast<short>(winH - 8)); LineTo(13, static_cast<short>(winH - 8));
                MoveTo(15, static_cast<short>(winH - 8)); LineTo(17, static_cast<short>(winH - 8));
            }
            RGBForeColor(&blackS);
            MoveTo(24, static_cast<short>(winH - 4));
            bool loadingNow = throbberAnimating;
            int zoomPct = static_cast<int>(std::lround(zoomLevel * 100.0f));
            std::string zoomTag = (zoomPct != 100) ? (" | " + std::to_string(zoomPct) + "%") : "";
            std::string readerTag = web.isReaderMode() ? " | Reader" : "";
            if (web.prefersDarkMode()) readerTag += " | Dark";
            if (!web.loadImages()) readerTag += " | No Images";
            std::string tabTag = "[" + std::to_string(activeTab + 1) + "/" + std::to_string(tabs.size()) + "] ";
            std::string st = (historyStatusFlash > 0)
                ? (tabTag + "History cleared | " + web.statusText() + " | " + uaShortTag + zoomTag + readerTag + " | " + web.buildInfo().modeShortLabel())
                : ((zoomStatusFlash > 0)
                    ? (tabTag + "Zoom: " + std::to_string(zoomPct) + "% | " + web.statusText() + " | " + uaShortTag + readerTag + " | " + web.buildInfo().modeShortLabel())
                    : (!web.hoveredTitle().empty()
                        ? (tabTag + "Tip: " + web.hoveredTitle())
                        : (!web.hoveredUrl().empty()
                            ? (tabTag + "Link: " + web.hoveredUrl())
                            : (tabTag + web.statusText() + " | " + uaShortTag + zoomTag + readerTag + " | " + web.buildInfo().modeShortLabel()))));
            if (historyStatusFlash > 0) --historyStatusFlash;
            if (zoomStatusFlash > 0) --zoomStatusFlash;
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
        }
        DrawGrowIcon(win);
    };

    EventRecord ev;
    std::string lastCssCursor = "default";
    auto updateMacCursor = [&]() {
        if (urlActive || findActive) {
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
            CursHandle ch = GetCursor(iBeamCursor);
            if (ch && *ch) SetCursor(*ch);
#endif
            lastCssCursor = "text";
            return;
        }
        Point curPt;
        GetMouse(&curPt);
        if (!PtInRect(curPt, &pageDst)) {
            if (lastCssCursor != "default") {
                lastCssCursor = "default";
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
                InitCursor();
#endif
            }
            return;
        }
        mac::MacRect vp = scaledPageViewport();
        int dstW = std::max(1, static_cast<int>(pageDst.right - pageDst.left));
        int dstH = std::max(1, static_cast<int>(pageDst.bottom - pageDst.top));
        int vx = ((curPt.h - pageDst.left) * vp.width()) / dstW;
        int vy = ((curPt.v - pageDst.top) * vp.height()) / dstH;
        if (web.handleMouseMove(vx, vy, vp, true)) needRedraw = true;
        std::string cssCur = web.cursorAt(vx, vy);
        if (cssCur == lastCssCursor) return;
        lastCssCursor = cssCur;
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
        short curId = 0;
        if (cssCur == "text") curId = iBeamCursor;
        else if (cssCur == "crosshair") curId = crossCursor;
        else if (cssCur == "wait" || cssCur == "progress") curId = watchCursor;
        else if (cssCur == "pointer" || cssCur == "grab" || cssCur == "grabbing" || cssCur == "move") curId = plusCursor;
        if (curId == 0) InitCursor();
        else {
            CursHandle ch = GetCursor(curId);
            if (ch && *ch) SetCursor(*ch);
        }
#endif
    };
    while (running) {
        if (web.poll()) {
            if (!urlActive) syncUrlBar();
            needRedraw = true;
        }
        uint32_t curNavSeq = web.navigationSeq();
        if (curNavSeq != lastNavSeq) {
            lastNavSeq = curNavSeq;
            throbberHoldTicks = 28;
            needRedraw = true;
        }
        bool webTransferring = web.isTransferring();
        if (webTransferring || throbberHoldTicks > 0) {
            if (webTransferring) {
                if (throbberHoldTicks < 8) throbberHoldTicks = 8;
            } else if (throbberHoldTicks > 0) {
                --throbberHoldTicks;
            }
            loadAnimPhase = (loadAnimPhase + 1) & 15;
            if (!webTransferring && throbberHoldTicks == 0) {
                loadAnimPhase = 0;
            }
            needRedraw = true;
        }
        updateMacCursor();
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
                                if (hitCtrl == cGo) {
                                    Handle h = TEGetText(teUrl);
                                    std::string target(*h, static_cast<size_t>((*teUrl)->teLength));
                                    TEDeactivate(teUrl);
                                    urlActive = false;
                                    target = normalizeTypedUrl(target);
                                    if (!target.empty()) web.navigate(target, true);
                                    syncUrlBar();
                                }
                                needRedraw = true;
                            }
                        } else if (localPt.v >= 3 && localPt.v <= 42) {
                            short maxBtnRight = static_cast<short>(winW >= 440 ? (winW - 48) : (winW - 6));
                            for (int bi = 0; bi < 7; ++bi) {
                                NavIconBtn btn = navBtnAt(bi);
                                if (btn.r.right > maxBtnRight) break;
                                if (PtInRect(localPt, &btn.r)) {
                                    if (bi == 0) { web.goBack(); syncUrlBar(); }
                                    else if (bi == 1) { web.goForward(); syncUrlBar(); }
                                    else if (bi == 2) { web.navigate(prefs.homeUrl, true); syncUrlBar(); }
                                    else if (bi == 3) { web.reload(); }
                                    else if (bi == 4) {
                                        prefs.loadImages = !prefs.loadImages;
                                        web.setLoadImages(prefs.loadImages);
                                        web.reload();
                                    } else if (bi == 5) {
                                        openFindBar();
                                    } else if (bi == 6) {
                                        web.stopAllMedia();
                                        throbberHoldTicks = 0;
                                        loadAnimPhase = 0;
                                    }
                                    needRedraw = true;
                                    break;
                                }
                            }
                            if (winW >= 440) {
                                Rect thR = {4, static_cast<short>(winW - 44), 40, static_cast<short>(winW - 8)};
                                if (PtInRect(localPt, &thR)) {
                                    web.navigate(prefs.homeUrl, true);
                                    syncUrlBar();
                                    needRedraw = true;
                                }
                            }
                            if (winW >= 468) {
                                Rect dp = devPillRect();
                                if (PtInRect(localPt, &dp)) {
                                    web.navigate("about:console", true);
                                    syncUrlBar();
                                    needRedraw = true;
                                }
                            }
                        } else if (PtInRect(localPt, &rUrl)) {
                            web.blurFocusedInput();
                            TEDeactivate(teFind);
                            findActive = false;
                            TEActivate(teUrl);
                            urlActive = true;
                            TEClick(localPt, false, teUrl);
                            needRedraw = true;
                        } else if (localPt.v >= tabBarTop && localPt.v < basePageTop) {
                            bool hitTabBar = false;
                            for (int ti = 0; ti < static_cast<int>(tabs.size()); ++ti) {
                                Rect tr = tabRectAt(ti);
                                if (PtInRect(localPt, &tr)) {
                                    if (tabs.size() > 1 && localPt.h >= tr.right - 16) {
                                        closeTabAt(ti);
                                    } else {
                                        switchToTab(ti);
                                    }
                                    hitTabBar = true;
                                    break;
                                }
                            }
                            if (!hitTabBar && tabs.size() < 8) {
                                Rect nr = newTabBtnRect();
                                if (PtInRect(localPt, &nr)) {
                                    openNewTab(prefs.homeUrl);
                                    hitTabBar = true;
                                }
                            }
                            if (hitTabBar) needRedraw = true;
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
                        bool shift = (ev.modifiers & shiftKey) != 0;
                        // Cmd+Left / Cmd+Right arrows -> Back / Forward (Classic Mac browser convention)!
                        if (ch == 0x1C && !urlActive && !findActive && !web.hasFocusedInput()) {
                            web.goBack();
                            syncUrlBar();
                            needRedraw = true;
                            break;
                        }
                        if (ch == 0x1D && !urlActive && !findActive && !web.hasFocusedInput()) {
                            web.goForward();
                            syncUrlBar();
                            needRedraw = true;
                            break;
                        }
                        if (shift && (ch == 'g' || ch == 'G')) {
                            if (web.findMatchCount() > 0) web.findPrev();
                            else openFindBar();
                            needRedraw = true;
                            break;
                        }
                        if (shift && (ch == 'h' || ch == 'H')) {
                            web.navigate(prefs.homeUrl, true);
                            syncUrlBar();
                            needRedraw = true;
                            break;
                        }
                        if (shift && (ch == 'r' || ch == 'R')) {
                            web.toggleReaderMode();
                            syncCurrentTabMeta();
                            needRedraw = true;
                            break;
                        }
                        if (shift && (ch == 'c' || ch == 'C')) {
                            const std::string& curUrl = web.currentUrl();
                            if (!curUrl.empty()) {
                                ZeroScrap();
                                PutScrap(static_cast<long>(curUrl.size()), 0x54455854UL, curUrl.data());
                            }
                            needRedraw = true;
                            break;
                        }
                        if (ch == 'l' || ch == 'L') {
                            web.blurFocusedInput();
                            TEDeactivate(teFind);
                            findActive = false;
                            TEActivate(teUrl);
                            TESetSelect(0, (*teUrl)->teLength, teUrl);
                            urlActive = true;
                            needRedraw = true;
                            break;
                        }
                        if (ch == 'u' || ch == 'U') {
                            std::string vsUrl = "view-source:" + web.currentUrl();
                            openNewTabWithHtml(vsUrl, "Source", web.buildViewSourceHtml());
                            needRedraw = true;
                            break;
                        }
                        if (ch == 'i' || ch == 'I') {
                            openNewTabWithHtml("about:page-info", "Page Info", web.buildPageInfoHtml());
                            needRedraw = true;
                            break;
                        }
                        if (ch == 't' || ch == 'T') {
                            if ((ev.modifiers & shiftKey) != 0) reopenClosedTab();
                            else openNewTab(prefs.homeUrl);
                            needRedraw = true;
                            break;
                        }
                        if (ch == 'd' || ch == 'D') {
                            if (tabs.size() < 8) openNewTab(web.currentUrl());
                            needRedraw = true;
                            break;
                        }
                        if (ch >= '1' && ch <= '8') {
                            int idx = ch - '1';
                            if (idx < static_cast<int>(tabs.size())) {
                                switchToTab(idx);
                                needRedraw = true;
                            }
                            break;
                        }
                        if (ch == 'w' || ch == 'W') {
                            closeTabAt(activeTab);
                            needRedraw = true;
                            break;
                        }
                        if (ch == ']') {
                            if (tabs.size() > 1) switchToTab((activeTab + 1) % static_cast<int>(tabs.size()));
                            needRedraw = true;
                            break;
                        }
                        if (ch == '[') {
                            if (tabs.size() > 1) switchToTab((activeTab - 1 + static_cast<int>(tabs.size())) % static_cast<int>(tabs.size()));
                            needRedraw = true;
                            break;
                        }
                        if (ch == '+' || ch == '=') {
                            zoomLevel = std::min(2.0f, zoomLevel + 0.15f);
                            prefs.zoomLevel = zoomLevel;
                            zoomStatusFlash = 3;
                            saveClassicPrefs(prefs);
                            needRedraw = true;
                            break;
                        }
                        if (ch == '-') {
                            zoomLevel = std::max(0.5f, zoomLevel - 0.15f);
                            prefs.zoomLevel = zoomLevel;
                            zoomStatusFlash = 3;
                            saveClassicPrefs(prefs);
                            needRedraw = true;
                            break;
                        }
                        if (ch == '0') {
                            zoomLevel = 1.0f;
                            prefs.zoomLevel = zoomLevel;
                            zoomStatusFlash = 3;
                            saveClassicPrefs(prefs);
                            needRedraw = true;
                            break;
                        }
                        if ((ch == 'i' || ch == 'I') && (ev.modifiers & shiftKey) != 0) {
                            toggleLoadImages();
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
                            target = normalizeTypedUrl(target);
                            if (!target.empty()) web.navigate(target, true);
                            syncUrlBar();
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
                        // Classic Mac page keyboard navigation: Page Up/Down, Home/End, Space/Shift+Space, arrows
                        mac::MacRect kvp = scaledPageViewport();
                        int pageStep = std::max(36, kvp.height() - 24);
                        bool shiftDown = (ev.modifiers & shiftKey) != 0;
                        if (ch == 27 && findOpen) { closeFindBar(); needRedraw = true; }
                        else if (ch == 30) { web.scrollBy(-36); needRedraw = true; }
                        else if (ch == 31) { web.scrollBy(36); needRedraw = true; }
                        else if (ch == 0x0B) { web.scrollBy(-pageStep); needRedraw = true; }          // Page Up
                        else if (ch == 0x0C) { web.scrollBy(pageStep); needRedraw = true; }           // Page Down
                        else if (ch == 0x01) { web.scrollTo(0); needRedraw = true; }                  // Home
                        else if (ch == 0x04) { web.scrollTo(web.contentHeight()); needRedraw = true; } // End
                        else if (ch == ' ') { web.scrollBy(shiftDown ? -pageStep : pageStep); needRedraw = true; }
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

    prefs.zoomLevel = zoomLevel;
    prefs.jsEnabled = web.jsEnabled();
    prefs.uaTag = uaShortTag;
    prefs.darkMode = web.prefersDarkMode();
    saveClassicPrefs(prefs);

    if (pageGw) DisposeGWorld(pageGw);
    TEDispose(teFind);
    TEDispose(teUrl);
    DisposeWindow(win);
    return 0;
}
