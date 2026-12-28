#include "ppc_demo_common.h"
#include "web_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace mac {
using ppc_demos::PPCAsm;
using ppc_demos::packageSimplePPCApp;
using ppc_demos::pushPEFBE16;
using ppc_demos::pushPEFBE32;


bool buildMacWebPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    // 1. Declare all InterfaceLib CFM imports (TOC slots start at RTOC + 8)
    struct Imp { const char* name; uint8_t cls; };
    const std::vector<Imp> imps = {
        {"InitGraf",       kPEFTVectorSymbol}, // 0
        {"InitFonts",      kPEFTVectorSymbol}, // 1
        {"InitWindows",    kPEFTVectorSymbol}, // 2
        {"InitMenus",      kPEFTVectorSymbol}, // 3
        {"InitCursor",     kPEFTVectorSymbol}, // 4
        {"NewMenu",        kPEFTVectorSymbol}, // 5
        {"AppendMenu",     kPEFTVectorSymbol}, // 6
        {"InsertMenu",     kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",    kPEFTVectorSymbol}, // 8
        {"MenuSelect",     kPEFTVectorSymbol}, // 9
        {"MenuKey",        kPEFTVectorSymbol}, // 10
        {"HiliteMenu",     kPEFTVectorSymbol}, // 11
        {"NewCWindow",     kPEFTVectorSymbol}, // 12
        {"SetPort",        kPEFTVectorSymbol}, // 13
        {"SetRect",        kPEFTVectorSymbol}, // 14
        {"EraseRect",      kPEFTVectorSymbol}, // 15
        {"FrameRect",      kPEFTVectorSymbol}, // 16
        {"FrameRoundRect", kPEFTVectorSymbol}, // 17
        {"MoveTo",         kPEFTVectorSymbol}, // 18
        {"LineTo",         kPEFTVectorSymbol}, // 19
        {"TextFont",       kPEFTVectorSymbol}, // 20
        {"TextSize",       kPEFTVectorSymbol}, // 21
        {"DrawString",     kPEFTVectorSymbol}, // 22
        {"DrawGrowIcon",   kPEFTVectorSymbol}, // 23
        {"WaitNextEvent",  kPEFTVectorSymbol}, // 24
        {"BeginUpdate",    kPEFTVectorSymbol}, // 25
        {"EndUpdate",      kPEFTVectorSymbol}, // 26
        {"FindWindow",     kPEFTVectorSymbol}, // 27
        {"GlobalToLocal",  kPEFTVectorSymbol}, // 28
        {"DragWindow",     kPEFTVectorSymbol}, // 29
        {"GrowWindow",     kPEFTVectorSymbol}, // 30
        {"SizeWindow",     kPEFTVectorSymbol}, // 31
        {"TrackGoAway",    kPEFTVectorSymbol}, // 32
        {"TrackBox",       kPEFTVectorSymbol}, // 33
        {"ZoomWindow",     kPEFTVectorSymbol}, // 34
        {"ExitToShell",    kPEFTVectorSymbol}, // 35
        {"WebNav",         kPEFTVectorSymbol}, // 36
        {"WebRender",      kPEFTVectorSymbol}, // 37
        {"WebClick",       kPEFTVectorSymbol}, // 38
        {"WebKey",         kPEFTVectorSymbol}, // 39
        {"WebPoll",        kPEFTVectorSymbol}, // 40
        {"WebScroll",      kPEFTVectorSymbol}, // 41
        {"WebBack",        kPEFTVectorSymbol}, // 42
        {"WebFwd",         kPEFTVectorSymbol}, // 43
        {"WebReload",      kPEFTVectorSymbol}, // 44
        {"WebHome",        kPEFTVectorSymbol}, // 45
        {"WebToggleJS",    kPEFTVectorSymbol}, // 46
        {"WebGetUrlP",     kPEFTVectorSymbol}, // 47
        {"WebGetStatusP",  kPEFTVectorSymbol}, // 48
        {"WebCopy",        kPEFTVectorSymbol}, // 49
        {"WebSelectAll",     kPEFTVectorSymbol}, // 50
        {"WebSetUrlFocus",   kPEFTVectorSymbol}, // 51
        {"StringWidth",      kPEFTVectorSymbol}, // 52
        {"RGBForeColor",     kPEFTVectorSymbol}, // 53
        {"TickCount",        kPEFTVectorSymbol}, // 54
        {"PenSize",          kPEFTVectorSymbol}, // 55
        {"PaintRect",        kPEFTVectorSymbol}, // 56
        {"WebGetClipboardP", kPEFTVectorSymbol}, // 57
        {"WebSetClipboardP", kPEFTVectorSymbol}, // 58
        {"WebToggleReader",  kPEFTVectorSymbol}, // 59
        {"WebIsReaderMode",  kPEFTVectorSymbol}, // 60
        {"WebGetUrl",        kPEFTVectorSymbol}, // 61
        {"WebGetTitleP",     kPEFTVectorSymbol}, // 62
        {"WebGetScrollY",    kPEFTVectorSymbol}, // 63
        {"WebSetScrollY",    kPEFTVectorSymbol}, // 64
        {"PaintRoundRect",   kPEFTVectorSymbol}, // 65
        {"BlockMoveData",    kPEFTVectorSymbol}, // 66
        {"qd",               kPEFDataSymbol},    // 67
        {"WebBuildViewSource", kPEFTVectorSymbol}, // 68
        {"WebBuildPageInfo",   kPEFTVectorSymbol}, // 69
        {"WebFindInPage",      kPEFTVectorSymbol}, // 70
        {"WebFindNext",        kPEFTVectorSymbol}, // 71
        {"WebFindPrev",        kPEFTVectorSymbol}, // 72
        {"WebFindClear",       kPEFTVectorSymbol}, // 73
        {"WebFindStatusP",     kPEFTVectorSymbol}, // 74
        {"WebAddBookmark",     kPEFTVectorSymbol}, // 75
        {"WebBookmarkCount",   kPEFTVectorSymbol}, // 76
        {"WebBookmarkTitleP",  kPEFTVectorSymbol}, // 77
        {"WebNavBookmark",     kPEFTVectorSymbol}, // 78
        {"WebShowBookmarks",   kPEFTVectorSymbol}, // 79
        {"WebSetPrefersDarkMode", kPEFTVectorSymbol}, // 80
        {"WebPrefersDarkMode",    kPEFTVectorSymbol}, // 81
        {"CheckItem",             kPEFTVectorSymbol}, // 82
        {"WebSetLoadImages",      kPEFTVectorSymbol}, // 83
        {"WebLoadImages",         kPEFTVectorSymbol}, // 84
        {"WebBuildStorageInspector", kPEFTVectorSymbol}, // 85
        {"WebCursorAt",              kPEFTVectorSymbol}, // 86
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // 2. Build Data Section (RTOC = section 1 base)
    //   [0..7]:     Main TVector {code=0, toc=0}
    //   [8..327]:   80 import slots (80 * 4 = 320 B)
    //   [352..367]: EventRecord (16 B)
    //   [368..375]: scratch Rect (8 B)
    //   [376..379]: scratch Point (4 B)
    //   [380..383]: hitWin ptr (4 B)
    //   [384..391]: bBox Rect (8 B)
    //   [396..651]: urlBuf (256 B Pascal string)
    //   [656..911]: statusBuf (256 B Pascal string)
    //   [912..967]: RGB16 color constants
    //   [968..975]: tabCount (4 B), activeTab (4 B)
    //   [976..2895]: 6 Tab Slots * 320 B each (urlC[256] + titleP[48] + scrollY[4] + readerOn[4] + pad[8])
    //   [2896..3087]: Find bar (open flag, query, status) + Bookmarks menu handle & title scratch
    //   [3088..]:   Constant Pascal & C strings
    constexpr int16_t kEvtOff         = 416;
    constexpr int16_t kRectOff        = 432;
    constexpr int16_t kPtOff          = 440;
    constexpr int16_t kHitWinOff      = 444;
    constexpr int16_t kBBoxOff        = 448;
    constexpr int16_t kUrlBufOff      = 460;
    constexpr int16_t kStBufOff       = 720;
    constexpr int16_t kRgbBlueOff     = 976;
    constexpr int16_t kRgbSelBgOff    = 984;
    constexpr int16_t kRgbBlackOff    = 992;
    constexpr int16_t kRgbWhiteOff    = 1000;
    constexpr int16_t kRgbTabBgOff    = 1008;
    constexpr int16_t kRgbTabInactOff = 1016;
    constexpr int16_t kRgbReaderOnOff = 1024;
    constexpr int16_t kTabCountOff    = 1032;
    constexpr int16_t kActiveTabOff   = 1036;
    constexpr int16_t kTabSlotsOff    = 1040;
    constexpr int16_t kTabStride      = 320;
    constexpr int16_t kMaxTabs        = 6;
    constexpr int16_t kVpTopY         = 65;
    constexpr int16_t kFindOpenOff    = 2960; // 4 B: inline Find bar visible
    constexpr int16_t kBkMenuOff      = 2964; // 4 B: Bookmarks MenuHandle
    constexpr int16_t kFindQueryOff   = 2968; // 64 B Pascal string (max 60 chars + NUL)
    constexpr int16_t kFindStatusOff  = 3032; // 48 B Pascal string ("3 of 12" / "Not found")
    constexpr int16_t kBkTitleOff     = 3080; // 64 B Pascal scratch for bookmark menu titles
    constexpr int16_t kRgbFindBgOff   = 3144; // 8 B Find bar platinum backdrop
    constexpr int16_t kGoMenuOff      = 3152; // 4 B Go MenuHandle (Prefer Dark Mode checkmark)
    constexpr int16_t kGoDarkItem     = 13;   // Go -> Prefer Dark Mode
    constexpr int16_t kGoImgItem      = 14;   // Go -> Load Images (Cmd+Shift+I)
    constexpr int16_t kGoStorageItem  = 15;   // Go -> Cookies & Storage... (about:storage)
    constexpr int16_t kFindH          = 22;   // Find bar height (sits between viewport and status bar)
    static_assert(8 + 87 * 4 <= kEvtOff, "import slots overlap EventRecord");
    static_assert(kTabSlotsOff + kMaxTabs * kTabStride <= kFindOpenOff, "tab slots overlap find state");

    std::vector<uint8_t> data(3160, 0);
    auto setRGBData = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        data[static_cast<size_t>(off + 0)] = r; data[static_cast<size_t>(off + 1)] = r;
        data[static_cast<size_t>(off + 2)] = g; data[static_cast<size_t>(off + 3)] = g;
        data[static_cast<size_t>(off + 4)] = b; data[static_cast<size_t>(off + 5)] = b;
    };
    setRGBData(kRgbBlueOff,     0x00u, 0x66u, 0xFFu); // Focus ring blue
    setRGBData(kRgbSelBgOff,    0xB0u, 0xD2u, 0xFFu); // Mac OS 7.5.5 selection blue
    setRGBData(kRgbBlackOff,    0x00u, 0x00u, 0x00u);
    setRGBData(kRgbWhiteOff,    0xFFu, 0xFFu, 0xFFu);
    setRGBData(kRgbTabBgOff,    0xDCu, 0xDCu, 0xE4u); // Platinum folder-tab strip backdrop
    setRGBData(kRgbTabInactOff, 0xCBu, 0xCBu, 0xD4u); // Inactive folder tab
    setRGBData(kRgbReaderOnOff, 0x24u, 0x62u, 0xCEu); // Active Reader Mode & active tab accent blue
    setRGBData(kRgbFindBgOff,   0xE6u, 0xE6u, 0xECu); // Find bar platinum
    // Initialize tabCount = 1, activeTab = 0
    data[kTabCountOff + 3] = 1u;
    data[kActiveTabOff + 3] = 0u;
    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0); // also NUL-terminated for safety
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sWinTitle   = addPStr("MacWeb (PowerPC Native - CFM/PEF)");
    int16_t sMApple     = addPStr("\x14");
    int16_t sMAppleIt   = addPStr("About MacWeb (PPC)...");
    int16_t sMFile      = addPStr("File");
    int16_t sMFileIt    = addPStr("New Tab/T;Close Tab/W;-;Home/H;Reload/R;MacRepo/M;-;Quit/Q");
    int16_t sMEdit      = addPStr("Edit");
    int16_t sMEditIt    = addPStr("Copy/C;Select All/A;-;Find.../F;Find Again/G");
    int16_t sMGo        = addPStr("Go");
    int16_t sMGoIt      = addPStr("Back/[;Forward/];JS Test/K;Console;Toggle JS/J;-;Reader Mode;View Page Source/U;Page Info/I;-;Bookmarks.../B;-;Prefer Dark Mode;Load Images;Cookies & Storage...");
    int16_t sMBk        = addPStr("Bookmarks");
    int16_t sMBkIt      = addPStr("Add Bookmark/D;Show All Bookmarks;-");
    int16_t sFindLbl    = addPStr("Find:");
    int16_t sFindPrev   = addPStr("<");
    int16_t sFindNext   = addPStr(">");
    int16_t sFindDone   = addPStr("Done");

    int16_t sBBack      = addPStr("<Back");
    int16_t sBFwd       = addPStr("Fwd>");
    int16_t sBReload    = addPStr("Reload");
    int16_t sBHome      = addPStr("Home");
    int16_t sBRepo      = addPStr("MacRepo");
    int16_t sBJs        = addPStr("JSTest");
    int16_t sBTog       = addPStr("JS+/-");
    int16_t sBCopy      = addPStr("Copy");
    int16_t sBUp        = addPStr("Up");
    int16_t sBDn        = addPStr("Dn");
    int16_t sBReader    = addPStr("Reader");
    int16_t sTabPlus    = addPStr("+");
    int16_t sTabClose   = addPStr("x");

    int16_t cHomeUrl    = addCStr("about:home");
    int16_t cRepoUrl    = addCStr("https://www.macintoshrepository.org/");
    int16_t cJsUrl      = addCStr("about:jstest");
    int16_t cConUrl     = addCStr("about:console");

    // 3. Emit genuine 32-bit Big-Endian PowerPC machine instructions
    //    Register map (non-volatile):
    //      r15..r17 = tab loop scratch during redraw,
    //      r18 = urlSelAll (0/1), r19 = urlFocusTick,
    //      r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase,
    //      r24 = urlFocused (0/1), r25 = urlLen, r26 = screenW, r27 = screenH
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Helper: save live URL, title, scrollY, and readerMode into active PPC RAM tab slot!
    auto emitSyncActiveTab = [&]() {
        a.lwz(3, kActiveTabOff, 2);
        a.mulli(3, 3, kTabStride);
        a.addi(4, 2, kTabSlotsOff);
        a.add(30, 4, 3);                      // r30 = &tabSlots[activeTab]
        a.mr(3, 30); a.li(4, 255);
        a.callTVector(impOff(61));            // WebGetUrl(slot->urlC, 255)
        a.addi(3, 30, 256); a.li(4, 15);
        a.callTVector(impOff(62));            // WebGetTitleP(slot->titleP, 15)
        a.callTVector(impOff(63));            // WebGetScrollY() -> r3
        a.stw(3, 304, 30);                    // slot->scrollY = r3
        a.callTVector(impOff(60));            // WebIsReaderMode() -> r3
        a.stw(3, 308, 30);                    // slot->readerOn = r3
    };

    // Helper: SetRect(&kRect, 2, kVpTopY, winW - 1, winH - 16 - (findOpen ? kFindH : 0))
    auto emitVpRect = [&]() {
        a.lwz(7, kFindOpenOff, 2);
        a.mulli(7, 7, static_cast<int16_t>(-kFindH));
        a.add(7, 7, 22);
        a.addi(7, 7, -16);
        a.addi(3, 2, kRectOff); a.li(4, 2); a.li(5, kVpTopY); a.addi(6, 21, -1);
        a.callTVector(impOff(14));
    };

    // Load qdBase -> InitGraf(&qd.thePort), InitFonts, InitWindows, InitMenus, InitCursor
    a.lwz(23, impOff(67), 2);
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    // Build Menu Bar: Apple (128), File (129), Edit (130), Go (131)
    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5)); // NewMenu -> r3
        a.mr(28, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));             // AppendMenu
        a.mr(3, 28); a.li(4, 0); a.callTVector(impOff(7));            // InsertMenu
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMEdit,  sMEditIt);
    addMenu(131, sMGo,    sMGoIt);
    a.stw(28, kGoMenuOff, 2);             // Go MenuHandle
    a.callTVector(impOff(81));            // WebPrefersDarkMode() -> initial checkmark
    a.mr(5, 3);
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoDarkItem);
    a.callTVector(impOff(82));            // CheckItem(goMenu, Prefer Dark Mode, state)
    a.callTVector(impOff(84));            // WebLoadImages() -> initial checkmark
    a.mr(5, 3);
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoImgItem);
    a.callTVector(impOff(82));            // CheckItem(goMenu, Load Images, state)
    addMenu(132, sMBk,    sMBkIt);
    a.stw(28, kBkMenuOff, 2);             // keep Bookmarks MenuHandle for live AppendMenu
    // Re-populate Bookmarks menu with any bookmarks saved earlier this session
    a.callTVector(impOff(76));            // WebBookmarkCount() -> r3
    a.mr(16, 3);
    a.li(15, 0);
    a.label("bk_init_loop");
    a.cmpw(15, 16);
    a.bge("bk_init_done");
    a.mr(3, 15); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(77));            // WebBookmarkTitleP(i, &title)
    a.lwz(3, kBkMenuOff, 2); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(6));             // AppendMenu(bkMenu, title)
    a.addi(15, 15, 1);
    a.b("bk_init_loop");
    a.label("bk_init_done");
    a.callTVector(impOff(8)); // DrawMenuBar

    // Read screen dimensions from qd.screenBits.bounds (+86 top, +88 left, +90 bottom, +92 right)
    a.lha(27, 90, 23); // screenH
    a.lha(26, 92, 23); // screenW

    // Create zoomable + growable document window (procID = 8 = zoomDocProc):
    //   bounds = {left=16, top=42, right=screenW-16, bottom=screenH-12}
    a.addi(3, 2, kRectOff);
    a.li(4, 16);
    a.li(5, 42);
    a.addi(6, 26, -16);
    a.addi(7, 27, -12);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0);
    a.addi(4, 2, kRectOff);
    a.addi(5, 2, sWinTitle);
    a.li(6, 1);
    a.li(7, 8);  // zoomDocProc (supports Drag + Grow + Zoom + GoAway!)
    a.li(8, -1); // frontmost
    a.li(9, 1);  // goAway
    a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow -> r3 = winPtr
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    a.addi(21, 26, -32); // winW = screenW - 32
    a.addi(22, 27, -54); // winH = screenH - 54
    a.li(18, 0);         // urlSelAll = 0
    a.li(19, 0);         // urlFocusTick = 0
    a.li(24, 0);         // urlFocused = 0
    a.li(25, 0);         // urlLen = 0

    // Navigate to about:home initially
    a.addi(3, 2, cHomeUrl);
    a.callTVector(impOff(36)); // WebNav("about:home")

    // =========================================================================
    // REDRAW ROUTINE
    // =========================================================================
    a.label("redraw");
    a.mr(3, 20);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    // Keep active PPC RAM tab slot synced with live WebEngine URL/Title/ScrollY/Reader state!
    emitSyncActiveTab();

    // Render LiteHTML + QuickJS + Selection + Scrollbar into viewport (2, kVpTopY, winW - 1, winH - 16 [- kFindH])
    emitVpRect();
    a.mr(3, 20); a.addi(4, 2, kRectOff); a.li(5, 1);
    a.callTVector(impOff(37)); // WebRender(winPtr, &vpRect, 1)

    // Status bar (0, winH - 16, winW - 16, winH) — aligned pixel-for-pixel with DrawGrowIcon!
    a.li(3, 3); a.callTVector(impOff(20)); // TextFont(Geneva)
    a.li(3, 12); a.callTVector(impOff(21));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -16); a.addi(6, 21, -16); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(15)); // EraseRect
    a.addi(3, 2, kStBufOff); a.callTVector(impOff(48)); // WebGetStatusP
    a.li(3, 6); a.addi(4, 22, -4); a.callTVector(impOff(18));
    a.addi(3, 2, kStBufOff); a.callTVector(impOff(22)); // DrawString

    // Classic bottom-right 16x16 Grow Box + aligned status/scrollbar dividers!
    a.mr(3, 20);
    a.callTVector(impOff(23)); // DrawGrowIcon(winPtr)

    // =========================================================================
    // INLINE FIND-IN-PAGE BAR (y = winH-38 .. winH-16): Find: [query] < > Done  "3 of 12"
    // =========================================================================
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("fb_draw_done");
    a.addi(3, 2, kRgbFindBgOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -38); a.mr(6, 21); a.addi(7, 22, -16);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));     // PaintRect platinum strip
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 0); a.addi(4, 22, -38); a.callTVector(impOff(18));
    a.mr(3, 21); a.addi(4, 22, -38); a.callTVector(impOff(19)); // top divider
    a.li(3, 0); a.addi(4, 22, -17); a.callTVector(impOff(18));
    a.mr(3, 21); a.addi(4, 22, -17); a.callTVector(impOff(19)); // bottom divider
    a.li(3, 8); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, sFindLbl); a.callTVector(impOff(22));      // "Find:"
    // Query text field (44, winH-35, 334, winH-19)
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 44); a.addi(5, 22, -35); a.li(6, 334); a.addi(7, 22, -19);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.cmpwi(24, 0);
    a.bne("fb_field_unfocused");
    a.addi(3, 2, kRgbBlueOff); a.callTVector(impOff(53));   // focused: 2px blue focus ring
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(55));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16));
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(55));
    a.b("fb_field_text");
    a.label("fb_field_unfocused");
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16));
    a.label("fb_field_text");
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 49); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, kFindQueryOff); a.callTVector(impOff(22));  // query text
    a.cmpwi(24, 0);
    a.bne("fb_no_caret");
    a.addi(3, 2, kFindQueryOff); a.callTVector(impOff(52));  // StringWidth(query)
    a.addi(28, 3, 50);
    a.cmpwi(28, 330); a.ble("fb_caret_ok"); a.li(28, 330); a.label("fb_caret_ok");
    a.mr(3, 28); a.addi(4, 22, -33); a.callTVector(impOff(18));
    a.mr(3, 28); a.addi(4, 22, -21); a.callTVector(impOff(19)); // caret
    a.label("fb_no_caret");
    // Prev / Next / Done buttons
    struct FBtn { int16_t l, r, lblOff; };
    const FBtn fbtns[3] = {{340, 362, sFindPrev}, {366, 388, sFindNext}, {394, 440, sFindDone}};
    for (const auto& fb : fbtns) {
        a.addi(3, 2, kRectOff); a.li(4, fb.l); a.addi(5, 22, -35); a.li(6, fb.r); a.addi(7, 22, -19);
        a.callTVector(impOff(14));
        a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(65)); // PaintRoundRect
        a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
        a.li(3, static_cast<int16_t>(fb.l + 8)); a.addi(4, 22, -23);
        a.callTVector(impOff(18));
        a.addi(3, 2, fb.lblOff); a.callTVector(impOff(22));
    }
    // Live match status ("3 of 12" / "Not found")
    a.addi(3, 2, kFindStatusOff); a.callTVector(impOff(74)); // WebFindStatusP
    a.li(3, 452); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, kFindStatusOff); a.callTVector(impOff(22));
    a.label("fb_draw_done");

    // Erase & paint edge-to-edge top toolbar area (0, 0, winW, 42) cleanly over top of divider
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, 42);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(15)); // EraseRect

    // Toolbar buttons (y=3..20) in Geneva
    struct TBtn { int16_t l, r, lblOff; };
    const TBtn tbtns[10] = {
        {  4,  44, sBBack},
        { 48,  84, sBFwd},
        { 88, 136, sBReload},
        {140, 182, sBHome},
        {186, 250, sBRepo},
        {254, 306, sBJs},
        {310, 356, sBTog},
        {360, 400, sBCopy},
        {404, 434, sBUp},
        {438, 468, sBDn},
    };
    for (const auto& b : tbtns) {
        a.addi(3, 2, kRectOff); a.li(4, b.l); a.li(5, 3); a.li(6, b.r); a.li(7, 20);
        a.callTVector(impOff(14)); // SetRect
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6);
        a.callTVector(impOff(17)); // FrameRoundRect
        a.li(3, static_cast<int16_t>(b.l + 5)); a.li(4, 15);
        a.callTVector(impOff(18)); // MoveTo
        a.addi(3, 2, b.lblOff);
        a.callTVector(impOff(22)); // DrawString
    }

    // Reader Mode Toolbar Button (x=472..524, y=3..20) — highlighted blue when Reader Mode is active!
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 3); a.li(6, 524); a.li(7, 20);
    a.callTVector(impOff(14));
    a.callTVector(impOff(60)); // WebIsReaderMode() -> r3
    a.cmpwi(3, 0);
    a.beq("btn_reader_off");
    a.addi(3, 2, kRgbReaderOnOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(65)); // PaintRoundRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.li(3, 478); a.li(4, 15); a.callTVector(impOff(18));
    a.addi(3, 2, sBReader); a.callTVector(impOff(22));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.b("btn_reader_done");
    a.label("btn_reader_off");
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
    a.li(3, 478); a.li(4, 15); a.callTVector(impOff(18));
    a.addi(3, 2, sBReader); a.callTVector(impOff(22));
    a.label("btn_reader_done");

    // URL Box (4, 23, winW - 4, 39): crisp 2px blue focus ring, soft-blue Cmd+A/Cmd+L highlight,
    // and blinking vertical text caret '|' when focused!
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 23); a.addi(6, 21, -4); a.li(7, 39);
    a.callTVector(impOff(14));
    a.cmpwi(24, 0);
    a.beq("url_frame_unfocused");

    // Focused: 2px blue focus ring (#0066FF)
    a.addi(3, 2, kRgbBlueOff);  a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlue)
    a.li(3, 2); a.li(4, 2);     a.callTVector(impOff(55)); // PenSize(2, 2)
    a.addi(3, 2, kRectOff);     a.callTVector(impOff(16)); // FrameRect
    a.li(3, 1); a.li(4, 1);     a.callTVector(impOff(55)); // PenSize(1, 1)
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlack)

    // If urlSelAll != 0 && urlLen > 0, paint soft Mac OS 7.5.5 selection highlight (#B0D2FF) behind URL text!
    a.cmpwi(18, 0);
    a.beq("draw_url_str");
    a.cmpwi(25, 0);
    a.ble("draw_url_str");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(52));  // r3 = StringWidth(&urlBuf)
    a.addi(28, 3, 10);          // selRight = 8 + width + 2
    a.addi(29, 21, -7);         // maxSelRight = winW - 7
    a.cmpw(28, 29);
    a.ble("sel_x_ok");
    a.mr(28, 29);
    a.label("sel_x_ok");
    a.addi(3, 2, kRectOff); a.li(4, 7); a.li(5, 25); a.mr(6, 28); a.li(7, 37);
    a.callTVector(impOff(14));  // SetRect(&kRect, 7, 25, selRight, 37)
    a.addi(3, 2, kRgbSelBgOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbSelBg)
    a.addi(3, 2, kRectOff);     a.callTVector(impOff(56)); // PaintRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlack)
    a.b("draw_url_str");

    a.label("url_frame_unfocused");
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(16)); // FrameRect (1px black)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47)); // WebGetUrlP

    a.label("draw_url_str");
    a.li(3, 8); a.li(4, 34); a.callTVector(impOff(18)); // MoveTo
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(22)); // DrawString

    // Draw blinking vertical text caret '|' at end of URL when focused and not select-all!
    a.cmpwi(24, 0);
    a.beq("after_url_caret");
    a.cmpwi(18, 0);
    a.bne("after_url_caret");
    a.callTVector(impOff(54));  // r3 = TickCount()
    a.subf(3, 19, 3);           // r3 = TickCount() - urlFocusTick
    a.andi_(3, 3, 32u);         // blink phase (~0.53s ON / ~0.53s OFF, solid immediately on focus/type!)
    a.cmpwi(3, 0);
    a.bne("after_url_caret");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(52));  // r3 = StringWidth(&urlBuf)
    a.addi(28, 3, 9);           // caretX = 8 + width + 1
    a.addi(29, 21, -8);         // maxCaretX = winW - 8
    a.cmpw(28, 29);
    a.ble("caret_x_ok");
    a.mr(28, 29);
    a.label("caret_x_ok");
    a.li(3, 2); a.li(4, 1); a.callTVector(impOff(55)); // PenSize(2, 1)
    a.mr(3, 28); a.li(4, 25); a.callTVector(impOff(18)); // MoveTo(caretX, 25)
    a.mr(3, 28); a.li(4, 35); a.callTVector(impOff(19)); // LineTo(caretX, 35)
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(55)); // PenSize(1, 1)
    a.label("after_url_caret");

    // Toolbar bottom divider line (0, 42) -> (winW, 42)
    a.li(3, 0); a.li(4, 42); a.callTVector(impOff(18));
    a.mr(3, 21); a.li(4, 42); a.callTVector(impOff(19));

    // =========================================================================
    // CLASSIC MAC OS 7.5.5 FOLDER-TAB STRIP (y = 43..64, up to 6 PPC RAM tabs!)
    // =========================================================================
    a.addi(3, 2, kRgbTabBgOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 43); a.mr(6, 21); a.li(7, 64);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56)); // PaintRect platinum strip
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 0); a.li(4, 64); a.callTVector(impOff(18));
    a.mr(3, 21); a.li(4, 64); a.callTVector(impOff(19)); // bottom seam at y=64

    a.lwz(17, kTabCountOff, 2);  // r17 = tabCount
    a.lwz(28, kActiveTabOff, 2); // r28 = activeTab
    a.li(16, 0);                 // r16 = i (0..tabCount-1)

    a.label("tab_draw_loop");
    a.cmpw(16, 17);
    a.bge("tab_draw_plus");
    a.mulli(15, 16, 140);
    a.addi(15, 15, 6);           // r15 = tabLeft = 6 + i * 140
    a.addi(29, 15, 136);         // r29 = tabRight = tabLeft + 136
    a.addi(3, 21, -28);
    a.cmpw(29, 3);
    a.bgt("tab_draw_plus");

    a.cmpw(16, 28);
    a.bne("tab_draw_inactive");

    // Active Folder Tab: crisp white interior merging seamlessly into viewport + 2px blue top accent!
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 44); a.mr(6, 29); a.li(7, 65);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbReaderOnOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.addi(4, 15, 1); a.li(5, 44); a.addi(6, 29, -1); a.li(7, 46);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.mr(3, 15); a.li(4, 64); a.callTVector(impOff(18));
    a.mr(3, 15); a.li(4, 44); a.callTVector(impOff(19));
    a.mr(3, 29); a.li(4, 44); a.callTVector(impOff(19));
    a.mr(3, 29); a.li(4, 64); a.callTVector(impOff(19));
    a.b("tab_draw_text");

    a.label("tab_draw_inactive");
    a.addi(3, 2, kRgbTabInactOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 46); a.mr(6, 29); a.li(7, 64);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // FrameRect

    a.label("tab_draw_text");
    a.mulli(3, 16, kTabStride);
    a.addi(4, 2, kTabSlotsOff);
    a.add(30, 4, 3);
    a.addi(3, 15, 7); a.li(4, 59); a.callTVector(impOff(18));
    a.addi(3, 30, 256); a.callTVector(impOff(22)); // DrawString(slot->titleP)
    a.cmpwi(17, 1);
    a.ble("tab_draw_next");
    a.addi(3, 29, -13); a.li(4, 59); a.callTVector(impOff(18));
    a.addi(3, 2, sTabClose); a.callTVector(impOff(22)); // DrawString("x")
    a.label("tab_draw_next");
    a.addi(16, 16, 1);
    a.b("tab_draw_loop");

    // Draw [+] New Tab button when tabCount < 6
    a.label("tab_draw_plus");
    a.cmpwi(17, kMaxTabs);
    a.bge("tab_draw_done");
    a.mulli(15, 17, 140);
    a.addi(15, 15, 6);
    a.addi(29, 15, 22);
    a.cmpw(29, 21);
    a.bge("tab_draw_done");
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 46); a.mr(6, 29); a.li(7, 62);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 4); a.callTVector(impOff(65)); // PaintRoundRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 4); a.callTVector(impOff(17)); // FrameRoundRect
    a.addi(3, 15, 7); a.li(4, 58); a.callTVector(impOff(18));
    a.addi(3, 2, sTabPlus); a.callTVector(impOff(22));
    a.label("tab_draw_done");

    // =========================================================================
    // MAIN EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1);                  // everyEvent (0xFFFF)
    a.addi(4, 2, kEvtOff);        // &evt
    a.li(5, 1);                   // sleep = 1 tick
    a.li(6, 0);                   // mouseRgn = nil
    a.callTVector(impOff(24));    // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("check_poll");

    a.lhz(28, kEvtOff + 0, 2);    // evt.what
    a.cmpwi(28, 1); a.beq("ev_mousedown");
    a.cmpwi(28, 3); a.beq("ev_keydown");
    a.cmpwi(28, 5); a.beq("ev_keydown"); // autoKey
    a.cmpwi(28, 6); a.beq("ev_update");
    a.b("check_poll");

    // Live auto-refresh poll on idle!
    a.label("check_poll");
    a.callTVector(impOff(40)); // WebPoll()
    a.cmpwi(3, 0);
    a.bne("redraw");
    a.b("ev_loop");

    // updateEvt
    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(25)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(26)); // EndUpdate
    a.b("redraw");

    // =========================================================================
    // KEYBOARD HANDLING (MenuKey Cmd shortcuts, URL Bar editing, WebKey, Scroll)
    // =========================================================================
    a.label("ev_keydown");
    a.lwz(28, kEvtOff + 2, 2);    // evt.message
    a.andi_(28, 28, 0x00FFu);     // r28 = ascii
    a.lhz(29, kEvtOff + 14, 2);   // r29 = modifiers

    // Command key held? (0x0100)
    a.andi_(3, 29, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("key_no_cmd");
    // Cmd+Shift+R: toggle Reader Mode! (Must precede MenuKey so plain Cmd+R still Reloads!)
    a.andi_(3, 29, 0x0200u);
    a.cmpwi(3, 0);
    a.beq("cmd_not_shift_r");
    a.cmpwi(28, 'r'); a.beq("act_reader");
    a.cmpwi(28, 'R'); a.beq("act_reader");
    a.cmpwi(28, 'g'); a.beq("act_find_prev"); // Cmd+Shift+G: Find Previous
    a.cmpwi(28, 'G'); a.beq("act_find_prev");
    a.cmpwi(28, 'i'); a.beq("act_loadimg");   // Cmd+Shift+I: Load Images toggle (plain Cmd+I = Page Info)
    a.cmpwi(28, 'I'); a.beq("act_loadimg");
    a.label("cmd_not_shift_r");
    // Cmd+L: focus & highlight URL bar (classic browser shortcut!)
    a.cmpwi(28, 'l'); a.beq("cmd_focus_url");
    a.cmpwi(28, 'L'); a.beq("cmd_focus_url");
    // URL bar focused clipboard / select-all shortcuts (Cmd+A/C/X/V)
    a.cmpwi(24, 0);
    a.beq("cmd_try_menu");
    a.cmpwi(28, 'a'); a.beq("url_selall");
    a.cmpwi(28, 'A'); a.beq("url_selall");
    a.cmpwi(28, 'c'); a.beq("url_copy");
    a.cmpwi(28, 'C'); a.beq("url_copy");
    a.cmpwi(28, 'x'); a.beq("url_cut");
    a.cmpwi(28, 'X'); a.beq("url_cut");
    a.cmpwi(28, 'v'); a.beq("url_paste");
    a.cmpwi(28, 'V'); a.beq("url_paste");
    a.label("cmd_try_menu");
    // Try MenuKey first (handles Cmd+C/A/Q/R/H/M/T/D/J/[/])!
    a.mr(3, 28);
    a.callTVector(impOff(10)); // MenuKey(ascii)
    a.cmpwi(3, 0);
    a.bne("dispatch_menu");
    // Fallback to WebKey (Cmd+X/V/etc.)
    a.mr(3, 28); a.mr(4, 29);
    a.callTVector(impOff(39)); // WebKey(ascii, mods)
    a.cmpwi(3, 0);
    a.bne("redraw");
    a.b("ev_loop");

    a.label("cmd_focus_url");
    a.li(24, 1);
    a.li(3, 1); a.callTVector(impOff(51)); // WebSetUrlFocus(1)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47));             // WebGetUrlP(&urlBuf)
    a.lbz(25, kUrlBufOff, 2);              // urlLen = urlBuf[0]
    a.li(18, 0);
    a.cmpwi(25, 0);
    a.ble("cmd_focus_url_tick");
    a.li(18, 1);                           // highlight full URL on Cmd+L!
    a.label("cmd_focus_url_tick");
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_selall");
    a.cmpwi(25, 0);
    a.ble("ev_loop");
    a.li(18, 1);
    a.b("redraw");

    a.label("url_copy");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(58));             // WebSetClipboardP(&urlBuf)
    a.b("ev_loop");

    a.label("url_cut");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(58));             // WebSetClipboardP(&urlBuf)
    a.li(25, 0);
    a.stb(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_paste");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(57));             // WebGetClipboardP(&urlBuf)
    a.cmpwi(3, 0);
    a.ble("ev_loop");
    a.lbz(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("key_no_cmd");
    // URL Bar focused?
    a.cmpwi(24, 0);
    a.beq("key_not_url");
    a.cmpwi(28, 13);  a.beq("url_commit"); // Return
    a.cmpwi(28, 3);   a.beq("url_commit"); // Enter
    a.cmpwi(28, 27);  a.beq("url_cancel"); // Escape
    a.cmpwi(28, 8);   a.beq("url_bs");     // Backspace
    a.cmpwi(28, 127); a.beq("url_bs");     // Forward Delete
    a.cmpwi(28, 28);  a.beq("url_desel");  // Left arrow
    a.cmpwi(28, 29);  a.beq("url_desel");  // Right arrow
    a.cmpwi(28, 1);   a.beq("url_desel");  // Home
    a.cmpwi(28, 4);   a.beq("url_desel");  // End
    a.cmpwi(28, 32);  a.blt("ev_loop");
    a.cmpwi(28, 126); a.bgt("ev_loop");
    // If URL is highlighted (urlSelAll != 0), typing replaces it cleanly!
    a.cmpwi(18, 0);
    a.beq("url_type_append");
    a.li(25, 0);
    a.li(18, 0);
    a.label("url_type_append");
    a.cmpwi(25, 195); a.bge("ev_loop");
    // Append char to urlBuf[1 + urlLen], increment urlLen, store urlBuf[0]
    a.addi(4, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.stbx(28, 4, 25);
    a.addi(25, 25, 1);
    a.stb(25, kUrlBufOff, 2);
    a.callTVector(impOff(54));             // refresh caret blink phase
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_desel");
    a.cmpwi(18, 0);
    a.beq("ev_loop");
    a.li(18, 0);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_bs");
    a.cmpwi(18, 0);
    a.beq("url_bs_one");
    // Delete entire highlighted URL!
    a.li(25, 0);
    a.stb(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");
    a.label("url_bs_one");
    a.cmpwi(25, 0); a.ble("ev_loop");
    a.addi(25, 25, -1);
    a.stb(25, kUrlBufOff, 2);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_cancel");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.b("redraw");

    a.label("url_commit");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    // Null-terminate urlBuf[1 + urlLen] and call WebNav(&urlBuf[1])
    a.addi(4, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.li(5, 0);
    a.stbx(5, 4, 25);
    a.addi(3, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.callTVector(impOff(36)); // WebNav
    a.b("redraw");

    a.label("key_not_url");
    // Inline Find bar captures typing while open (Return = next, Shift+Return = prev, Esc = close)
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("key_web");
    a.cmpwi(28, 13);  a.beq("find_ret");
    a.cmpwi(28, 3);   a.beq("find_ret");
    a.cmpwi(28, 27);  a.beq("act_find_close");
    a.cmpwi(28, 8);   a.beq("find_bs");
    a.cmpwi(28, 127); a.beq("find_bs");
    a.cmpwi(28, 32);  a.blt("key_web");
    a.cmpwi(28, 126); a.bgt("key_web");
    a.lbz(5, kFindQueryOff, 2);
    a.cmpwi(5, 60); a.bge("ev_loop");
    a.addi(4, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.stbx(28, 4, 5);
    a.addi(5, 5, 1);
    a.stb(5, kFindQueryOff, 2);
    a.b("find_research");
    a.label("find_bs");
    a.lbz(5, kFindQueryOff, 2);
    a.cmpwi(5, 0); a.ble("ev_loop");
    a.addi(5, 5, -1);
    a.stb(5, kFindQueryOff, 2);
    a.b("find_research");
    a.label("find_ret");
    a.andi_(3, 29, 0x0200u);
    a.cmpwi(3, 0);
    a.bne("act_find_prev");
    a.b("act_find_next");

    a.label("key_web");
    // Forward key to focused HTML <input>/<textarea> via WebKey first!
    a.mr(3, 28); a.mr(4, 29);
    a.callTVector(impOff(39)); // WebKey
    a.cmpwi(3, 0);
    a.bne("redraw");

    // Browser navigation & scroll hotkeys
    a.cmpwi(28, 'q'); a.beq("do_exit");
    a.cmpwi(28, 'Q'); a.beq("do_exit");
    a.cmpwi(28, 27);  a.beq("do_exit");
    a.cmpwi(28, 31);  a.beq("key_down");
    a.cmpwi(28, 30);  a.beq("key_up");
    a.cmpwi(28, 12);  a.beq("key_pgdn");
    a.cmpwi(28, ' '); a.beq("key_pgdn");
    a.cmpwi(28, 11);  a.beq("key_pgup");
    a.cmpwi(28, 1);   a.beq("key_top");
    a.cmpwi(28, 4);   a.beq("key_end");
    a.cmpwi(28, 'b'); a.beq("act_back");
    a.cmpwi(28, 'h'); a.beq("act_home");
    a.cmpwi(28, 'm'); a.beq("act_repo");
    a.cmpwi(28, 'j'); a.beq("act_togjs");
    a.b("ev_loop");

    // =========================================================================
    // MOUSE DOWN HANDLING
    // =========================================================================
    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2); // evt.where
    a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(27)); // FindWindow -> r3 = partCode
    a.mr(28, 3);
    a.cmpwi(28, 1); a.beq("do_menu");   // inMenuBar
    a.cmpwi(28, 6); a.beq("do_goaway"); // inGoAway
    a.cmpwi(28, 4); a.beq("do_drag");   // inDrag
    a.cmpwi(28, 5); a.beq("do_grow");   // inGrow
    a.cmpwi(28, 7); a.beq("do_zoom");   // inZoomIn
    a.cmpwi(28, 8); a.beq("do_zoom");   // inZoomOut
    a.cmpwi(28, 3); a.bne("ev_loop");   // inContent

    // Convert global click to local coords in scratch Point
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort(winPtr)
    a.lwz(3, kEvtOff + 10, 2);
    a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff);
    a.callTVector(impOff(28)); // GlobalToLocal
    a.lha(30, kPtOff + 0, 2);  // r30 = localY
    a.lha(29, kPtOff + 2, 2);  // r29 = localX

    // Toolbar row (localY < 22)?
    a.cmpwi(30, 22);
    a.bge("click_not_tb");
    a.cmpwi(24, 0);
    a.beq("click_tb_dispatch");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_tb_dispatch");
    a.cmpwi(29, 46);  a.blt("act_back");
    a.cmpwi(29, 86);  a.blt("act_fwd");
    a.cmpwi(29, 138); a.blt("act_reload");
    a.cmpwi(29, 184); a.blt("act_home");
    a.cmpwi(29, 252); a.blt("act_repo");
    a.cmpwi(29, 308); a.blt("act_jstest");
    a.cmpwi(29, 358); a.blt("act_togjs");
    a.cmpwi(29, 402); a.blt("act_copy");
    a.cmpwi(29, 436); a.blt("key_up");
    a.cmpwi(29, 470); a.blt("key_down");
    a.cmpwi(29, 528); a.blt("act_reader");
    a.b("ev_loop");

    // URL Bar row (22 <= localY < 42)?
    a.label("click_not_tb");
    a.cmpwi(30, 42);
    a.bge("click_not_url");
    a.cmpwi(24, 0);
    a.bne("click_url_keep");
    a.li(24, 1);
    a.li(3, 1); a.callTVector(impOff(51)); // WebSetUrlFocus(1)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47));             // WebGetUrlP(&urlBuf)
    a.lbz(25, kUrlBufOff, 2);              // urlLen = urlBuf[0]
    a.label("click_url_keep");
    a.li(18, 0);                           // caret at end on single-click (Cmd+A/Cmd+L selects all!)
    a.callTVector(impOff(54));             // TickCount() -> caret solid immediately!
    a.mr(19, 3);
    a.b("redraw");

    // Classic Mac Folder-Tab Strip (42 <= localY < 64)?
    a.label("click_not_url");
    a.cmpwi(30, 64);
    a.bge("click_viewport");
    a.cmpwi(24, 0);
    a.beq("click_tab_bar");
    a.li(24, 0); a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_tab_bar");
    a.cmpwi(29, 6);
    a.blt("ev_loop");
    a.addi(3, 29, -6);
    a.li(4, 140);
    a.divw(28, 3, 4);            // r28 = clicked tab index
    a.mulli(5, 28, 140);
    a.subf(29, 5, 3);            // r29 = localX inside slot (0..139)
    a.lwz(17, kTabCountOff, 2);  // r17 = tabCount
    a.cmpw(28, 17);
    a.blt("click_existing_tab");
    a.bne("ev_loop");
    // Clicked right after last tab: [+] New Tab button?
    a.cmpwi(17, kMaxTabs); a.bge("ev_loop");
    a.cmpwi(29, 24); a.blt("act_newtab");
    a.b("ev_loop");

    a.label("click_existing_tab");
    a.cmpwi(29, 136); a.bge("ev_loop");
    a.cmpwi(17, 1); a.ble("click_tab_switch");
    a.cmpwi(29, 118); a.blt("click_tab_switch");
    a.mr(3, 28);
    a.b("close_tab_r3");
    a.label("click_tab_switch");
    a.mr(3, 28);
    a.b("switch_tab_r3");

    // Web Viewport click / text selection / scrollbar drag!
    a.label("click_viewport");
    // Inline Find bar row (winH-38 <= localY < winH-16) when open
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("click_vp_main");
    a.addi(4, 22, -38);
    a.cmpw(30, 4);
    a.blt("click_vp_main");
    a.addi(4, 22, -16);
    a.cmpw(30, 4);
    a.bge("ev_loop");
    a.cmpwi(24, 0);
    a.beq("click_fb_hit");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0) -> Find field takes focus
    a.label("click_fb_hit");
    a.cmpwi(29, 338); a.blt("redraw");
    a.cmpwi(29, 364); a.blt("act_find_prev");
    a.cmpwi(29, 390); a.blt("act_find_next");
    a.cmpwi(29, 444); a.blt("act_find_close");
    a.b("redraw");
    a.label("click_vp_main");
    a.cmpwi(24, 0);
    a.beq("click_vp_do");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_vp_do");
    a.mr(3, 29); a.addi(4, 30, static_cast<int16_t>(-kVpTopY));
    a.callTVector(impOff(86)); // WebCursorAt(vx, vy)
    emitVpRect(); // SetRect(&vpRect) honoring the Find bar
    a.mr(3, 29); a.mr(4, 30); a.addi(5, 2, kRectOff); a.li(6, 0);
    a.callTVector(impOff(38)); // WebClick(localX, localY, &vpRect, 0)
    a.b("redraw");

    // Menu Bar Selection -> dispatch_menu
    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2);
    a.callTVector(impOff(9)); // MenuSelect(evt.where) -> r3 = (menuID<<16)|item

    a.label("dispatch_menu");
    a.mr(28, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(28, 0); a.beq("ev_loop");
    a.srwi16(29, 28);                      // r29 = menuID
    a.andi_(30, 28, 0xFFFFu);              // r30 = item

    a.cmpwi(29, 128); a.beq("act_home");   // Apple -> About/Home
    a.cmpwi(29, 129); a.beq("m_file");
    a.cmpwi(29, 130); a.beq("m_edit");
    a.cmpwi(29, 131); a.beq("m_go");
    a.cmpwi(29, 132); a.beq("m_bk");
    a.b("ev_loop");

    a.label("m_file");
    a.cmpwi(30, 1); a.beq("act_newtab");
    a.cmpwi(30, 2); a.beq("act_closetab");
    a.cmpwi(30, 4); a.beq("act_home");
    a.cmpwi(30, 5); a.beq("act_reload");
    a.cmpwi(30, 6); a.beq("act_repo");
    a.cmpwi(30, 8); a.beq("do_exit");
    a.b("ev_loop");

    a.label("m_edit");
    a.cmpwi(30, 1); a.beq("act_copy");
    a.cmpwi(30, 2); a.beq("act_selall");
    a.cmpwi(30, 4); a.beq("act_find_open");
    a.cmpwi(30, 5); a.beq("act_find_next");
    a.b("ev_loop");

    a.label("m_bk");
    a.cmpwi(30, 1); a.beq("act_bk_add");
    a.cmpwi(30, 2); a.beq("act_bk_show");
    a.cmpwi(30, 4); a.blt("ev_loop");
    a.addi(3, 30, -4);                     // bookmark index = item - 4
    a.callTVector(impOff(78));             // WebNavBookmark(idx)
    a.b("redraw");

    a.label("m_go");
    a.cmpwi(30, 1); a.beq("act_back");
    a.cmpwi(30, 2); a.beq("act_fwd");
    a.cmpwi(30, 3); a.beq("act_jstest");
    a.cmpwi(30, 4); a.beq("act_console");
    a.cmpwi(30, 5); a.beq("act_togjs");
    a.cmpwi(30, 7); a.beq("act_reader");
    a.cmpwi(30, 8); a.beq("act_viewsrc");
    a.cmpwi(30, 9); a.beq("act_pageinfo");
    a.cmpwi(30, 11); a.beq("act_bk_show");
    a.cmpwi(30, kGoDarkItem); a.beq("act_dark");
    a.cmpwi(30, kGoImgItem); a.beq("act_loadimg");
    a.cmpwi(30, kGoStorageItem); a.beq("act_storage");
    a.b("ev_loop");

    // Window Management (GoAway, DragWindow w/ live XOR frame, GrowWindow, ZoomWindow)
    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(32)); // TrackGoAway
    a.cmpwi(3, 0);
    a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.addi(5, 23, 86);         // &qd.screenBits.bounds
    a.callTVector(impOff(29)); // DragWindow (live dotted gray XOR outline frame!)
    a.b("redraw");

    a.label("do_grow");
    a.addi(3, 2, kBBoxOff); a.li(4, 280); a.li(5, 140); a.mr(6, 26); a.mr(7, 27);
    a.callTVector(impOff(14)); // SetRect(&bBox, minW=280, minH=140, screenW, screenH)
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.addi(5, 2, kBBoxOff);
    a.callTVector(impOff(30)); // GrowWindow -> (newH<<16)|newW
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.andi_(21, 3, 0xFFFFu);   // winW = newW
    a.srwi16(22, 3);           // winH = newH
    a.mr(3, 20); a.mr(4, 21); a.mr(5, 22); a.li(6, 1);
    a.callTVector(impOff(31)); // SizeWindow(winPtr, newW, newH, true)
    a.b("redraw");

    a.label("do_zoom");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.mr(5, 28);
    a.callTVector(impOff(33)); // TrackBox
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2);
    a.mr(4, 28);
    a.li(5, 1);
    a.callTVector(impOff(34)); // ZoomWindow
    // Sync winW/winH from updated winPtr->portRect (+16 top, +18 left, +20 bottom, +22 right)
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("redraw");

    // Browser Action Dispatch
    a.label("act_back");    a.callTVector(impOff(42)); a.b("redraw");
    a.label("act_fwd");     a.callTVector(impOff(43)); a.b("redraw");
    a.label("act_reload");  a.callTVector(impOff(44)); a.b("redraw");
    a.label("act_home");    a.callTVector(impOff(45)); a.b("redraw");
    a.label("act_togjs");   a.callTVector(impOff(46)); a.b("redraw");
    a.label("act_reader");  a.callTVector(impOff(59)); a.b("redraw");
    a.label("act_copy");    a.li(3, 0); a.li(4, 0); a.callTVector(impOff(49)); a.b("redraw");
    a.label("act_selall");  a.callTVector(impOff(50)); a.b("redraw");
    a.label("act_repo");    a.addi(3, 2, cRepoUrl); a.callTVector(impOff(36)); a.b("redraw");
    a.label("act_jstest");  a.addi(3, 2, cJsUrl);   a.callTVector(impOff(36)); a.b("redraw");
    a.label("act_console"); a.addi(3, 2, cConUrl);  a.callTVector(impOff(36)); a.b("redraw");

    // Multi-Tab Actions (New Tab Cmd+T, Switch Tab, Close Tab Cmd+W)
    a.label("act_newtab");
    a.lwz(17, kTabCountOff, 2);
    a.cmpwi(17, kMaxTabs);
    a.bge("ev_loop");
    emitSyncActiveTab();
    a.stw(17, kActiveTabOff, 2); // activeTab = old tabCount
    a.addi(3, 17, 1);
    a.stw(3, kTabCountOff, 2);   // ++tabCount
    a.addi(3, 2, cHomeUrl);
    a.callTVector(impOff(36));   // WebNav("about:home")
    a.li(3, 0); a.callTVector(impOff(64)); // WebSetScrollY(0)
    a.b("redraw");

    // View Page Source (Cmd+U) / Page Info (Cmd+I): open host-built HTML in a NEW folder tab
    // (built from the current page BEFORE switching; reuses the active tab when 6 tabs are open).
    auto emitOpenGeneratedTab = [&](const std::string& lbl, int importIdx) {
        a.label(lbl);
        a.lwz(17, kTabCountOff, 2);
        a.cmpwi(17, kMaxTabs);
        a.bge(lbl + "_build");
        emitSyncActiveTab();
        a.lwz(17, kTabCountOff, 2);
        a.stw(17, kActiveTabOff, 2); // activeTab = old tabCount
        a.addi(3, 17, 1);
        a.stw(3, kTabCountOff, 2);   // ++tabCount
        a.label(lbl + "_build");
        a.callTVector(impOff(importIdx));
        a.li(3, 0); a.callTVector(impOff(64)); // WebSetScrollY(0)
        a.b("redraw");
    };
    emitOpenGeneratedTab("act_viewsrc", 68);
    emitOpenGeneratedTab("act_pageinfo", 69);
    emitOpenGeneratedTab("act_bk_show", 79);  // Go -> Bookmarks... (about:bookmarks page)
    emitOpenGeneratedTab("act_storage", 85);  // Go -> Cookies & Storage... (about:storage page)

    // Bookmarks: Cmd+D adds current page + appends it live to the Bookmarks menu
    a.label("act_bk_add");
    a.callTVector(impOff(75));             // WebAddBookmark() -> new index or -1 (duplicate)
    a.cmpwi(3, 0);
    a.blt("redraw");
    a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(77));             // WebBookmarkTitleP(idx, &title)
    a.lwz(3, kBkMenuOff, 2); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(6));              // AppendMenu(bkMenu, title)
    a.b("redraw");

    // Go -> Prefer Dark Mode: toggle prefers-color-scheme + live checkmark
    a.label("act_dark");
    a.callTVector(impOff(81));             // WebPrefersDarkMode()
    a.li(28, 1);
    a.cmpwi(3, 0);
    a.beq("act_dark_set");
    a.li(28, 0);
    a.label("act_dark_set");
    a.mr(3, 28);
    a.callTVector(impOff(80));             // WebSetPrefersDarkMode(new)
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoDarkItem); a.mr(5, 28);
    a.callTVector(impOff(82));             // CheckItem
    a.b("redraw");

    // Go -> Load Images: text-only browsing toggle + live checkmark
    a.label("act_loadimg");
    a.callTVector(impOff(84));             // WebLoadImages()
    a.li(28, 1);
    a.cmpwi(3, 0);
    a.beq("act_loadimg_set");
    a.li(28, 0);
    a.label("act_loadimg_set");
    a.mr(3, 28);
    a.callTVector(impOff(83));             // WebSetLoadImages(new)
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoImgItem); a.mr(5, 28);
    a.callTVector(impOff(82));             // CheckItem
    a.b("redraw");

    // Inline Find-in-Page actions
    a.label("act_find_open");
    a.li(3, 1);
    a.stw(3, kFindOpenOff, 2);
    a.cmpwi(24, 0);
    a.beq("find_research");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0) -> Find field takes keyboard focus
    a.label("find_research");
    a.lbz(5, kFindQueryOff, 2);
    a.addi(4, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.li(6, 0);
    a.stbx(6, 4, 5);                       // NUL-terminate query
    a.addi(3, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.callTVector(impOff(70));             // WebFindInPage(query) (empty query clears highlights)
    a.b("redraw");

    a.label("act_find_next");
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("act_find_open");
    a.lbz(3, kFindQueryOff, 2);
    a.cmpwi(3, 0);
    a.beq("redraw");
    a.callTVector(impOff(71));             // WebFindNext()
    a.b("redraw");

    a.label("act_find_prev");
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("act_find_open");
    a.lbz(3, kFindQueryOff, 2);
    a.cmpwi(3, 0);
    a.beq("redraw");
    a.callTVector(impOff(72));             // WebFindPrev()
    a.b("redraw");

    a.label("act_find_close");
    a.li(3, 0);
    a.stw(3, kFindOpenOff, 2);
    a.callTVector(impOff(73));             // WebFindClear()
    a.b("redraw");

    // Switch to tab index in r3
    a.label("switch_tab_r3");
    a.mr(29, 3);                 // r29 = target tab index
    a.lwz(28, kActiveTabOff, 2);
    a.cmpw(29, 28);
    a.beq("ev_loop");
    emitSyncActiveTab();
    a.stw(29, kActiveTabOff, 2);
    a.label("restore_active_tab");
    a.lwz(29, kActiveTabOff, 2);
    a.mulli(3, 29, kTabStride);
    a.addi(4, 2, kTabSlotsOff);
    a.add(30, 4, 3);             // r30 = &tabSlots[activeTab]
    a.mr(3, 30);                 // slot->urlC
    a.callTVector(impOff(36));   // WebNav(slot->urlC)
    a.lwz(3, 304, 30);           // slot->scrollY
    a.callTVector(impOff(64));   // WebSetScrollY(slot->scrollY)
    a.lwz(28, 308, 30);          // wantReader = slot->readerOn
    a.callTVector(impOff(60));   // curReader = WebIsReaderMode()
    a.cmpw(3, 28);
    a.beq("redraw");
    a.callTVector(impOff(59));   // WebToggleReader() to match tab's saved Reader state!
    a.b("redraw");

    // Close active tab (Cmd+W) or tab index in r3
    a.label("act_closetab");
    a.lwz(3, kActiveTabOff, 2);
    a.label("close_tab_r3");
    a.mr(29, 3);                 // r29 = delIdx
    a.lwz(17, kTabCountOff, 2);
    a.cmpwi(17, 1);
    a.ble("do_exit");            // Closing last tab exits cleanly!
    emitSyncActiveTab();
    // Shift slots [delIdx+1 .. tabCount-1] left by 1 slot via BlockMoveData!
    a.addi(28, 29, 1);           // nextIdx = delIdx + 1
    a.subf(5, 28, 17);           // trailingCount = tabCount - (delIdx + 1)
    a.cmpwi(5, 0);
    a.ble("close_tab_noshift");
    a.mulli(5, 5, kTabStride);   // byteCount
    a.mulli(3, 28, kTabStride);
    a.addi(6, 2, kTabSlotsOff);
    a.add(3, 6, 3);              // srcPtr = &tabSlots[delIdx + 1]
    a.mulli(4, 29, kTabStride);
    a.add(4, 6, 4);              // dstPtr = &tabSlots[delIdx]
    a.callTVector(impOff(66));   // BlockMoveData(src, dst, bytes)
    a.label("close_tab_noshift");
    a.addi(17, 17, -1);
    a.stw(17, kTabCountOff, 2);  // --tabCount
    a.lwz(28, kActiveTabOff, 2);
    a.cmpw(29, 28);
    a.bge("close_tab_clamp");
    a.addi(28, 28, -1);          // closed a tab to the left -> shift activeTab left
    a.label("close_tab_clamp");
    a.cmpw(28, 17);
    a.blt("close_tab_store");
    a.addi(28, 17, -1);
    a.label("close_tab_store");
    a.stw(28, kActiveTabOff, 2);
    a.b("restore_active_tab");

    a.label("key_up");   a.li(3, -36);    a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_down"); a.li(3,  36);    a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_pgup"); a.li(3, -180);   a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_pgdn"); a.li(3,  180);   a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_top");  a.li(3, -30000); a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_end");  a.li(3,  30000); a.callTVector(impOff(41)); a.b("redraw");

    a.label("do_exit");
    a.callTVector(impOff(35)); // ExitToShell
    a.blr();

    if (!a.resolve()) return false;

    // 4. Assemble genuine Apple PEF ('Joy!peff', 'pwpc') binary container
    std::vector<uint8_t> codeRaw;
    codeRaw.reserve(a.code.size() * 4u);
    for (uint32_t w : a.code) pushPEFBE32(codeRaw, w);

    std::string strTbl;
    auto addLdrStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s);
        strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addLdrStr("InterfaceLib");
    std::vector<uint32_t> symNameOffs;
    symNameOffs.reserve(imps.size());
    for (const auto& imp : imps) symNameOffs.push_back(addLdrStr(imp.name));

    // Relocations on section 1:
    //   0x4600: DSC2 (RelocTVector8, run=1) at +0 (main TVector)
    //   0x4A00 | (imps.size() - 1): SYMR (RelocImportRun) at +8..
    std::vector<uint16_t> relocs = {
        0x4600u,
        static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))
    };

    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u);                         // mainSection = 1
    pushPEFBE32(ldr, 0u);                         // mainOffset = 0
    pushPEFBE32(ldr, 0xFFFFFFFFu);                // initSection = -1
    pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu);                // termSection = -1
    pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u);                         // importedLibraryCount = 1
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u);                         // relocSectionCount = 1
    pushPEFBE32(ldr, relocInstrOff);
    pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);

    // 1 Imported Library Entry (24 bytes)
    pushPEFBE32(ldr, libNameOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);

    // Import Symbol Table (4 bytes each)
    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].cls) << 24) | (symNameOffs[i] & 0x00FFFFFFu));
    }

    // Relocation Header for Section 1 (12 bytes)
    pushPEFBE16(ldr, 1u);
    pushPEFBE16(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(relocs.size()));
    pushPEFBE32(ldr, 0u);

    for (uint16_t r : relocs) pushPEFBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(data.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG1);
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG2);
    pushPEFBE32(outDataFork, PEFLoader::ARCH_PWPC);
    pushPEFBE32(outDataFork, 1u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE16(outDataFork, 3u); // sectionCount
    pushPEFBE16(outDataFork, 2u); // instSectionCount
    pushPEFBE32(outDataFork, 0u);

    auto pushSecHdr = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushPEFBE32(outDataFork, 0xFFFFFFFFu);
        pushPEFBE32(outDataFork, 0u);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, off);
        outDataFork.push_back(kind);
        outDataFork.push_back(1);
        outDataFork.push_back(4);
        outDataFork.push_back(0);
    };
    pushSecHdr(static_cast<uint32_t>(codeRaw.size()), codeOff, kPEFCodeSection);
    pushSecHdr(static_cast<uint32_t>(data.size()),    dataOff, kPEFUnpackedDataSection);
    pushSecHdr(static_cast<uint32_t>(ldr.size()),     ldrOff,  kPEFLoaderSection);

    outDataFork.resize(codeOff, 0);
    outDataFork.insert(outDataFork.end(), codeRaw.begin(), codeRaw.end());
    outDataFork.resize(dataOff, 0);
    outDataFork.insert(outDataFork.end(), data.begin(), data.end());
    outDataFork.resize(ldrOff, 0);
    outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    // 5. Build Resource Fork: 'cfrg' ID 0 + 'HRES' ID 0 + 'SIZE' ID -1
    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1); // memberCount = 1
    const std::string fragName = "MacWeb (PPC)";
    uint16_t memberSize = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u);
    pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); // usage = kApplicationCFrag
    cfrg.push_back(1); // where = kDataForkCFragLocator
    pushPEFBE32(cfrg, 0u);
    pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u);
    pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, memberSize);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + memberSize) cfrg.push_back(0);

    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, "MacWeb (PPC)");
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    // SIZE -1: flags (acceptSuspendResume | is32BitCompatible | doesActivateOnFGSwitch = 0x5880), pref=4MB, min=2MB
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u);
    pushPEFBE32(sizeRes, 4u * 1024u * 1024u);
    pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");

    return true;
}

// Built-in PowerPC 60 FPS Bouncing Color Spheres Demo
bool buildBouncePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf", kPEFTVectorSymbol},      // 0
        {"InitFonts", kPEFTVectorSymbol},     // 1
        {"InitWindows", kPEFTVectorSymbol},   // 2
        {"InitMenus", kPEFTVectorSymbol},     // 3
        {"InitCursor", kPEFTVectorSymbol},    // 4
        {"NewCWindow", kPEFTVectorSymbol},    // 5
        {"SetPort", kPEFTVectorSymbol},       // 6
        {"SetRect", kPEFTVectorSymbol},       // 7
        {"EraseRect", kPEFTVectorSymbol},     // 8
        {"PaintOval", kPEFTVectorSymbol},     // 9
        {"FrameOval", kPEFTVectorSymbol},     // 10
        {"RGBForeColor", kPEFTVectorSymbol},  // 11
        {"WaitNextEvent", kPEFTVectorSymbol}, // 12
        {"FindWindow", kPEFTVectorSymbol},    // 13
        {"DragWindow", kPEFTVectorSymbol},    // 14
        {"TrackGoAway", kPEFTVectorSymbol},   // 15
        {"ExitToShell", kPEFTVectorSymbol},   // 16
        {"qd", kPEFDataSymbol},               // 17
    };
    auto impOff = [](int i) -> int16_t { return static_cast<int16_t>(8 + i * 4); };

    constexpr int16_t kEvtOff = 128, kRectOff = 144, kHitOff = 152, kRgbOff = 160;
    std::vector<uint8_t> data(192, 0);
    auto putRgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        data[off] = r >> 8; data[off+1] = r & 0xFF;
        data[off+2] = g >> 8; data[off+3] = g & 0xFF;
        data[off+4] = b >> 8; data[off+5] = b & 0xFF;
    };
    putRgb(kRgbOff + 0,  0x0000, 0x0000, 0x0000);
    putRgb(kRgbOff + 8,  0x2222, 0x6666, 0xEEEE);
    putRgb(kRgbOff + 16, 0xEEEE, 0x3333, 0x4444);
    int16_t sTitle = static_cast<int16_t>(data.size());
    std::string title = "Bounce (PowerPC Native)";
    data.push_back(static_cast<uint8_t>(title.size()));
    data.insert(data.end(), title.begin(), title.end());
    data.push_back(0);
    while (data.size() & 3u) data.push_back(0);

    // r20=win, r21=x1, r22=y1, r23=qd, r24=vx1, r25=vy1, r26=x2, r27=y2, r28=vx2, r29=vy2
    PPCAsm a;
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(23, impOff(17), 2);
    a.addi(3, 23, 202); a.callTVector(impOff(0));
    a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));
    a.addi(3, 2, kRectOff); a.li(4, 90); a.li(5, 64); a.li(6, 490); a.li(7, 364);
    a.callTVector(impOff(7));
    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(5)); a.mr(20, 3); a.callTVector(impOff(6));

    a.li(21, 60);  a.li(22, 50);  a.li(24, 4);  a.li(25, 3);
    a.li(26, 260); a.li(27, 170); a.li(28, -3); a.li(29, 4);

    a.label("frame");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.li(6, 400); a.li(7, 300);
    a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(8));

    auto stepAndDrawBall = [&](uint32_t rx, uint32_t ry, uint32_t rvx, uint32_t rvy, int16_t rgbOff, const std::string& pfx) {
        a.add(rx, rx, rvx); a.add(ry, ry, rvy);
        a.cmpwi(rx, 4);   a.bge(pfx + "x0"); a.neg(rvx, rvx); a.li(rx, 4);   a.label(pfx + "x0");
        a.cmpwi(rx, 356); a.ble(pfx + "x1"); a.neg(rvx, rvx); a.li(rx, 356); a.label(pfx + "x1");
        a.cmpwi(ry, 4);   a.bge(pfx + "y0"); a.neg(rvy, rvy); a.li(ry, 4);   a.label(pfx + "y0");
        a.cmpwi(ry, 256); a.ble(pfx + "y1"); a.neg(rvy, rvy); a.li(ry, 256); a.label(pfx + "y1");
        a.addi(3, 2, static_cast<int16_t>(kRgbOff + rgbOff)); a.callTVector(impOff(11));
        a.addi(3, 2, kRectOff); a.mr(4, rx); a.mr(5, ry); a.addi(6, rx, 40); a.addi(7, ry, 40);
        a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(9));
        a.addi(3, 2, kRgbOff); a.callTVector(impOff(11));
        a.addi(3, 2, kRectOff); a.callTVector(impOff(10));
    };
    stepAndDrawBall(21, 22, 24, 25, 8,  "b1_");
    stepAndDrawBall(26, 27, 28, 29, 16, "b2_");

    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(12));
    a.cmpwi(3, 0); a.beq("frame");
    a.lhz(3, kEvtOff, 2);
    a.cmpwi(3, 3); a.beq("do_key");
    a.cmpwi(3, 1); a.bne("frame");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitOff); a.callTVector(impOff(13));
    a.cmpwi(3, 6); a.beq("do_goaway");
    a.cmpwi(3, 4); a.bne("frame");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(14)); a.b("frame");
    a.label("do_goaway");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.callTVector(impOff(15));
    a.cmpwi(3, 0); a.bne("do_exit"); a.b("frame");
    a.label("do_key");
    a.lwz(3, kEvtOff + 2, 2); a.andi_(3, 3, 0xFFu);
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.b("frame");
    a.label("do_exit");
    a.callTVector(impOff(16)); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Bounce (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =========================================================================
// Built-in Iconic 1994 Power Macintosh Flagship: Graphing Calculator (PPC)!
// Genuine 32-bit Big-Endian PowerPC IEEE-754 FPU + MathLib 3D Shaded Surface
// (Ripple z=sin(r)/r, Waves sin(x)*cos(y), Saddle (x^2-y^2)/2, 2D Plot)
// with Painter's-order shaded facets, 3D axes, mouse-drag rotation & Auto-Spin!
// =========================================================================
bool buildGraphingCalcPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",       kPEFTVectorSymbol}, // 0
        {"InitFonts",      kPEFTVectorSymbol}, // 1
        {"InitWindows",    kPEFTVectorSymbol}, // 2
        {"InitMenus",      kPEFTVectorSymbol}, // 3
        {"InitCursor",     kPEFTVectorSymbol}, // 4
        {"NewMenu",        kPEFTVectorSymbol}, // 5
        {"AppendMenu",     kPEFTVectorSymbol}, // 6
        {"InsertMenu",     kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",    kPEFTVectorSymbol}, // 8
        {"MenuSelect",     kPEFTVectorSymbol}, // 9
        {"MenuKey",        kPEFTVectorSymbol}, // 10
        {"HiliteMenu",     kPEFTVectorSymbol}, // 11
        {"NewCWindow",     kPEFTVectorSymbol}, // 12
        {"SetPort",        kPEFTVectorSymbol}, // 13
        {"SetRect",        kPEFTVectorSymbol}, // 14
        {"EraseRect",      kPEFTVectorSymbol}, // 15
        {"PaintRect",      kPEFTVectorSymbol}, // 16
        {"FrameRect",      kPEFTVectorSymbol}, // 17
        {"PaintRoundRect", kPEFTVectorSymbol}, // 18
        {"FrameRoundRect", kPEFTVectorSymbol}, // 19
        {"MoveTo",         kPEFTVectorSymbol}, // 20
        {"LineTo",         kPEFTVectorSymbol}, // 21
        {"PenSize",        kPEFTVectorSymbol}, // 22
        {"RGBForeColor",   kPEFTVectorSymbol}, // 23
        {"TextFont",       kPEFTVectorSymbol}, // 24
        {"TextSize",       kPEFTVectorSymbol}, // 25
        {"DrawString",     kPEFTVectorSymbol}, // 26
        {"PaintPoly",      kPEFTVectorSymbol}, // 27
        {"FramePoly",      kPEFTVectorSymbol}, // 28
        {"NewPtr",         kPEFTVectorSymbol}, // 29
        {"NewHandle",      kPEFTVectorSymbol}, // 30
        {"WaitNextEvent",  kPEFTVectorSymbol}, // 31
        {"BeginUpdate",    kPEFTVectorSymbol}, // 32
        {"EndUpdate",      kPEFTVectorSymbol}, // 33
        {"FindWindow",     kPEFTVectorSymbol}, // 34
        {"GlobalToLocal",  kPEFTVectorSymbol}, // 35
        {"DragWindow",     kPEFTVectorSymbol}, // 36
        {"TrackGoAway",    kPEFTVectorSymbol}, // 37
        {"TrackBox",       kPEFTVectorSymbol}, // 38
        {"ZoomWindow",     kPEFTVectorSymbol}, // 39
        {"GetMouse",       kPEFTVectorSymbol}, // 40
        {"Button",         kPEFTVectorSymbol}, // 41
        {"ExitToShell",    kPEFTVectorSymbol}, // 42
        {"sin",            kPEFTVectorSymbol}, // 43
        {"cos",            kPEFTVectorSymbol}, // 44
        {"sqrt",           kPEFTVectorSymbol}, // 45
        {"exp",            kPEFTVectorSymbol}, // 46
        {"sprintf",        kPEFTVectorSymbol}, // 47
        {"strlen",         kPEFTVectorSymbol}, // 48
        {"Microseconds",   kPEFTVectorSymbol}, // 49
        {"qd",             kPEFDataSymbol},    // 50
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kGridN     = 20;   // 20x20 = 400 shaded 3D quads, 21x21 = 441 vertices!
    constexpr int16_t kVtxStride = 21;
    constexpr int16_t kToolbarH  = 32;
    constexpr int16_t kStatusH   = 22;

    // RTOC Data Layout (all doubles 8-byte aligned; fits comfortably in <2.2 KB)
    constexpr int16_t kYawOff         = 224;
    constexpr int16_t kPitchOff       = 232;
    constexpr int16_t kCosYOff        = 240;
    constexpr int16_t kSinYOff        = 248;
    constexpr int16_t kCosPOff        = 256;
    constexpr int16_t kSinPOff        = 264;
    constexpr int16_t kCenterXOff     = 272;
    constexpr int16_t kCenterYOff     = 280;
    constexpr int16_t kFocalOff       = 288;
    constexpr int16_t kSpinStepOff    = 296;
    constexpr int16_t kDragScaleXOff  = 304;
    constexpr int16_t kDragScaleYOff  = 312;
    constexpr int16_t kPitchMinOff    = 320;
    constexpr int16_t kPitchMaxOff    = 328;
    constexpr int16_t kRadToDegOff    = 336;
    constexpr int16_t kTwoPiOff       = 344;
    constexpr int16_t kZeroOff        = 352;
    constexpr int16_t kHalfOff        = 360;
    constexpr int16_t kQuarterOff     = 368;
    constexpr int16_t kCamDistOff     = 376;
    constexpr int16_t kDomainMinOff   = 384;
    constexpr int16_t kDomainStepOff  = 392;
    constexpr int16_t kEpsOff         = 400;
    constexpr int16_t kRippleAmpOff   = 408;
    constexpr int16_t kWaveFreqOff    = 416;
    constexpr int16_t kWaveAmpOff     = 424;
    constexpr int16_t kSaddleScaleOff = 432;
    constexpr int16_t kColorBiasOff   = 440;
    constexpr int16_t kColorScaleOff  = 448;
    constexpr int16_t kLightScaleOff  = 456;
    constexpr int16_t kPlotMinXOff    = 464;
    constexpr int16_t kPlotStepXOff   = 472;
    constexpr int16_t kThreeOff       = 480;
    constexpr int16_t kPlotAmpYOff    = 488;
    constexpr int16_t kPlotScaleXOff  = 496;
    constexpr int16_t kIntBiasOff     = 504;
    constexpr int16_t kIntTmpOff      = 512;
    constexpr int16_t kFctTmpOff      = 520;
    constexpr int16_t kAxisLenOff     = 528;
    constexpr int16_t kAxisZLenOff    = 536;
    constexpr int16_t kInitYawOff     = 544;
    constexpr int16_t kInitPitchOff   = 552;
    constexpr int16_t kFocalScaleOff  = 560;
    constexpr int16_t kNudgeYawOff    = 568;
    constexpr int16_t kNudgePitchOff  = 576;

    constexpr int16_t kEvtOff         = 592; // 16B
    constexpr int16_t kRectOff        = 608; // 8B
    constexpr int16_t kPtOff          = 616; // 4B
    constexpr int16_t kHitWinOff      = 620; // 4B
    constexpr int16_t kT0Off          = 624; // 8B
    constexpr int16_t kT1Off          = 632; // 8B
    constexpr int16_t kLastDragXOff   = 640; // 4B
    constexpr int16_t kLastDragYOff   = 644; // 4B
    constexpr int16_t kAxisOriginOff  = 648; // 4B packed Point
    constexpr int16_t kIxStartOff     = 652; // 4B
    constexpr int16_t kIxStepOff      = 656; // 4B
    constexpr int16_t kIyStartOff     = 660; // 4B
    constexpr int16_t kIyStepOff      = 664; // 4B
    constexpr int16_t kHudBufOff      = 672; // 128B Pascal string
    constexpr int16_t kPalOff         = 800; // 64 x 8B = 512B smooth height+lighting gradient

    constexpr int16_t kColBgOff        = 1312;
    constexpr int16_t kColToolbarOff   = 1320;
    constexpr int16_t kColWireOff      = 1328;
    constexpr int16_t kColBtnActiveOff = 1336;
    constexpr int16_t kColWhiteOff     = 1344;
    constexpr int16_t kColBlackOff     = 1352;
    constexpr int16_t kColGridOff      = 1360;
    constexpr int16_t kColAxisXOff     = 1368;
    constexpr int16_t kColAxisYOff     = 1376;
    constexpr int16_t kColAxisZOff     = 1384;
    constexpr int16_t kColCurve2DOff   = 1392;
    constexpr int16_t kColBtnFillOff   = 1400;
    constexpr int16_t kColHairlineOff  = 1408;

    std::vector<uint8_t> data(1416, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    auto putU32 = [&](int16_t off, uint32_t v) {
        data[static_cast<size_t>(off + 0)] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        data[static_cast<size_t>(off + 1)] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[static_cast<size_t>(off + 2)] = static_cast<uint8_t>((v >> 8)  & 0xFFu);
        data[static_cast<size_t>(off + 3)] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putRGB = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        uint16_t r16 = static_cast<uint16_t>(r * 257u);
        uint16_t g16 = static_cast<uint16_t>(g * 257u);
        uint16_t b16 = static_cast<uint16_t>(b * 257u);
        data[static_cast<size_t>(off + 0)] = static_cast<uint8_t>(r16 >> 8);
        data[static_cast<size_t>(off + 1)] = static_cast<uint8_t>(r16 & 0xFFu);
        data[static_cast<size_t>(off + 2)] = static_cast<uint8_t>(g16 >> 8);
        data[static_cast<size_t>(off + 3)] = static_cast<uint8_t>(g16 & 0xFFu);
        data[static_cast<size_t>(off + 4)] = static_cast<uint8_t>(b16 >> 8);
        data[static_cast<size_t>(off + 5)] = static_cast<uint8_t>(b16 & 0xFFu);
    };

    putDouble(kYawOff,         0.62);
    putDouble(kPitchOff,       0.48);
    putDouble(kInitYawOff,     0.62);
    putDouble(kInitPitchOff,   0.48);
    putDouble(kSpinStepOff,    0.045);
    putDouble(kDragScaleXOff,  0.014);
    putDouble(kDragScaleYOff,  0.011);
    putDouble(kPitchMinOff,    0.14);
    putDouble(kPitchMaxOff,    1.36);
    putDouble(kRadToDegOff,    57.29577951308232);
    putDouble(kTwoPiOff,       6.283185307179586);
    putDouble(kZeroOff,        0.0);
    putDouble(kHalfOff,        0.5);
    putDouble(kQuarterOff,     0.25);
    putDouble(kCamDistOff,     18.5);
    putDouble(kDomainMinOff,  -6.5);
    putDouble(kDomainStepOff,  13.0 / static_cast<double>(kGridN));
    putDouble(kEpsOff,         0.0001);
    putDouble(kRippleAmpOff,   3.2);
    putDouble(kWaveFreqOff,    0.58);
    putDouble(kWaveAmpOff,     1.8);
    putDouble(kSaddleScaleOff, 0.056);
    putDouble(kColorBiasOff,   24.0);
    putDouble(kColorScaleOff,  13.5);
    putDouble(kLightScaleOff,  0.55);
    putDouble(kPlotMinXOff,   -6.283185307179586);
    putDouble(kPlotStepXOff,   12.566370614359172 / 220.0);
    putDouble(kThreeOff,       3.0);
    putDouble(kPlotAmpYOff,    105.0);
    putDouble(kPlotScaleXOff,  46.0);
    putDouble(kAxisLenOff,     8.4);
    putDouble(kAxisZLenOff,    4.6);
    putDouble(kFocalScaleOff,  1.04);
    putDouble(kNudgeYawOff,    0.12);
    putDouble(kNudgePitchOff,  0.08);
    putU32(kIntBiasOff + 0, 0x43300000u);
    putU32(kIntBiasOff + 4, 0x80000000u);
    putU32(kIntTmpOff + 0,  0x43300000u);

    // Populate 64-entry vibrant PowerMac NuCalc elevation+lighting gradient palette!
    struct Stop { double t; uint8_t r, g, b; };
    const Stop stops[] = {
        {0.00,  22,  34, 122}, // Deep midnight royal indigo (low troughs)
        {0.20,  28, 108, 214}, // Electric sapphire blue
        {0.40,  24, 194, 208}, // Luminous cyan-teal
        {0.58,  52, 218, 118}, // Crisp emerald green
        {0.75, 246, 206,  38}, // Warm goldenrod
        {0.90, 252,  98,  42}, // Vivid coral-vermilion
        {1.00, 255, 224, 244}, // Specular radiant peak highlight
    };
    for (int i = 0; i < 64; ++i) {
        double t = static_cast<double>(i) / 63.0;
        size_t s = 0;
        while (s + 2 < sizeof(stops) / sizeof(stops[0]) && t > stops[s + 1].t) ++s;
        double f = (t - stops[s].t) / std::max(1e-6, stops[s + 1].t - stops[s].t);
        f = std::clamp(f, 0.0, 1.0);
        uint8_t r = static_cast<uint8_t>(std::round(stops[s].r + (stops[s + 1].r - stops[s].r) * f));
        uint8_t g = static_cast<uint8_t>(std::round(stops[s].g + (stops[s + 1].g - stops[s].g) * f));
        uint8_t b = static_cast<uint8_t>(std::round(stops[s].b + (stops[s + 1].b - stops[s].b) * f));
        putRGB(static_cast<int16_t>(kPalOff + i * 8), r, g, b);
    }

    putRGB(kColBgOff,         16,  22,  38);
    putRGB(kColToolbarOff,   234, 234, 238);
    putRGB(kColWireOff,       18,  28,  48);
    putRGB(kColBtnActiveOff,  36,  98, 206);
    putRGB(kColWhiteOff,     255, 255, 255);
    putRGB(kColBlackOff,       0,   0,   0);
    putRGB(kColGridOff,       38,  54,  84);
    putRGB(kColAxisXOff,     112, 184, 255);
    putRGB(kColAxisYOff,      96, 236, 168);
    putRGB(kColAxisZOff,     255, 218,  92);
    putRGB(kColCurve2DOff,    56, 240, 255);
    putRGB(kColBtnFillOff,   250, 250, 252);
    putRGB(kColHairlineOff,  120, 124, 134);

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sTitle    = addPStr("Graphing Calculator (PowerPC 3D FPU)");
    int16_t sMApple   = addPStr("\x14");
    int16_t sMAppleIt = addPStr("About Graphing Calculator (PPC)...");
    int16_t sMFile    = addPStr("File");
    int16_t sMFileIt  = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMEq      = addPStr("Equation");
    int16_t sMEqIt    = addPStr("Ripple: z=sin(r)/r/1;Waves: sin(x)*cos(y)/2;Saddle: (x^2-y^2)/2/3;2D Plot: sin(x)+0.5cos(3x)/4");
    int16_t sMView    = addPStr("View");
    int16_t sMViewIt  = addPStr("Toggle Auto-Spin/S;Reset Angles/R");

    int16_t sBRipple  = addPStr("1:Ripple");
    int16_t sBWaves   = addPStr("2:Waves");
    int16_t sBSaddle  = addPStr("3:Saddle");
    int16_t sB2D      = addPStr("4:2D Plot");
    int16_t sBSpin    = addPStr("Spin");
    int16_t sBReset   = addPStr("Reset");
    int16_t sAxisX    = addPStr("X");
    int16_t sAxisY    = addPStr("Y");
    int16_t sAxisZ    = addPStr("Z");
    int16_t sPlotLbl  = addPStr("2D Plot: y = sin(x) + 0.5*cos(3x)");

    int16_t cEq0      = addCStr("z = sin(r)/r");
    int16_t cEq1      = addCStr("z = sin(x)*cos(y)");
    int16_t cEq2      = addCStr("z = (x^2 - y^2)/2");
    int16_t cEq3      = addCStr("y = sin(x) + 0.5*cos(3x)");
    int16_t cOn       = addCStr("ON");
    int16_t cOff      = addCStr("OFF");
    int16_t cHudFmt   = addCStr("%s  |  Yaw:%d deg  Pitch:%d deg  |  Spin:%s  |  %dms (%d FPS)  |  Drag to Rotate");

    // Emit genuine 32-bit Big-Endian PowerPC FPU + QuickDraw code!
    // Non-volatile register map:
    //   r16 = dragging (0/1), r17 = autoSpin (0/1), r18 = eqMode (0..3)
    //   r19 = vtxBase (441 * 16B on heap), r20 = winPtr, r21 = winW, r22 = winH
    //   r23 = qdBase, r24 = polyH (reusable 30B Polygon Handle)
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Helper: signed 32-bit int in reg `rIn` -> IEEE-754 double in `fOut` (uses scratch `rTmp`, `fBias`)
    auto emitIntToDouble = [&](uint32_t fOut, uint32_t rIn, uint32_t rTmp, uint32_t fBias) {
        a.xoris(rTmp, rIn, 0x8000u);
        a.stw(rTmp, static_cast<int16_t>(kIntTmpOff + 4), 2);
        a.lfd(fOut, kIntTmpOff, 2);
        a.fsub(fOut, fOut, fBias);
    };
    // Helper: IEEE-754 double in `fIn` -> signed 32-bit int in `rOut` via genuine PPC `fctiwz`!
    auto emitDoubleToInt = [&](uint32_t rOut, uint32_t fIn, uint32_t fTmp) {
        a.fctiwz(fTmp, fIn);
        a.stfd(fTmp, kFctTmpOff, 2);
        a.lwz(rOut, static_cast<int16_t>(kFctTmpOff + 4), 2);
    };

    // Toolbox Init
    a.lwz(23, impOff(50), 2); // qdBase
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(29, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 29); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMEq,    sMEqIt);
    addMenu(131, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // Allocate vertex buffer (441 * 16 = 7056 -> 7168 B) and reusable 5-point Polygon Handle (30 B)
    a.li(3, 7168); a.callTVector(impOff(29)); // NewPtr
    a.mr(19, 3);
    a.li(3, 30);   a.callTVector(impOff(30)); // NewHandle
    a.mr(24, 3);

    // Compute centered window geometry from qd.screenBits.bounds
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40);
    a.addi(22, 30, -64);
    a.cmpwi(21, 760); a.ble("gc_w_ok"); a.li(21, 760); a.label("gc_w_ok");
    a.cmpwi(22, 540); a.ble("gc_h_ok"); a.li(22, 540); a.label("gc_h_ok");

    a.subf(3, 21, 29); a.srwi(3, 3, 1); // left = (screenW - winW)/2
    a.mr(4, 3);
    a.li(5, 44);
    a.add(6, 3, 21);
    a.addi(7, 22, 44);
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    // Initialize reusable Polygon header: size = 30, bbox = {0, 0, winH, winW}
    a.lwz(3, 0, 24); // *polyH
    a.li(4, 30); a.sth(4, 0, 3);
    a.li(4, 0);  a.sth(4, 2, 3); a.sth(4, 4, 3);
    a.sth(22, 6, 3); a.sth(21, 8, 3);

    a.li(16, 0); // dragging = 0
    a.li(17, 1); // autoSpin = 1 (live smooth rotation!)
    a.li(18, 0); // eqMode = 0 (Ripple: z = sin(r)/r)

    // =========================================================================
    // RENDER FRAME (3D Shaded Heightfield OR 2D Plot + Chrome + HUD)
    // =========================================================================
    a.label("render_frame");
    a.addi(3, 2, kT0Off); a.callTVector(impOff(49)); // Microseconds(&t0)
    a.mr(3, 20); a.callTVector(impOff(13));          // SetPort(winPtr)

    // Compute dynamic centerX = winW / 2, centerY = kToolbarH + (winH - kToolbarH - kStatusH)/2 + 12,
    // focal = (winH - kToolbarH - kStatusH) * 1.22
    a.lfd(28, kIntBiasOff, 2);
    a.srwi(3, 21, 1);
    emitIntToDouble(14, 3, 4, 28);
    a.stfd(14, kCenterXOff, 2);

    a.addi(3, 22, static_cast<int16_t>(-(kToolbarH + kStatusH))); // vpH
    a.srwi(4, 3, 1);
    a.addi(4, 4, static_cast<int16_t>(kToolbarH - 6));
    emitIntToDouble(15, 4, 5, 28);
    a.stfd(15, kCenterYOff, 2);

    emitIntToDouble(16, 3, 5, 28);
    a.lfd(17, kFocalScaleOff, 2);
    a.fmul(16, 16, 17);
    a.stfd(16, kFocalOff, 2);

    // Clear dark workstation viewport (0, kToolbarH, winW, winH - kStatusH)
    a.addi(3, 2, kColBgOff); a.callTVector(impOff(23)); // RGBForeColor(bg)
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, kToolbarH); a.mr(6, 21); a.addi(7, 22, -kStatusH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect

    // Branch to 2D Plot if eqMode == 3
    a.cmpwi(18, 3);
    a.beq("render_2d_plot");

    // ---- 3D TRIG PRECOMPUTATION via MathLib sin() & cos() ----
    a.lfd(1, kYawOff, 2);   a.callTVector(impOff(44)); a.stfd(1, kCosYOff, 2); // cos(yaw)
    a.lfd(1, kYawOff, 2);   a.callTVector(impOff(43)); a.stfd(1, kSinYOff, 2); // sin(yaw)
    a.lfd(1, kPitchOff, 2); a.callTVector(impOff(44)); a.stfd(1, kCosPOff, 2); // cos(pitch)
    a.lfd(1, kPitchOff, 2); a.callTVector(impOff(43)); a.stfd(1, kSinPOff, 2); // sin(pitch)

    // Helper lambda to project 3D point (fX, fY, fZ) into packed Mac Point (rSx, rSy) using non-volatile FPRs:
    // Requires: f14=cosY, f15=sinY, f16=cosP, f17=sinP, f18=centerX, f19=centerY, f20=focal, f21=camDist
    auto emitProject3D = [&](uint32_t fX, uint32_t fY, uint32_t fZ, uint32_t rOutX, uint32_t rOutY) {
        // rx = x*cosY - y*sinY
        a.fmul(6, fX, 14);
        a.fmul(7, fY, 15);
        a.fsub(6, 6, 7);        // f6 = rx
        // ry = x*sinY + y*cosY
        a.fmul(7, fX, 15);
        a.fmadd(7, fY, 14, 7);  // f7 = ry
        // depth = ry*cosP - z*sinP
        a.fmul(8, 7, 16);
        a.fmul(9, fZ, 17);
        a.fsub(8, 8, 9);        // f8 = depth
        // sy3d = z*cosP + ry*sinP
        a.fmul(9, fZ, 16);
        a.fmadd(9, 7, 17, 9);   // f9 = sy3d
        // persp = focal / (camDist + depth)
        a.fadd(10, 21, 8);
        a.fdiv(10, 20, 10);     // f10 = persp
        // sx = centerX + rx * persp; sy = centerY - sy3d * persp
        a.fmadd(11, 6, 10, 18); // f11 = sx
        a.fmul(12, 9, 10);
        a.fsub(12, 19, 12);     // f12 = sy
        emitDoubleToInt(rOutX, 11, 13);
        emitDoubleToInt(rOutY, 12, 13);
    };

    // Load projection constants into non-volatile FPRs f14..f21
    a.lfd(14, kCosYOff,    2);
    a.lfd(15, kSinYOff,    2);
    a.lfd(16, kCosPOff,    2);
    a.lfd(17, kSinPOff,    2);
    a.lfd(18, kCenterXOff, 2);
    a.lfd(19, kCenterYOff, 2);
    a.lfd(20, kFocalOff,   2);
    a.lfd(21, kCamDistOff, 2);

    // Draw projected 3D coordinate axes (Origin -> +X, +Y, +Z) cleanly behind/around surface!
    a.lfd(2, kZeroOff, 2);
    emitProject3D(2, 2, 2, 25, 26); // Origin -> (r25=ox, r26=oy)
    a.sth(26, kAxisOriginOff + 0, 2);
    a.sth(25, kAxisOriginOff + 2, 2);
    a.li(3, 3); a.callTVector(impOff(24));  // Geneva
    a.li(3, 12); a.callTVector(impOff(25));

    auto drawAxis = [&](int16_t colOff, int16_t lblOff, int axisKind) {
        a.lfd(2, kZeroOff, 2);
        a.lfd(3, kZeroOff, 2);
        a.lfd(4, kZeroOff, 2);
        if (axisKind == 0) a.lfd(2, kAxisLenOff,  2);
        if (axisKind == 1) a.lfd(3, kAxisLenOff,  2);
        if (axisKind == 2) a.lfd(4, kAxisZLenOff, 2);
        emitProject3D(2, 3, 4, 27, 28);
        a.addi(3, 2, colOff); a.callTVector(impOff(23));
        a.lha(3, kAxisOriginOff + 2, 2); a.lha(4, kAxisOriginOff + 0, 2);
        a.callTVector(impOff(20)); // MoveTo(ox, oy)
        a.mr(3, 27); a.mr(4, 28);
        a.callTVector(impOff(21)); // LineTo(ax, ay)
        a.addi(3, 27, 3); a.addi(4, 28, 3);
        a.callTVector(impOff(20));
        a.addi(3, 2, lblOff); a.callTVector(impOff(26)); // DrawString("X"/"Y"/"Z")
    };
    drawAxis(kColAxisXOff, sAxisX, 0);
    drawAxis(kColAxisYOff, sAxisY, 1);
    drawAxis(kColAxisZOff, sAxisZ, 2);

    // ---- VERTEX EVALUATION & 3D PROJECTION LOOP (21 x 21 = 441 vertices) ----
    // f22 = x, f23 = y, f24 = domainMin, f25 = domainStep
    a.lfd(24, kDomainMinOff,  2);
    a.lfd(25, kDomainStepOff, 2);
    a.mr(27, 19);         // r27 = write ptr into vtxBase
    a.fmr(23, 24);        // f23 = y = -6.5
    a.li(25, 0);          // r25 = iy (0..20)

    a.label("vtx_y_loop");
    a.fmr(22, 24);        // f22 = x = -6.5
    a.li(26, 0);          // r26 = ix (0..20)

    a.label("vtx_x_loop");
    a.cmpwi(18, 0); a.beq("eval_ripple");
    a.cmpwi(18, 1); a.beq("eval_waves");
    // Eq 2: Saddle z = (x^2 - y^2) * 0.056
    a.fmul(2, 22, 22);
    a.fmul(3, 23, 23);
    a.fsub(2, 2, 3);
    a.lfd(3, kSaddleScaleOff, 2);
    a.fmul(26, 2, 3); // f26 = z
    a.b("eval_done");

    a.label("eval_ripple");
    // Eq 0: Ripple z = 3.2 * sin(r) / r, r = sqrt(x^2 + y^2 + 0.0001)
    a.fmul(2, 22, 22);
    a.fmadd(2, 23, 23, 2);
    a.lfd(3, kEpsOff, 2);
    a.fadd(1, 2, 3);
    a.callTVector(impOff(45)); // f1 = sqrt(x^2+y^2+eps)
    a.fmr(27, 1);              // f27 = r (non-volatile across sin!)
    a.callTVector(impOff(43)); // f1 = sin(r)
    a.fdiv(2, 1, 27);
    a.lfd(3, kRippleAmpOff, 2);
    a.fmul(26, 2, 3);          // f26 = z
    a.b("eval_done");

    a.label("eval_waves");
    // Eq 1: Waves z = 1.8 * sin(x * 0.58) * cos(y * 0.58)
    a.lfd(2, kWaveFreqOff, 2);
    a.fmul(1, 22, 2);
    a.callTVector(impOff(43)); // f1 = sin(x*0.58)
    a.fmr(27, 1);
    a.lfd(2, kWaveFreqOff, 2);
    a.fmul(1, 23, 2);
    a.callTVector(impOff(44)); // f1 = cos(y*0.58)
    a.fmul(2, 27, 1);
    a.lfd(3, kWaveAmpOff, 2);
    a.fmul(26, 2, 3);          // f26 = z

    a.label("eval_done");
    // Project (f22=x, f23=y, f26=z) -> (r28=sx, r29=sy) & store packed Point + double z!
    emitProject3D(22, 23, 26, 28, 29);
    a.sth(29, 0, 27);   // Point.v = sy
    a.sth(28, 2, 27);   // Point.h = sx
    a.stfd(26, 8, 27);  // z (double)
    a.addi(27, 27, 16);

    a.fadd(22, 22, 25); // x += step
    a.addi(26, 26, 1);
    a.cmpwi(26, kVtxStride);
    a.blt("vtx_x_loop");

    a.fadd(23, 23, 25); // y += step
    a.addi(25, 25, 1);
    a.cmpwi(25, kVtxStride);
    a.blt("vtx_y_loop");

    // ---- EXACT BACK-TO-FRONT PAINTER'S ORDER QUAD RENDERING (20 x 20 = 400 FACETS) ----
    // Larger x*sinY + y*cosY is farther -> paint farthest quads first!
    a.lfd(1, kZeroOff, 2);
    a.fcmpu(0, 15, 1); // sinY >= 0?
    a.blt("ix_asc");
    a.li(3, kGridN - 1); a.li(4, -1); a.b("ix_set");
    a.label("ix_asc");
    a.li(3, 0);          a.li(4, 1);
    a.label("ix_set");
    a.stw(3, kIxStartOff, 2);
    a.stw(4, kIxStepOff,  2);

    a.fcmpu(0, 14, 1); // cosY >= 0?
    a.blt("iy_asc");
    a.li(3, kGridN - 1); a.li(4, -1); a.b("iy_set");
    a.label("iy_asc");
    a.li(3, 0);          a.li(4, 1);
    a.label("iy_set");
    a.stw(3, kIyStartOff, 2);
    a.stw(4, kIyStepOff,  2);

    // Load shading constants into f22..f25
    a.lfd(22, kQuarterOff,    2);
    a.lfd(23, kColorBiasOff,  2);
    a.lfd(24, kColorScaleOff, 2);
    a.lfd(25, kLightScaleOff, 2);

    a.lwz(25, kIyStartOff, 2); // r25 = iy
    a.li(27, kGridN);          // r27 = outer count

    a.label("quad_y_loop");
    a.lwz(26, kIxStartOff, 2); // r26 = ix
    a.li(28, kGridN);          // r28 = inner count

    a.label("quad_x_loop");
    // Base vertex offset: (iy * 21 + ix) * 16 -> r29 = &vtx(ix, iy)
    a.mulli(3, 25, kVtxStride);
    a.add(3, 3, 26);
    a.slwi(3, 3, 4);
    a.add(29, 19, 3); // r29 = p00; p10 = r29+16; p01 = r29+336; p11 = r29+352 (21*16 = 336!)

    // Copy 4 projected Mac Points into reusable Polygon handle (*r24)
    a.lwz(3, 0, 24);        // r3 = *polyH
    a.lwz(4,   0, 29);      // p00
    a.lwz(5,  16, 29);      // p10
    a.lwz(6, 352, 29);      // p11
    a.lwz(7, 336, 29);      // p01
    a.stw(4, 10, 3);
    a.stw(5, 14, 3);
    a.stw(6, 18, 3);
    a.stw(7, 22, 3);
    a.stw(4, 26, 3);        // close back to p00

    // Compute height + directional slope shading -> palette index [0..63]
    a.lfd(2,   8, 29);      // z00
    a.lfd(3,  24, 29);      // z10
    a.lfd(4, 360, 29);      // z11
    a.lfd(5, 344, 29);      // z01
    a.fadd(6, 2, 3);
    a.fadd(7, 4, 5);
    a.fadd(6, 6, 7);
    a.fmul(6, 6, 22);       // zAvg = (z00+z10+z11+z01)*0.25
    a.fsub(7, 3, 2);        // dx = z10 - z00
    a.fsub(8, 5, 2);        // dy = z01 - z00
    a.fsub(7, 7, 8);        // directional light term = dx - dy
    a.fmadd(6, 7, 25, 6);   // shade = zAvg + 0.55*(dx - dy)
    a.fmadd(6, 6, 24, 23);  // idx = 24.0 + shade * 13.5
    emitDoubleToInt(3, 6, 9);
    a.cmpwi(3, 0);  a.bge("cidx_lo"); a.li(3, 0);  a.label("cidx_lo");
    a.cmpwi(3, 63); a.ble("cidx_hi"); a.li(3, 63); a.label("cidx_hi");
    a.slwi(3, 3, 3); // idx * 8
    a.addi(4, 2, kPalOff);
    a.add(3, 4, 3);
    a.callTVector(impOff(23)); // RGBForeColor(&pal[idx])
    a.mr(3, 24);
    a.callTVector(impOff(27)); // PaintPoly(polyH)

    // Crisp dark wireframe mesh outline
    a.addi(3, 2, kColWireOff);
    a.callTVector(impOff(23));
    a.mr(3, 24);
    a.callTVector(impOff(28)); // FramePoly(polyH)

    a.lwz(4, kIxStepOff, 2);
    a.add(26, 26, 4);
    a.addi(28, 28, -1);
    a.cmpwi(28, 0);
    a.bne("quad_x_loop");

    a.lwz(4, kIyStepOff, 2);
    a.add(25, 25, 4);
    a.addi(27, 27, -1);
    a.cmpwi(27, 0);
    a.bne("quad_y_loop");
    a.b("draw_chrome");

    // =========================================================================
    // 2D PLOT MODE (Eq 3: y = sin(x) + 0.5*cos(3x) with grid, axes & glow curve)
    // =========================================================================
    a.label("render_2d_plot");
    a.addi(3, 2, kColGridOff); a.callTVector(impOff(23));
    // Vertical grid lines every 46 px
    a.li(25, 46);
    a.label("grid_v_loop");
    a.mr(3, 25); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 25); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));
    a.addi(25, 25, 46);
    a.cmpw(25, 21);
    a.blt("grid_v_loop");
    // Horizontal grid lines every 44 px
    a.li(25, kToolbarH + 44);
    a.addi(26, 22, -kStatusH);
    a.label("grid_h_loop");
    a.li(3, 0); a.mr(4, 25); a.callTVector(impOff(20));
    a.mr(3, 21); a.mr(4, 25); a.callTVector(impOff(21));
    a.addi(25, 25, 44);
    a.cmpw(25, 26);
    a.blt("grid_h_loop");

    // Bright center X & Y axes
    a.addi(3, 2, kColAxisXOff); a.callTVector(impOff(23));
    a.srwi(25, 21, 1); // cx
    a.addi(26, 22, static_cast<int16_t>(-(kToolbarH + kStatusH)));
    a.srwi(26, 26, 1);
    a.addi(26, 26, kToolbarH); // cy
    a.li(3, 0); a.mr(4, 26); a.callTVector(impOff(20));
    a.mr(3, 21); a.mr(4, 26); a.callTVector(impOff(21));
    a.mr(3, 25); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 25); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));

    // Legend label
    a.addi(3, 2, kColWhiteOff); a.callTVector(impOff(23));
    a.li(3, 3); a.callTVector(impOff(24));
    a.li(3, 12); a.callTVector(impOff(25));
    a.li(3, 14); a.li(4, kToolbarH + 18); a.callTVector(impOff(20));
    a.addi(3, 2, sPlotLbl); a.callTVector(impOff(26));

    // Plot smooth 220-segment curve in bold 2px glowing cyan!
    a.addi(3, 2, kColCurve2DOff); a.callTVector(impOff(23));
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(22)); // PenSize(2, 2)
    a.lfd(18, kCenterXOff,  2);
    a.lfd(19, kCenterYOff,  2);
    a.lfd(22, kPlotMinXOff, 2);  // x = -2*pi
    a.lfd(23, kPlotStepXOff, 2); // dx
    a.lfd(24, kThreeOff,    2);
    a.lfd(25, kHalfOff,     2);
    a.lfd(26, kPlotScaleXOff, 2);
    a.lfd(27, kPlotAmpYOff, 2);
    a.lfd(29, kYawOff,      2);  // live phase offset from yaw!
    a.li(27, 0);                 // sample index 0..220

    a.label("plot2d_loop");
    a.fadd(1, 22, 29);           // x + phase
    a.callTVector(impOff(43));   // sin(x + phase)
    a.fmr(28, 1);
    a.fadd(2, 22, 29);
    a.fmul(1, 2, 24);            // 3*(x + phase)
    a.callTVector(impOff(44));   // cos(3*(x + phase))
    a.fmadd(2, 1, 25, 28);       // y = sin(x+p) + 0.5*cos(3*(x+p))
    a.fmadd(3, 22, 26, 18);      // sx = cx + x * 46.0
    a.fmul(4, 2, 27);
    a.fsub(4, 19, 4);            // sy = cy - y * 105.0
    emitDoubleToInt(28, 3, 9);
    emitDoubleToInt(29, 4, 9);
    a.cmpwi(27, 0);
    a.bne("plot2d_lineto");
    a.mr(3, 28); a.mr(4, 29); a.callTVector(impOff(20)); // MoveTo
    a.b("plot2d_next");
    a.label("plot2d_lineto");
    a.mr(3, 28); a.mr(4, 29); a.callTVector(impOff(21)); // LineTo
    a.label("plot2d_next");
    a.fadd(22, 22, 23);
    a.addi(27, 27, 1);
    a.cmpwi(27, 221);
    a.blt("plot2d_loop");
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(22)); // restore PenSize(1, 1)

    // =========================================================================
    // TOP PLATINUM TOOLBAR & BOTTOM STATUS HUD (drawn crisp on top!)
    // =========================================================================
    a.label("draw_chrome");
    a.addi(3, 2, kColToolbarOff); a.callTVector(impOff(23));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kToolbarH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect top bar
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -kStatusH); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect bottom bar

    a.addi(3, 2, kColHairlineOff); a.callTVector(impOff(23));
    a.li(3, 0); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 21); a.li(4, kToolbarH); a.callTVector(impOff(21));
    a.li(3, 0); a.addi(4, 22, -kStatusH); a.callTVector(impOff(20));
    a.mr(3, 21); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));

    a.li(3, 3); a.callTVector(impOff(24)); // Geneva
    a.li(3, 12); a.callTVector(impOff(25));

    // Helper: draw toolbar button with active-highlight check against reg `rTest == matchVal`
    auto drawBtn = [&](int16_t l, int16_t r, int16_t lblOff, uint32_t rTest, int16_t matchVal, const std::string& pfx) {
        a.addi(3, 2, kRectOff); a.li(4, l); a.li(5, 5); a.li(6, r); a.li(7, 26);
        a.callTVector(impOff(14));
        if (rTest != 0) {
            a.cmpwi(rTest, matchVal);
            a.bne(pfx + "_off");
            a.addi(3, 2, kColBtnActiveOff); a.callTVector(impOff(23));
            a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18)); // PaintRoundRect
            a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
            a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(19)); // FrameRoundRect
            a.addi(3, 2, kColWhiteOff); a.callTVector(impOff(23));
            a.b(pfx + "_txt");
            a.label(pfx + "_off");
        }
        a.addi(3, 2, kColBtnFillOff); a.callTVector(impOff(23));
        a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
        a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
        a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(19));
        a.label(pfx + "_txt");
        a.li(3, static_cast<int16_t>(l + 8)); a.li(4, 20); a.callTVector(impOff(20));
        a.addi(3, 2, lblOff); a.callTVector(impOff(26));
    };
    drawBtn(  8,  82, sBRipple, 18, 0, "b0");
    drawBtn( 88, 160, sBWaves,  18, 1, "b1");
    drawBtn(166, 240, sBSaddle, 18, 2, "b2");
    drawBtn(246, 326, sB2D,     18, 3, "b3");
    drawBtn(340, 398, sBSpin,   17, 1, "b4");
    drawBtn(404, 464, sBReset,   0, 0, "b5");

    // Measure render time & format live HUD status string
    a.addi(3, 2, kT1Off); a.callTVector(impOff(49)); // Microseconds(&t1)
    a.lwz(3, static_cast<int16_t>(kT0Off + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1Off + 4), 2);
    a.subf(28, 3, 4); // elapsed us
    a.li(5, 1000);
    a.divw(28, 28, 5); // r28 = elapsed ms
    a.cmpwi(28, 1); a.bge("ms_ok"); a.li(28, 1); a.label("ms_ok");
    a.li(5, 1000);
    a.divw(29, 5, 28); // r29 = FPS

    // Yaw & Pitch in degrees via FPU
    a.lfd(1, kYawOff, 2);   a.lfd(2, kRadToDegOff, 2); a.fmul(1, 1, 2); emitDoubleToInt(6, 1, 9); // r6 = yawDeg
    a.lfd(1, kPitchOff, 2); a.lfd(2, kRadToDegOff, 2); a.fmul(1, 1, 2); emitDoubleToInt(7, 1, 9); // r7 = pitchDeg

    // Select equation string -> r5
    a.addi(5, 2, cEq0);
    a.cmpwi(18, 1); a.bne("eqs1"); a.addi(5, 2, cEq1); a.label("eqs1");
    a.cmpwi(18, 2); a.bne("eqs2"); a.addi(5, 2, cEq2); a.label("eqs2");
    a.cmpwi(18, 3); a.bne("eqs3"); a.addi(5, 2, cEq3); a.label("eqs3");

    // Spin ON/OFF -> r8
    a.addi(8, 2, cOff);
    a.cmpwi(17, 0); a.beq("sp_off_s"); a.addi(8, 2, cOn); a.label("sp_off_s");

    // sprintf(&hudBuf[1], cHudFmt, eqStr, yawDeg, pitchDeg, spinStr, ms, fps)
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.addi(4, 2, cHudFmt);
    a.mr(9, 28);
    a.mr(10, 29);
    a.callTVector(impOff(47)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.callTVector(impOff(48)); // strlen
    a.cmpwi(3, 120); a.ble("hud_len_ok"); a.li(3, 120); a.label("hud_len_ok");
    a.stb(3, kHudBufOff, 2);

    a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(20));
    a.addi(3, 2, kHudBufOff); a.callTVector(impOff(26)); // DrawString HUD!

    // =========================================================================
    // MAIN EVENT LOOP (Cooperative Drag, Auto-Spin, Buttons, Menus, Hotkeys)
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(31)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");

    a.lhz(28, kEvtOff + 0, 2);
    a.cmpwi(28, 1); a.beq("ev_mousedown");
    a.cmpwi(28, 2); a.beq("ev_mouseup");
    a.cmpwi(28, 3); a.beq("ev_keydown");
    a.cmpwi(28, 5); a.beq("ev_keydown");
    a.cmpwi(28, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_mouseup");
    a.li(16, 0);
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(32)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(33)); // EndUpdate
    a.b("render_frame");

    // Idle tick: handle live 3D mouse-drag OR Auto-Spin!
    a.label("ev_idle");
    a.cmpwi(16, 0);
    a.beq("idle_check_spin");
    a.callTVector(impOff(41)); // Button()
    a.cmpwi(3, 0);
    a.bne("drag_update");
    a.li(16, 0);
    a.b("ev_loop");

    a.label("drag_update");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.addi(3, 2, kPtOff); a.callTVector(impOff(40)); // GetMouse(&pt)
    a.lha(28, kPtOff + 2, 2); // curX
    a.lha(29, kPtOff + 0, 2); // curY
    a.lwz(3, kLastDragXOff, 2);
    a.lwz(4, kLastDragYOff, 2);
    a.subf(5, 3, 28); // dx = curX - lastX
    a.subf(6, 4, 29); // dy = curY - lastY
    a.cmpwi(5, 0); a.bne("drag_apply");
    a.cmpwi(6, 0); a.beq("ev_loop");
    a.label("drag_apply");
    a.stw(28, kLastDragXOff, 2);
    a.stw(29, kLastDragYOff, 2);
    a.lfd(28, kIntBiasOff, 2);
    emitIntToDouble(1, 5, 7, 28);
    a.lfd(2, kDragScaleXOff, 2);
    a.lfd(3, kYawOff, 2);
    a.fmadd(3, 1, 2, 3);
    a.stfd(3, kYawOff, 2);
    emitIntToDouble(1, 6, 7, 28);
    a.lfd(2, kDragScaleYOff, 2);
    a.lfd(3, kPitchOff, 2);
    a.fmadd(3, 1, 2, 3);
    a.lfd(4, kPitchMinOff, 2); a.fcmpu(0, 3, 4); a.bge("p_lo"); a.fmr(3, 4); a.label("p_lo");
    a.lfd(4, kPitchMaxOff, 2); a.fcmpu(0, 3, 4); a.ble("p_hi"); a.fmr(3, 4); a.label("p_hi");
    a.stfd(3, kPitchOff, 2);
    a.b("render_frame");

    a.label("idle_check_spin");
    a.cmpwi(17, 0);
    a.beq("ev_loop");
    a.lfd(1, kYawOff, 2);
    a.lfd(2, kSpinStepOff, 2);
    a.lfd(3, kTwoPiOff, 2);
    a.fadd(1, 1, 2);
    a.fcmpu(0, 1, 3); a.blt("yaw_wrap_ok"); a.fsub(1, 1, 3); a.label("yaw_wrap_ok");
    a.stfd(1, kYawOff, 2);
    a.b("render_frame");

    // Keyboard Shortcuts
    a.label("ev_keydown");
    a.lwz(28, kEvtOff + 2, 2); a.andi_(28, 28, 0xFFu);
    a.lhz(29, kEvtOff + 14, 2);
    a.andi_(3, 29, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("key_plain");
    a.mr(3, 28); a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0); a.bne("dispatch_menu");
    a.label("key_plain");
    a.cmpwi(28, '1'); a.beq("act_eq0");
    a.cmpwi(28, '2'); a.beq("act_eq1");
    a.cmpwi(28, '3'); a.beq("act_eq2");
    a.cmpwi(28, '4'); a.beq("act_eq3");
    a.cmpwi(28, ' '); a.beq("act_spin");
    a.cmpwi(28, 's'); a.beq("act_spin");
    a.cmpwi(28, 'S'); a.beq("act_spin");
    a.cmpwi(28, 'r'); a.beq("act_reset");
    a.cmpwi(28, 'R'); a.beq("act_reset");
    a.cmpwi(28, 28);  a.beq("act_yaw_l");
    a.cmpwi(28, 29);  a.beq("act_yaw_r");
    a.cmpwi(28, 30);  a.beq("act_pitch_u");
    a.cmpwi(28, 31);  a.beq("act_pitch_d");
    a.cmpwi(28, 'q'); a.beq("do_exit");
    a.cmpwi(28, 'Q'); a.beq("do_exit");
    a.cmpwi(28, 27);  a.beq("do_exit");
    a.b("ev_loop");

    // Mouse Down
    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(34)); // FindWindow
    a.mr(28, 3);
    a.cmpwi(28, 1); a.beq("do_menu");
    a.cmpwi(28, 6); a.beq("do_goaway");
    a.cmpwi(28, 4); a.beq("do_drag");
    a.cmpwi(28, 7); a.beq("do_zoom");
    a.cmpwi(28, 8); a.beq("do_zoom");
    a.cmpwi(28, 3); a.bne("ev_loop");

    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvtOff + 10, 2); a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff); a.callTVector(impOff(35)); // GlobalToLocal
    a.lha(30, kPtOff + 0, 2); // localY
    a.lha(29, kPtOff + 2, 2); // localX

    a.cmpwi(30, kToolbarH);
    a.bge("click_vp");
    a.cmpwi(29,  84); a.blt("act_eq0");
    a.cmpwi(29, 162); a.blt("act_eq1");
    a.cmpwi(29, 242); a.blt("act_eq2");
    a.cmpwi(29, 328); a.blt("act_eq3");
    a.cmpwi(29, 400); a.blt("act_spin");
    a.cmpwi(29, 466); a.blt("act_reset");
    a.b("ev_loop");

    // Start interactive 3D drag inside viewport
    a.label("click_vp");
    a.li(16, 1);
    a.stw(29, kLastDragXOff, 2);
    a.stw(30, kLastDragYOff, 2);
    a.b("ev_loop");

    // Menu Dispatch
    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2); a.callTVector(impOff(9)); // MenuSelect
    a.label("dispatch_menu");
    a.mr(28, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(28, 0); a.beq("ev_loop");
    a.srwi16(29, 28); a.andi_(30, 28, 0xFFFFu);
    a.cmpwi(29, 129); a.beq("mf_dis");
    a.cmpwi(29, 130); a.beq("me_dis");
    a.cmpwi(29, 131); a.beq("mv_dis");
    a.b("ev_loop");

    a.label("mf_dis");
    a.cmpwi(30, 1); a.beq("act_reset");
    a.cmpwi(30, 3); a.beq("do_exit");
    a.b("ev_loop");

    a.label("me_dis");
    a.cmpwi(30, 1); a.beq("act_eq0");
    a.cmpwi(30, 2); a.beq("act_eq1");
    a.cmpwi(30, 3); a.beq("act_eq2");
    a.cmpwi(30, 4); a.beq("act_eq3");
    a.b("ev_loop");

    a.label("mv_dis");
    a.cmpwi(30, 1); a.beq("act_spin");
    a.cmpwi(30, 2); a.beq("act_reset");
    a.b("ev_loop");

    // Actions
    a.label("act_eq0"); a.li(18, 0); a.b("render_frame");
    a.label("act_eq1"); a.li(18, 1); a.b("render_frame");
    a.label("act_eq2"); a.li(18, 2); a.b("render_frame");
    a.label("act_eq3"); a.li(18, 3); a.b("render_frame");
    a.label("act_spin");
    a.cmpwi(17, 0); a.beq("spin_set1"); a.li(17, 0); a.b("render_frame");
    a.label("spin_set1"); a.li(17, 1); a.b("render_frame");
    a.label("act_reset");
    a.lfd(1, kInitYawOff, 2);   a.stfd(1, kYawOff, 2);
    a.lfd(1, kInitPitchOff, 2); a.stfd(1, kPitchOff, 2);
    a.b("render_frame");

    a.label("act_yaw_l");
    a.lfd(1, kYawOff, 2); a.lfd(2, kNudgeYawOff, 2); a.fsub(1, 1, 2); a.stfd(1, kYawOff, 2); a.b("render_frame");
    a.label("act_yaw_r");
    a.lfd(1, kYawOff, 2); a.lfd(2, kNudgeYawOff, 2); a.fadd(1, 1, 2); a.stfd(1, kYawOff, 2); a.b("render_frame");
    a.label("act_pitch_u");
    a.lfd(1, kPitchOff, 2); a.lfd(2, kNudgePitchOff, 2); a.fadd(1, 1, 2);
    a.lfd(3, kPitchMaxOff, 2); a.fcmpu(0, 1, 3); a.ble("pu_ok"); a.fmr(1, 3); a.label("pu_ok");
    a.stfd(1, kPitchOff, 2); a.b("render_frame");
    a.label("act_pitch_d");
    a.lfd(1, kPitchOff, 2); a.lfd(2, kNudgePitchOff, 2); a.fsub(1, 1, 2);
    a.lfd(3, kPitchMinOff, 2); a.fcmpu(0, 1, 3); a.bge("pd_ok"); a.fmr(1, 3); a.label("pd_ok");
    a.stfd(1, kPitchOff, 2); a.b("render_frame");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(36)); a.b("render_frame");

    a.label("do_zoom");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.mr(5, 28);
    a.callTVector(impOff(38)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2); a.mr(4, 28); a.li(5, 1); a.callTVector(impOff(39));
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("render_frame");

    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(37)); a.cmpwi(3, 0); a.bne("do_exit"); a.b("ev_loop");

    a.label("do_exit");
    a.callTVector(impOff(42));
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Graphing Calculator (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC FPU + MathLib::sin + SoundLib Synth & Oscilloscope (PPC)
// =============================================================================
bool buildSynthPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",          kPEFTVectorSymbol}, // 0
        {"InitFonts",         kPEFTVectorSymbol}, // 1
        {"InitWindows",       kPEFTVectorSymbol}, // 2
        {"InitMenus",         kPEFTVectorSymbol}, // 3
        {"InitCursor",        kPEFTVectorSymbol}, // 4
        {"NewMenu",           kPEFTVectorSymbol}, // 5
        {"AppendMenu",        kPEFTVectorSymbol}, // 6
        {"InsertMenu",        kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",       kPEFTVectorSymbol}, // 8
        {"MenuSelect",        kPEFTVectorSymbol}, // 9
        {"MenuKey",           kPEFTVectorSymbol}, // 10
        {"HiliteMenu",        kPEFTVectorSymbol}, // 11
        {"NewCWindow",        kPEFTVectorSymbol}, // 12
        {"SetPort",           kPEFTVectorSymbol}, // 13
        {"SetRect",           kPEFTVectorSymbol}, // 14
        {"EraseRect",         kPEFTVectorSymbol}, // 15
        {"PaintRect",         kPEFTVectorSymbol}, // 16
        {"FrameRect",         kPEFTVectorSymbol}, // 17
        {"FrameRoundRect",    kPEFTVectorSymbol}, // 18
        {"PaintRoundRect",    kPEFTVectorSymbol}, // 19
        {"MoveTo",            kPEFTVectorSymbol}, // 20
        {"LineTo",            kPEFTVectorSymbol}, // 21
        {"RGBForeColor",      kPEFTVectorSymbol}, // 22
        {"TextFont",          kPEFTVectorSymbol}, // 23
        {"TextSize",          kPEFTVectorSymbol}, // 24
        {"DrawString",        kPEFTVectorSymbol}, // 25
        {"WaitNextEvent",     kPEFTVectorSymbol}, // 26
        {"BeginUpdate",       kPEFTVectorSymbol}, // 27
        {"EndUpdate",         kPEFTVectorSymbol}, // 28
        {"FindWindow",        kPEFTVectorSymbol}, // 29
        {"GlobalToLocal",     kPEFTVectorSymbol}, // 30
        {"DragWindow",        kPEFTVectorSymbol}, // 31
        {"TrackGoAway",       kPEFTVectorSymbol}, // 32
        {"ExitToShell",       kPEFTVectorSymbol}, // 33
        {"SndNewChannel",     kPEFTVectorSymbol}, // 34
        {"SndDoCommand",      kPEFTVectorSymbol}, // 35
        {"SndDisposeChannel", kPEFTVectorSymbol}, // 36
        {"sin",               kPEFTVectorSymbol}, // 37
        {"sprintf",           kPEFTVectorSymbol}, // 38
        {"strlen",            kPEFTVectorSymbol}, // 39
        {"qd",                kPEFDataSymbol},    // 40
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kWinW    = 560;
    constexpr int16_t kWinH    = 380;
    constexpr int16_t kNumPcm  = 4410; // 0.20s @ 22050 Hz
    constexpr int16_t kScopeX  = 12;
    constexpr int16_t kScopeY  = 38;
    constexpr int16_t kScopeW  = 356;
    constexpr int16_t kScopeH  = 178;
    constexpr int16_t kScopePts = 340;
    constexpr int16_t kSpecX   = 380;
    constexpr int16_t kSpecY   = 38;
    constexpr int16_t kSpecW   = 168;
    constexpr int16_t kSpecH   = 178;
    constexpr int16_t kPianoX  = 12;
    constexpr int16_t kPianoY  = 230;
    constexpr int16_t kKeyW    = 67;
    constexpr int16_t kKeyH    = 134;

    // ---- RTOC Data Layout (imports occupy 8..171) ----
    constexpr int16_t kZero      = 176;
    constexpr int16_t kOne       = 184;
    constexpr int16_t kNegOne    = 192;
    constexpr int16_t kTwo       = 200;
    constexpr int16_t kThree     = 208;
    constexpr int16_t kFour      = 216;
    constexpr int16_t kHalf      = 224;
    constexpr int16_t kTwoPi     = 232;
    constexpr int16_t kBiasPos   = 240; // 2^52 = 4503599627370496.0
    constexpr int16_t kSampleRate= 248; // 22050.0
    constexpr int16_t kNumPcmD   = 256; // 4410.0
    constexpr int16_t kAmp96     = 264; // 96.0
    constexpr int16_t kMid128    = 272; // 128.0
    constexpr int16_t kScopeAmp  = 280; // 68.0
    constexpr int16_t kScopeMidY = 288; // 127.0
    constexpr int16_t kScopeCyc  = 296; // 2.0 / 340.0
    constexpr int16_t kBarMaxH   = 304; // 134.0
    constexpr int16_t kFreqTbl   = 312; // 8 doubles (64B -> 376)

    constexpr int16_t kCurWave   = 376; // int32: 0=Sine,1=Square,2=Saw,3=Triangle
    constexpr int16_t kCurNote   = 380; // int32: 0..7 = C4..C5
    constexpr int16_t kWinPtr    = 384; // WindowPtr
    constexpr int16_t kSndChan   = 388; // SndChannelPtr
    constexpr int16_t kOutWin    = 392; // FindWindow out
    constexpr int16_t kTmpDbl    = 400; // 8B scratch
    constexpr int16_t kEvt       = 408; // 16B EventRecord
    constexpr int16_t kRect      = 424; // 8B Rect
    constexpr int16_t kRGB       = 432; // 6B RGBColor
    constexpr int16_t kPt        = 440; // 4B Point
    constexpr int16_t kSndCmd    = 448; // 8B SndCommand
    constexpr int16_t kCStr      = 456; // 64B sprintf buffer
    constexpr int16_t kPStr      = 520; // 68B Pascal buffer

    // Strings (fixed strides for easy indexing)
    constexpr int16_t kStrTitle     = 592; // Pascal
    constexpr int16_t kStrApple     = 624;
    constexpr int16_t kStrAppleIt   = 632;
    constexpr int16_t kStrFile      = 664;
    constexpr int16_t kStrFileIt    = 672;
    constexpr int16_t kStrWave      = 688;
    constexpr int16_t kStrWaveIt    = 696;
    constexpr int16_t kStrTone      = 736;
    constexpr int16_t kStrToneIt    = 744;
    constexpr int16_t kStrHudFmt    = 776; // C "%s  %.1f Hz  %s"
    constexpr int16_t kStrScopeLbl  = 808; // Pascal
    constexpr int16_t kStrSpecLbl   = 840; // Pascal
    constexpr int16_t kStrHint      = 872; // Pascal
    constexpr int16_t kWaveBtnStr   = 928; // 4 x 16B Pascal
    constexpr int16_t kWaveNameC    = 992; // 4 x 12B C strings
    constexpr int16_t kNoteNameStr  = 1040; // 8 x 4B Pascal + 8 x 4B C? Use 8 x 4B C (for sprintf) + 8 x 4B Pascal
    constexpr int16_t kNoteNameC    = 1072; // 8 x 4B C
    constexpr int16_t kKeyLblStr    = 1104; // 8 x 4B Pascal
    constexpr int16_t kStdSH        = 1136; // 22B stdSH header + kNumPcm bytes (4410B) -> ends at 5568
    constexpr int16_t kDataSize     = static_cast<int16_t>(kStdSH + 22 + kNumPcm + 8);

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE16 = [&](int16_t off, uint16_t v) {
        data[off]     = static_cast<uint8_t>(v >> 8);
        data[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF64 = [&](int16_t off, double d) {
        uint64_t u = 0; std::memcpy(&u, &d, 8);
        putBE32(off, static_cast<uint32_t>(u >> 32));
        putBE32(static_cast<int16_t>(off + 4), static_cast<uint32_t>(u & 0xFFFFFFFFu));
    };
    auto putPStr = [&](int16_t off, const std::string& s) {
        data[off] = static_cast<uint8_t>(s.size());
        std::memcpy(data.data() + off + 1, s.data(), s.size());
    };
    auto putCStr = [&](int16_t off, const std::string& s) {
        std::memcpy(data.data() + off, s.data(), s.size());
        data[off + static_cast<int16_t>(s.size())] = 0;
    };

    putF64(kZero,       0.0);
    putF64(kOne,        1.0);
    putF64(kNegOne,    -1.0);
    putF64(kTwo,        2.0);
    putF64(kThree,      3.0);
    putF64(kFour,       4.0);
    putF64(kHalf,       0.5);
    putF64(kTwoPi,      6.28318530717958647692);
    putF64(kBiasPos,    4503599627370496.0);
    putF64(kSampleRate, 22050.0);
    putF64(kNumPcmD,    static_cast<double>(kNumPcm));
    putF64(kAmp96,      96.0);
    putF64(kMid128,     128.0);
    putF64(kScopeAmp,   66.0);
    putF64(kScopeMidY,  127.0);
    putF64(kScopeCyc,   2.0 / static_cast<double>(kScopePts));
    putF64(kBarMaxH,    134.0);

    static constexpr double kFreqs[8] = {
        261.6256, 293.6648, 329.6276, 349.2282, 391.9954, 440.0000, 493.8833, 523.2511
    };
    for (int i = 0; i < 8; ++i) putF64(static_cast<int16_t>(kFreqTbl + i * 8), kFreqs[i]);

    putBE32(kCurWave, 0u); // Sine
    putBE32(kCurNote, 5u); // A4 (440.0 Hz)

    putPStr(kStrTitle,    "Synth & Oscilloscope (PPC)");
    putPStr(kStrApple,    "\x14");
    putPStr(kStrAppleIt,  "About Synth (PPC)...");
    putPStr(kStrFile,     "File");
    putPStr(kStrFileIt,   "Quit/Q");
    putPStr(kStrWave,     "Wave");
    putPStr(kStrWaveIt,   "Sine/1;Square/2;Sawtooth/3;Triangle/4");
    putPStr(kStrTone,     "Tone");
    putPStr(kStrToneIt,   "Replay;C4;E4;G4;A4");
    putCStr(kStrHudFmt,   "%s  %.1f Hz  %s");
    putPStr(kStrScopeLbl, "SCOPE  22050 Hz  PPC FPU");
    putPStr(kStrSpecLbl,  "HARMONICS (1..16)");
    putPStr(kStrHint,     "Keys: A-K Note | 1-4 Wave | Space Replay | Q Quit");

    static const char* const kWBtn[4]  = {"1: Sine", "2: Square", "3: Saw", "4: Tri"};
    static const char* const kWName[4] = {"SINE", "SQUARE", "SAW", "TRIANGLE"};
    for (int i = 0; i < 4; ++i) {
        putPStr(static_cast<int16_t>(kWaveBtnStr + i * 16), kWBtn[i]);
        putCStr(static_cast<int16_t>(kWaveNameC  + i * 12), kWName[i]);
    }
    static const char* const kNName[8] = {"C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"};
    static const char* const kKName[8] = {"A", "S", "D", "F", "G", "H", "J", "K"};
    for (int i = 0; i < 8; ++i) {
        putPStr(static_cast<int16_t>(kNoteNameStr + i * 4), kNName[i]);
        putCStr(static_cast<int16_t>(kNoteNameC   + i * 4), kNName[i]);
        putPStr(static_cast<int16_t>(kKeyLblStr   + i * 4), kKName[i]);
    }

    // 22-byte stdSH SoundHeader (inline PCM at +22)
    putBE32(kStdSH + 0,  0u); // inline
    putBE32(kStdSH + 4,  static_cast<uint32_t>(kNumPcm));
    putBE32(kStdSH + 8,  22050u << 16); // sampleRate Fixed
    putBE32(kStdSH + 12, 0u);
    putBE32(kStdSH + 16, 0u);
    data[kStdSH + 20] = 0u;  // stdSH
    data[kStdSH + 21] = 60u; // middle C baseFrequency
    putBE16(kSndCmd + 0, 81u); // bufferCmd
    putBE16(kSndCmd + 2, 0u);

    PPCAsm a;
    auto i2d = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330);
        a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2);
        a.lfd(0, kBiasPos, 2);
        a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB);
        a.callTVector(impOff(22)); // RGBForeColor
    };
    auto setRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        a.addi(3, 2, kRect);
        a.li(4, l); a.li(5, t); a.li(6, r); a.li(7, b);
        a.callTVector(impOff(14)); // SetRect
    };
    auto paintRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b);
        a.addi(3, 2, kRect);
        a.callTVector(impOff(16)); // PaintRect
    };
    auto frameRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b);
        a.addi(3, 2, kRect);
        a.callTVector(impOff(17)); // FrameRect
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Init Toolbox
    a.lwz(3, impOff(40), 2);
    a.addi(3, 3, 202);
    a.callTVector(impOff(0));  // InitGraf(&qd.thePort)
    a.callTVector(impOff(1));  // InitFonts
    a.callTVector(impOff(2));  // InitWindows
    a.callTVector(impOff(3));  // InitMenus
    a.callTVector(impOff(4));  // InitCursor

    // Build menus: Apple(1), File(2), Wave(3), Tone(4)
    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5)); // NewMenu
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6)); // AppendMenu
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));             // InsertMenu
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrWave,  kStrWaveIt);
    addMenu(4, kStrTone,  kStrToneIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // NewCWindow(0, {42,40,422,600}, title, true, 0, -1, true, 0)
    setRect(40, 42, static_cast<int16_t>(40 + kWinW), static_cast<int16_t>(42 + kWinH));
    a.li(3, 0);
    a.addi(4, 2, kRect);
    a.addi(5, 2, kStrTitle);
    a.li(6, 1);
    a.li(7, 0);
    a.li(8, -1);
    a.li(9, 1);
    a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.stw(3, kWinPtr, 2);
    a.callTVector(impOff(13)); // SetPort

    // Open SoundLib channel: SndNewChannel(&kSndChan, 5 /*sampledSynth*/, 0x0080 /*initMono*/, 0)
    a.addi(3, 2, kSndChan);
    a.li(4, 5);
    a.li(5, 0x0080);
    a.li(6, 0);
    a.callTVector(impOff(34)); // SndNewChannel

    // Initial synth + playback + render
    a.bl("synth_and_play");
    a.bl("draw_ui");

    // Event loop
    a.label("ev_loop");
    a.li(3, -1); // everyEvent
    a.addi(4, 2, kEvt);
    a.li(5, 2);  // sleep
    a.li(6, 0);
    a.callTVector(impOff(26)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_loop");

    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // SetPort
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(27)); // BeginUpdate
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(28)); // EndUpdate
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin);
    a.callTVector(impOff(29)); // FindWindow
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2);
    a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    setRect(0, 20, 640, 480);
    a.addi(5, 2, kRect);
    a.callTVector(impOff(31)); // DragWindow
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2);
    a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(32)); // TrackGoAway
    a.cmpwi(3, 0);
    a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); // MenuSelect
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // SetPort
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2);
    a.addi(3, 2, kPt);
    a.callTVector(impOff(30)); // GlobalToLocal
    a.lha(14, kPt, 2); // y
    a.lha(15, static_cast<int16_t>(kPt + 2), 2); // x

    // Check waveform buttons (y in [5..24])
    a.cmpwi(14, 5);  a.blt("md_chk_piano");
    a.cmpwi(14, 24); a.bgt("md_chk_piano");
    a.cmpwi(15, 10); a.blt("ev_loop");
    a.cmpwi(15, 92); a.bgt("md_wb1"); a.li(3, 0); a.b("md_set_wave");
    a.label("md_wb1");
    a.cmpwi(15, 98);  a.blt("ev_loop");
    a.cmpwi(15, 184); a.bgt("md_wb2"); a.li(3, 1); a.b("md_set_wave");
    a.label("md_wb2");
    a.cmpwi(15, 190); a.blt("ev_loop");
    a.cmpwi(15, 268); a.bgt("md_wb3"); a.li(3, 2); a.b("md_set_wave");
    a.label("md_wb3");
    a.cmpwi(15, 274); a.blt("ev_loop");
    a.cmpwi(15, 364); a.bgt("ev_loop"); a.li(3, 3);
    a.label("md_set_wave");
    a.stw(3, kCurWave, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("ev_loop");

    // Check 8-key piano (x in [12..547], y in [230..364])
    a.label("md_chk_piano");
    a.cmpwi(14, kPianoY); a.blt("ev_loop");
    a.cmpwi(14, static_cast<int16_t>(kPianoY + kKeyH)); a.bgt("ev_loop");
    a.cmpwi(15, kPianoX); a.blt("ev_loop");
    a.cmpwi(15, static_cast<int16_t>(kPianoX + 8 * kKeyW)); a.bge("ev_loop");
    a.addi(15, 15, static_cast<int16_t>(-kPianoX));
    a.li(4, kKeyW);
    a.divw(3, 15, 4);
    a.stw(3, kCurNote, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2);
    a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2);
    a.andi_(15, 15, 0x0100); // cmdKey
    a.cmpwi(15, 0);
    a.beq("kd_plain");
    a.mr(3, 14);
    a.callTVector(impOff(10)); // MenuKey
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("kd_plain");
    // Quit on q / Q / Esc
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    // Replay on Space
    a.cmpwi(14, ' '); a.beq("kd_replay");
    // Waveforms 1..4
    a.cmpwi(14, '1'); a.beq("kd_w0");
    a.cmpwi(14, '2'); a.beq("kd_w1");
    a.cmpwi(14, '3'); a.beq("kd_w2");
    a.cmpwi(14, '4'); a.beq("kd_w3");
    // Notes A S D F G H J K (lower/upper)
    static const char kKeysLo[8] = {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k'};
    static const char kKeysHi[8] = {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K'};
    for (int i = 0; i < 8; ++i) {
        std::string lbl = "kd_n" + std::to_string(i);
        a.cmpwi(14, kKeysLo[i]); a.beq(lbl);
        a.cmpwi(14, kKeysHi[i]); a.beq(lbl);
    }
    a.b("ev_loop");

    a.label("kd_replay");
    a.bl("synth_and_play");
    a.b("ev_loop");

    for (int i = 0; i < 4; ++i) {
        a.label("kd_w" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.b("md_set_wave");
    }
    for (int i = 0; i < 8; ++i) {
        a.label("kd_n" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.stw(3, kCurNote, 2);
        a.bl("synth_and_play");
        a.bl("draw_ui");
        a.b("ev_loop");
    }

    // Menu dispatch subroutine (r3 = (menuID << 16) | item)
    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3);
    a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_wave");
    a.cmpwi(15, 1); a.beq("do_quit");
    a.b("hm_done");
    a.label("hm_wave");
    a.cmpwi(14, 3); a.bne("hm_tone");
    a.cmpwi(15, 1); a.blt("hm_done");
    a.cmpwi(15, 4); a.bgt("hm_done");
    a.addi(3, 15, -1);
    a.stw(3, kCurWave, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("hm_done");
    a.label("hm_tone");
    a.cmpwi(14, 4); a.bne("hm_done");
    a.cmpwi(15, 1); a.beq("hm_replay");
    a.cmpwi(15, 2); a.beq("hm_c4");
    a.cmpwi(15, 3); a.beq("hm_e4");
    a.cmpwi(15, 4); a.beq("hm_g4");
    a.cmpwi(15, 5); a.beq("hm_a4");
    a.b("hm_done");
    a.label("hm_replay"); a.bl("synth_and_play"); a.b("hm_done");
    a.label("hm_c4"); a.li(3, 0); a.b("hm_set_note");
    a.label("hm_e4"); a.li(3, 2); a.b("hm_set_note");
    a.label("hm_g4"); a.li(3, 4); a.b("hm_set_note");
    a.label("hm_a4"); a.li(3, 5);
    a.label("hm_set_note");
    a.stw(3, kCurNote, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.label("hm_done");
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    a.label("do_quit");
    a.lwz(3, kSndChan, 2);
    a.cmpwi(3, 0);
    a.beq("dq_exit");
    a.li(4, 1);
    a.callTVector(impOff(36)); // SndDisposeChannel
    a.label("dq_exit");
    a.callTVector(impOff(33)); // ExitToShell
    a.addi(1, 1, 128);
    a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // eval_wave(f1 = phase >= 0) -> f1 in [-1.0, +1.0] (PPC FPU + MathLib::sin)
    // =========================================================================
    a.label("eval_wave");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    // Wrap phase to [0, 1): frac = phase - trunc(phase)
    a.fctiwz(0, 1);
    a.stfd(0, kTmpDbl, 2);
    a.lwz(4, static_cast<int16_t>(kTmpDbl + 4), 2);
    i2d(2, 4, 5);
    a.fsub(1, 1, 2);

    a.lwz(3, kCurWave, 2);
    a.cmpwi(3, 0); a.beq("ew_sine");
    a.cmpwi(3, 1); a.beq("ew_square");
    a.cmpwi(3, 2); a.beq("ew_saw");
    // Triangle: phase < 0.5 ? (4*phase - 1) : (3 - 4*phase)
    a.lfd(0, kHalf, 2);
    a.fcmpu(0, 1, 0);
    a.blt("ew_tri_up");
    a.lfd(0, kFour, 2); a.lfd(2, kThree, 2);
    a.fnmsub(1, 1, 0, 2); // 3 - 4*phase
    a.b("ew_done");
    a.label("ew_tri_up");
    a.lfd(0, kFour, 2); a.lfd(2, kOne, 2);
    a.fmsub(1, 1, 0, 2);  // 4*phase - 1
    a.b("ew_done");

    a.label("ew_sine");
    a.lfd(0, kTwoPi, 2);
    a.fmul(1, 1, 0);
    a.callTVector(impOff(37)); // MathLib::sin(2*pi*phase)
    a.b("ew_done");

    a.label("ew_square");
    a.lfd(0, kHalf, 2);
    a.fcmpu(0, 1, 0);
    a.blt("ew_sq_hi");
    a.lfd(1, kNegOne, 2);
    a.b("ew_done");
    a.label("ew_sq_hi");
    a.lfd(1, kOne, 2);
    a.b("ew_done");

    a.label("ew_saw");
    a.lfd(0, kTwo, 2); a.lfd(2, kOne, 2);
    a.fmsub(1, 1, 0, 2); // 2*phase - 1

    a.label("ew_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // synth_and_play(): synthesize kNumPcm samples into stdSH + SndDoCommand
    // =========================================================================
    a.label("synth_and_play");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurNote, 2);
    a.slwi(3, 3, 3); // * 8
    a.addi(4, 2, kFreqTbl);
    a.add(4, 4, 3);
    a.lfd(14, 0, 4); // f14 = freqHz
    a.lfd(15, kSampleRate, 2);
    a.fdiv(14, 14, 15); // f14 = phaseInc = freq / 22050
    a.lfd(15, kZero, 2); // f15 = phase = 0
    a.lfd(16, kNumPcmD, 2);
    a.li(16, 0); // i = 0
    a.addi(17, 2, static_cast<int16_t>(kStdSH + 22)); // pcm base
    a.label("sp_loop");
    a.fmr(1, 15);
    a.bl("eval_wave"); // f1 in [-1, 1]
    // Fade-out envelope: env = 1 - i / N
    i2d(2, 16, 5);
    a.fdiv(2, 2, 16);
    a.lfd(0, kOne, 2);
    a.fsub(2, 0, 2);
    a.fmul(1, 1, 2);
    // sample = 128 + wave * env * 96
    a.lfd(0, kAmp96, 2);
    a.lfd(2, kMid128, 2);
    a.fmadd(1, 1, 0, 2);
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(3, static_cast<int16_t>(kTmpDbl + 4), 2);
    a.stbx(3, 17, 16);
    a.fadd(15, 15, 14);
    a.addi(16, 16, 1);
    a.cmpwi(16, kNumPcm);
    a.blt("sp_loop");

    // Issue SndDoCommand(chan, &kSndCmd, false)
    a.lwz(3, kSndChan, 2);
    a.cmpwi(3, 0);
    a.beq("sp_done");
    a.addi(4, 2, kStdSH);
    a.stw(4, static_cast<int16_t>(kSndCmd + 4), 2);
    a.addi(4, 2, kSndCmd);
    a.li(5, 0);
    a.callTVector(impOff(35)); // SndDoCommand
    a.label("sp_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // c2p_draw(): convert kCStr (C string) to kPStr (Pascal) and DrawString
    // =========================================================================
    a.label("c2p_draw");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kCStr);
    a.callTVector(impOff(39)); // strlen
    a.cmpwi(3, 60);
    a.ble("c2p_ok");
    a.li(3, 60);
    a.label("c2p_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0);
    a.addi(5, 2, kCStr);
    a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("c2p_copy");
    a.cmpw(4, 3);
    a.bge("c2p_emit");
    a.add(7, 5, 4); a.lbz(8, 0, 7);
    a.stbx(8, 6, 4);
    a.addi(4, 4, 1);
    a.b("c2p_copy");
    a.label("c2p_emit");
    a.addi(3, 2, kPStr);
    a.callTVector(impOff(25)); // DrawString
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // draw_ui(): Header + HUD + Phosphor Scope + 16-Band Spectrum + 8-Key Piano
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);

    // Background classic light gray
    setRGB(0xE000, 0xE400, 0xE800);
    paintRect(0, 0, kWinW, kWinH);
    setRGB(0xD000, 0xD400, 0xD800);
    paintRect(0, 0, kWinW, 29);
    setRGB(0x7000, 0x7800, 0x8000);
    paintRect(0, 29, kWinW, 30);

    // 4 Waveform selector buttons
    a.li(3, 3); a.callTVector(impOff(23));  // TextFont(geneva)
    a.li(3, 10); a.callTVector(impOff(24)); // TextSize(10)
    static const int16_t kBtnL[4] = {10, 98, 190, 274};
    static const int16_t kBtnR[4] = {92, 184, 268, 364};
    a.lwz(18, kCurWave, 2);
    for (int i = 0; i < 4; ++i) {
        std::string inact = "wb_inact" + std::to_string(i);
        std::string txt   = "wb_txt" + std::to_string(i);
        a.cmpwi(18, static_cast<int16_t>(i));
        a.bne(inact);
        setRGB(0x1000, 0x5800, 0x2800);
        paintRect(kBtnL[i], 5, kBtnR[i], 24);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        a.b(txt);
        a.label(inact);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        paintRect(kBtnL[i], 5, kBtnR[i], 24);
        setRGB(0x2000, 0x2000, 0x2000);
        a.label(txt);
        a.li(3, static_cast<int16_t>(kBtnL[i] + 10)); a.li(4, 18); a.callTVector(impOff(20)); // MoveTo
        a.addi(3, 2, static_cast<int16_t>(kWaveBtnStr + i * 16)); a.callTVector(impOff(25)); // DrawString
        setRGB(0x3000, 0x3800, 0x3800);
        frameRect(kBtnL[i], 5, kBtnR[i], 24);
    }

    // Live HUD: "%s  %.1f Hz  %s"
    a.lwz(19, kCurNote, 2);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.slwi(5, 19, 2); a.addi(6, 2, kNoteNameC); a.add(5, 6, 5); // note name C* (r5, slot 2)
    a.slwi(6, 19, 3); a.addi(7, 2, kFreqTbl); a.add(6, 7, 6);
    a.lfd(1, 0, 6); // freqHz in f1 (consumes slots 3..4 in PPC varargs ABI)
    a.mulli(8, 18, 12); a.addi(7, 2, kWaveNameC); a.add(8, 7, 8); // wave name C* (r8, slot 5)
    a.callTVector(impOff(38)); // sprintf
    setRGB(0x0C00, 0x3000, 0x1800);
    a.li(3, 382); a.li(4, 18); a.callTVector(impOff(20));
    a.bl("c2p_draw");

    // ---- Phosphor-Green CRT Oscilloscope ----
    setRGB(0x0600, 0x1A00, 0x0C00);
    paintRect(kScopeX, kScopeY, static_cast<int16_t>(kScopeX + kScopeW), static_cast<int16_t>(kScopeY + kScopeH));
    // Grid lines
    setRGB(0x1200, 0x3E00, 0x1E00);
    for (int gx = 1; gx <= 7; ++gx) {
        int16_t x = static_cast<int16_t>(kScopeX + gx * 44);
        a.li(3, x); a.li(4, static_cast<int16_t>(kScopeY + 1)); a.callTVector(impOff(20));
        a.li(3, x); a.li(4, static_cast<int16_t>(kScopeY + kScopeH - 1)); a.callTVector(impOff(21));
    }
    for (int gy = 1; gy <= 3; ++gy) {
        int16_t y = static_cast<int16_t>(kScopeY + gy * 44);
        if (gy == 2) continue;
        a.li(3, static_cast<int16_t>(kScopeX + 1)); a.li(4, y); a.callTVector(impOff(20));
        a.li(3, static_cast<int16_t>(kScopeX + kScopeW - 1)); a.li(4, y); a.callTVector(impOff(21));
    }
    // Brighter center X-axis
    setRGB(0x1E00, 0x6400, 0x2E00);
    a.li(3, static_cast<int16_t>(kScopeX + 1)); a.li(4, 127); a.callTVector(impOff(20));
    a.li(3, static_cast<int16_t>(kScopeX + kScopeW - 1)); a.li(4, 127); a.callTVector(impOff(21));
    // Outer bezel
    setRGB(0x2800, 0x3000, 0x2C00);
    frameRect(kScopeX, kScopeY, static_cast<int16_t>(kScopeX + kScopeW), static_cast<int16_t>(kScopeY + kScopeH));
    // CRT label
    setRGB(0x5A00, 0xDC00, 0x7800);
    a.li(3, static_cast<int16_t>(kScopeX + 8)); a.li(4, static_cast<int16_t>(kScopeY + 15)); a.callTVector(impOff(20));
    a.addi(3, 2, kStrScopeLbl); a.callTVector(impOff(25));

    // Trace pass 0 = soft phosphor bloom (+1px y), pass 1 = bright phosphor core
    a.li(22, 0);
    a.label("sc_pass");
    a.cmpwi(22, 0); a.bne("sc_core_col");
    setRGB(0x1800, 0x8C00, 0x3800);
    a.b("sc_go");
    a.label("sc_core_col");
    setRGB(0x4000, 0xFFFF, 0x6E00);
    a.label("sc_go");
    a.li(16, 0);
    a.label("sc_loop");
    i2d(1, 16, 5);
    a.lfd(0, kScopeCyc, 2);
    a.fmul(1, 1, 0); // phase = i * 2.0 / 340.0
    a.bl("eval_wave");
    a.lfd(0, kScopeAmp, 2);
    a.fneg(0, 0);
    a.lfd(2, kScopeMidY, 2);
    a.fmadd(1, 1, 0, 2); // y = 127 - 66 * wave
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(4, static_cast<int16_t>(kTmpDbl + 4), 2);
    a.cmpwi(22, 0); a.bne("sc_noy");
    a.addi(4, 4, 1); // +1px soft bloom on pass 0, exact trace on pass 1
    a.label("sc_noy");
    a.addi(3, 16, static_cast<int16_t>(kScopeX + 8));
    a.cmpwi(16, 0); a.bne("sc_lineto");
    a.callTVector(impOff(20)); // MoveTo
    a.b("sc_next");
    a.label("sc_lineto");
    a.callTVector(impOff(21)); // LineTo
    a.label("sc_next");
    a.addi(16, 16, 1);
    a.cmpwi(16, kScopePts);
    a.blt("sc_loop");
    a.addi(22, 22, 1);
    a.cmpwi(22, 2);
    a.blt("sc_pass");

    // ---- 16-Band Harmonic Spectrum Analyzer ----
    setRGB(0x0600, 0x1600, 0x1000);
    paintRect(kSpecX, kSpecY, static_cast<int16_t>(kSpecX + kSpecW), static_cast<int16_t>(kSpecY + kSpecH));
    setRGB(0x2800, 0x3000, 0x2C00);
    frameRect(kSpecX, kSpecY, static_cast<int16_t>(kSpecX + kSpecW), static_cast<int16_t>(kSpecH + kSpecY));
    setRGB(0x5A00, 0xDC00, 0x7800);
    a.li(3, static_cast<int16_t>(kSpecX + 10)); a.li(4, static_cast<int16_t>(kSpecY + 15)); a.callTVector(impOff(20));
    a.addi(3, 2, kStrSpecLbl); a.callTVector(impOff(25));

    a.li(16, 1); // harmonic k = 1..16
    a.label("hm_bar_loop");
    a.lwz(3, kCurWave, 2);
    a.lfd(1, kZero, 2);
    a.cmpwi(3, 0); a.beq("hb_sine");
    a.cmpwi(3, 1); a.beq("hb_sq");
    a.cmpwi(3, 2); a.beq("hb_saw");
    // Triangle: odd k -> 1/(k*k)
    a.andi_(4, 16, 1); a.cmpwi(4, 0); a.beq("hb_draw");
    i2d(2, 16, 5); a.fmul(2, 2, 2); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2);
    a.b("hb_draw");
    a.label("hb_sine");
    a.cmpwi(16, 1); a.bne("hb_draw");
    a.lfd(1, kOne, 2); a.b("hb_draw");
    a.label("hb_sq");
    a.andi_(4, 16, 1); a.cmpwi(4, 0); a.beq("hb_draw");
    i2d(2, 16, 5); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2); a.b("hb_draw");
    a.label("hb_saw");
    i2d(2, 16, 5); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2);
    a.label("hb_draw");
    a.lfd(0, kBarMaxH, 2);
    a.fmul(1, 1, 0);
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(17, static_cast<int16_t>(kTmpDbl + 4), 2); // bar height in pixels (0..134)
    // x0 = kSpecX + 5 + (k - 1) * 10
    a.addi(20, 16, -1);
    a.mulli(20, 20, 10);
    a.addi(20, 20, static_cast<int16_t>(kSpecX + 5));
    // Draw LED segments bottom-up in 4px steps
    a.li(21, 0);
    a.label("hb_seg_loop");
    a.cmpw(21, 17);
    a.bge("hb_next");
    a.cmpwi(21, 104); a.bge("hb_col_hi");
    a.cmpwi(21, 68);  a.bge("hb_col_mid");
    setRGB(0x3000, 0xF000, 0x6000); a.b("hb_seg_go");
    a.label("hb_col_mid");
    setRGB(0xD200, 0xF000, 0x3200); a.b("hb_seg_go");
    a.label("hb_col_hi");
    setRGB(0xFF00, 0x8200, 0x3000);
    a.label("hb_seg_go");
    a.li(0, static_cast<int16_t>(kSpecY + kSpecH - 10));
    a.subf(14, 21, 0); // bot = 206 - segY
    a.addi(15, 14, -3); // top = bot - 3
    a.addi(3, 2, kRect);
    a.mr(4, 20); a.mr(5, 15); a.addi(6, 20, 8); a.mr(7, 14);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect
    a.addi(21, 21, 5);
    a.b("hb_seg_loop");
    a.label("hb_next");
    a.addi(16, 16, 1);
    a.cmpwi(16, 17);
    a.blt("hm_bar_loop");

    // ---- 8-Key Playable Piano (C4..C5) ----
    a.lwz(19, kCurNote, 2);
    for (int i = 0; i < 8; ++i) {
        int16_t kl = static_cast<int16_t>(kPianoX + i * kKeyW);
        int16_t kr = static_cast<int16_t>(kl + kKeyW);
        std::string nAct = "pk_w" + std::to_string(i);
        std::string nDrw = "pk_d" + std::to_string(i);
        a.cmpwi(19, static_cast<int16_t>(i));
        a.bne(nAct);
        setRGB(0xA500, 0xFA00, 0xB900); // Active mint highlight
        a.b(nDrw);
        a.label(nAct);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        a.label(nDrw);
        paintRect(kl, kPianoY, kr, static_cast<int16_t>(kPianoY + kKeyH));
        setRGB(0x2000, 0x2400, 0x2800);
        frameRect(kl, kPianoY, kr, static_cast<int16_t>(kPianoY + kKeyH));
        // Note name + keyboard shortcut
        a.li(3, static_cast<int16_t>(kl + 25)); a.li(4, static_cast<int16_t>(kPianoY + kKeyH - 26)); a.callTVector(impOff(20));
        a.addi(3, 2, static_cast<int16_t>(kNoteNameStr + i * 4)); a.callTVector(impOff(25));
        setRGB(0x6000, 0x7000, 0x6800);
        a.li(3, static_cast<int16_t>(kl + 29)); a.li(4, static_cast<int16_t>(kPianoY + kKeyH - 10)); a.callTVector(impOff(20));
        a.addi(3, 2, static_cast<int16_t>(kKeyLblStr + i * 4)); a.callTVector(impOff(25));
    }
    // Decorative black keys (between C-D, D-E, F-G, G-A, A-B)
    static const int kBlackIdx[5] = {0, 1, 3, 4, 5};
    setRGB(0x1400, 0x1800, 0x1A00);
    for (int bi : kBlackIdx) {
        int16_t bx = static_cast<int16_t>(kPianoX + (bi + 1) * kKeyW - 19);
        paintRect(bx, kPianoY, static_cast<int16_t>(bx + 38), static_cast<int16_t>(kPianoY + 78));
    }

    // Bottom hint strip
    setRGB(0x3800, 0x4200, 0x3C00);
    a.li(3, 12); a.li(4, 376); a.callTVector(impOff(20));
    a.addi(3, 2, kStrHint); a.callTVector(impOff(25));

    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Synth & Oscilloscope (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Conway's Life Lab (PPC): 96x64 Toroidal B3/S23 + Age Heatmap
// =============================================================================
bool buildLifePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"InitCursor",      kPEFTVectorSymbol}, // 4
        {"NewMenu",         kPEFTVectorSymbol}, // 5
        {"AppendMenu",      kPEFTVectorSymbol}, // 6
        {"InsertMenu",      kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",     kPEFTVectorSymbol}, // 8
        {"MenuSelect",      kPEFTVectorSymbol}, // 9
        {"MenuKey",         kPEFTVectorSymbol}, // 10
        {"HiliteMenu",      kPEFTVectorSymbol}, // 11
        {"NewCWindow",      kPEFTVectorSymbol}, // 12
        {"SetPort",         kPEFTVectorSymbol}, // 13
        {"SetRect",         kPEFTVectorSymbol}, // 14
        {"EraseRect",       kPEFTVectorSymbol}, // 15
        {"PaintRect",       kPEFTVectorSymbol}, // 16
        {"FrameRect",       kPEFTVectorSymbol}, // 17
        {"MoveTo",          kPEFTVectorSymbol}, // 18
        {"LineTo",          kPEFTVectorSymbol}, // 19
        {"RGBForeColor",    kPEFTVectorSymbol}, // 20
        {"TextFont",        kPEFTVectorSymbol}, // 21
        {"TextSize",        kPEFTVectorSymbol}, // 22
        {"DrawString",      kPEFTVectorSymbol}, // 23
        {"WaitNextEvent",   kPEFTVectorSymbol}, // 24
        {"BeginUpdate",     kPEFTVectorSymbol}, // 25
        {"EndUpdate",       kPEFTVectorSymbol}, // 26
        {"FindWindow",      kPEFTVectorSymbol}, // 27
        {"GlobalToLocal",   kPEFTVectorSymbol}, // 28
        {"DragWindow",      kPEFTVectorSymbol}, // 29
        {"TrackGoAway",     kPEFTVectorSymbol}, // 30
        {"ExitToShell",     kPEFTVectorSymbol}, // 31
        {"NewGWorld",       kPEFTVectorSymbol}, // 32
        {"GetGWorldPixMap", kPEFTVectorSymbol}, // 33
        {"GetPixBaseAddr",  kPEFTVectorSymbol}, // 34
        {"CopyBits",        kPEFTVectorSymbol}, // 35
        {"Microseconds",    kPEFTVectorSymbol}, // 36
        {"sprintf",         kPEFTVectorSymbol}, // 37
        {"strlen",          kPEFTVectorSymbol}, // 38
        {"qd",              kPEFDataSymbol},    // 39
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kGridW = 96;
    constexpr int16_t kGridH = 64;
    constexpr int16_t kCells = kGridW * kGridH; // 6144
    constexpr int16_t kGwW   = kGridW * 3;      // 288 (2x2 lit + 1px gap)
    constexpr int16_t kGwH   = kGridH * 3;      // 192
    constexpr int16_t kWinW  = 592;
    constexpr int16_t kWinH  = 436;
    constexpr int16_t kCanX  = 8;
    constexpr int16_t kCanY  = 34;
    constexpr int16_t kCanW  = 576; // 96 * 6
    constexpr int16_t kCanH  = 384; // 64 * 6

    // ---- RTOC Data Layout (imports 8..167, all < 15000) ----
    constexpr int16_t kBiasPos     = 168; // 2^52
    constexpr int16_t kInsnPerGen  = 176; // 307200.0
    constexpr int16_t kCurPreset   = 184; // 0..4
    constexpr int16_t kPaused      = 188; // 0=running, 1=paused
    constexpr int16_t kGen         = 192;
    constexpr int16_t kPop         = 196;
    constexpr int16_t kCurGrid     = 200; // 0=A, 1=B
    constexpr int16_t kRngState    = 204;
    constexpr int16_t kWinPtr      = 208;
    constexpr int16_t kGwPtr       = 212;
    constexpr int16_t kGwRowBytes  = 216;
    constexpr int16_t kGwBase      = 220;
    constexpr int16_t kOutWin      = 224;
    constexpr int16_t kLastMipsDbl = 232;
    constexpr int16_t kUs0         = 240;
    constexpr int16_t kUs1         = 248;
    constexpr int16_t kTmpDbl      = 256;
    constexpr int16_t kEvt         = 264; // 16B
    constexpr int16_t kRect        = 280; // 8B
    constexpr int16_t kSrcRect     = 288; // 8B
    constexpr int16_t kRGB         = 296; // 6B
    constexpr int16_t kPt          = 304; // 4B
    constexpr int16_t kCStr        = 312; // 80B
    constexpr int16_t kPStr        = 392; // 84B

    constexpr int16_t kStrTitle    = 480; // 32B Pascal
    constexpr int16_t kStrApple    = 512;
    constexpr int16_t kStrAppleIt  = 520;
    constexpr int16_t kStrFile     = 552;
    constexpr int16_t kStrFileIt   = 560;
    constexpr int16_t kStrPat      = 576;
    constexpr int16_t kStrPatIt    = 584; // 80B Pascal
    constexpr int16_t kStrSim      = 664;
    constexpr int16_t kStrSimIt    = 672; // 48B Pascal
    constexpr int16_t kStrRule     = 720; // 24B Pascal
    constexpr int16_t kStrHudFmt   = 744; // 64B C
    constexpr int16_t kBtnStr      = 808; // 8 x 12B Pascal (96B)
    constexpr int16_t kPresetNameC = 904; // 5 x 16B C (80B)
    constexpr int16_t kStrRunC     = 984;
    constexpr int16_t kStrPauseC   = 992;
    constexpr int16_t kStrBtnPause = 1000;
    constexpr int16_t kStrBtnRun   = 1008;
    constexpr int16_t kPatGun      = 1024; // pairs (x,y), 0xFF end
    constexpr int16_t kPatPulsar   = 1120;
    constexpr int16_t kPatRPent    = 1248;
    constexpr int16_t kPatAcorn    = 1280;
    constexpr int16_t kColorLUT    = 1312; // 256 * 4 = 1024B -> 2336
    constexpr int16_t kGridA       = 2336; // 6144B -> 8480
    constexpr int16_t kGridB       = 8480; // 6144B -> 14624
    constexpr int16_t kDataSize    = 14632;

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF64 = [&](int16_t off, double d) {
        uint64_t u = 0; std::memcpy(&u, &d, 8);
        putBE32(off, static_cast<uint32_t>(u >> 32));
        putBE32(static_cast<int16_t>(off + 4), static_cast<uint32_t>(u & 0xFFFFFFFFu));
    };
    auto putPStr = [&](int16_t off, const std::string& s) {
        data[off] = static_cast<uint8_t>(s.size());
        std::memcpy(data.data() + off + 1, s.data(), s.size());
    };
    auto putCStr = [&](int16_t off, const std::string& s) {
        std::memcpy(data.data() + off, s.data(), s.size());
        data[off + static_cast<int16_t>(s.size())] = 0;
    };
    auto putPairs = [&](int16_t off, const std::vector<std::pair<int, int>>& pts, int ox, int oy) {
        int16_t p = off;
        for (const auto& [x, y] : pts) {
            data[p++] = static_cast<uint8_t>(x + ox);
            data[p++] = static_cast<uint8_t>(y + oy);
        }
        data[p++] = 0xFFu;
        data[p++] = 0xFFu;
    };

    putF64(kBiasPos, 4503599627370496.0);
    putF64(kInsnPerGen, 307200.0);
    putF64(kLastMipsDbl, 0.0);
    putBE32(kCurPreset, 0u);
    putBE32(kPaused, 0u);
    putBE32(kRngState, 0xC0FFEE42u);

    putPStr(kStrTitle,   "Conway's Life Lab (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Life (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrPat,     "Pattern");
    putPStr(kStrPatIt,   "1: Glider Gun/1;2: Pulsar/2;3: R-Pentomino/3;4: Random Soup/4;5: Acorn/5");
    putPStr(kStrSim,     "Sim");
    putPStr(kStrSimIt,   "Pause or Resume/ ;Single Step/S;Clear/C");
    putPStr(kStrRule,    "Rule B3/S23");
    putCStr(kStrHudFmt,  "Gen:%u  Pop:%u  %s  %s  Rule B3/S23  %.0f MIPS");
    static const char* const kBtns[8] = {"1:Gun", "2:Pulsar", "3:R-Pent", "4:Soup", "5:Acorn", "Pause", "Step", "Clear"};
    for (int i = 0; i < 8; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    static const char* const kPNames[5] = {"Glider Gun", "Pulsar", "R-Pentomino", "Random Soup", "Acorn"};
    for (int i = 0; i < 5; ++i) putCStr(static_cast<int16_t>(kPresetNameC + i * 16), kPNames[i]);
    putCStr(kStrRunC, "RUN");
    putCStr(kStrPauseC, "PAUSE");
    putPStr(kStrBtnPause, "Pause");
    putPStr(kStrBtnRun, "Run");

    // Gosper Glider Gun (36 cells)
    putPairs(kPatGun, {
        {0,4},{0,5},{1,4},{1,5},
        {10,4},{10,5},{10,6},{11,3},{11,7},{12,2},{12,8},{13,2},{13,8},
        {14,5},{15,3},{15,7},{16,4},{16,5},{16,6},{17,5},
        {20,2},{20,3},{20,4},{21,2},{21,3},{21,4},{22,1},{22,5},
        {24,0},{24,1},{24,5},{24,6},
        {34,2},{34,3},{35,2},{35,3}
    }, 8, 8);

    // Pulsar (48 cells, period 3)
    {
        std::vector<std::pair<int, int>> pl;
        static const int kO[3] = {2, 3, 4};
        for (int k : kO) {
            for (int sx : {-1, 1}) {
                for (int sy : {-1, 1}) {
                    pl.push_back({sx * k, sy * 1});
                    pl.push_back({sx * k, sy * 6});
                    pl.push_back({sx * 1, sy * k});
                    pl.push_back({sx * 6, sy * k});
                }
            }
        }
        putPairs(kPatPulsar, pl, 48, 32);
    }
    putPairs(kPatRPent, {{1,0},{2,0},{0,1},{1,1},{1,2}}, 47, 30);
    putPairs(kPatAcorn, {{1,0},{3,1},{0,2},{1,2},{4,2},{5,2},{6,2}}, 44, 30);

    // 256-entry Cell-Age Color Heatmap LUT (0=charcoal dead, 1=spark cyan -> gold -> magenta)
    auto lerpCol = [](uint8_t r0, uint8_t g0, uint8_t b0, uint8_t r1, uint8_t g1, uint8_t b1, float t) -> uint32_t {
        uint8_t r = static_cast<uint8_t>(r0 + (r1 - r0) * t);
        uint8_t g = static_cast<uint8_t>(g0 + (g1 - g0) * t);
        uint8_t b = static_cast<uint8_t>(b0 + (b1 - b0) * t);
        return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    };
    putBE32(kColorLUT, 0x0010121Au); // dead cell charcoal
    for (int age = 1; age < 256; ++age) {
        uint32_t c;
        if (age == 1)       c = 0x00A8FFFFu; // brand-new electric white-cyan spark
        else if (age <= 7)  c = lerpCol(0x00, 0xE5, 0xFF, 0x20, 0xE8, 0x90, (age - 2) / 5.0f);
        else if (age <= 19) c = lerpCol(0x60, 0xEA, 0x60, 0xFF, 0xD5, 0x40, (age - 8) / 11.0f);
        else if (age <= 39) c = lerpCol(0xFF, 0xC4, 0x30, 0xFF, 0x52, 0x62, (age - 20) / 19.0f);
        else                c = lerpCol(0xF0, 0x40, 0xD8, 0x98, 0x28, 0xE8, std::min(1.0f, (age - 40) / 60.0f));
        putBE32(static_cast<int16_t>(kColorLUT + age * 4), c);
    }

    PPCAsm a;
    auto lbzx = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto xor_ = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (316u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2d = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330);
        a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2);
        a.lfd(0, kBiasPos, 2);
        a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB);
        a.callTVector(impOff(20)); // RGBForeColor
    };
    auto setRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        a.addi(3, 2, kRect); a.li(4, l); a.li(5, t); a.li(6, r); a.li(7, b);
        a.callTVector(impOff(14));
    };
    auto paintRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(16));
    };
    auto frameRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(17));
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(3, impOff(39), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0));  // InitGraf
    a.callTVector(impOff(1));  // InitFonts
    a.callTVector(impOff(2));  // InitWindows
    a.callTVector(impOff(3));  // InitMenus
    a.callTVector(impOff(4));  // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrPat,   kStrPatIt);
    addMenu(4, kStrSim,   kStrSimIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // 288 x 192 32-bit xRGB8888 offscreen GWorld
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32)); // NewGWorld
    a.lwz(3, kGwPtr, 2);
    a.callTVector(impOff(33)); // GetGWorldPixMap
    a.mr(14, 3);
    a.lwz(4, 0, 14);
    a.lhz(4, 4, 4);
    a.andi_(4, 4, 0x3FFF);
    a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14);
    a.callTVector(impOff(34)); // GetPixBaseAddr
    a.stw(3, kGwBase, 2);

    // NewCWindow(0, {34,24,470,616}, title, true, 0, -1, true, 0)
    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2);
    a.callTVector(impOff(13));

    a.li(3, 0);
    a.bl("load_preset");
    a.bl("draw_ui");

    // Event loop
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");

    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2);
    a.cmpwi(3, 0);
    a.bne("ev_loop");
    a.bl("step_life");
    a.bl("draw_grid_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin);
    a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30));
    a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2);
    a.addi(3, 2, kPt);
    a.callTVector(impOff(28));
    a.lha(14, kPt, 2);
    a.lha(15, static_cast<int16_t>(kPt + 2), 2);

    a.cmpwi(14, 5); a.blt("md_chk_grid");
    a.cmpwi(14, 24); a.bgt("md_chk_grid");
    static const int16_t kBL[8] = {8, 66, 130, 196, 254, 324, 386, 432};
    static const int16_t kBR[8] = {62, 126, 192, 250, 314, 382, 428, 478};
    for (int i = 0; i < 8; ++i) {
        std::string nxt = "md_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 5) {
            a.li(3, static_cast<int16_t>(i));
            a.bl("load_preset");
            a.bl("draw_ui");
        } else if (i == 5) {
            a.bl("toggle_pause");
        } else if (i == 6) {
            a.bl("step_life");
            a.bl("draw_grid_and_hud");
        } else {
            a.bl("clear_grid");
            a.bl("draw_grid_and_hud");
        }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("md_chk_grid");
    a.cmpwi(14, kCanY); a.blt("ev_loop");
    a.cmpwi(14, static_cast<int16_t>(kCanY + kCanH)); a.bge("ev_loop");
    a.cmpwi(15, kCanX); a.blt("ev_loop");
    a.cmpwi(15, static_cast<int16_t>(kCanX + kCanW)); a.bge("ev_loop");
    a.addi(15, 15, static_cast<int16_t>(-kCanX));
    a.addi(14, 14, static_cast<int16_t>(-kCanY));
    a.li(4, 6);
    a.divw(15, 15, 4);
    a.divw(14, 14, 4);
    a.mulli(14, 14, kGridW);
    a.add(14, 14, 15);
    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("md_g1");
    a.addi(4, 2, kGridA); a.b("md_gtog");
    a.label("md_g1"); a.addi(4, 2, kGridB);
    a.label("md_gtog");
    lbzx(5, 4, 14);
    a.lwz(6, kPop, 2);
    a.cmpwi(5, 0); a.bne("md_kill");
    a.li(5, 1); a.addi(6, 6, 1); a.b("md_gst");
    a.label("md_kill");
    a.li(5, 0); a.addi(6, 6, -1);
    a.label("md_gst");
    a.stbx(5, 4, 14);
    a.stw(6, kPop, 2);
    a.bl("draw_grid_and_hud");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2);
    a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2);
    a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    a.cmpwi(14, ' '); a.beq("kd_pause");
    a.cmpwi(14, 's'); a.beq("kd_step");
    a.cmpwi(14, 'S'); a.beq("kd_step");
    a.cmpwi(14, 'c'); a.beq("kd_clear");
    a.cmpwi(14, 'C'); a.beq("kd_clear");
    for (int i = 0; i < 5; ++i) {
        a.cmpwi(14, static_cast<int16_t>('1' + i));
        a.beq("kd_p" + std::to_string(i));
    }
    a.b("ev_loop");

    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_step");  a.bl("step_life"); a.bl("draw_grid_and_hud"); a.b("ev_loop");
    a.label("kd_clear"); a.bl("clear_grid"); a.bl("draw_grid_and_hud"); a.b("ev_loop");
    for (int i = 0; i < 5; ++i) {
        a.label("kd_p" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.bl("load_preset");
        a.bl("draw_ui");
        a.b("ev_loop");
    }

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2);
    a.cmpwi(3, 0); a.bne("tp_unpause");
    a.li(3, 1); a.b("tp_store");
    a.label("tp_unpause"); a.li(3, 0);
    a.label("tp_store"); a.stw(3, kPaused, 2);
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_pat");
    a.cmpwi(15, 1); a.beq("do_quit");
    a.b("hm_done");
    a.label("hm_pat");
    a.cmpwi(14, 3); a.bne("hm_sim");
    a.cmpwi(15, 1); a.blt("hm_done");
    a.cmpwi(15, 5); a.bgt("hm_done");
    a.addi(3, 15, -1); a.bl("load_preset"); a.bl("draw_ui");
    a.b("hm_done");
    a.label("hm_sim");
    a.cmpwi(14, 4); a.bne("hm_done");
    a.cmpwi(15, 1); a.beq("hms_p");
    a.cmpwi(15, 2); a.beq("hms_s");
    a.cmpwi(15, 3); a.beq("hms_c");
    a.b("hm_done");
    a.label("hms_p"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hms_s"); a.bl("step_life"); a.bl("draw_grid_and_hud"); a.b("hm_done");
    a.label("hms_c"); a.bl("clear_grid"); a.bl("draw_grid_and_hud");
    a.label("hm_done");
    a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // clear_grid()
    // =========================================================================
    a.label("clear_grid");
    a.li(3, 0); a.li(4, 0);
    a.addi(5, 2, kGridA);
    a.addi(6, 2, kGridB);
    a.label("cg_loop");
    a.stbx(4, 5, 3);
    a.stbx(4, 6, 3);
    a.addi(3, 3, 1);
    a.cmpwi(3, kCells);
    a.blt("cg_loop");
    a.stw(4, kGen, 2);
    a.stw(4, kPop, 2);
    a.stw(4, kCurGrid, 2);
    a.blr();

    // =========================================================================
    // load_preset(r3 = 0..4)
    // =========================================================================
    a.label("load_preset");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.stw(3, kCurPreset, 2);
    a.bl("clear_grid");
    a.lwz(3, kCurPreset, 2);
    a.cmpwi(3, 3); a.beq("lp_soup");
    a.cmpwi(3, 0); a.beq("lp_p0");
    a.cmpwi(3, 1); a.beq("lp_p1");
    a.cmpwi(3, 2); a.beq("lp_p2");
    a.addi(4, 2, kPatAcorn); a.b("lp_pairs");
    a.label("lp_p0"); a.addi(4, 2, kPatGun); a.b("lp_pairs");
    a.label("lp_p1"); a.addi(4, 2, kPatPulsar); a.b("lp_pairs");
    a.label("lp_p2"); a.addi(4, 2, kPatRPent);
    a.label("lp_pairs");
    a.addi(5, 2, kGridA);
    a.li(6, 0);
    a.label("lp_loop");
    a.lbz(7, 0, 4);
    a.cmpwi(7, 0xFF); a.beq("lp_done");
    a.lbz(8, 1, 4);
    a.mulli(8, 8, kGridW);
    a.add(8, 8, 7);
    a.li(9, 1);
    a.stbx(9, 5, 8);
    a.addi(6, 6, 1);
    a.addi(4, 4, 2);
    a.b("lp_loop");

    a.label("lp_soup");
    a.addi(5, 2, kGridA);
    a.lwz(7, kRngState, 2);
    a.li(6, 0); a.li(8, 0);
    a.label("lps_loop");
    a.slwi(9, 7, 13); xor_(7, 7, 9);
    a.srwi(9, 7, 17); xor_(7, 7, 9);
    a.slwi(9, 7, 5);  xor_(7, 7, 9);
    a.andi_(9, 7, 3);
    a.cmpwi(9, 0); a.bne("lps_next");
    a.li(9, 1); a.stbx(9, 5, 8); a.addi(6, 6, 1);
    a.label("lps_next");
    a.addi(8, 8, 1);
    a.cmpwi(8, kCells); a.blt("lps_loop");
    a.stw(7, kRngState, 2);

    a.label("lp_done");
    a.stw(6, kPop, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // step_life(): toroidal B3/S23 with age increment (1..255)
    // =========================================================================
    a.label("step_life");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("sl_b2a");
    a.addi(14, 2, kGridA); a.addi(15, 2, kGridB); a.li(3, 1); a.b("sl_go");
    a.label("sl_b2a");
    a.addi(14, 2, kGridB); a.addi(15, 2, kGridA); a.li(3, 0);
    a.label("sl_go");
    a.stw(3, kCurGrid, 2);
    a.li(18, 0);
    a.li(16, 0);

    a.label("sl_y");
    a.addi(19, 16, -1); a.cmpwi(19, 0); a.bge("sl_ym_ok"); a.li(19, static_cast<int16_t>(kGridH - 1));
    a.label("sl_ym_ok");
    a.addi(21, 16, 1);  a.cmpwi(21, kGridH); a.blt("sl_yp_ok"); a.li(21, 0);
    a.label("sl_yp_ok");
    a.mulli(19, 19, kGridW);
    a.mulli(20, 16, kGridW);
    a.mulli(21, 21, kGridW);

    a.li(17, 0);
    a.label("sl_x");
    a.addi(22, 17, -1); a.cmpwi(22, 0); a.bge("sl_xm_ok"); a.li(22, static_cast<int16_t>(kGridW - 1));
    a.label("sl_xm_ok");
    a.addi(23, 17, 1);  a.cmpwi(23, kGridW); a.blt("sl_xp_ok"); a.li(23, 0);
    a.label("sl_xp_ok");

    a.li(24, 0);
    auto addNb = [&](uint32_t rRow, uint32_t rCol) {
        std::string lbl = "nb_skip_" + std::to_string(a.code.size());
        a.add(3, rRow, rCol); lbzx(4, 14, 3);
        a.cmpwi(4, 0); a.beq(lbl);
        a.addi(24, 24, 1);
        a.label(lbl);
    };
    addNb(19, 22); addNb(19, 17); addNb(19, 23);
    addNb(20, 22);                addNb(20, 23);
    addNb(21, 22); addNb(21, 17); addNb(21, 23);

    a.add(3, 20, 17);
    lbzx(25, 14, 3);
    a.li(4, 0);
    a.cmpwi(25, 0); a.bne("sl_alive");
    a.cmpwi(24, 3); a.bne("sl_write");
    a.li(4, 1); a.addi(18, 18, 1); a.b("sl_write");
    a.label("sl_alive");
    a.cmpwi(24, 2); a.beq("sl_surv");
    a.cmpwi(24, 3); a.bne("sl_write");
    a.label("sl_surv");
    a.addi(4, 25, 1);
    a.cmpwi(4, 255); a.ble("sl_age_ok"); a.li(4, 255);
    a.label("sl_age_ok");
    a.addi(18, 18, 1);
    a.label("sl_write");
    a.stbx(4, 15, 3);

    a.addi(17, 17, 1);
    a.cmpwi(17, kGridW); a.blt("sl_x");
    a.addi(16, 16, 1);
    a.cmpwi(16, kGridH); a.blt("sl_y");

    a.stw(18, kPop, 2);
    a.lwz(3, kGen, 2); a.addi(3, 3, 1); a.stw(3, kGen, 2);

    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4);
    a.cmpwi(3, 1); a.bge("sl_us_ok"); a.li(3, 1);
    a.label("sl_us_ok");
    i2d(1, 3, 5);
    a.lfd(0, kInsnPerGen, 2);
    a.fdiv(1, 0, 1);
    a.stfd(1, kLastMipsDbl, 2);

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // draw_grid_and_hud()
    // =========================================================================
    a.label("draw_grid_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);

    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("dg_b");
    a.addi(14, 2, kGridA); a.b("dg_go");
    a.label("dg_b"); a.addi(14, 2, kGridB);
    a.label("dg_go");
    a.lwz(15, kGwBase, 2);
    a.lwz(16, kGwRowBytes, 2);
    a.addi(17, 2, kColorLUT);
    a.lis(18, 0x001B); a.ori(18, 18, 0x1F2E);

    a.li(19, 0);
    a.label("dg_y");
    a.mulli(20, 19, 3);
    a.mr(22, 15);
    a.li(3, 0);
    a.cmpwi(20, 0); a.beq("dg_rp_ok");
    a.label("dg_rp_mul");
    a.add(22, 22, 16); a.addi(3, 3, 1); a.cmpw(3, 20); a.blt("dg_rp_mul");
    a.label("dg_rp_ok");
    a.add(23, 22, 16);
    a.add(24, 23, 16);
    a.mulli(21, 19, kGridW);

    a.li(25, 0);
    a.label("dg_x");
    a.add(3, 21, 25);
    lbzx(4, 14, 3);
    a.slwi(4, 4, 2);
    a.lwzx(5, 17, 4);
    a.mulli(6, 25, 12);
    stwx(5, 22, 6);
    stwx(5, 23, 6);
    stwx(18, 24, 6);
    a.addi(7, 6, 4);
    stwx(5, 22, 7);
    stwx(5, 23, 7);
    stwx(18, 24, 7);
    a.addi(7, 6, 8);
    stwx(18, 22, 7);
    stwx(18, 23, 7);
    stwx(18, 24, 7);

    a.addi(25, 25, 1);
    a.cmpwi(25, kGridW); a.blt("dg_x");
    a.addi(19, 19, 1);
    a.cmpwi(19, kGridH); a.blt("dg_y");

    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35)); // CopyBits

    setRGB(0x1A00, 0x1E00, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kGen, 2);
    a.lwz(6, kPop, 2);
    a.lwz(7, kCurPreset, 2); a.slwi(7, 7, 4); a.addi(8, 2, kPresetNameC); a.add(7, 8, 7);
    a.lwz(8, kPaused, 2);
    a.cmpwi(8, 0); a.bne("hud_p");
    a.addi(8, 2, kStrRunC); a.b("hud_f");
    a.label("hud_p"); a.addi(8, 2, kStrPauseC);
    a.label("hud_f");
    a.lfd(1, kLastMipsDbl, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("hc_ok"); a.li(3, 76);
    a.label("hc_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("hc_cp");
    a.cmpw(4, 3); a.bge("hc_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4);
    a.addi(4, 4, 1); a.b("hc_cp");
    a.label("hc_dr");
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xA000, 0xF000, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // draw_ui()
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x2200, 0x2600, 0x3000);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kCurPreset, 2);
    for (int i = 0; i < 8; ++i) {
        if (i < 5) {
            std::string offLbl = "lb_off" + std::to_string(i);
            std::string txtLbl = "lb_txt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x0000, 0xAF00, 0xDC00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1000, 0x1800);
            a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x3600, 0x3D00, 0x4E00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE800, 0xEE00, 0xF800);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x3A00, 0x3400, 0x4C00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xFF00, 0xE600, 0x9000);
            a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 5) {
                a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("lb_run");
                a.addi(3, 2, kStrBtnPause); a.b("lb_pdr");
                a.label("lb_run"); a.addi(3, 2, kStrBtnRun);
                a.label("lb_pdr"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x5A00, 0x6600, 0x7E00);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    setRGB(0x8800, 0xE000, 0xF500);
    a.li(3, 494); a.li(4, 18); a.callTVector(impOff(18));
    a.addi(3, 2, kStrRule); a.callTVector(impOff(23));

    setRGB(0x3800, 0x4200, 0x5800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));

    a.bl("draw_grid_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Conway's Life Lab (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

} // namespace mac
