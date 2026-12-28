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

// =============================================================================
// Built-in PowerPC Brick Breaker Arcade (PPC)
// 288x192 32-bit GWorld scaled 2x via CopyBits: 6 rainbow rows of beveled 3D
// bricks (multi-hit silver + glowing gold bonus), mouse/arrow paddle, glowing
// ball with 8-sample phosphor trail, 48-particle exploding sparks, SysBeep SFX,
// 3 levels (Classic, Fortress, Diamond), Auto-Demo AI (A), Space Pause, R Reset.
// =============================================================================
bool buildBreakoutPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"TEInit",          kPEFTVectorSymbol}, // 4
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
        {"GetMouse",        kPEFTVectorSymbol}, // 39
        {"SysBeep",         kPEFTVectorSymbol}, // 40
        {"qd",              kPEFDataSymbol},    // 41
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW    = 288;
    constexpr int16_t kH    = 192;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;

    constexpr int16_t kCols     = 10;
    constexpr int16_t kRows     = 6;
    constexpr int16_t kBrickW   = 25;
    constexpr int16_t kBrickH   = 10;
    constexpr int16_t kBrickGap = 2;
    constexpr int16_t kGridX0   = 10;
    constexpr int16_t kGridY0   = 18;
    constexpr int16_t kPadY     = 172;
    constexpr int16_t kPadH     = 8;
    constexpr int16_t kPadHalfW = 22;
    constexpr int16_t kTrailN   = 8;
    constexpr int16_t kSparkN   = 48;

    // ---- RTOC Data Layout ----
    constexpr int16_t kBiasPos      = 176;
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;
    constexpr int16_t kBallX        = 224;
    constexpr int16_t kBallY        = 232;
    constexpr int16_t kBallVX       = 240;
    constexpr int16_t kBallVY       = 248;
    constexpr int16_t kPadX         = 256;
    constexpr int16_t kZero         = 264;
    constexpr int16_t kHalf         = 272;
    constexpr int16_t kGravity      = 280;
    constexpr int16_t kMinX         = 288;
    constexpr int16_t kMaxX         = 296;
    constexpr int16_t kMinY         = 304;
    constexpr int16_t kPadLeft      = 312;
    constexpr int16_t kPadRight     = 320;
    constexpr int16_t kPadStep      = 328;
    constexpr int16_t kMaxBallVX    = 336;
    constexpr int16_t kPadTopF      = 344;
    constexpr int16_t kPadBotF      = 352;
    constexpr int16_t kPadHalfF     = 360;
    constexpr int16_t kBotOutF      = 368;
    constexpr int16_t kEnglish      = 376;
    constexpr int16_t kBallSpeed    = 384;
    constexpr int16_t kWobble       = 392;
    constexpr int16_t kOne          = 400;
    constexpr int16_t kSparkDrag    = 408;

    constexpr int16_t kCurLv        = 416;
    constexpr int16_t kAutoDemo     = 420;
    constexpr int16_t kPaused       = 424;
    constexpr int16_t kScore        = 428;
    constexpr int16_t kLives        = 432;
    constexpr int16_t kBricksLeft   = 436;
    constexpr int16_t kFrameCnt     = 440;
    constexpr int16_t kSfxCool      = 444;
    constexpr int16_t kRngState     = 448;
    constexpr int16_t kTrailHead    = 452;
    constexpr int16_t kSparkHead    = 456;
    constexpr int16_t kWinPtr       = 460;
    constexpr int16_t kGwPtr        = 464;
    constexpr int16_t kGwRowBytes   = 468;
    constexpr int16_t kGwBase       = 472;
    constexpr int16_t kOutWin       = 476;
    constexpr int16_t kEvt          = 480; // 16B
    constexpr int16_t kRect         = 496; // 8B
    constexpr int16_t kSrcRect      = 504; // 8B
    constexpr int16_t kRGB          = 512; // 6B
    constexpr int16_t kMousePt      = 520; // 4B
    constexpr int16_t kCStr         = 528; // 80B
    constexpr int16_t kPStr         = 608; // 84B

    constexpr int16_t kStrTitle     = 696;
    constexpr int16_t kStrApple     = 728;
    constexpr int16_t kStrAppleIt   = 736;
    constexpr int16_t kStrFile      = 768;
    constexpr int16_t kStrFileIt    = 776;
    constexpr int16_t kStrLevel     = 792;
    constexpr int16_t kStrLevelIt   = 800; // 56B
    constexpr int16_t kStrPlay      = 856;
    constexpr int16_t kStrPlayIt    = 864; // 48B
    constexpr int16_t kStrHudFmt    = 912; // 64B
    constexpr int16_t kBtnStr       = 976; // 6 x 12B = 72B
    constexpr int16_t kLvNameC      = 1048; // 3 x 12B = 36B
    constexpr int16_t kStrOnC       = 1088;
    constexpr int16_t kStrOffC      = 1096;

    constexpr int16_t kRowBodyCol   = 1104; // 6 x 4 = 24B
    constexpr int16_t kRowHiCol     = 1128; // 6 x 4 = 24B
    constexpr int16_t kRowShCol     = 1152; // 6 x 4 = 24B
    constexpr int16_t kLvlMaps      = 1184; // 3 x 60 = 180B -> 1364
    constexpr int16_t kBricks       = 1376; // 60B -> 1436
    constexpr int16_t kTrailX       = 1440; // 8 x 4 = 32B (int32)
    constexpr int16_t kTrailY       = 1472; // 8 x 4 = 32B (int32)
    constexpr int16_t kTrailCol     = 1504; // 8 x 4 = 32B
    // Sparks: 48 x 40B = 1920B: +0=x(f64), +8=y(f64), +16=vx(f64), +24=vy(f64), +32=rgb(u32), +36=life(u32)
    constexpr int16_t kSparks       = 1536;
    constexpr int16_t kDataSize     = 3488;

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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kInsnPerFrame, 280000.0);
    putF64(kLastMips,     0.0);
    putF64(kBallX,        144.0);
    putF64(kBallY,        132.0);
    putF64(kBallVX,       1.35);
    putF64(kBallVY,       -2.15);
    putF64(kPadX,         144.0);
    putF64(kZero,         0.0);
    putF64(kHalf,         0.5);
    putF64(kGravity,      0.065);
    putF64(kMinX,         4.0);
    putF64(kMaxX,         283.0);
    putF64(kMinY,         4.0);
    putF64(kPadLeft,      24.0);
    putF64(kPadRight,     264.0);
    putF64(kPadStep,      8.0);
    putF64(kMaxBallVX,    2.15);
    putF64(kPadTopF,      168.0);
    putF64(kPadBotF,      176.0);
    putF64(kPadHalfF,     24.0);
    putF64(kBotOutF,      191.0);
    putF64(kEnglish,      0.092);
    putF64(kBallSpeed,    2.25);
    putF64(kWobble,       0.0);
    putF64(kOne,          1.0);
    putF64(kSparkDrag,    0.96);

    putBE32(kCurLv,     0u);
    putBE32(kAutoDemo,  1u); // ON by default!
    putBE32(kPaused,    0u);
    putBE32(kScore,     0u);
    putBE32(kLives,     3u);
    putBE32(kRngState,  0x517CC1B7u);

    putPStr(kStrTitle,   "Brick Breaker Arcade (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Brick Breaker (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrLevel,   "Level");
    putPStr(kStrLevelIt, "1: Classic/1;2: Fortress/2;3: Diamond/3");
    putPStr(kStrPlay,    "Play");
    putPStr(kStrPlayIt,  "Auto-Demo/A;Pause/ ;Reset/R");
    putCStr(kStrHudFmt,  "Score:%u Lives:%u Lv:%s Auto:%s %.0f MIPS");
    static const char* const kBtns[6]    = {"1:Class", "2:Fort", "3:Diam", "Auto", "Pause", "Reset"};
    static const char* const kLvNames[3] = {"Classic", "Fortress", "Diamond"};
    for (int i = 0; i < 6; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    for (int i = 0; i < 3; ++i) putCStr(static_cast<int16_t>(kLvNameC + i * 12), kLvNames[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");

    // 6 rainbow row palettes (body, specular top/left bevel, shadow bottom/right bevel)
    static const uint32_t kBody[6] = {0x00E83848u, 0x00F87828u, 0x00F8C428u, 0x0030C868u, 0x0028A8F0u, 0x009858F0u};
    static const uint32_t kHi[6]   = {0x00FF9AA8u, 0x00FFC080u, 0x00FFF098u, 0x0098F8B8u, 0x0098E8FFu, 0x00D8B4FFu};
    static const uint32_t kSh[6]   = {0x00801420u, 0x008C3408u, 0x008C6008u, 0x00106030u, 0x00104C80u, 0x00441C80u};
    for (int r = 0; r < 6; ++r) {
        putBE32(static_cast<int16_t>(kRowBodyCol + r * 4), kBody[r]);
        putBE32(static_cast<int16_t>(kRowHiCol   + r * 4), kHi[r]);
        putBE32(static_cast<int16_t>(kRowShCol   + r * 4), kSh[r]);
    }
    static const uint32_t kTCol[kTrailN] = {
        0x00103048u, 0x00184868u, 0x00206890u, 0x002890B8u,
        0x0038B8E0u, 0x0060D8FFu, 0x00A0F0FFu, 0x00E0FFFFu
    };
    for (int i = 0; i < kTrailN; ++i) putBE32(static_cast<int16_t>(kTrailCol + i * 4), kTCol[i]);

    // 3 levels (0=empty, 1=rainbow brick, 2=metallic silver 2-HP, 3=glowing gold bonus 3-HP)
    static const uint8_t kLevels[3][6][10] = {
        // 0: Classic
        {{2,2,2,3,3,3,3,2,2,2},
         {1,1,1,1,1,1,1,1,1,1},
         {1,1,1,1,1,1,1,1,1,1},
         {1,1,1,1,1,1,1,1,1,1},
         {1,1,1,1,1,1,1,1,1,1},
         {1,1,1,1,1,1,1,1,1,1}},
        // 1: Fortress
        {{2,2,0,2,3,3,2,0,2,2},
         {2,1,1,2,1,1,2,1,1,2},
         {2,1,3,1,1,1,1,3,1,2},
         {2,1,1,1,2,2,1,1,1,2},
         {2,2,1,1,1,1,1,1,2,2},
         {0,2,2,1,0,0,1,2,2,0}},
        // 2: Diamond
        {{0,0,0,0,3,3,0,0,0,0},
         {0,0,0,2,1,1,2,0,0,0},
         {0,0,2,1,3,3,1,2,0,0},
         {0,2,1,1,1,1,1,1,2,0},
         {0,0,2,1,1,1,1,2,0,0},
         {0,0,0,2,1,1,2,0,0,0}},
    };
    for (int l = 0; l < 3; ++l) {
        std::memcpy(data.data() + kLvlMaps + l * 60, &kLevels[l][0][0], 60);
    }

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto mullw = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (235u << 1)); };
    auto fabs_ = [&](uint32_t d, uint32_t b) { a.emit((63u << 26) | (d << 21) | (b << 11) | (264u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dP  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto d2i = [&](uint32_t rDst, uint32_t fSrc) {
        a.fctiwz(0, fSrc); a.stfd(0, kTmpDbl, 2);
        a.lwz(rDst, static_cast<int16_t>(kTmpDbl + 4), 2);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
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
    a.lwz(3, impOff(41), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrLevel, kStrLevelIt);
    addMenu(4, kStrPlay,  kStrPlayIt);
    a.callTVector(impOff(8));

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kW); a.li(7, kH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.bl("load_level");
    a.bl("draw_ui");

    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.bl("step_game");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(5, 2, kRect); a.li(6, 0); a.stw(6, kRect, 2);
    a.li(6, 1024); a.sth(6, static_cast<int16_t>(kRect + 4), 2); a.sth(6, static_cast<int16_t>(kRect + 6), 2);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.b("do_quit");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(14, 3); a.srwi(15, 14, 16); a.andi_(16, 14, 0xFFFF);
    a.li(3, 0); a.callTVector(impOff(11));
    a.cmpwi(15, 2); a.bne("hm_notf");
    a.cmpwi(16, 1); a.beq("do_quit");
    a.label("hm_notf");
    a.cmpwi(15, 3); a.bne("hm_notl");
    a.addi(16, 16, -1); a.cmpwi(16, 0); a.blt("hm_done"); a.cmpwi(16, 2); a.bgt("hm_done");
    a.stw(16, kCurLv, 2); a.bl("load_level"); a.bl("draw_ui"); a.b("hm_done");
    a.label("hm_notl");
    a.cmpwi(15, 4); a.bne("hm_done");
    a.cmpwi(16, 1); a.beq("hm_auto");
    a.cmpwi(16, 2); a.beq("hm_pause");
    a.cmpwi(16, 3); a.beq("hm_reset");
    a.b("hm_done");
    a.label("hm_auto");  a.bl("toggle_auto");  a.b("hm_done");
    a.label("hm_pause"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hm_reset"); a.bl("reset_game");   a.b("hm_done");
    a.label("hm_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.b("do_quit");

    // Button bar hits
    static const int16_t kBL[6] = {8, 72, 136, 200, 260, 320};
    static const int16_t kBR[6] = {68, 132, 196, 256, 316, 376};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.stw(3, kMousePt, 2);
    a.addi(3, 2, kMousePt); a.callTVector(impOff(28));
    a.lhz(14, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(15, kMousePt, 2);
    a.cmpwi(15, 4); a.blt("ev_loop"); a.cmpwi(15, 28); a.bgt("md_canvas");
    for (int i = 0; i < 6; ++i) {
        std::string nxt = "mbn" + std::to_string(i);
        a.cmpwi(14, kBL[i]); a.blt(nxt); a.cmpwi(14, kBR[i]); a.bgt(nxt);
        if (i < 3) {
            a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurLv, 2);
            a.bl("load_level"); a.bl("draw_ui");
        } else if (i == 3) {
            a.bl("toggle_auto");
        } else if (i == 4) {
            a.bl("toggle_pause");
        } else {
            a.bl("reset_game");
        }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    // Clicking canvas moves paddle to click X & disables auto-demo
    a.label("md_canvas");
    a.li(3, 0); a.stw(3, kAutoDemo, 2);
    a.addi(14, 14, static_cast<int16_t>(-kCanX)); a.srwi(14, 14, 1);
    i2dP(1, 14, 5);
    a.lfd(0, kPadLeft, 2); a.fcmpu(0, 1, 0); a.bge("mc_lo"); a.fmr(1, 0); a.label("mc_lo");
    a.lfd(0, kPadRight, 2); a.fcmpu(0, 1, 0); a.ble("mc_hi"); a.fmr(1, 0); a.label("mc_hi");
    a.stfd(1, kPadX, 2);
    a.bl("draw_ui");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 'a'); a.beq("kd_auto"); a.cmpwi(14, 'A'); a.beq("kd_auto");
    a.cmpwi(14, ' '); a.beq("kd_pause");
    a.cmpwi(14, 'r'); a.beq("kd_reset"); a.cmpwi(14, 'R'); a.beq("kd_reset");
    a.cmpwi(14, 'j'); a.beq("kd_left"); a.cmpwi(14, 'J'); a.beq("kd_left"); a.cmpwi(14, 0x1C); a.beq("kd_left");
    a.cmpwi(14, 'l'); a.beq("kd_right"); a.cmpwi(14, 'L'); a.beq("kd_right"); a.cmpwi(14, 0x1D); a.beq("kd_right");
    for (int i = 0; i < 3; ++i) { a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_lv" + std::to_string(i)); }
    a.b("ev_loop");

    a.label("kd_auto");  a.bl("toggle_auto");  a.b("ev_loop");
    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_reset"); a.bl("reset_game");   a.b("ev_loop");
    a.label("kd_left");
    a.lfd(1, kPadX, 2); a.lfd(0, kPadStep, 2); a.fsub(1, 1, 0);
    a.lfd(0, kPadLeft, 2); a.fcmpu(0, 1, 0); a.bge("kl_ok"); a.fmr(1, 0); a.label("kl_ok");
    a.stfd(1, kPadX, 2); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_right");
    a.lfd(1, kPadX, 2); a.lfd(0, kPadStep, 2); a.fadd(1, 1, 0);
    a.lfd(0, kPadRight, 2); a.fcmpu(0, 1, 0); a.ble("kr_ok"); a.fmr(1, 0); a.label("kr_ok");
    a.stfd(1, kPadX, 2); a.bl("render_and_hud"); a.b("ev_loop");
    for (int i = 0; i < 3; ++i) {
        a.label("kd_lv" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurLv, 2);
        a.bl("load_level"); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("toggle_auto");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoDemo, 2); a.cmpwi(3, 0); a.bne("ta0"); a.li(3, 1); a.b("tas"); a.label("ta0"); a.li(3, 0);
    a.label("tas"); a.stw(3, kAutoDemo, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps"); a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("reset_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.li(3, 0); a.stw(3, kScore, 2); a.stw(3, kPaused, 2);
    a.li(3, 3); a.stw(3, kLives, 2);
    a.bl("load_level"); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // load_level(): copy 60 bytes from kLvlMaps + curLv*60 into kBricks, count non-zero, reset ball/sparks/trail
    a.label("load_level");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurLv, 2); a.mulli(3, 3, 60);
    a.addi(4, 2, kLvlMaps); a.add(4, 4, 3);
    a.addi(5, 2, kBricks);
    a.li(6, 0); a.li(7, 0);
    a.label("ll_cp");
    lbzx(8, 4, 6); a.stbx(8, 5, 6);
    a.cmpwi(8, 0); a.beq("ll_z"); a.addi(7, 7, 1); a.label("ll_z");
    a.addi(6, 6, 1); a.cmpwi(6, 60); a.blt("ll_cp");
    a.stw(7, kBricksLeft, 2);
    a.bl("reset_ball");
    // clear sparks
    a.addi(4, 2, kSparks); a.li(5, 0); a.li(6, 0);
    a.label("ll_sc"); a.stw(6, 36, 4); a.addi(4, 4, 40); a.addi(5, 5, 1); a.cmpwi(5, kSparkN); a.blt("ll_sc");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // reset_ball(): place ball at (144, 132) aimed up-right into rainbow wall, clear trail
    a.label("reset_ball");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.li(3, 144); i2dP(1, 3, 5); a.stfd(1, kBallX, 2); a.stfd(1, kPadX, 2);
    a.li(3, 132); i2dP(1, 3, 5); a.stfd(1, kBallY, 2);
    a.li(3, 135); i2dP(1, 3, 5); a.li(4, 100); i2dP(2, 4, 5); a.fdiv(1, 1, 2); a.stfd(1, kBallVX, 2);
    a.li(3, 215); i2dP(1, 3, 5); a.fneg(1, 1); a.fdiv(1, 1, 2); a.stfd(1, kBallVY, 2);
    a.li(3, 144); a.li(4, 132); a.li(5, 0);
    a.label("rb_tr");
    a.slwi(6, 5, 2); a.addi(7, 2, kTrailX); stwx(3, 7, 6);
    a.addi(7, 2, kTrailY); stwx(4, 7, 6);
    a.addi(5, 5, 1); a.cmpwi(5, kTrailN); a.blt("rb_tr");
    a.li(3, 0); a.stw(3, kTrailHead, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // spawn_sparks(r3=px, r4=py, r5=rgb)
    a.label("spawn_sparks");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.mr(21, 4); a.mr(22, 5);
    a.li(23, 0);
    a.label("ss_loop");
    a.lwz(6, kSparkHead, 2); a.mulli(7, 6, 40); a.addi(8, 2, kSparks); a.add(8, 8, 7);
    a.addi(6, 6, 1); a.cmpwi(6, kSparkN); a.blt("ss_w"); a.li(6, 0); a.label("ss_w"); a.stw(6, kSparkHead, 2);
    i2dP(1, 20, 9); a.stfd(1, 0, 8);
    i2dP(1, 21, 9); a.stfd(1, 8, 8);
    // Simple LCG RNG for radial spark velocities (keep i2dP inputs non-negative!)
    a.lwz(9, kRngState, 2); a.mulli(9, 9, 16645); a.addi(9, 9, 10139); a.stw(9, kRngState, 2);
    a.srwi(10, 9, 16); a.andi_(10, 10, 0xFF);
    i2dP(1, 10, 11); a.li(11, 128); i2dP(2, 11, 12); a.fsub(1, 1, 2);
    a.li(11, 52); i2dP(3, 11, 12); a.fdiv(1, 1, 3); a.stfd(1, 16, 8);
    a.lwz(9, kRngState, 2); a.mulli(9, 9, 16645); a.addi(9, 9, 10139); a.stw(9, kRngState, 2);
    a.srwi(10, 9, 16); a.andi_(10, 10, 0xFF);
    i2dP(1, 10, 11); a.li(11, 175); i2dP(2, 11, 12); a.fsub(1, 1, 2);
    a.fdiv(1, 1, 3); a.stfd(1, 24, 8);
    a.stw(22, 32, 8);
    a.li(9, 26); a.stw(9, 36, 8);
    a.addi(23, 23, 1); a.cmpwi(23, 8); a.blt("ss_loop");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // step_game()
    a.label("step_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kFrameCnt, 2); a.addi(3, 3, 1); a.stw(3, kFrameCnt, 2);
    a.lwz(3, kSfxCool, 2); a.cmpwi(3, 0); a.ble("sg_nc"); a.addi(3, 3, -1); a.stw(3, kSfxCool, 2); a.label("sg_nc");

    // Paddle input: Auto-Demo AI OR mouse X when outside demo
    a.lwz(3, kAutoDemo, 2); a.cmpwi(3, 0); a.beq("sg_mouse");
    // AI tracks ballX with gentle wobble so shots sweep across bricks (keep i2dP input >= 0!)
    a.lfd(1, kBallX, 2);
    a.lwz(4, kFrameCnt, 2); a.andi_(4, 4, 31);
    i2dP(2, 4, 5); a.li(4, 16); i2dP(3, 4, 5); a.fsub(2, 2, 3);
    a.lfd(0, kHalf, 2); a.fmadd(1, 2, 0, 1);
    a.lfd(0, kPadLeft, 2); a.fcmpu(0, 1, 0); a.bge("ai_lo"); a.fmr(1, 0); a.label("ai_lo");
    a.lfd(0, kPadRight, 2); a.fcmpu(0, 1, 0); a.ble("ai_hi"); a.fmr(1, 0); a.label("ai_hi");
    a.stfd(1, kPadX, 2);
    a.b("sg_sub");

    a.label("sg_mouse");
    a.addi(3, 2, kMousePt); a.callTVector(impOff(39));
    a.lhz(4, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(5, kMousePt, 2);
    a.cmpwi(5, kCanY); a.blt("sg_sub"); a.cmpwi(5, static_cast<int16_t>(kCanY + kCanH)); a.bgt("sg_sub");
    a.cmpwi(4, kCanX); a.blt("sg_sub"); a.cmpwi(4, static_cast<int16_t>(kCanX + kCanW)); a.bgt("sg_sub");
    a.addi(4, 4, static_cast<int16_t>(-kCanX)); a.srwi(4, 4, 1);
    i2dP(1, 4, 6);
    a.lfd(0, kPadLeft, 2); a.fcmpu(0, 1, 0); a.bge("ms_lo"); a.fmr(1, 0); a.label("ms_lo");
    a.lfd(0, kPadRight, 2); a.fcmpu(0, 1, 0); a.ble("ms_hi"); a.fmr(1, 0); a.label("ms_hi");
    a.stfd(1, kPadX, 2);

    // 2 physics substeps per frame for rock-solid collision
    a.label("sg_sub");
    a.li(25, 0);
    a.label("sub_loop");
    a.lfd(1, kBallX, 2); a.lfd(2, kBallVX, 2); a.fadd(1, 1, 2);
    a.lfd(3, kBallY, 2); a.lfd(4, kBallVY, 2); a.fadd(3, 3, 4);
    // Wall bounces
    a.lfd(0, kMinX, 2); a.fcmpu(0, 1, 0); a.bge("wb_l"); a.fmr(1, 0); a.fneg(2, 2); a.label("wb_l");
    a.lfd(0, kMaxX, 2); a.fcmpu(0, 1, 0); a.ble("wb_r"); a.fmr(1, 0); a.fneg(2, 2); a.label("wb_r");
    a.lfd(0, kMinY, 2); a.fcmpu(0, 3, 0); a.bge("wb_t"); a.fmr(3, 0); a.fneg(4, 4); a.label("wb_t");
    // Paddle bounce
    a.lfd(0, kZero, 2); a.fcmpu(0, 4, 0); a.ble("pb_skip");
    a.lfd(0, kPadTopF, 2); a.fcmpu(0, 3, 0); a.blt("pb_skip");
    a.lfd(0, kPadBotF, 2); a.fcmpu(0, 3, 0); a.bgt("pb_skip");
    a.lfd(5, kPadX, 2); a.fsub(6, 1, 5); fabs_(7, 6);
    a.lfd(0, kPadHalfF, 2); a.fcmpu(0, 7, 0); a.bgt("pb_skip");
    a.lfd(3, kPadTopF, 2);
    fabs_(4, 4); a.fneg(4, 4);
    a.lfd(0, kEnglish, 2); a.fmul(2, 6, 0);
    a.lfd(0, kMaxBallVX, 2); a.fcmpu(0, 2, 0); a.ble("pb_vp"); a.fmr(2, 0); a.label("pb_vp");
    a.fneg(0, 0); a.fcmpu(0, 2, 0); a.bge("pb_vn"); a.fmr(2, 0); a.label("pb_vn");
    a.label("pb_skip");
    a.stfd(1, kBallX, 2); a.stfd(2, kBallVX, 2);
    a.stfd(3, kBallY, 2); a.stfd(4, kBallVY, 2);

    // Brick collision check (convert ballX, ballY to col/row)
    d2i(14, 1); d2i(15, 3);
    a.addi(16, 14, static_cast<int16_t>(-kGridX0));
    a.addi(17, 15, static_cast<int16_t>(-kGridY0));
    a.cmpwi(16, 0); a.blt("bc_done"); a.cmpwi(17, 0); a.blt("bc_done");
    a.li(18, static_cast<int16_t>(kBrickW + kBrickGap)); a.divw(19, 16, 18); // col
    a.li(18, static_cast<int16_t>(kBrickH + kBrickGap)); a.divw(20, 17, 18); // row
    a.cmpwi(19, kCols); a.bge("bc_done"); a.cmpwi(20, kRows); a.bge("bc_done");
    a.mulli(21, 20, kCols); a.add(21, 21, 19);
    a.addi(22, 2, kBricks); lbzx(23, 22, 21);
    a.cmpwi(23, 0); a.beq("bc_done");
    // Hit brick! Reflect VY, decrement HP, award score, spawn sparks!
    a.lfd(4, kBallVY, 2); a.fneg(4, 4); a.stfd(4, kBallVY, 2);
    a.addi(23, 23, -1); a.stbx(23, 22, 21);
    // Score: +10 normal, +25 silver/bonus hit, +50 bonus break
    a.lwz(24, kScore, 2);
    a.cmpwi(23, 0); a.bne("bc_dmg");
    a.addi(24, 24, 20);
    a.lwz(26, kBricksLeft, 2); a.addi(26, 26, -1); a.stw(26, kBricksLeft, 2);
    a.b("bc_sc");
    a.label("bc_dmg");
    a.addi(24, 24, 15);
    a.label("bc_sc");
    a.stw(24, kScore, 2);
    // Spark color from row palette (or gold/silver)
    a.cmpwi(23, 2); a.bne("bc_cs"); a.lis(5, 0x00FF); a.ori(5, 5, 0xD840); a.b("bc_sp");
    a.label("bc_cs");
    a.cmpwi(23, 1); a.bne("bc_cr"); a.lis(5, 0x00E0); a.ori(5, 5, 0xECFF); a.b("bc_sp");
    a.label("bc_cr");
    a.slwi(27, 20, 2); a.addi(28, 2, kRowHiCol); a.lwzx(5, 28, 27);
    a.label("bc_sp");
    a.mr(3, 14); a.mr(4, 15); a.bl("spawn_sparks");
    // Throttled retro SysBeep SFX
    a.lwz(27, kSfxCool, 2); a.cmpwi(27, 0); a.bgt("bc_nosfx");
    a.li(3, 1); a.callTVector(impOff(40));
    a.li(27, 16); a.stw(27, kSfxCool, 2);
    a.label("bc_nosfx");
    // Level cleared?
    a.lwz(26, kBricksLeft, 2); a.cmpwi(26, 0); a.bgt("bc_done");
    a.lwz(27, kCurLv, 2); a.addi(27, 27, 1); a.cmpwi(27, 3); a.blt("bc_nlv"); a.li(27, 0); a.label("bc_nlv");
    a.stw(27, kCurLv, 2); a.bl("load_level"); a.bl("draw_ui"); a.b("sg_sparks");
    a.label("bc_done");

    // Bottom out check
    a.lfd(3, kBallY, 2); a.lfd(0, kBotOutF, 2); a.fcmpu(0, 3, 0); a.blt("sub_next");
    a.lwz(27, kLives, 2); a.addi(27, 27, -1);
    a.cmpwi(27, 0); a.bgt("bo_ok");
    a.li(27, 3); a.stw(27, kLives, 2); a.li(28, 0); a.stw(28, kScore, 2);
    a.bl("load_level"); a.b("sg_sparks");
    a.label("bo_ok");
    a.stw(27, kLives, 2); a.bl("reset_ball"); a.b("sg_sparks");

    a.label("sub_next");
    a.addi(25, 25, 1); a.cmpwi(25, 2); a.blt("sub_loop");

    // Push ball into phosphor trail ring buffer
    a.lfd(1, kBallX, 2); d2i(3, 1);
    a.lfd(1, kBallY, 2); d2i(4, 1);
    a.lwz(5, kTrailHead, 2); a.slwi(6, 5, 2);
    a.addi(7, 2, kTrailX); stwx(3, 7, 6);
    a.addi(7, 2, kTrailY); stwx(4, 7, 6);
    a.addi(5, 5, 1); a.cmpwi(5, kTrailN); a.blt("tr_ok"); a.li(5, 0); a.label("tr_ok");
    a.stw(5, kTrailHead, 2);

    // Update 48 sparks (gravity + drag + life decay)
    a.label("sg_sparks");
    a.addi(8, 2, kSparks); a.li(9, 0);
    a.label("sp_loop");
    a.lwz(10, 36, 8); a.cmpwi(10, 0); a.ble("sp_nxt");
    a.addi(10, 10, -1); a.stw(10, 36, 8);
    a.lfd(1, 0, 8); a.lfd(2, 16, 8); a.lfd(0, kSparkDrag, 2); a.fmul(2, 2, 0); a.fadd(1, 1, 2);
    a.stfd(1, 0, 8); a.stfd(2, 16, 8);
    a.lfd(3, 8, 8); a.lfd(4, 24, 8); a.lfd(0, kGravity, 2); a.fadd(4, 4, 0); a.fadd(3, 3, 4);
    a.stfd(3, 8, 8); a.stfd(4, 24, 8);
    a.label("sp_nxt");
    a.addi(8, 8, 40); a.addi(9, 9, 1); a.cmpwi(9, kSparkN); a.blt("sp_loop");

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // render_and_hud()
    a.label("render_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);

    // 1. Deep arcade gradient backdrop + subtle horizontal scan grid lines
    a.li(16, 0);
    a.label("bg_y");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.srwi(18, 16, 4); // subtle blue gradient 0..11
    a.lis(19, 0x000A); a.ori(19, 19, 0x1028);
    a.add(19, 19, 18); a.slwi(20, 18, 8); a.add(19, 19, 20);
    a.andi_(21, 16, 15); a.cmpwi(21, 0); a.bne("bg_nl");
    a.lis(19, 0x0014); a.ori(19, 19, 0x244Cu);
    a.label("bg_nl");
    a.li(22, 0);
    a.label("bg_x");
    a.slwi(23, 22, 2); stwx(19, 17, 23);
    a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("bg_x");
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("bg_y");

    // 2. Crisp arena border (top/left/right glowing cyan neon rail)
    a.lis(19, 0x0030); a.ori(19, 19, 0xB8F0);
    a.li(22, 0);
    a.label("br_t"); a.slwi(23, 22, 2); stwx(19, 14, 23); a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("br_t");
    a.li(16, 0);
    a.label("br_s");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.stw(19, 0, 17); a.stw(19, static_cast<int16_t>((kW - 1) * 4), 17);
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("br_s");

    // 3. Draw 6x10 beveled 3D bricks (1=rainbow, 2=metallic silver, 3=glowing gold bonus)
    a.li(20, 0); // row
    a.label("dr_r");
    a.li(19, 0); // col
    a.label("dr_c");
    a.mulli(21, 20, kCols); a.add(21, 21, 19);
    a.addi(22, 2, kBricks); lbzx(23, 22, 21);
    a.cmpwi(23, 0); a.beq("dr_next");
    // Colors in r26=body, r27=hi, r28=sh
    a.cmpwi(23, 1); a.bne("dr_m2");
    a.slwi(24, 20, 2);
    a.addi(25, 2, kRowBodyCol); a.lwzx(26, 25, 24);
    a.addi(25, 2, kRowHiCol);   a.lwzx(27, 25, 24);
    a.addi(25, 2, kRowShCol);   a.lwzx(28, 25, 24);
    a.b("dr_fill");
    a.label("dr_m2");
    a.cmpwi(23, 2); a.bne("dr_m3");
    a.lis(26, 0x00B4); a.ori(26, 26, 0xC2D4);
    a.lis(27, 0x00F4); a.ori(27, 27, 0xFAFF);
    a.lis(28, 0x004C); a.ori(28, 28, 0x586C);
    a.b("dr_fill");
    a.label("dr_m3");
    a.lis(26, 0x00F8); a.ori(26, 26, 0xB818);
    a.lis(27, 0x00FF); a.ori(27, 27, 0xF498);
    a.lis(28, 0x0088); a.ori(28, 28, 0x5000);
    a.label("dr_fill");
    a.mulli(24, 19, static_cast<int16_t>(kBrickW + kBrickGap)); a.addi(24, 24, kGridX0); // bx0
    a.mulli(25, 20, static_cast<int16_t>(kBrickH + kBrickGap)); a.addi(25, 25, kGridY0); // by0
    a.li(29, 0);
    a.label("dr_py");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("dr_px");
    a.mr(3, 26); // body
    a.cmpwi(29, 0); a.beq("bp_hi"); a.cmpwi(31, 0); a.beq("bp_hi");
    a.cmpwi(29, static_cast<int16_t>(kBrickH - 1)); a.beq("bp_sh");
    a.cmpwi(31, static_cast<int16_t>(kBrickW - 1)); a.beq("bp_sh");
    a.cmpwi(29, 2); a.bne("bp_go"); a.mr(3, 27); a.b("bp_go"); // inner glossy stripe
    a.label("bp_hi"); a.mr(3, 27); a.b("bp_go");
    a.label("bp_sh"); a.mr(3, 28);
    a.label("bp_go");
    a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.addi(31, 31, 1); a.cmpwi(31, kBrickW); a.blt("dr_px");
    a.addi(29, 29, 1); a.cmpwi(29, kBrickH); a.blt("dr_py");
    a.label("dr_next");
    a.addi(19, 19, 1); a.cmpwi(19, kCols); a.blt("dr_c");
    a.addi(20, 20, 1); a.cmpwi(20, kRows); a.blt("dr_r");

    // 4. Metallic cyan-to-white beveled paddle
    a.lfd(1, kPadX, 2); d2i(24, 1); a.addi(24, 24, static_cast<int16_t>(-kPadHalfW));
    a.li(29, 0);
    a.label("pd_y");
    a.addi(30, 29, kPadY); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("pd_x");
    a.add(4, 24, 31);
    a.cmpwi(4, 1); a.blt("pd_sk"); a.cmpwi(4, static_cast<int16_t>(kW - 2)); a.bgt("pd_sk");
    a.lis(3, 0x0040); a.ori(3, 3, 0xC8F8);
    a.cmpwi(29, 1); a.bgt("pd_c1"); a.lis(3, 0x00F0); a.ori(3, 3, 0xFCFF); a.b("pd_pt");
    a.label("pd_c1");
    a.cmpwi(29, 6); a.blt("pd_c2"); a.lis(3, 0x0018); a.ori(3, 3, 0x5888); a.b("pd_pt");
    a.label("pd_c2");
    a.cmpwi(31, 4); a.blt("pd_cap"); a.cmpwi(31, static_cast<int16_t>(kPadHalfW * 2 - 4)); a.blt("pd_pt");
    a.label("pd_cap"); a.lis(3, 0x00FF); a.ori(3, 3, 0x8830);
    a.label("pd_pt"); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.label("pd_sk");
    a.addi(31, 31, 1); a.cmpwi(31, static_cast<int16_t>(kPadHalfW * 2)); a.blt("pd_x");
    a.addi(29, 29, 1); a.cmpwi(29, kPadH); a.blt("pd_y");

    // 5. Glowing 8-sample phosphor ball trail
    a.lwz(19, kTrailHead, 2);
    a.li(20, 0);
    a.label("tr_loop");
    a.add(21, 19, 20); a.cmpwi(21, kTrailN); a.blt("tr_w"); a.addi(21, 21, -kTrailN); a.label("tr_w");
    a.slwi(22, 21, 2);
    a.addi(23, 2, kTrailX); a.lwzx(24, 23, 22);
    a.addi(23, 2, kTrailY); a.lwzx(25, 23, 22);
    a.slwi(26, 20, 2); a.addi(23, 2, kTrailCol); a.lwzx(27, 23, 26);
    a.li(29, -2);
    a.label("tr_py");
    a.add(30, 25, 29); a.cmpwi(30, 1); a.blt("tr_ny"); a.cmpwi(30, static_cast<int16_t>(kH - 2)); a.bgt("tr_ny");
    mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -2);
    a.label("tr_px");
    a.add(4, 24, 31); a.cmpwi(4, 1); a.blt("tr_nx"); a.cmpwi(4, static_cast<int16_t>(kW - 2)); a.bgt("tr_nx");
    a.slwi(4, 4, 2); stwx(27, 30, 4);
    a.label("tr_nx"); a.addi(31, 31, 1); a.cmpwi(31, 2); a.ble("tr_px");
    a.label("tr_ny"); a.addi(29, 29, 1); a.cmpwi(29, 2); a.ble("tr_py");
    a.addi(20, 20, 1); a.cmpwi(20, kTrailN); a.blt("tr_loop");

    // 6. Crisp glowing ball core on top (cyan halo + white center)
    a.lfd(1, kBallX, 2); d2i(24, 1);
    a.lfd(1, kBallY, 2); d2i(25, 1);
    a.li(29, -3);
    a.label("bl_py");
    a.add(30, 25, 29); a.cmpwi(30, 1); a.blt("bl_ny"); a.cmpwi(30, static_cast<int16_t>(kH - 2)); a.bgt("bl_ny");
    mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -3);
    a.label("bl_px");
    mullw(5, 29, 29); mullw(6, 31, 31); a.add(5, 5, 6);
    a.cmpwi(5, 11); a.bgt("bl_nx");
    a.add(4, 24, 31); a.cmpwi(4, 1); a.blt("bl_nx"); a.cmpwi(4, static_cast<int16_t>(kW - 2)); a.bgt("bl_nx");
    a.lis(3, 0x0040); a.ori(3, 3, 0xE8FF);
    a.cmpwi(5, 4); a.bgt("bl_p"); a.lis(3, 0x00FF); a.ori(3, 3, 0xFFFF);
    a.label("bl_p"); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.label("bl_nx"); a.addi(31, 31, 1); a.cmpwi(31, 3); a.ble("bl_px");
    a.label("bl_ny"); a.addi(29, 29, 1); a.cmpwi(29, 3); a.ble("bl_py");

    // 7. Exploding colored brick sparks (2x2 glowing pixels)
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("ds_loop");
    a.lwz(21, 36, 19); a.cmpwi(21, 0); a.ble("ds_nxt");
    a.lfd(1, 0, 19); d2i(24, 1);
    a.lfd(1, 8, 19); d2i(25, 1);
    a.cmpwi(24, 1); a.blt("ds_nxt"); a.cmpwi(24, static_cast<int16_t>(kW - 3)); a.bgt("ds_nxt");
    a.cmpwi(25, 1); a.blt("ds_nxt"); a.cmpwi(25, static_cast<int16_t>(kH - 3)); a.bgt("ds_nxt");
    a.lwz(26, 32, 19);
    mullw(30, 25, 15); a.add(30, 14, 30); a.slwi(4, 24, 2); stwx(26, 30, 4);
    a.addi(4, 4, 4); stwx(26, 30, 4);
    a.add(30, 30, 15); stwx(26, 30, 4);
    a.addi(4, 4, -4); stwx(26, 30, 4);
    a.label("ds_nxt");
    a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSparkN); a.blt("ds_loop");

    // 8. Blit GWorld 2x to window via CopyBits
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Measure MIPS & render live HUD
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("bk_us"); a.li(3, 1); a.label("bk_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    // sprintf(kCStr, "Score:%u Lives:%u Lv:%s Auto:%s %.0f MIPS", score(r5), lives(r6), lv(r7), auto(r8), mips(f1))
    setRGB(0x1400, 0x1800, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kScore, 2);
    a.lwz(6, kLives, 2);
    a.lwz(7, kCurLv, 2); a.mulli(7, 7, 12); a.addi(9, 2, kLvNameC); a.add(7, 9, 7);
    a.lwz(8, kAutoDemo, 2); a.cmpwi(8, 0); a.bne("bk_aon");
    a.addi(8, 2, kStrOffC); a.b("bk_ago");
    a.label("bk_aon"); a.addi(8, 2, kStrOnC);
    a.label("bk_ago");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("bkh_ok"); a.li(3, 76); a.label("bkh_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("bkh_cp"); a.cmpw(4, 3); a.bge("bkh_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("bkh_cp");
    a.label("bkh_dr");
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xF000, 0xD800, 0x8000);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    setRGB(0x1400, 0x1800, 0x2A00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    a.lwz(18, kCurLv, 2);
    for (int i = 0; i < 6; ++i) {
        if (i < 3) {
            std::string offLbl = "bkb_off" + std::to_string(i), txtLbl = "bkb_txt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0xF000, 0xB800, 0x2800); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x1000, 0x0C00, 0x0400); a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x2800, 0x3000, 0x4800); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE800, 0xEE00, 0xFF00);
            a.label(txtLbl);
        } else {
            setRGB(0x2800, 0x3600, 0x4E00); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x5000, 0xE800, 0xFF00);
        }
        a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
        a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        setRGB(0x5200, 0x6400, 0x8800);
        frameRect(kBL[i], 5, kBR[i], 24);
    }
    setRGB(0x3800, 0x8800, 0xC800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Brick Breaker Arcade (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Falling Blocks Arcade (PPC)
// Clean-room 10x20 tetromino game rendered in a 288x192 32-bit GWorld scaled
// 2x via CopyBits: 7 vibrant 3D beveled pieces (I,O,T,S,Z,J,L), ghost landing
// preview, NEXT & HOLD (C) panels, line-clear glow flash, smart Auto-Play AI
// (A, ON by default), Space Hard Drop, P Pause, R Reset, crisp SysBeep SFX.
// =============================================================================
bool buildBlocksPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"TEInit",          kPEFTVectorSymbol}, // 4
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
        {"SysBeep",         kPEFTVectorSymbol}, // 39
        {"Random",          kPEFTVectorSymbol}, // 40
        {"qd",              kPEFDataSymbol},    // 41
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW    = 288;
    constexpr int16_t kH    = 192;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;

    constexpr int16_t kBW   = 10;
    constexpr int16_t kBH   = 20;
    constexpr int16_t kCell = 9;
    constexpr int16_t kGX0  = 99;
    constexpr int16_t kGY0  = 6;

    // ---- RTOC Data Layout ----
    constexpr int16_t kBiasPos      = 176;
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;

    constexpr int16_t kCurPiece     = 224; // 0..6
    constexpr int16_t kCurRot       = 228; // 0..3
    constexpr int16_t kCurX         = 232; // int32
    constexpr int16_t kCurY         = 236; // int32
    constexpr int16_t kNextPiece    = 240; // 0..6
    constexpr int16_t kHoldPiece    = 244; // -1 or 0..6
    constexpr int16_t kHoldUsed     = 248;
    constexpr int16_t kAutoAI       = 252; // 1=ON
    constexpr int16_t kPaused       = 256;
    constexpr int16_t kScore        = 260;
    constexpr int16_t kLines        = 264;
    constexpr int16_t kLevel        = 268;
    constexpr int16_t kDropTick     = 272;
    constexpr int16_t kClearTimer   = 276;
    constexpr int16_t kClearMask    = 280; // bitmask of rows flashing
    constexpr int16_t kAiDirty      = 284;
    constexpr int16_t kAiBestRot    = 288;
    constexpr int16_t kAiBestX      = 292;
    constexpr int16_t kAiBestScore  = 296;
    constexpr int16_t kSfxCool      = 300;
    constexpr int16_t kWinPtr       = 304;
    constexpr int16_t kGwPtr        = 308;
    constexpr int16_t kGwRowBytes   = 312;
    constexpr int16_t kGwBase       = 316;
    constexpr int16_t kOutWin       = 320;
    constexpr int16_t kEvt          = 324; // 16B
    constexpr int16_t kRect         = 340; // 8B
    constexpr int16_t kSrcRect      = 348; // 8B
    constexpr int16_t kRGB          = 356; // 6B
    constexpr int16_t kMousePt      = 364; // 4B
    constexpr int16_t kCStr         = 368; // 80B
    constexpr int16_t kPStr         = 448; // 84B

    constexpr int16_t kStrTitle     = 536;
    constexpr int16_t kStrApple     = 568;
    constexpr int16_t kStrAppleIt   = 576;
    constexpr int16_t kStrFile      = 608;
    constexpr int16_t kStrFileIt    = 616;
    constexpr int16_t kStrGame      = 632;
    constexpr int16_t kStrGameIt    = 640; // 64B
    constexpr int16_t kStrHudFmt    = 704; // 64B
    constexpr int16_t kBtnStr       = 768; // 4 x 12B = 48B
    constexpr int16_t kStrOnC       = 816;
    constexpr int16_t kStrOffC      = 824;
    constexpr int16_t kStrFmtUC     = 828;
    constexpr int16_t kStrHoldP     = 832;
    constexpr int16_t kStrNextP     = 848;
    constexpr int16_t kStrScoreP    = 864;
    constexpr int16_t kStrLinesP    = 880;
    constexpr int16_t kStrLevelP    = 896;

    constexpr int16_t kBodyCol      = 912; // 7 x 4 = 28B
    constexpr int16_t kHiCol        = 940; // 7 x 4 = 28B
    constexpr int16_t kShCol        = 968; // 7 x 4 = 28B
    // 7 pieces * 4 rotations * 4 blocks * 2 bytes (x, y) = 224B
    constexpr int16_t kShapes       = 1008;
    constexpr int16_t kBoard        = 1248; // 200B (0=empty, 1..7=piece+1)
    constexpr int16_t kSimBoard     = 1456; // 200B scratch for AI
    constexpr int16_t kLinePts      = 1664; // 5 x 4 = 20B
    constexpr int16_t kBagIdx       = 1684;
    constexpr int16_t kDataSize     = 1712;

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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kInsnPerFrame, 260000.0);
    putBE32(kHoldPiece,   0xFFFFFFFFu);
    putBE32(kAutoAI,      1u); // Smart Auto-Play AI ON by default!
    putBE32(kLevel,       1u);
    putBE32(kAiDirty,     1u);

    putPStr(kStrTitle,  "Falling Blocks Arcade (PPC)");
    putPStr(kStrApple,  "\x14");
    putPStr(kStrAppleIt,"About Falling Blocks (PPC)...");
    putPStr(kStrFile,   "File");
    putPStr(kStrFileIt, "Quit/Q");
    putPStr(kStrGame,   "Game");
    putPStr(kStrGameIt, "Auto-Play/A;Hold/C;Hard Drop/ ;Pause/P;Reset/R");
    putCStr(kStrHudFmt, "Score:%u Lines:%u Lv:%u Auto:%s %.0f MIPS");
    static const char* const kBtns[4] = {"Auto", "Hold", "Pause", "Reset"};
    for (int i = 0; i < 4; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");
    putCStr(kStrFmtUC, "%u");
    putPStr(kStrHoldP,  "HOLD");
    putPStr(kStrNextP,  "NEXT");
    putPStr(kStrScoreP, "SCORE");
    putPStr(kStrLinesP, "LINES");
    putPStr(kStrLevelP, "LEVEL");

    // 7 vibrant 3D beveled piece colors: I=Cyan, O=Gold, T=Violet, S=Emerald, Z=Red, J=Blue, L=Orange
    static const uint32_t kB[7] = {0x0024D0F0u, 0x00F8C820u, 0x00A848F0u, 0x0028D068u, 0x00F03848u, 0x003070F8u, 0x00F88024u};
    static const uint32_t kH2[7]= {0x00A0F8FFu, 0x00FFF4A0u, 0x00E0B4FFu, 0x00A0FFB8u, 0x00FFA0A8u, 0x00A0C4FFu, 0x00FFC890u};
    static const uint32_t kS[7] = {0x000A6478u, 0x00886008u, 0x004C147Cu, 0x000C6830u, 0x007C1018u, 0x00102C80u, 0x00843808u};
    for (int i = 0; i < 7; ++i) {
        putBE32(static_cast<int16_t>(kBodyCol + i * 4), kB[i]);
        putBE32(static_cast<int16_t>(kHiCol   + i * 4), kH2[i]);
        putBE32(static_cast<int16_t>(kShCol   + i * 4), kS[i]);
    }
    static const uint32_t kPts[5] = {0u, 100u, 300u, 500u, 800u};
    for (int i = 0; i < 5; ++i) putBE32(static_cast<int16_t>(kLinePts + i * 4), kPts[i]);

    // 7 pieces x 4 rotations x 4 blocks (x, y) in clean 0..3 coords
    static const uint8_t kShp[7][4][4][2] = {
        // I
        {{{0,1},{1,1},{2,1},{3,1}}, {{2,0},{2,1},{2,2},{2,3}}, {{0,2},{1,2},{2,2},{3,2}}, {{1,0},{1,1},{1,2},{1,3}}},
        // O
        {{{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}},
        // T
        {{{1,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{2,1},{1,2}}, {{0,1},{1,1},{2,1},{1,2}}, {{1,0},{0,1},{1,1},{1,2}}},
        // S
        {{{1,0},{2,0},{0,1},{1,1}}, {{1,0},{1,1},{2,1},{2,2}}, {{1,1},{2,1},{0,2},{1,2}}, {{0,0},{0,1},{1,1},{1,2}}},
        // Z
        {{{0,0},{1,0},{1,1},{2,1}}, {{2,0},{1,1},{2,1},{1,2}}, {{0,1},{1,1},{1,2},{2,2}}, {{1,0},{0,1},{1,1},{0,2}}},
        // J
        {{{0,0},{0,1},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{1,2}}, {{0,1},{1,1},{2,1},{2,2}}, {{1,0},{1,1},{0,2},{1,2}}},
        // L
        {{{2,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{1,2},{2,2}}, {{0,1},{1,1},{2,1},{0,2}}, {{0,0},{1,0},{1,1},{1,2}}},
    };
    std::memcpy(data.data() + kShapes, &kShp[0][0][0][0], 7 * 4 * 4 * 2);

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto mullw = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (235u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dP  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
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
    a.lwz(3, impOff(41), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrGame,  kStrGameIt);
    a.callTVector(impOff(8));

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kW); a.li(7, kH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.bl("reset_game");

    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.bl("step_game");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(5, 2, kRect); a.li(6, 0); a.stw(6, kRect, 2);
    a.li(6, 1024); a.sth(6, static_cast<int16_t>(kRect + 4), 2); a.sth(6, static_cast<int16_t>(kRect + 6), 2);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.b("do_quit");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(14, 3); a.srwi(15, 14, 16); a.andi_(16, 14, 0xFFFF);
    a.li(3, 0); a.callTVector(impOff(11));
    a.cmpwi(15, 2); a.bne("hm_notf");
    a.cmpwi(16, 1); a.beq("do_quit");
    a.label("hm_notf");
    a.cmpwi(15, 3); a.bne("hm_done");
    a.cmpwi(16, 1); a.beq("hm_auto");
    a.cmpwi(16, 2); a.beq("hm_hold");
    a.cmpwi(16, 3); a.beq("hm_drop");
    a.cmpwi(16, 4); a.beq("hm_pause");
    a.cmpwi(16, 5); a.beq("hm_reset");
    a.b("hm_done");
    a.label("hm_auto");  a.bl("toggle_auto");  a.b("hm_done");
    a.label("hm_hold");  a.bl("do_hold");      a.b("hm_done");
    a.label("hm_drop");  a.bl("do_hard_drop"); a.b("hm_done");
    a.label("hm_pause"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hm_reset"); a.bl("reset_game");   a.b("hm_done");
    a.label("hm_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.b("do_quit");

    static const int16_t kBL[4] = {8, 76, 144, 212};
    static const int16_t kBR[4] = {70, 138, 206, 274};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.stw(3, kMousePt, 2);
    a.addi(3, 2, kMousePt); a.callTVector(impOff(28));
    a.lhz(14, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(15, kMousePt, 2);
    a.cmpwi(15, 4); a.blt("ev_loop"); a.cmpwi(15, 28); a.bgt("ev_loop");
    for (int i = 0; i < 4; ++i) {
        std::string nxt = "tmbn" + std::to_string(i);
        a.cmpwi(14, kBL[i]); a.blt(nxt); a.cmpwi(14, kBR[i]); a.bgt(nxt);
        if (i == 0) a.bl("toggle_auto");
        else if (i == 1) a.bl("do_hold");
        else if (i == 2) a.bl("toggle_pause");
        else a.bl("reset_game");
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 'a'); a.beq("kd_auto"); a.cmpwi(14, 'A'); a.beq("kd_auto");
    a.cmpwi(14, 'c'); a.beq("kd_hold"); a.cmpwi(14, 'C'); a.beq("kd_hold");
    a.cmpwi(14, 'p'); a.beq("kd_pause"); a.cmpwi(14, 'P'); a.beq("kd_pause");
    a.cmpwi(14, 'r'); a.beq("kd_reset"); a.cmpwi(14, 'R'); a.beq("kd_reset");
    a.cmpwi(14, ' '); a.beq("kd_drop");
    a.cmpwi(14, 'j'); a.beq("kd_left"); a.cmpwi(14, 'J'); a.beq("kd_left"); a.cmpwi(14, 0x1C); a.beq("kd_left");
    a.cmpwi(14, 'l'); a.beq("kd_right"); a.cmpwi(14, 'L'); a.beq("kd_right"); a.cmpwi(14, 0x1D); a.beq("kd_right");
    a.cmpwi(14, 'w'); a.beq("kd_rot"); a.cmpwi(14, 'W'); a.beq("kd_rot"); a.cmpwi(14, 0x1E); a.beq("kd_rot");
    a.cmpwi(14, 's'); a.beq("kd_down"); a.cmpwi(14, 'S'); a.beq("kd_down"); a.cmpwi(14, 0x1F); a.beq("kd_down");
    a.b("ev_loop");

    a.label("kd_auto");  a.bl("toggle_auto");  a.b("ev_loop");
    a.label("kd_hold");  a.bl("do_hold");      a.b("ev_loop");
    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_reset"); a.bl("reset_game");   a.b("ev_loop");
    a.label("kd_drop");  a.bl("do_hard_drop"); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_left");
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.addi(5, 5, -1); a.lwz(6, kCurY, 2);
    a.addi(7, 2, kBoard); a.bl("can_place"); a.cmpwi(3, 0); a.beq("kl_end");
    a.lwz(5, kCurX, 2); a.addi(5, 5, -1); a.stw(5, kCurX, 2);
    a.label("kl_end"); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_right");
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.addi(5, 5, 1); a.lwz(6, kCurY, 2);
    a.addi(7, 2, kBoard); a.bl("can_place"); a.cmpwi(3, 0); a.beq("kr_end");
    a.lwz(5, kCurX, 2); a.addi(5, 5, 1); a.stw(5, kCurX, 2);
    a.label("kr_end"); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_rot");
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.addi(4, 4, 1); a.andi_(4, 4, 3);
    a.lwz(5, kCurX, 2); a.lwz(6, kCurY, 2); a.addi(7, 2, kBoard);
    a.bl("can_place"); a.cmpwi(3, 0); a.beq("ko_end");
    a.lwz(4, kCurRot, 2); a.addi(4, 4, 1); a.andi_(4, 4, 3); a.stw(4, kCurRot, 2);
    a.label("ko_end"); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_down");
    a.bl("soft_drop"); a.bl("render_and_hud"); a.b("ev_loop");

    a.label("toggle_auto");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoAI, 2); a.cmpwi(3, 0); a.bne("ta0"); a.li(3, 1); a.b("tas"); a.label("ta0"); a.li(3, 0);
    a.label("tas"); a.stw(3, kAutoAI, 2); a.li(3, 1); a.stw(3, kAiDirty, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps"); a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // next_rand_piece() -> r3 in 0..6 (uses Park-Miller Random() + smooth bag cycling)
    a.label("next_rand_piece");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.callTVector(impOff(40)); // Random -> signed int16
    a.cmpwi(3, 0); a.bge("nr_pos"); a.neg(3, 3); a.label("nr_pos");
    a.lwz(4, kBagIdx, 2); a.add(3, 3, 4); a.addi(4, 4, 1); a.stw(4, kBagIdx, 2);
    a.li(5, 7); a.divw(6, 3, 5); a.mulli(6, 6, 7); a.subf(3, 6, 3);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // can_place(r3=piece, r4=rot, r5=px, r6=py, r7=boardPtr) -> r3=1 ok / 0 blocked
    a.label("can_place");
    a.mulli(8, 3, 32); a.mulli(9, 4, 8); a.add(8, 8, 9);
    a.addi(8, 8, kShapes); a.add(8, 2, 8);
    a.li(9, 0);
    a.label("cp_loop");
    a.slwi(10, 9, 1);
    lbzx(11, 8, 10); a.addi(10, 10, 1); lbzx(12, 8, 10);
    a.add(11, 11, 5); a.add(12, 12, 6);
    a.cmpwi(11, 0); a.blt("cp_no"); a.cmpwi(11, kBW); a.bge("cp_no");
    a.cmpwi(12, 0); a.blt("cp_no"); a.cmpwi(12, kBH); a.bge("cp_no");
    a.mulli(10, 12, kBW); a.add(10, 10, 11);
    lbzx(11, 7, 10); a.cmpwi(11, 0); a.bne("cp_no");
    a.addi(9, 9, 1); a.cmpwi(9, 4); a.blt("cp_loop");
    a.li(3, 1); a.blr();
    a.label("cp_no");
    a.li(3, 0); a.blr();

    // spawn_piece()
    a.label("spawn_piece");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kNextPiece, 2); a.stw(3, kCurPiece, 2);
    a.bl("next_rand_piece"); a.stw(3, kNextPiece, 2);
    a.li(3, 0); a.stw(3, kCurRot, 2); a.stw(3, kCurY, 2); a.stw(3, kHoldUsed, 2);
    a.li(3, 3); a.stw(3, kCurX, 2);
    a.li(3, 1); a.stw(3, kAiDirty, 2);
    // Check top-out -> clear board if blocked
    a.lwz(3, kCurPiece, 2); a.li(4, 0); a.li(5, 3); a.li(6, 0); a.addi(7, 2, kBoard);
    a.bl("can_place"); a.cmpwi(3, 0); a.bne("sp_ok");
    a.bl("clear_board_only");
    a.label("sp_ok");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("clear_board_only");
    a.addi(3, 2, kBoard); a.li(4, 0); a.li(5, 0);
    a.label("cb_lp"); a.stbx(5, 3, 4); a.addi(4, 4, 1); a.cmpwi(4, 200); a.blt("cb_lp");
    a.li(3, 0); a.stw(3, kClearTimer, 2); a.stw(3, kClearMask, 2);
    a.blr();

    a.label("reset_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.bl("clear_board_only");
    a.li(3, 0); a.stw(3, kScore, 2); a.stw(3, kLines, 2); a.stw(3, kPaused, 2);
    a.stw(3, kDropTick, 2); a.stw(3, kHoldUsed, 2);
    a.li(3, 1); a.stw(3, kLevel, 2); a.stw(3, kAiDirty, 2);
    a.li(3, -1); a.stw(3, kHoldPiece, 2);
    a.bl("next_rand_piece"); a.stw(3, kNextPiece, 2);
    a.bl("spawn_piece");
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // do_hold()
    a.label("do_hold");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kHoldUsed, 2); a.cmpwi(3, 0); a.bne("dh_end");
    a.lwz(4, kHoldPiece, 2); a.lwz(5, kCurPiece, 2);
    a.stw(5, kHoldPiece, 2);
    a.cmpwi(4, 0); a.bge("dh_swap");
    a.bl("spawn_piece"); a.b("dh_mark");
    a.label("dh_swap");
    a.stw(4, kCurPiece, 2);
    a.li(3, 0); a.stw(3, kCurRot, 2); a.stw(3, kCurY, 2);
    a.li(3, 3); a.stw(3, kCurX, 2);
    a.li(3, 1); a.stw(3, kAiDirty, 2);
    a.label("dh_mark");
    a.li(3, 1); a.stw(3, kHoldUsed, 2);
    a.bl("render_and_hud");
    a.label("dh_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // lock_piece(): stamps kCurPiece into kBoard, detects full rows, sets clear flash OR spawns next
    a.label("lock_piece");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.lwz(6, kCurY, 2);
    a.mulli(8, 3, 32); a.mulli(9, 4, 8); a.add(8, 8, 9); a.addi(8, 8, kShapes); a.add(8, 2, 8);
    a.addi(11, 3, 1); // stored cell value 1..7
    a.addi(7, 2, kBoard);
    a.li(9, 0);
    a.label("lp_st");
    a.slwi(10, 9, 1);
    lbzx(12, 8, 10); a.addi(10, 10, 1); lbzx(13, 8, 10);
    a.add(12, 12, 5); a.add(13, 13, 6);
    a.cmpwi(12, 0); a.blt("lp_sk"); a.cmpwi(12, kBW); a.bge("lp_sk");
    a.cmpwi(13, 0); a.blt("lp_sk"); a.cmpwi(13, kBH); a.bge("lp_sk");
    a.mulli(10, 13, kBW); a.add(10, 10, 12); a.stbx(11, 7, 10);
    a.label("lp_sk");
    a.addi(9, 9, 1); a.cmpwi(9, 4); a.blt("lp_st");
    // Award +10 lock points
    a.lwz(14, kScore, 2); a.addi(14, 14, 10); a.stw(14, kScore, 2);
    // Scan rows for full lines
    a.li(14, 0); a.li(15, 0); // r14=mask, r15=count
    a.li(16, 0);
    a.label("lp_r");
    a.mulli(17, 16, kBW); a.li(18, 0); a.li(19, 1);
    a.label("lp_c");
    a.add(20, 17, 18); lbzx(21, 7, 20); a.cmpwi(21, 0); a.bne("lp_ok"); a.li(19, 0); a.label("lp_ok");
    a.addi(18, 18, 1); a.cmpwi(18, kBW); a.blt("lp_c");
    a.cmpwi(19, 0); a.beq("lp_nr");
    a.li(20, 1); a.emit((31u << 26) | (20u << 21) | (20u << 16) | (16u << 11) | (24u << 1)); // slw r20, r20, r16
    a.emit((31u << 26) | (20u << 21) | (14u << 16) | (20u << 11) | (444u << 1)); // or r14, r14, r20
    a.addi(15, 15, 1);
    a.label("lp_nr");
    a.addi(16, 16, 1); a.cmpwi(16, kBH); a.blt("lp_r");
    a.cmpwi(15, 0); a.beq("lp_noclr");
    a.stw(14, kClearMask, 2);
    a.li(16, 6); a.stw(16, kClearTimer, 2);
    a.callTVector(impOff(39)); // celebratory SysBeep on line clear!
    a.b("lp_end");
    a.label("lp_noclr");
    a.lwz(16, kSfxCool, 2); a.cmpwi(16, 0); a.bgt("lp_nos");
    a.li(3, 1); a.callTVector(impOff(39)); a.li(16, 18); a.stw(16, kSfxCool, 2);
    a.label("lp_nos");
    a.bl("spawn_piece");
    a.label("lp_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // collapse_lines(): collapse masked rows & score
    a.label("collapse_lines");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(14, kClearMask, 2); a.addi(7, 2, kBoard);
    a.li(15, 0); // cleared count
    a.li(16, 19); a.li(17, 19); // src=19, dst=19
    a.label("cl_row");
    a.li(18, 1); a.emit((31u << 26) | (18u << 21) | (18u << 16) | (16u << 11) | (24u << 1));
    a.emit((31u << 26) | (14u << 21) | (18u << 16) | (18u << 11) | (28u << 1)); // and r18, r14, r18
    a.cmpwi(18, 0); a.beq("cl_keep");
    a.addi(15, 15, 1); a.b("cl_next");
    a.label("cl_keep");
    a.cmpw(16, 17); a.beq("cl_same");
    a.mulli(19, 16, kBW); a.mulli(20, 17, kBW); a.li(21, 0);
    a.label("cl_cp"); a.add(22, 19, 21); lbzx(23, 7, 22); a.add(22, 20, 21); a.stbx(23, 7, 22);
    a.addi(21, 21, 1); a.cmpwi(21, kBW); a.blt("cl_cp");
    a.label("cl_same");
    a.addi(17, 17, -1);
    a.label("cl_next");
    a.addi(16, 16, -1); a.cmpwi(16, 0); a.bge("cl_row");
    // zero top remaining rows 0..dst
    a.li(23, 0);
    a.label("cl_z"); a.cmpwi(17, 0); a.blt("cl_sc");
    a.mulli(20, 17, kBW); a.li(21, 0);
    a.label("cl_zc"); a.add(22, 20, 21); a.stbx(23, 7, 22); a.addi(21, 21, 1); a.cmpwi(21, kBW); a.blt("cl_zc");
    a.addi(17, 17, -1); a.b("cl_z");
    a.label("cl_sc");
    a.cmpwi(15, 4); a.ble("cl_c4"); a.li(15, 4); a.label("cl_c4");
    a.lwz(16, kLines, 2); a.add(16, 16, 15); a.stw(16, kLines, 2);
    // level = 1 + lines / 10
    a.li(17, 10); a.divw(16, 16, 17); a.addi(16, 16, 1); a.stw(16, kLevel, 2);
    a.slwi(18, 15, 2); a.addi(19, 2, kLinePts); a.lwzx(18, 19, 18); mullw(18, 18, 16);
    a.lwz(19, kScore, 2); a.add(19, 19, 18); a.stw(19, kScore, 2);
    a.li(18, 0); a.stw(18, kClearMask, 2);
    a.bl("spawn_piece");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("soft_drop");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.lwz(6, kCurY, 2); a.addi(6, 6, 1);
    a.addi(7, 2, kBoard); a.bl("can_place"); a.cmpwi(3, 0); a.beq("sd_lk");
    a.lwz(6, kCurY, 2); a.addi(6, 6, 1); a.stw(6, kCurY, 2); a.b("sd_end");
    a.label("sd_lk"); a.bl("lock_piece");
    a.label("sd_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_hard_drop");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.label("hd_lp");
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.lwz(6, kCurY, 2); a.addi(6, 6, 1);
    a.addi(7, 2, kBoard); a.bl("can_place"); a.cmpwi(3, 0); a.beq("hd_lk");
    a.lwz(6, kCurY, 2); a.addi(6, 6, 1); a.stw(6, kCurY, 2); a.b("hd_lp");
    a.label("hd_lk"); a.bl("lock_piece");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // ai_choose_move(): evaluates all (rot 0..3, x -2..9) by lines - height - holes - bumpiness
    a.label("ai_choose_move");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lis(3, static_cast<uint16_t>(0x8000u)); a.stw(3, kAiBestScore, 2);
    a.li(3, 0); a.stw(3, kAiBestRot, 2); a.li(3, 3); a.stw(3, kAiBestX, 2);
    a.li(20, 0); // rot
    a.label("ai_r");
    a.li(21, -2); // x
    a.label("ai_x");
    a.lwz(3, kCurPiece, 2); a.mr(4, 20); a.mr(5, 21); a.li(6, 0); a.addi(7, 2, kBoard);
    a.bl("can_place"); a.cmpwi(3, 0); a.beq("ai_nx");
    // Drop y down to landing position
    a.li(22, 0);
    a.label("ai_dy");
    a.lwz(3, kCurPiece, 2); a.mr(4, 20); a.mr(5, 21); a.addi(6, 22, 1); a.addi(7, 2, kBoard);
    a.bl("can_place"); a.cmpwi(3, 0); a.beq("ai_sim");
    a.addi(22, 22, 1); a.b("ai_dy");
    a.label("ai_sim");
    // Copy kBoard -> kSimBoard
    a.addi(14, 2, kBoard); a.addi(15, 2, kSimBoard); a.li(16, 0);
    a.label("ai_cp"); lbzx(17, 14, 16); a.stbx(17, 15, 16); a.addi(16, 16, 1); a.cmpwi(16, 200); a.blt("ai_cp");
    // Stamp piece
    a.lwz(3, kCurPiece, 2); a.mulli(8, 3, 32); a.mulli(9, 20, 8); a.add(8, 8, 9);
    a.addi(8, 8, kShapes); a.add(8, 2, 8); a.li(9, 0); a.li(13, 1);
    a.label("ai_st");
    a.slwi(10, 9, 1); lbzx(11, 8, 10); a.addi(10, 10, 1); lbzx(12, 8, 10);
    a.add(11, 11, 21); a.add(12, 12, 22);
    a.mulli(10, 12, kBW); a.add(10, 10, 11); a.stbx(13, 15, 10);
    a.addi(9, 9, 1); a.cmpwi(9, 4); a.blt("ai_st");
    // Evaluate lines (r23), aggHeight (r24), holes (r25), bumpiness (r26), prevH (r27)
    a.li(23, 0); a.li(16, 0);
    a.label("ai_lr"); a.mulli(17, 16, kBW); a.li(18, 0); a.li(19, 1);
    a.label("ai_lc"); a.add(10, 17, 18); lbzx(11, 15, 10); a.cmpwi(11, 0); a.bne("ai_lo"); a.li(19, 0); a.label("ai_lo");
    a.addi(18, 18, 1); a.cmpwi(18, kBW); a.blt("ai_lc");
    a.cmpwi(19, 0); a.beq("ai_ln"); a.addi(23, 23, 1); a.label("ai_ln");
    a.addi(16, 16, 1); a.cmpwi(16, kBH); a.blt("ai_lr");
    a.li(24, 0); a.li(25, 0); a.li(26, 0); a.li(27, -1); a.li(18, 0);
    a.label("ai_col");
    a.li(28, 0); a.li(29, 0); a.li(16, 0); // r28=seenBlock, r29=colH
    a.label("ai_cy");
    a.mulli(17, 16, kBW); a.add(17, 17, 18); lbzx(11, 15, 17);
    a.cmpwi(11, 0); a.beq("ai_emp");
    a.cmpwi(28, 0); a.bne("ai_cy_n");
    a.li(28, 1); a.li(29, kBH); a.subf(29, 16, 29); a.b("ai_cy_n");
    a.label("ai_emp");
    a.cmpwi(28, 0); a.beq("ai_cy_n"); a.addi(25, 25, 1); // hole!
    a.label("ai_cy_n");
    a.addi(16, 16, 1); a.cmpwi(16, kBH); a.blt("ai_cy");
    a.add(24, 24, 29);
    a.cmpwi(27, 0); a.blt("ai_nb");
    a.subf(30, 27, 29); a.cmpwi(30, 0); a.bge("ai_bp"); a.neg(30, 30); a.label("ai_bp");
    a.add(26, 26, 30);
    a.label("ai_nb");
    a.mr(27, 29);
    a.addi(18, 18, 1); a.cmpwi(18, kBW); a.blt("ai_col");
    // score = lines*420 - height*8 - holes*36 - bumpiness*10
    a.mulli(30, 23, 420);
    a.mulli(31, 24, 8); a.subf(30, 31, 30);
    a.mulli(31, 25, 36); a.subf(30, 31, 30);
    a.mulli(31, 26, 10); a.subf(30, 31, 30);
    a.lwz(31, kAiBestScore, 2); a.cmpw(30, 31); a.ble("ai_nx");
    a.stw(30, kAiBestScore, 2); a.stw(20, kAiBestRot, 2); a.stw(21, kAiBestX, 2);
    a.label("ai_nx");
    a.addi(21, 21, 1); a.cmpwi(21, 10); a.blt("ai_x");
    a.addi(20, 20, 1); a.cmpwi(20, 4); a.blt("ai_r");
    a.li(3, 0); a.stw(3, kAiDirty, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // step_game()
    a.label("step_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kSfxCool, 2); a.cmpwi(3, 0); a.ble("sg_nc"); a.addi(3, 3, -1); a.stw(3, kSfxCool, 2); a.label("sg_nc");
    a.lwz(3, kClearTimer, 2); a.cmpwi(3, 0); a.ble("sg_noc");
    a.addi(3, 3, -1); a.stw(3, kClearTimer, 2);
    a.cmpwi(3, 0); a.bgt("sg_end");
    a.bl("collapse_lines"); a.b("sg_end");
    a.label("sg_noc");
    a.lwz(3, kAutoAI, 2); a.cmpwi(3, 0); a.beq("sg_grav");
    a.lwz(3, kAiDirty, 2); a.cmpwi(3, 0); a.beq("sg_ai_act");
    a.bl("ai_choose_move");
    a.label("sg_ai_act");
    a.lwz(4, kCurRot, 2); a.lwz(5, kAiBestRot, 2); a.cmpw(4, 5); a.beq("sg_ai_x");
    a.addi(4, 4, 1); a.andi_(4, 4, 3); a.stw(4, kCurRot, 2); a.b("sg_drop2");
    a.label("sg_ai_x");
    a.lwz(4, kCurX, 2); a.lwz(5, kAiBestX, 2); a.cmpw(4, 5); a.beq("sg_drop2");
    a.bgt("sg_ai_l"); a.addi(4, 4, 1); a.b("sg_ai_sx");
    a.label("sg_ai_l"); a.addi(4, 4, -1);
    a.label("sg_ai_sx"); a.stw(4, kCurX, 2);
    a.label("sg_drop2");
    a.bl("soft_drop"); a.b("sg_end");
    a.label("sg_grav");
    a.lwz(3, kDropTick, 2); a.addi(3, 3, 1); a.stw(3, kDropTick, 2);
    a.cmpwi(3, 8); a.blt("sg_end");
    a.li(3, 0); a.stw(3, kDropTick, 2);
    a.bl("soft_drop");
    a.label("sg_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_cell(r3=px, r4=py, r5=pieceIdx 0..6, r6=outlineOnly)
    // Preserves r19..r25 for callers!
    a.label("draw_cell");
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);
    a.slwi(9, 5, 2);
    a.addi(10, 2, kBodyCol); a.lwzx(26, 10, 9);
    a.addi(10, 2, kHiCol);   a.lwzx(27, 10, 9);
    a.addi(10, 2, kShCol);   a.lwzx(28, 10, 9);
    a.li(29, 0);
    a.label("dc_y");
    a.add(30, 4, 29); a.cmpwi(30, 0); a.blt("dc_ny"); a.cmpwi(30, kH); a.bge("dc_ny");
    mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("dc_x");
    a.add(7, 3, 31); a.cmpwi(7, 0); a.blt("dc_nx"); a.cmpwi(7, kW); a.bge("dc_nx");
    a.cmpwi(6, 0); a.beq("dc_solid");
    // Ghost outline: only draw perimeter pixels with highlight color
    a.cmpwi(29, 0); a.beq("dc_go"); a.cmpwi(29, static_cast<int16_t>(kCell - 1)); a.beq("dc_go");
    a.cmpwi(31, 0); a.beq("dc_go"); a.cmpwi(31, static_cast<int16_t>(kCell - 1)); a.beq("dc_go");
    a.b("dc_nx");
    a.label("dc_go"); a.mr(8, 27); a.b("dc_put");
    a.label("dc_solid");
    a.mr(8, 26);
    a.cmpwi(29, 0); a.beq("dc_hi"); a.cmpwi(31, 0); a.beq("dc_hi");
    a.cmpwi(29, static_cast<int16_t>(kCell - 1)); a.beq("dc_sh");
    a.cmpwi(31, static_cast<int16_t>(kCell - 1)); a.beq("dc_sh");
    a.cmpwi(29, 1); a.bne("dc_put"); a.cmpwi(31, static_cast<int16_t>(kCell - 2)); a.bge("dc_put");
    a.label("dc_hi"); a.mr(8, 27); a.b("dc_put");
    a.label("dc_sh"); a.mr(8, 28);
    a.label("dc_put");
    a.slwi(7, 7, 2); stwx(8, 30, 7);
    a.label("dc_nx"); a.addi(31, 31, 1); a.cmpwi(31, kCell); a.blt("dc_x");
    a.label("dc_ny"); a.addi(29, 29, 1); a.cmpwi(29, kCell); a.blt("dc_y");
    a.blr();

    // render_and_hud()
    a.label("render_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);

    // 1. Deep arcade backdrop + subtle grid inside playfield
    a.li(16, 0);
    a.label("tb_y");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.srwi(18, 16, 4);
    a.lis(19, 0x000A); a.ori(19, 19, 0x1028); a.add(19, 19, 18); a.slwi(20, 18, 8); a.add(19, 19, 20);
    a.li(22, 0);
    a.label("tb_x");
    a.mr(3, 19);
    a.cmpwi(22, kGX0); a.blt("tb_put"); a.cmpwi(22, static_cast<int16_t>(kGX0 + kBW * kCell)); a.bge("tb_put");
    a.cmpwi(16, kGY0); a.blt("tb_put"); a.cmpwi(16, static_cast<int16_t>(kGY0 + kBH * kCell)); a.bge("tb_put");
    a.lis(3, 0x0006); a.ori(3, 3, 0x0A16);
    a.addi(21, 22, static_cast<int16_t>(-kGX0)); a.li(23, kCell); a.divw(24, 21, 23); a.mulli(24, 24, kCell); a.cmpw(21, 24); a.beq("tb_gr");
    a.addi(21, 16, static_cast<int16_t>(-kGY0)); a.divw(24, 21, 23); a.mulli(24, 24, kCell); a.cmpw(21, 24); a.bne("tb_put");
    a.label("tb_gr"); a.lis(3, 0x0012); a.ori(3, 3, 0x1E38);
    a.label("tb_put"); a.slwi(23, 22, 2); stwx(3, 17, 23);
    a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("tb_x");
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("tb_y");

    // 2. Draw glowing border around playfield, HOLD box (20,22..84,72), NEXT box (204,22..268,72)
    auto neonBox = [&](int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t hi, uint16_t lo, const char* tag) {
        a.lis(19, hi); a.ori(19, 19, lo);
        a.li(16, y0); mullw(17, 16, 15); a.add(17, 14, 17);
        a.li(16, y1); mullw(18, 16, 15); a.add(18, 14, 18);
        a.li(22, x0);
        a.label(std::string(tag) + "h");
        a.slwi(23, 22, 2); stwx(19, 17, 23); stwx(19, 18, 23);
        a.addi(22, 22, 1); a.cmpwi(22, x1); a.ble(std::string(tag) + "h");
        a.li(16, y0);
        a.label(std::string(tag) + "v");
        mullw(17, 16, 15); a.add(17, 14, 17);
        a.li(23, static_cast<int16_t>(x0 * 4)); stwx(19, 17, 23);
        a.li(23, static_cast<int16_t>(x1 * 4)); stwx(19, 17, 23);
        a.addi(16, 16, 1); a.cmpwi(16, y1); a.ble(std::string(tag) + "v");
    };
    neonBox(static_cast<int16_t>(kGX0 - 1), static_cast<int16_t>(kGY0 - 1),
            static_cast<int16_t>(kGX0 + kBW * kCell), static_cast<int16_t>(kGY0 + kBH * kCell), 0x0030, 0xD0FF, "pf");
    neonBox(20, 22, 84, 72, 0x0040, 0x90D8, "hd");
    neonBox(204, 22, 268, 72, 0x0040, 0x90D8, "nx");

    // 3. Draw settled board cells (flashing white/cyan for rows in kClearMask!)
    a.lwz(19, kClearTimer, 2); a.lwz(20, kClearMask, 2);
    a.li(21, 0); // row
    a.label("bd_r");
    a.li(22, 0); // col
    a.label("bd_c");
    a.mulli(23, 21, kBW); a.add(23, 23, 22);
    a.addi(7, 2, kBoard); lbzx(5, 7, 23);
    a.cmpwi(5, 0); a.beq("bd_nc");
    a.addi(3, 22, 0); a.mulli(3, 3, kCell); a.addi(3, 3, kGX0);
    a.addi(4, 21, 0); a.mulli(4, 4, kCell); a.addi(4, 4, kGY0);
    // Line-clear flash override
    a.cmpwi(19, 0); a.ble("bd_nrm");
    a.li(24, 1); a.emit((31u << 26) | (24u << 21) | (24u << 16) | (21u << 11) | (24u << 1));
    a.emit((31u << 26) | (20u << 21) | (24u << 16) | (24u << 11) | (28u << 1));
    a.cmpwi(24, 0); a.beq("bd_nrm");
    a.li(5, 0); a.li(6, 0); a.bl("draw_cell"); a.b("bd_nc");
    a.label("bd_nrm");
    a.addi(5, 5, -1); a.li(6, 0); a.bl("draw_cell");
    a.label("bd_nc");
    a.addi(22, 22, 1); a.cmpwi(22, kBW); a.blt("bd_c");
    a.addi(21, 21, 1); a.cmpwi(21, kBH); a.blt("bd_r");

    // 4. Compute ghostY and draw ghost landing outline + active piece
    a.lwz(19, kClearTimer, 2); a.cmpwi(19, 0); a.bgt("dr_side");
    a.lwz(20, kCurY, 2);
    a.label("gh_lp");
    a.lwz(3, kCurPiece, 2); a.lwz(4, kCurRot, 2); a.lwz(5, kCurX, 2); a.addi(6, 20, 1); a.addi(7, 2, kBoard);
    a.bl("can_place"); a.cmpwi(3, 0); a.beq("gh_dr");
    a.addi(20, 20, 1); a.b("gh_lp");
    a.label("gh_dr");
    // Draw ghost outline at (kCurX, r20)
    a.lwz(22, kCurPiece, 2); a.lwz(23, kCurRot, 2); a.mulli(24, 22, 32); a.mulli(25, 23, 8); a.add(24, 24, 25);
    a.addi(24, 24, kShapes); a.add(24, 2, 24);
    a.lwz(25, kCurX, 2);
    a.li(21, 0);
    a.label("dr_gh");
    a.slwi(10, 21, 1); lbzx(3, 24, 10); a.addi(10, 10, 1); lbzx(4, 24, 10);
    a.add(3, 3, 25); a.add(4, 4, 20);
    a.mulli(3, 3, kCell); a.addi(3, 3, kGX0); a.mulli(4, 4, kCell); a.addi(4, 4, kGY0);
    a.mr(5, 22); a.li(6, 1); a.bl("draw_cell");
    a.addi(21, 21, 1); a.cmpwi(21, 4); a.blt("dr_gh");
    // Draw solid active piece at (kCurX, kCurY)
    a.lwz(20, kCurY, 2);
    a.li(21, 0);
    a.label("dr_act");
    a.slwi(10, 21, 1); lbzx(3, 24, 10); a.addi(10, 10, 1); lbzx(4, 24, 10);
    a.add(3, 3, 25); a.add(4, 4, 20);
    a.mulli(3, 3, kCell); a.addi(3, 3, kGX0); a.mulli(4, 4, kCell); a.addi(4, 4, kGY0);
    a.mr(5, 22); a.li(6, 0); a.bl("draw_cell");
    a.addi(21, 21, 1); a.cmpwi(21, 4); a.blt("dr_act");

    // 5. Draw HOLD & NEXT mini pieces inside their boxes
    a.label("dr_side");
    a.lwz(22, kHoldPiece, 2); a.cmpwi(22, 0); a.blt("dr_nxt");
    a.mulli(24, 22, 32); a.addi(24, 24, kShapes); a.add(24, 2, 24);
    a.li(21, 0);
    a.label("dr_hld");
    a.slwi(10, 21, 1); lbzx(3, 24, 10); a.addi(10, 10, 1); lbzx(4, 24, 10);
    a.mulli(3, 3, kCell); a.addi(3, 3, 34); a.mulli(4, 4, kCell); a.addi(4, 4, 38);
    a.mr(5, 22); a.li(6, 0); a.bl("draw_cell");
    a.addi(21, 21, 1); a.cmpwi(21, 4); a.blt("dr_hld");

    a.label("dr_nxt");
    a.lwz(22, kNextPiece, 2);
    a.mulli(24, 22, 32); a.addi(24, 24, kShapes); a.add(24, 2, 24);
    a.li(21, 0);
    a.label("dr_nxp");
    a.slwi(10, 21, 1); lbzx(3, 24, 10); a.addi(10, 10, 1); lbzx(4, 24, 10);
    a.mulli(3, 3, kCell); a.addi(3, 3, 218); a.mulli(4, 4, kCell); a.addi(4, 4, 38);
    a.mr(5, 22); a.li(6, 0); a.bl("draw_cell");
    a.addi(21, 21, 1); a.cmpwi(21, 4); a.blt("dr_nxp");

    // 6. Blit GWorld 2x to window via CopyBits
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Crisp side panel labels (drawn directly on window port at 2x coordinates!)
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x7000, 0xE800, 0xFF00);
    a.li(3, 86);  a.li(4, 68); a.callTVector(impOff(18)); a.addi(3, 2, kStrHoldP);  a.callTVector(impOff(23));
    a.li(3, 456); a.li(4, 68); a.callTVector(impOff(18)); a.addi(3, 2, kStrNextP);  a.callTVector(impOff(23));
    setRGB(0xF800, 0xD800, 0x6000);
    a.li(3, 54);  a.li(4, 232); a.callTVector(impOff(18)); a.addi(3, 2, kStrScoreP); a.callTVector(impOff(23));
    a.li(3, 54);  a.li(4, 286); a.callTVector(impOff(18)); a.addi(3, 2, kStrLinesP); a.callTVector(impOff(23));
    a.li(3, 54);  a.li(4, 340); a.callTVector(impOff(18)); a.addi(3, 2, kStrLevelP); a.callTVector(impOff(23));

    // Draw crisp numeric readouts under SCORE, LINES, LEVEL
    setRGB(0xE800, 0xF800, 0xFF00);
    auto drawSideNum = [&](int16_t dataOff, int16_t yPos, const char* tag) {
        a.addi(3, 2, kCStr); a.addi(4, 2, kStrFmtUC); a.lwz(5, dataOff, 2);
        a.callTVector(impOff(37));
        a.addi(3, 2, kCStr); a.callTVector(impOff(38));
        a.cmpwi(3, 16); a.ble(std::string(tag) + "ok"); a.li(3, 16); a.label(std::string(tag) + "ok");
        a.stb(3, kPStr, 2);
        a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
        a.label(std::string(tag) + "cp"); a.cmpw(4, 3); a.bge(std::string(tag) + "dr");
        a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b(std::string(tag) + "cp");
        a.label(std::string(tag) + "dr");
        a.li(3, 54); a.li(4, yPos); a.callTVector(impOff(18));
        a.addi(3, 2, kPStr); a.callTVector(impOff(23));
    };
    drawSideNum(kScore, 248, "sn0");
    drawSideNum(kLines, 302, "sn1");
    drawSideNum(kLevel, 356, "sn2");
    // 7. Measure MIPS & draw bottom HUD bar
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("tb_us"); a.li(3, 1); a.label("tb_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1400, 0x1800, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    // sprintf(kCStr, "Score:%u Lines:%u Lv:%u Auto:%s %.0f MIPS", score, lines, level, autoStr, mips)
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kScore, 2); a.lwz(6, kLines, 2); a.lwz(7, kLevel, 2);
    a.lwz(8, kAutoAI, 2); a.cmpwi(8, 0); a.bne("tb_aon");
    a.addi(8, 2, kStrOffC); a.b("tb_ago");
    a.label("tb_aon"); a.addi(8, 2, kStrOnC);
    a.label("tb_ago");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("tbh_ok"); a.li(3, 76); a.label("tbh_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("tbh_cp"); a.cmpw(4, 3); a.bge("tbh_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("tbh_cp");
    a.label("tbh_dr");
    setRGB(0xF000, 0xD800, 0x8000);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    setRGB(0x1400, 0x1800, 0x2A00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    for (int i = 0; i < 4; ++i) {
        setRGB(0x2800, 0x3600, 0x4E00); paintRect(kBL[i], 5, kBR[i], 24);
        setRGB(0x5000, 0xE800, 0xFF00);
        a.li(3, static_cast<int16_t>(kBL[i] + 10)); a.li(4, 18); a.callTVector(impOff(18));
        a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        setRGB(0x5200, 0x6400, 0x8800);
        frameRect(kBL[i], 5, kBR[i], 24);
    }
    setRGB(0x3800, 0x8800, 0xC800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Falling Blocks Arcade (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Space Rocks Vector Arcade (PPC)
// IEEE-754 FPU (MathLib::sin/cos, fmadd, fsqrt) vector-phosphor space shooter
// in a 288x192 32-bit GWorld scaled 2x via CopyBits: rotating cyan ship + orange
// exhaust flame, 3 sizes of jagged spinning splitting asteroids, plasma laser
// bolts, 50% phosphor trail fade, exploding neon sparks, Smart Auto-Pilot (A).
// =============================================================================
bool buildAsteroidsPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"TEInit",          kPEFTVectorSymbol}, // 4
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
        {"SysBeep",         kPEFTVectorSymbol}, // 39
        {"sin",             kPEFTVectorSymbol}, // 40
        {"cos",             kPEFTVectorSymbol}, // 41
        {"qd",              kPEFDataSymbol},    // 42
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW     = 288;
    constexpr int16_t kH     = 192;
    constexpr int16_t kWinW  = 592;
    constexpr int16_t kWinH  = 436;
    constexpr int16_t kCanX  = 8;
    constexpr int16_t kCanY  = 34;
    constexpr int16_t kCanW  = 576;
    constexpr int16_t kCanH  = 384;
    constexpr int16_t kRockN = 16;
    constexpr int16_t kBoltN = 8;
    constexpr int16_t kSpkN  = 48;

    // ---- RTOC Data Layout ----
    constexpr int16_t kBiasPos      = 4352; // beyond 43-import table (8..180)
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;
    constexpr int16_t kShipX        = 224;
    constexpr int16_t kShipY        = 232;
    constexpr int16_t kShipVX       = 240;
    constexpr int16_t kShipVY       = 248;
    constexpr int16_t kShipAng      = 256;
    constexpr int16_t kZero         = 264;
    constexpr int16_t kWF           = 272; // 288.0
    constexpr int16_t kHF           = 280; // 192.0
    constexpr int16_t kDrag         = 288; // 0.985
    constexpr int16_t kThrust       = 296; // 0.14
    constexpr int16_t kTurnStep     = 304; // 0.11
    constexpr int16_t kAiTurn       = 312; // 0.085
    constexpr int16_t kBoltSpd      = 320; // 4.8
    constexpr int16_t kTwoPiOver8   = 328; // 0.7853981634
    constexpr int16_t kRad3         = 336; // 18.0
    constexpr int16_t kRad2         = 344; // 11.0
    constexpr int16_t kRad1         = 352; // 6.0
    constexpr int16_t kSpkDrag      = 360; // 0.96
    constexpr int16_t kShipRad      = 368; // 9.0
    constexpr int16_t kShipBackAng  = 376; // 2.45 rad
    constexpr int16_t kFlameLen     = 384; // 14.0
    constexpr int16_t kBigDist2     = 392; // 1e12
    constexpr int16_t kSafeDist2    = 400; // 42*42
    constexpr int16_t kAiAimEps     = 408; // 0.35
    constexpr int16_t kOne          = 416;
    constexpr int16_t kJitterScale  = 424; // 0.06

    constexpr int16_t kAutoPilot    = 432;
    constexpr int16_t kPaused       = 436;
    constexpr int16_t kScore        = 440;
    constexpr int16_t kWave         = 444;
    constexpr int16_t kShips        = 448;
    constexpr int16_t kFrameCnt     = 452;
    constexpr int16_t kFireCool     = 456;
    constexpr int16_t kSfxCool      = 460;
    constexpr int16_t kThrusting    = 464;
    constexpr int16_t kRng          = 468;
    constexpr int16_t kSpkHead      = 472;
    constexpr int16_t kBoltHead     = 476;
    constexpr int16_t kRockAlive    = 480;
    constexpr int16_t kWinPtr       = 484;
    constexpr int16_t kGwPtr        = 488;
    constexpr int16_t kGwRowBytes   = 492;
    constexpr int16_t kGwBase       = 496;
    constexpr int16_t kOutWin       = 500;
    constexpr int16_t kEvt          = 504; // 16B
    constexpr int16_t kRect         = 520; // 8B
    constexpr int16_t kSrcRect      = 528; // 8B
    constexpr int16_t kRGB          = 536; // 6B
    constexpr int16_t kMousePt      = 544; // 4B
    constexpr int16_t kCStr         = 552; // 80B
    constexpr int16_t kPStr         = 632; // 84B

    constexpr int16_t kStrTitle     = 720;
    constexpr int16_t kStrApple     = 760;
    constexpr int16_t kStrAppleIt   = 768;
    constexpr int16_t kStrFile      = 808;
    constexpr int16_t kStrFileIt    = 816;
    constexpr int16_t kStrGame      = 832;
    constexpr int16_t kStrGameIt    = 840; // 64B
    constexpr int16_t kStrHudFmt    = 904; // 64B
    constexpr int16_t kBtnStr       = 968; // 4 x 12B = 48B
    constexpr int16_t kStrOnC       = 1016;
    constexpr int16_t kStrOffC      = 1024;
    constexpr int16_t kStars        = 1032; // 36 x 4B (x, y) = 144B -> 1176
    constexpr int16_t kRockCol      = 1184; // 4 x 4B = 16B
    // Rocks: 16 x 56B = 896B: +0=x, +8=y, +16=vx, +24=vy, +32=ang, +40=spin, +48=size(0..3), +52=seed
    constexpr int16_t kRocks        = 1200;
    // Bolts: 8 x 40B = 320B: +0=x, +8=y, +16=vx, +24=vy, +32=life, +36=pad
    constexpr int16_t kBolts        = 2096;
    // Sparks: 48 x 40B = 1920B: +0=x, +8=y, +16=vx, +24=vy, +32=rgb, +36=life
    constexpr int16_t kSparks       = 2416;
    constexpr int16_t kDataSize     = 4368;

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE16 = [&](int16_t off, uint16_t v) {
        data[off] = static_cast<uint8_t>(v >> 8);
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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kInsnPerFrame, 320000.0);
    putF64(kWF,           288.0);
    putF64(kHF,           192.0);
    putF64(kDrag,         0.985);
    putF64(kThrust,       0.14);
    putF64(kTurnStep,     0.12);
    putF64(kAiTurn,       0.09);
    putF64(kBoltSpd,      4.8);
    putF64(kTwoPiOver8,   0.7853981633974483);
    putF64(kRad3,         18.0);
    putF64(kRad2,         11.0);
    putF64(kRad1,         6.0);
    putF64(kSpkDrag,      0.95);
    putF64(kShipRad,      9.0);
    putF64(kShipBackAng,  2.45);
    putF64(kFlameLen,     15.0);
    putF64(kBigDist2,     1e12);
    putF64(kSafeDist2,    2600.0);
    putF64(kAiAimEps,     0.38);
    putF64(kOne,          1.0);
    putF64(kJitterScale,  0.075);

    putBE32(kAutoPilot, 1u); // ON by default for live vector dogfights!
    putBE32(kWave,      1u);
    putBE32(kShips,     3u);
    putBE32(kRng,       0x7A3D19B5u);

    putPStr(kStrTitle,  "Space Rocks Vector Arcade (PPC)");
    putPStr(kStrApple,  "\x14");
    putPStr(kStrAppleIt,"About Space Rocks (PPC)...");
    putPStr(kStrFile,   "File");
    putPStr(kStrFileIt, "Quit/Q");
    putPStr(kStrGame,   "Game");
    putPStr(kStrGameIt, "Auto-Pilot/A;Hyperspace/H;Fire/ ;Pause/P;Reset/R");
    putCStr(kStrHudFmt, "Score:%u Wave:%u Ships:%u Auto:%s %.0f MIPS");
    static const char* const kBtns[4] = {"Auto", "Hyper", "Pause", "Reset"};
    for (int i = 0; i < 4; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");

    // Deterministic background starfield
    uint32_t st = 0x13579BDFu;
    for (int i = 0; i < 36; ++i) {
        st = st * 1664525u + 1013904223u;
        uint16_t sx = static_cast<uint16_t>((st >> 16) % static_cast<uint32_t>(kW - 4) + 2u);
        st = st * 1664525u + 1013904223u;
        uint16_t sy = static_cast<uint16_t>((st >> 16) % static_cast<uint32_t>(kH - 4) + 2u);
        putBE16(static_cast<int16_t>(kStars + i * 4), sx);
        putBE16(static_cast<int16_t>(kStars + i * 4 + 2), sy);
    }
    putBE32(kRockCol + 0,  0u);
    putBE32(kRockCol + 4,  0x00FF70B8u); // Small: neon magenta
    putBE32(kRockCol + 8,  0x0060F0D0u); // Medium: phosphor aqua
    putBE32(kRockCol + 12, 0x00FFD060u); // Large: glowing amber gold

    PPCAsm a;
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto mullw = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (235u << 1)); };
    auto fsqrt = [&](uint32_t d, uint32_t b) { a.emit((63u << 26) | (d << 21) | (b << 11) | (22u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dP  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto d2i = [&](uint32_t rDst, uint32_t fSrc) {
        a.fctiwz(0, fSrc); a.stfd(0, kTmpDbl, 2);
        a.lwz(rDst, static_cast<int16_t>(kTmpDbl + 4), 2);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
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
    a.lwz(3, impOff(42), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrGame,  kStrGameIt);
    a.callTVector(impOff(8));

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kW); a.li(7, kH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.bl("reset_game");

    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.bl("step_game");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(5, 2, kRect); a.li(6, 0); a.stw(6, kRect, 2);
    a.li(6, 1024); a.sth(6, static_cast<int16_t>(kRect + 4), 2); a.sth(6, static_cast<int16_t>(kRect + 6), 2);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.b("do_quit");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(14, 3); a.srwi(15, 14, 16); a.andi_(16, 14, 0xFFFF);
    a.li(3, 0); a.callTVector(impOff(11));
    a.cmpwi(15, 2); a.bne("hm_notf");
    a.cmpwi(16, 1); a.beq("do_quit");
    a.label("hm_notf");
    a.cmpwi(15, 3); a.bne("hm_done");
    a.cmpwi(16, 1); a.beq("hm_auto");
    a.cmpwi(16, 2); a.beq("hm_hyp");
    a.cmpwi(16, 3); a.beq("hm_fire");
    a.cmpwi(16, 4); a.beq("hm_pause");
    a.cmpwi(16, 5); a.beq("hm_reset");
    a.b("hm_done");
    a.label("hm_auto");  a.bl("toggle_auto");  a.b("hm_done");
    a.label("hm_hyp");   a.bl("hyperspace");   a.b("hm_done");
    a.label("hm_fire");  a.bl("fire_bolt");    a.b("hm_done");
    a.label("hm_pause"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hm_reset"); a.bl("reset_game");   a.b("hm_done");
    a.label("hm_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.b("do_quit");

    static const int16_t kBL[4] = {8, 76, 144, 212};
    static const int16_t kBR[4] = {70, 138, 206, 274};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.stw(3, kMousePt, 2);
    a.addi(3, 2, kMousePt); a.callTVector(impOff(28));
    a.lhz(14, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(15, kMousePt, 2);
    a.cmpwi(15, 4); a.blt("ev_loop"); a.cmpwi(15, 28); a.bgt("ev_loop");
    for (int i = 0; i < 4; ++i) {
        std::string nxt = "asbn" + std::to_string(i);
        a.cmpwi(14, kBL[i]); a.blt(nxt); a.cmpwi(14, kBR[i]); a.bgt(nxt);
        if (i == 0) a.bl("toggle_auto");
        else if (i == 1) a.bl("hyperspace");
        else if (i == 2) a.bl("toggle_pause");
        else a.bl("reset_game");
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 'a'); a.beq("kd_auto"); a.cmpwi(14, 'A'); a.beq("kd_auto");
    a.cmpwi(14, 'h'); a.beq("kd_hyp");  a.cmpwi(14, 'H'); a.beq("kd_hyp");
    a.cmpwi(14, 'p'); a.beq("kd_pause");a.cmpwi(14, 'P'); a.beq("kd_pause");
    a.cmpwi(14, 'r'); a.beq("kd_reset");a.cmpwi(14, 'R'); a.beq("kd_reset");
    a.cmpwi(14, ' '); a.beq("kd_fire");
    a.cmpwi(14, 'j'); a.beq("kd_left"); a.cmpwi(14, 'J'); a.beq("kd_left"); a.cmpwi(14, 0x1C); a.beq("kd_left");
    a.cmpwi(14, 'l'); a.beq("kd_right");a.cmpwi(14, 'L'); a.beq("kd_right");a.cmpwi(14, 0x1D); a.beq("kd_right");
    a.cmpwi(14, 'w'); a.beq("kd_thr");  a.cmpwi(14, 'W'); a.beq("kd_thr");  a.cmpwi(14, 0x1E); a.beq("kd_thr");
    a.b("ev_loop");

    a.label("kd_auto");  a.bl("toggle_auto");  a.b("ev_loop");
    a.label("kd_hyp");   a.bl("hyperspace");   a.b("ev_loop");
    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_reset"); a.bl("reset_game");   a.b("ev_loop");
    a.label("kd_fire");  a.bl("fire_bolt"); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_left");  a.lfd(1, kShipAng, 2); a.lfd(0, kTurnStep, 2); a.fsub(1, 1, 0); a.stfd(1, kShipAng, 2); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_right"); a.lfd(1, kShipAng, 2); a.lfd(0, kTurnStep, 2); a.fadd(1, 1, 0); a.stfd(1, kShipAng, 2); a.bl("render_and_hud"); a.b("ev_loop");
    a.label("kd_thr");   a.bl("apply_thrust"); a.bl("render_and_hud"); a.b("ev_loop");

    a.label("toggle_auto");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoPilot, 2); a.cmpwi(3, 0); a.bne("ta0"); a.li(3, 1); a.b("tas"); a.label("ta0"); a.li(3, 0);
    a.label("tas"); a.stw(3, kAutoPilot, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps"); a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // rng_next() -> r3 (0..255)
    a.label("rng_byte");
    a.lwz(9, kRng, 2); a.mulli(9, 9, 16645); a.addi(9, 9, 10139); a.stw(9, kRng, 2);
    a.srwi(3, 9, 16); a.andi_(3, 3, 0xFF);
    a.blr();

    // wrap_xy(f1=x, f2=y) -> wrapped f1, f2 in [0..288, 0..192)
    a.label("wrap_xy");
    a.lfd(0, kZero, 2); a.fcmpu(0, 1, 0); a.bge("wx1"); a.lfd(0, kWF, 2); a.fadd(1, 1, 0); a.label("wx1");
    a.lfd(0, kWF, 2);   a.fcmpu(0, 1, 0); a.blt("wx2"); a.fsub(1, 1, 0); a.label("wx2");
    a.lfd(0, kZero, 2); a.fcmpu(0, 2, 0); a.bge("wy1"); a.lfd(0, kHF, 2); a.fadd(2, 2, 0); a.label("wy1");
    a.lfd(0, kHF, 2);   a.fcmpu(0, 2, 0); a.blt("wy2"); a.fsub(2, 2, 0); a.label("wy2");
    a.blr();

    // apply_thrust()
    a.label("apply_thrust");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(41)); // cos
    a.lfd(0, kThrust, 2); a.lfd(2, kShipVX, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kShipVX, 2);
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(40)); // sin
    a.lfd(0, kThrust, 2); a.lfd(2, kShipVY, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kShipVY, 2);
    a.li(3, 1); a.stw(3, kThrusting, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // hyperspace()
    a.label("hyperspace");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.bl("rng_byte"); a.addi(3, 3, 16); i2dP(1, 3, 5); a.stfd(1, kShipX, 2);
    a.bl("rng_byte"); a.li(4, 150); a.divw(5, 3, 4); a.mulli(5, 5, 150); a.subf(3, 5, 3); a.addi(3, 3, 21);
    i2dP(1, 3, 5); a.stfd(1, kShipY, 2);
    a.lfd(0, kZero, 2); a.stfd(0, kShipVX, 2); a.stfd(0, kShipVY, 2);
    a.bl("spawn_sparks_ship");
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // spawn_sparks(r3=px, r4=py, r5=rgb, r6=count)
    a.label("spawn_sparks");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.mr(21, 4); a.mr(22, 5); a.mr(23, 6);
    a.li(24, 0);
    a.label("ss_lp");
    a.lwz(7, kSpkHead, 2); a.mulli(8, 7, 40); a.addi(8, 8, kSparks); a.add(8, 2, 8);
    a.addi(7, 7, 1); a.cmpwi(7, kSpkN); a.blt("ss_w"); a.li(7, 0); a.label("ss_w"); a.stw(7, kSpkHead, 2);
    i2dP(1, 20, 9); a.stfd(1, 0, 8);
    i2dP(1, 21, 9); a.stfd(1, 8, 8);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.li(9, 44); i2dP(3, 9, 10); a.fdiv(1, 1, 3); a.stfd(1, 16, 8);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.fdiv(1, 1, 3); a.stfd(1, 24, 8);
    a.stw(22, 32, 8);
    a.li(9, 28); a.stw(9, 36, 8);
    a.addi(24, 24, 1); a.cmpw(24, 23); a.blt("ss_lp");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("spawn_sparks_ship");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kShipX, 2); d2i(3, 1); a.lfd(1, kShipY, 2); d2i(4, 1);
    a.lis(5, 0x0040); a.ori(5, 5, 0xF8FF); a.li(6, 10);
    a.bl("spawn_sparks");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // fire_bolt()
    a.label("fire_bolt");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(7, kBoltHead, 2); a.mulli(20, 7, 40); a.addi(20, 20, kBolts); a.add(20, 2, 20);
    a.addi(7, 7, 1); a.cmpwi(7, kBoltN); a.blt("fb_w"); a.li(7, 0); a.label("fb_w"); a.stw(7, kBoltHead, 2);
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(41)); a.fmr(21, 1); // cos
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(40)); a.fmr(22, 1); // sin
    a.lfd(0, kShipRad, 2); a.lfd(1, kShipX, 2); a.fmadd(1, 21, 0, 1); a.stfd(1, 0, 20);
    a.lfd(1, kShipY, 2); a.fmadd(1, 22, 0, 1); a.stfd(1, 8, 20);
    a.lfd(0, kBoltSpd, 2); a.fmul(1, 21, 0); a.stfd(1, 16, 20);
    a.fmul(1, 22, 0); a.stfd(1, 24, 20);
    a.li(9, 44); a.stw(9, 32, 20);
    a.lwz(9, kSfxCool, 2); a.cmpwi(9, 0); a.bgt("fb_ns");
    a.li(3, 1); a.callTVector(impOff(39)); a.li(9, 14); a.stw(9, kSfxCool, 2);
    a.label("fb_ns");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // spawn_rock(r3=xInt, r4=yInt, r5=size)
    a.label("spawn_rock");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.mr(21, 4); a.mr(22, 5);
    a.addi(23, 2, kRocks); a.li(24, 0);
    a.label("sr_find");
    a.lwz(9, 48, 23); a.cmpwi(9, 0); a.beq("sr_slot");
    a.addi(23, 23, 56); a.addi(24, 24, 1); a.cmpwi(24, kRockN); a.blt("sr_find");
    a.b("sr_done");
    a.label("sr_slot");
    i2dP(1, 20, 9); a.stfd(1, 0, 23);
    i2dP(1, 21, 9); a.stfd(1, 8, 23);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.li(9, 110); i2dP(3, 9, 10); a.fdiv(1, 1, 3); a.stfd(1, 16, 23);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.fdiv(1, 1, 3); a.stfd(1, 24, 23);
    a.lfd(0, kZero, 2); a.stfd(0, 32, 23);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.li(9, 3200); i2dP(3, 9, 10); a.fdiv(1, 1, 3); a.stfd(1, 40, 23);
    a.stw(22, 48, 23);
    a.bl("rng_byte"); a.stw(3, 52, 23);
    a.label("sr_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // spawn_wave()
    a.label("spawn_wave");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(19, 2, kRocks); a.li(20, 0); a.li(9, 0);
    a.label("sw_clr"); a.stw(9, 48, 19); a.addi(19, 19, 56); a.addi(20, 20, 1); a.cmpwi(20, kRockN); a.blt("sw_clr");
    // Place 5 dramatic starting rocks framing the ship
    a.li(3, 212); a.li(4, 62);  a.li(5, 3); a.bl("spawn_rock");
    a.li(3, 66);  a.li(4, 52);  a.li(5, 3); a.bl("spawn_rock");
    a.li(3, 72);  a.li(4, 146); a.li(5, 3); a.bl("spawn_rock");
    a.li(3, 228); a.li(4, 144); a.li(5, 2); a.bl("spawn_rock");
    a.li(3, 186); a.li(4, 92);  a.li(5, 2); a.bl("spawn_rock");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("reset_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.li(3, 0); a.stw(3, kScore, 2); a.stw(3, kPaused, 2); a.stw(3, kFireCool, 2); a.stw(3, kThrusting, 2);
    a.li(3, 1); a.stw(3, kWave, 2); a.li(3, 3); a.stw(3, kShips, 2);
    a.li(3, 144); i2dP(1, 3, 5); a.stfd(1, kShipX, 2);
    a.li(3, 96);  i2dP(1, 3, 5); a.stfd(1, kShipY, 2);
    a.lfd(0, kZero, 2); a.stfd(0, kShipVX, 2); a.stfd(0, kShipVY, 2); a.stfd(0, kShipAng, 2);
    a.addi(19, 2, kBolts); a.li(20, 0); a.li(9, 0);
    a.label("rg_bl"); a.stw(9, 32, 19); a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kBoltN); a.blt("rg_bl");
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("rg_sp"); a.stw(9, 36, 19); a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSpkN); a.blt("rg_sp");
    a.bl("spawn_wave");
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // step_game()
    a.label("step_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kFrameCnt, 2); a.addi(3, 3, 1); a.stw(3, kFrameCnt, 2);
    a.li(3, 0); a.stw(3, kThrusting, 2);
    a.lwz(3, kFireCool, 2); a.cmpwi(3, 0); a.ble("sg_fc"); a.addi(3, 3, -1); a.stw(3, kFireCool, 2); a.label("sg_fc");
    a.lwz(3, kSfxCool, 2);  a.cmpwi(3, 0); a.ble("sg_sc"); a.addi(3, 3, -1); a.stw(3, kSfxCool, 2);  a.label("sg_sc");

    // Smart Auto-Pilot AI: find nearest asteroid (fsqrt), turn toward it, thrust if far, fire!
    a.lwz(3, kAutoPilot, 2); a.cmpwi(3, 0); a.beq("sg_ship");
    a.lfd(20, kBigDist2, 2); // bestD2
    a.li(21, 0); // bestIdx (-1 = none)
    a.addi(21, 21, -1);
    a.lfd(22, kShipX, 2); a.lfd(23, kShipY, 2);
    a.addi(19, 2, kRocks); a.li(20, 0);
    a.label("ai_scan");
    a.lwz(9, 48, 19); a.cmpwi(9, 0); a.beq("ai_sn");
    a.lfd(1, 0, 19); a.fsub(1, 1, 22);
    a.lfd(2, 8, 19); a.fsub(2, 2, 23);
    a.fmul(3, 1, 1); a.fmadd(3, 2, 2, 3);
    a.fcmpu(0, 3, 20); a.bge("ai_sn");
    a.fmr(20, 3); a.mr(21, 20); a.fmr(24, 1); a.fmr(25, 2);
    a.label("ai_sn");
    a.addi(19, 19, 56); a.addi(20, 20, 1); a.cmpwi(20, kRockN); a.blt("ai_scan");
    a.cmpwi(21, 0); a.blt("sg_ship");
    // Real IEEE-754 fsqrt normalization for crisp vector aiming!
    fsqrt(26, 20);
    a.lfd(0, kOne, 2); a.fcmpu(0, 26, 0); a.bge("ai_dn"); a.fmr(26, 0); a.label("ai_dn");
    a.fdiv(24, 24, 26); a.fdiv(25, 25, 26); // unit dir to target
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(41)); a.fmr(27, 1); // cos(ang)
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(40)); a.fmr(28, 1); // sin(ang)
    // cross = cos*ty - sin*tx (sign tells left/right turn!)
    a.fmul(1, 27, 25); a.fmsub(1, 28, 24, 1);
    a.lfd(2, kShipAng, 2); a.lfd(0, kAiTurn, 2);
    a.lfd(3, kZero, 2); a.fcmpu(0, 1, 3); a.blt("ai_tl");
    a.fadd(2, 2, 0); a.b("ai_ta");
    a.label("ai_tl"); a.fsub(2, 2, 0);
    a.label("ai_ta"); a.stfd(2, kShipAng, 2);
    // dot = cos*tx + sin*ty; fire if facing target!
    a.fmul(1, 27, 24); a.fmadd(1, 28, 25, 1);
    a.lfd(0, kAiAimEps, 2); a.fcmpu(0, 1, 0); a.blt("ai_nof");
    a.lwz(9, kFireCool, 2); a.cmpwi(9, 0); a.bgt("ai_nof");
    a.bl("fire_bolt"); a.li(9, 7); a.stw(9, kFireCool, 2);
    a.label("ai_nof");
    a.lfd(0, kSafeDist2, 2); a.fcmpu(0, 20, 0); a.ble("sg_ship");
    a.bl("apply_thrust");

    // Ship physics integration + drag + wrap
    a.label("sg_ship");
    a.lfd(0, kDrag, 2);
    a.lfd(3, kShipVX, 2); a.fmul(3, 3, 0); a.stfd(3, kShipVX, 2);
    a.lfd(4, kShipVY, 2); a.fmul(4, 4, 0); a.stfd(4, kShipVY, 2);
    a.lfd(1, kShipX, 2); a.fadd(1, 1, 3);
    a.lfd(2, kShipY, 2); a.fadd(2, 2, 4);
    a.bl("wrap_xy");
    a.stfd(1, kShipX, 2); a.stfd(2, kShipY, 2);

    // Move asteroids & count alive
    a.li(21, 0); a.addi(19, 2, kRocks); a.li(20, 0);
    a.label("rm_lp");
    a.lwz(9, 48, 19); a.cmpwi(9, 0); a.beq("rm_nx");
    a.addi(21, 21, 1);
    a.lfd(1, 0, 19); a.lfd(3, 16, 19); a.fadd(1, 1, 3);
    a.lfd(2, 8, 19); a.lfd(4, 24, 19); a.fadd(2, 2, 4);
    a.bl("wrap_xy");
    a.stfd(1, 0, 19); a.stfd(2, 8, 19);
    a.lfd(1, 32, 19); a.lfd(2, 40, 19); a.fadd(1, 1, 2); a.stfd(1, 32, 19);
    a.label("rm_nx");
    a.addi(19, 19, 56); a.addi(20, 20, 1); a.cmpwi(20, kRockN); a.blt("rm_lp");
    a.stw(21, kRockAlive, 2);
    a.cmpwi(21, 0); a.bgt("sg_bolts");
    a.lwz(9, kWave, 2); a.addi(9, 9, 1); a.stw(9, kWave, 2);
    a.bl("spawn_wave");

    // Move plasma bolts & test collision against asteroids
    a.label("sg_bolts");
    a.addi(22, 2, kBolts); a.li(23, 0);
    a.label("bm_lp");
    a.lwz(9, 32, 22); a.cmpwi(9, 0); a.ble("bm_nx");
    a.addi(9, 9, -1); a.stw(9, 32, 22);
    a.lfd(1, 0, 22); a.lfd(3, 16, 22); a.fadd(1, 1, 3);
    a.lfd(2, 8, 22); a.lfd(4, 24, 22); a.fadd(2, 2, 4);
    a.bl("wrap_xy");
    a.stfd(1, 0, 22); a.stfd(2, 8, 22);
    // Test bolt (f1, f2) vs every alive rock
    a.addi(19, 2, kRocks); a.li(20, 0);
    a.label("bc_lp");
    a.lwz(24, 48, 19); a.cmpwi(24, 0); a.beq("bc_nx");
    a.lfd(3, 0, 19); a.fsub(3, 1, 3);
    a.lfd(4, 8, 19); a.fsub(4, 2, 4);
    a.fmul(5, 3, 3); a.fmadd(5, 4, 4, 5);
    a.lfd(6, kRad1, 2);
    a.cmpwi(24, 2); a.bne("bc_r3"); a.lfd(6, kRad2, 2); a.b("bc_rr");
    a.label("bc_r3"); a.cmpwi(24, 3); a.bne("bc_rr"); a.lfd(6, kRad3, 2);
    a.label("bc_rr");
    a.fmul(6, 6, 6); a.fcmpu(0, 5, 6); a.bgt("bc_nx");
    // HIT! Kill bolt, destroy rock, award score, spawn neon sparks, split into 2 smaller rocks!
    a.li(9, 0); a.stw(9, 32, 22); a.stw(9, 48, 19);
    a.lwz(25, kScore, 2);
    a.cmpwi(24, 3); a.bne("hc_m"); a.addi(25, 25, 20); a.b("hc_sc");
    a.label("hc_m"); a.cmpwi(24, 2); a.bne("hc_s"); a.addi(25, 25, 50); a.b("hc_sc");
    a.label("hc_s"); a.addi(25, 25, 100);
    a.label("hc_sc"); a.stw(25, kScore, 2);
    a.lfd(7, 0, 19); d2i(3, 7); a.lfd(7, 8, 19); d2i(4, 7);
    a.slwi(26, 24, 2); a.addi(27, 2, kRockCol); a.lwzx(5, 27, 26); a.li(6, 12);
    a.mr(28, 3); a.mr(29, 4); a.bl("spawn_sparks");
    a.cmpwi(24, 1); a.ble("bm_nx");
    a.addi(24, 24, -1);
    a.mr(3, 28); a.mr(4, 29); a.mr(5, 24); a.bl("spawn_rock");
    a.mr(3, 28); a.mr(4, 29); a.mr(5, 24); a.bl("spawn_rock");
    a.b("bm_nx");
    a.label("bc_nx");
    a.addi(19, 19, 56); a.addi(20, 20, 1); a.cmpwi(20, kRockN); a.blt("bc_lp");
    a.label("bm_nx");
    a.addi(22, 22, 40); a.addi(23, 23, 1); a.cmpwi(23, kBoltN); a.blt("bm_lp");

    // Update 48 neon sparks
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("sp_lp");
    a.lwz(9, 36, 19); a.cmpwi(9, 0); a.ble("sp_nx");
    a.addi(9, 9, -1); a.stw(9, 36, 19);
    a.lfd(0, kSpkDrag, 2);
    a.lfd(1, 0, 19); a.lfd(2, 16, 19); a.fmul(2, 2, 0); a.fadd(1, 1, 2); a.stfd(1, 0, 19); a.stfd(2, 16, 19);
    a.lfd(3, 8, 19); a.lfd(4, 24, 19); a.fmul(4, 4, 0); a.fadd(3, 3, 4); a.stfd(3, 8, 19); a.stfd(4, 24, 19);
    a.label("sp_nx");
    a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSpkN); a.blt("sp_lp");

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_line(r3=x0, r4=y0, r5=x1, r6=y1, r7=rgb) — Bresenham directly into 32-bit GWorld
    // Preserves r19..r25! Uses r8..r12, r26..r31.
    a.label("draw_line");
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);
    a.subf(26, 3, 5); a.li(28, 1); a.cmpwi(26, 0); a.bge("dl_dxp"); a.neg(26, 26); a.li(28, -1); a.label("dl_dxp");
    a.subf(27, 4, 6); a.li(29, 1); a.cmpwi(27, 0); a.bge("dl_dyp"); a.neg(27, 27); a.li(29, -1); a.label("dl_dyp");
    a.subf(30, 27, 26); // err = dx - dy
    a.li(31, 0);
    a.label("dl_lp");
    a.cmpwi(3, 0); a.blt("dl_sk"); a.cmpwi(3, kW); a.bge("dl_sk");
    a.cmpwi(4, 0); a.blt("dl_sk"); a.cmpwi(4, kH); a.bge("dl_sk");
    mullw(8, 4, 15); a.add(8, 14, 8); a.slwi(9, 3, 2); stwx(7, 8, 9);
    a.label("dl_sk");
    a.cmpw(3, 5); a.bne("dl_go"); a.cmpw(4, 6); a.beq("dl_end");
    a.label("dl_go");
    a.addi(31, 31, 1); a.cmpwi(31, 160); a.bgt("dl_end");
    a.slwi(10, 30, 1); // e2 = 2 * err
    a.neg(11, 27); a.cmpw(10, 11); a.ble("dl_ny"); a.subf(30, 27, 30); a.add(3, 3, 28);
    a.label("dl_ny");
    a.cmpw(10, 26); a.bge("dl_lp"); a.add(30, 30, 26); a.add(4, 4, 29);
    a.b("dl_lp");
    a.label("dl_end");
    a.blr();

    // render_and_hud()
    a.label("render_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);

    // 1. 50% phosphor fade of previous frame (deep space vector trails!)
    a.lis(19, 0x007F); a.ori(19, 19, 0x7F7F);
    a.li(16, 0);
    a.label("pf_y");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.li(22, 0);
    a.label("pf_x");
    a.slwi(23, 22, 2); a.lwzx(18, 17, 23); a.srwi(18, 18, 1);
    a.emit((31u << 26) | (18u << 21) | (18u << 16) | (19u << 11) | (28u << 1)); // and r18, r18, r19
    stwx(18, 17, 23);
    a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("pf_x");
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("pf_y");

    // 2. Crisp starfield dots
    a.addi(19, 2, kStars); a.li(20, 0); a.lis(21, 0x0070); a.ori(21, 21, 0x90C8);
    a.label("st_lp");
    a.lhz(3, 0, 19); a.lhz(4, 2, 19);
    mullw(17, 4, 15); a.add(17, 14, 17); a.slwi(23, 3, 2); stwx(21, 17, 23);
    a.addi(19, 19, 4); a.addi(20, 20, 1); a.cmpwi(20, 36); a.blt("st_lp");

    // 3. Draw spinning jagged vector asteroids (8 vertices each!)
    a.addi(19, 2, kRocks); a.li(20, 0);
    a.label("ar_lp");
    a.lwz(21, 48, 19); a.cmpwi(21, 0); a.beq("ar_nx");
    a.lfd(20, 0, 19); a.lfd(21, 8, 19); // cx, cy
    a.lfd(22, 32, 19); // base angle
    a.lfd(23, kRad1, 2);
    a.cmpwi(21, 2); a.bne("ar_r3"); a.lfd(23, kRad2, 2); a.b("ar_rr");
    a.label("ar_r3"); a.cmpwi(21, 3); a.bne("ar_rr"); a.lfd(23, kRad3, 2);
    a.label("ar_rr");
    a.slwi(24, 21, 2); a.addi(25, 2, kRockCol); a.lwzx(22, 25, 24); // color in r22
    a.lwz(23, 52, 19); // seed in r23
    a.li(24, 0); // vertex index 0..8
    a.label("av_lp");
    a.andi_(25, 24, 7);
    // Compute jagged radius = baseR * (0.76 + ((seed + v*37) & 7) * 0.075)
    a.mulli(3, 25, 37); a.add(3, 3, 23); a.andi_(3, 3, 7);
    i2dP(1, 3, 4); a.lfd(0, kJitterScale, 2); a.fmul(1, 1, 0);
    a.lfd(0, kOne, 2); a.fadd(1, 1, 0); a.fmul(24, 23, 1); // Wait: keep baseR ~0.8..1.3
    i2dP(2, 25, 4); a.lfd(0, kTwoPiOver8, 2); a.fmadd(25, 2, 0, 22);
    a.fmr(1, 25); a.callTVector(impOff(41)); a.fmadd(1, 24, 1, 20); d2i(5, 1);
    a.fmr(1, 25); a.callTVector(impOff(40)); a.fmadd(1, 24, 1, 21); d2i(6, 1);
    a.cmpwi(24, 0); a.beq("av_first");
    a.lha(3, kMousePt, 2); a.lha(4, static_cast<int16_t>(kMousePt + 2), 2);
    a.mr(7, 22); a.bl("draw_line");
    a.label("av_first");
    a.sth(5, kMousePt, 2); a.sth(6, static_cast<int16_t>(kMousePt + 2), 2);
    a.addi(24, 24, 1); a.cmpwi(24, 8); a.ble("av_lp");
    a.label("ar_nx");
    a.addi(19, 19, 56); a.addi(20, 20, 1); a.cmpwi(20, kRockN); a.blt("ar_lp");

    // 4. Draw player ship (glowing cyan vector triangle + orange exhaust flame!)
    a.lfd(20, kShipX, 2); a.lfd(21, kShipY, 2); a.lfd(22, kShipAng, 2); a.lfd(23, kShipRad, 2);
    a.fmr(1, 22); a.callTVector(impOff(41)); a.fmadd(1, 23, 1, 20); d2i(23, 1); // noseX
    a.fmr(1, 22); a.callTVector(impOff(40)); a.fmadd(1, 23, 1, 21); d2i(24, 1); // noseY
    a.lfd(0, kShipBackAng, 2); a.fadd(1, 22, 0); a.fmr(25, 1);
    a.callTVector(impOff(41)); a.fmadd(1, 23, 1, 20); d2i(25, 1); // leftX (note r25 vs f25 separate!)
    a.fmr(1, 25); a.callTVector(impOff(40)); a.fmadd(1, 23, 1, 21); d2i(19, 1); // leftY
    a.lfd(0, kShipBackAng, 2); a.fsub(1, 22, 0); a.fmr(25, 1);
    a.callTVector(impOff(41)); a.fmadd(1, 23, 1, 20); d2i(20, 1); // rightX
    a.fmr(1, 25); a.callTVector(impOff(40)); a.fmadd(1, 23, 1, 21); d2i(21, 1); // rightY
    // Save right/left/nose? Draw right now in bright cyan!
    a.lis(7, 0x0040); a.ori(7, 7, 0xF8FF);
    a.mr(3, 23); a.mr(4, 24); a.mr(5, 25); a.mr(6, 19); a.bl("draw_line");
    a.mr(3, 23); a.mr(4, 24); a.mr(5, 20); a.mr(6, 21); a.bl("draw_line");
    a.lis(7, 0x0018); a.ori(7, 7, 0x98D8);
    a.mr(3, 25); a.mr(4, 19); a.mr(5, 20); a.mr(6, 21); a.bl("draw_line");
    // Flickering orange/gold exhaust flame when thrusting!
    a.lwz(9, kThrusting, 2); a.cmpwi(9, 0); a.beq("no_flm");
    a.lfd(23, kFlameLen, 2);
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(41)); a.fneg(1, 1); a.fmadd(1, 23, 1, 20); d2i(5, 1);
    a.lfd(1, kShipAng, 2); a.callTVector(impOff(40)); a.fneg(1, 1); a.fmadd(1, 23, 1, 21); d2i(6, 1);
    a.add(3, 25, 20); a.srwi(3, 3, 1); a.add(4, 19, 21); a.srwi(4, 4, 1);
    a.lis(7, 0x00FF); a.ori(7, 7, 0xB820); a.bl("draw_line");
    a.label("no_flm");

    // 5. Draw glowing plasma laser bolts
    a.addi(19, 2, kBolts); a.li(20, 0); a.lis(7, 0x0090); a.ori(7, 7, 0xFFFF);
    a.label("db_lp");
    a.lwz(9, 32, 19); a.cmpwi(9, 0); a.ble("db_nx");
    a.lfd(1, 0, 19); d2i(3, 1); a.lfd(2, 8, 19); d2i(4, 2);
    a.lfd(3, 16, 19); a.fsub(1, 1, 3); d2i(5, 1);
    a.lfd(4, 24, 19); a.fsub(2, 2, 4); d2i(6, 2);
    a.bl("draw_line");
    a.label("db_nx");
    a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kBoltN); a.blt("db_lp");

    // 6. Draw exploding neon sparks (2x2 glowing pixels)
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("ds_lp");
    a.lwz(9, 36, 19); a.cmpwi(9, 0); a.ble("ds_nx");
    a.lfd(1, 0, 19); d2i(3, 1); a.lfd(1, 8, 19); d2i(4, 1);
    a.cmpwi(3, 1); a.blt("ds_nx"); a.cmpwi(3, static_cast<int16_t>(kW - 3)); a.bgt("ds_nx");
    a.cmpwi(4, 1); a.blt("ds_nx"); a.cmpwi(4, static_cast<int16_t>(kH - 3)); a.bgt("ds_nx");
    a.lwz(21, 32, 19);
    mullw(17, 4, 15); a.add(17, 14, 17); a.slwi(23, 3, 2); stwx(21, 17, 23);
    a.addi(23, 23, 4); stwx(21, 17, 23);
    a.add(17, 17, 15); stwx(21, 17, 23);
    a.addi(23, 23, -4); stwx(21, 17, 23);
    a.label("ds_nx");
    a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSpkN); a.blt("ds_lp");

    // 7. Blit GWorld 2x to window via CopyBits
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Measure MIPS & draw bottom HUD bar
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("as_us"); a.li(3, 1); a.label("as_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1000, 0x1400, 0x2400);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kScore, 2); a.lwz(6, kWave, 2); a.lwz(7, kShips, 2);
    a.lwz(8, kAutoPilot, 2); a.cmpwi(8, 0); a.bne("as_aon");
    a.addi(8, 2, kStrOffC); a.b("as_ago");
    a.label("as_aon"); a.addi(8, 2, kStrOnC);
    a.label("as_ago");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("ash_ok"); a.li(3, 76); a.label("ash_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("ash_cp"); a.cmpw(4, 3); a.bge("ash_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("ash_cp");
    a.label("ash_dr");
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x6000, 0xF000, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRGB(0x1000, 0x1400, 0x2600);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    for (int i = 0; i < 4; ++i) {
        setRGB(0x2000, 0x3400, 0x4E00); paintRect(kBL[i], 5, kBR[i], 24);
        setRGB(0x5000, 0xF000, 0xFF00);
        a.li(3, static_cast<int16_t>(kBL[i] + 10)); a.li(4, 18); a.callTVector(impOff(18));
        a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        setRGB(0x4000, 0x7800, 0xA800);
        frameRect(kBL[i], 5, kBR[i], 24);
    }
    setRGB(0x3000, 0xA800, 0xE800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Space Rocks Vector Arcade (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Classic Reversi AI (PPC)
// 8x8 emerald baize board with beveled mahogany border, 3D shaded glossy
// obsidian-black & ivory-white discs with drop shadows & specular highlights,
// glowing legal-move dots, gold last-move ring, corner-weighted positional AI,
// AI vs AI demo (A, ON by default), Human vs AI (H), Undo (U), New Game (N).
// =============================================================================
bool buildReversiPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"TEInit",          kPEFTVectorSymbol}, // 4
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
        {"SysBeep",         kPEFTVectorSymbol}, // 39
        {"qd",              kPEFDataSymbol},    // 40
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW    = 288;
    constexpr int16_t kH    = 192;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;
    constexpr int16_t kBX0  = 24;
    constexpr int16_t kBY0  = 16;
    constexpr int16_t kCell = 20;

    // ---- RTOC Data Layout ----
    constexpr int16_t kBiasPos      = 176;
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;

    constexpr int16_t kTurn         = 224; // 1=Black, 2=White
    constexpr int16_t kAiDemo       = 228; // 1=AI vs AI, 0=Human(B) vs AI(W)
    constexpr int16_t kGameOver     = 232;
    constexpr int16_t kBlackCnt     = 236;
    constexpr int16_t kWhiteCnt     = 240;
    constexpr int16_t kMoves        = 244;
    constexpr int16_t kLastIdx      = 248; // -1 or 0..63
    constexpr int16_t kUndoTop      = 252;
    constexpr int16_t kAiDelay      = 256;
    constexpr int16_t kBestScore    = 260;
    constexpr int16_t kBestX        = 264;
    constexpr int16_t kBestY        = 268;
    constexpr int16_t kWinPtr       = 272;
    constexpr int16_t kGwPtr        = 276;
    constexpr int16_t kGwRowBytes   = 280;
    constexpr int16_t kGwBase       = 284;
    constexpr int16_t kOutWin       = 288;
    constexpr int16_t kEvt          = 292; // 16B
    constexpr int16_t kRect         = 308; // 8B
    constexpr int16_t kSrcRect      = 316; // 8B
    constexpr int16_t kRGB          = 324; // 6B
    constexpr int16_t kMousePt      = 332; // 4B
    constexpr int16_t kCStr         = 336; // 80B
    constexpr int16_t kPStr         = 416; // 84B

    constexpr int16_t kStrTitle     = 504;
    constexpr int16_t kStrApple     = 536;
    constexpr int16_t kStrAppleIt   = 544;
    constexpr int16_t kStrFile      = 576;
    constexpr int16_t kStrFileIt    = 584;
    constexpr int16_t kStrGame      = 600;
    constexpr int16_t kStrGameIt    = 608; // 56B
    constexpr int16_t kStrHudFmt    = 664; // 64B
    constexpr int16_t kBtnStr       = 728; // 4 x 12B = 48B
    constexpr int16_t kStrBlackC    = 776;
    constexpr int16_t kStrWhiteC    = 784;
    constexpr int16_t kStrDoneC     = 792;
    constexpr int16_t kStrAiC       = 800;
    constexpr int16_t kStrHumC      = 812;
    constexpr int16_t kStrFmtUC     = 820;
    constexpr int16_t kStrBlackP    = 824;
    constexpr int16_t kStrWhiteP    = 836;
    constexpr int16_t kStrTurnP     = 848;
    constexpr int16_t kStrMovesP    = 860;
    constexpr int16_t kStrModeP     = 872;
    constexpr int16_t kDirs         = 888; // 8 x 2 bytes (dx, dy signed int8) = 16B
    constexpr int16_t kWeights      = 904; // 64 signed int8 -> 968
    constexpr int16_t kBoard        = 968; // 64B -> 1032
    constexpr int16_t kUndoBoards   = 1032; // 64 x 64 = 4096B -> 5128
    constexpr int16_t kUndoTurn     = 5128; // 64 x 4 = 256B -> 5384
    constexpr int16_t kUndoLast     = 5384; // 64 x 4 = 256B -> 5640
    constexpr int16_t kDataSize     = 5664;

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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kInsnPerFrame, 240000.0);
    putBE32(kAiDemo,      1u);
    putBE32(kLastIdx,     0xFFFFFFFFu);

    putPStr(kStrTitle,   "Classic Reversi AI (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Reversi AI (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrGame,    "Game");
    putPStr(kStrGameIt,  "AI vs AI/A;Human vs AI/H;Undo/U;New Game/N");
    putCStr(kStrHudFmt,  "B:%u W:%u Turn:%s Moves:%u %s %.0f MIPS");
    static const char* const kBtns[4] = {"AI Demo", "Human", "Undo", "New"};
    for (int i = 0; i < 4; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    putCStr(kStrBlackC, "BLACK");
    putCStr(kStrWhiteC, "WHITE");
    putCStr(kStrDoneC,  "DONE!");
    putCStr(kStrAiC,    "AI-vs-AI");
    putCStr(kStrHumC,   "Human");
    putCStr(kStrFmtUC,  "%u");
    putPStr(kStrBlackP, "BLACK");
    putPStr(kStrWhiteP, "WHITE");
    putPStr(kStrTurnP,  "TURN");
    putPStr(kStrMovesP, "MOVES");
    putPStr(kStrModeP,  "MODE");

    static const int8_t kD[8][2] = {{-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1}};
    std::memcpy(data.data() + kDirs, &kD[0][0], 16);
    static const int8_t kWts[8][8] = {
        {100,-20, 10,  5,  5, 10,-20,100},
        {-20,-40, -2, -2, -2, -2,-40,-20},
        { 10, -2,  6,  2,  2,  6, -2, 10},
        {  5, -2,  2,  1,  1,  2, -2,  5},
        {  5, -2,  2,  1,  1,  2, -2,  5},
        { 10, -2,  6,  2,  2,  6, -2, 10},
        {-20,-40, -2, -2, -2, -2,-40,-20},
        {100,-20, 10,  5,  5, 10,-20,100},
    };
    std::memcpy(data.data() + kWeights, &kWts[0][0], 64);

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto extsb = [&](uint32_t ra, uint32_t s) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (954u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto mullw = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (235u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dP  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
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
    a.lwz(3, impOff(40), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrGame,  kStrGameIt);
    a.callTVector(impOff(8));

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kW); a.li(7, kH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.bl("new_game");

    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kGameOver, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.lwz(3, kAiDemo, 2); a.cmpwi(3, 0); a.bne("ev_ai");
    a.lwz(3, kTurn, 2); a.cmpwi(3, 2); a.bne("ev_loop"); // Human=Black, AI=White
    a.label("ev_ai");
    a.lwz(3, kAiDelay, 2); a.addi(3, 3, 1); a.stw(3, kAiDelay, 2);
    a.cmpwi(3, 2); a.blt("ev_loop");
    a.li(3, 0); a.stw(3, kAiDelay, 2);
    a.bl("ai_step");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(5, 2, kRect); a.li(6, 0); a.stw(6, kRect, 2);
    a.li(6, 1024); a.sth(6, static_cast<int16_t>(kRect + 4), 2); a.sth(6, static_cast<int16_t>(kRect + 6), 2);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.b("do_quit");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(14, 3); a.srwi(15, 14, 16); a.andi_(16, 14, 0xFFFF);
    a.li(3, 0); a.callTVector(impOff(11));
    a.cmpwi(15, 2); a.bne("hm_notf");
    a.cmpwi(16, 1); a.beq("do_quit");
    a.label("hm_notf");
    a.cmpwi(15, 3); a.bne("hm_done");
    a.cmpwi(16, 1); a.beq("hm_ai");
    a.cmpwi(16, 2); a.beq("hm_hum");
    a.cmpwi(16, 3); a.beq("hm_undo");
    a.cmpwi(16, 4); a.beq("hm_new");
    a.b("hm_done");
    a.label("hm_ai");   a.li(3, 1); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); a.b("hm_done");
    a.label("hm_hum");  a.li(3, 0); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); a.b("hm_done");
    a.label("hm_undo"); a.bl("do_undo");  a.b("hm_done");
    a.label("hm_new");  a.bl("new_game"); a.b("hm_done");
    a.label("hm_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.b("do_quit");

    static const int16_t kBL[4] = {8, 84, 152, 212};
    static const int16_t kBR[4] = {78, 146, 206, 266};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.stw(3, kMousePt, 2);
    a.addi(3, 2, kMousePt); a.callTVector(impOff(28));
    a.lhz(14, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(15, kMousePt, 2);
    a.cmpwi(15, 4); a.blt("ev_loop"); a.cmpwi(15, 28); a.bgt("md_board");
    for (int i = 0; i < 4; ++i) {
        std::string nxt = "rvbn" + std::to_string(i);
        a.cmpwi(14, kBL[i]); a.blt(nxt); a.cmpwi(14, kBR[i]); a.bgt(nxt);
        if (i == 0) { a.li(3, 1); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); }
        else if (i == 1) { a.li(3, 0); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); }
        else if (i == 2) a.bl("do_undo");
        else a.bl("new_game");
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    // Board click in 2x coordinates -> cell (cx, cy)
    a.label("md_board");
    a.lwz(3, kGameOver, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.addi(14, 14, static_cast<int16_t>(-kCanX)); a.srwi(14, 14, 1); a.addi(14, 14, static_cast<int16_t>(-kBX0));
    a.addi(15, 15, static_cast<int16_t>(-kCanY)); a.srwi(15, 15, 1); a.addi(15, 15, static_cast<int16_t>(-kBY0));
    a.cmpwi(14, 0); a.blt("ev_loop"); a.cmpwi(15, 0); a.blt("ev_loop");
    a.li(16, kCell); a.divw(14, 14, 16); a.divw(15, 15, 16);
    a.cmpwi(14, 8); a.bge("ev_loop"); a.cmpwi(15, 8); a.bge("ev_loop");
    a.mr(3, 14); a.mr(4, 15); a.lwz(5, kTurn, 2); a.li(6, 0); a.bl("eval_or_apply");
    a.cmpwi(3, 0); a.ble("ev_loop");
    a.li(3, 0); a.stw(3, kAiDemo, 2);
    a.bl("push_undo");
    a.mr(3, 14); a.mr(4, 15); a.lwz(5, kTurn, 2); a.li(6, 1); a.bl("eval_or_apply");
    a.mr(3, 15); a.slwi(3, 3, 3); a.add(3, 3, 14); a.stw(3, kLastIdx, 2);
    a.lwz(3, kMoves, 2); a.addi(3, 3, 1); a.stw(3, kMoves, 2);
    a.li(3, 1); a.callTVector(impOff(39));
    a.bl("advance_turn");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 'a'); a.beq("kd_ai");   a.cmpwi(14, 'A'); a.beq("kd_ai");
    a.cmpwi(14, 'h'); a.beq("kd_hum");  a.cmpwi(14, 'H'); a.beq("kd_hum");
    a.cmpwi(14, 'u'); a.beq("kd_undo"); a.cmpwi(14, 'U'); a.beq("kd_undo");
    a.cmpwi(14, 'n'); a.beq("kd_new");  a.cmpwi(14, 'N'); a.beq("kd_new");
    a.cmpwi(14, ' '); a.beq("kd_step");
    a.b("ev_loop");
    a.label("kd_ai");   a.li(3, 1); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); a.b("ev_loop");
    a.label("kd_hum");  a.li(3, 0); a.stw(3, kAiDemo, 2); a.bl("draw_ui"); a.b("ev_loop");
    a.label("kd_undo"); a.bl("do_undo");  a.b("ev_loop");
    a.label("kd_new");  a.bl("new_game"); a.b("ev_loop");
    a.label("kd_step"); a.bl("ai_step"); a.bl("render_and_hud"); a.b("ev_loop");

    // new_game()
    a.label("new_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kBoard); a.li(4, 0); a.li(5, 0);
    a.label("ng_c"); a.stbx(5, 3, 4); a.addi(4, 4, 1); a.cmpwi(4, 64); a.blt("ng_c");
    a.li(5, 2); a.stb(5, static_cast<int16_t>(kBoard + 27), 2); a.stb(5, static_cast<int16_t>(kBoard + 36), 2);
    a.li(5, 1); a.stb(5, static_cast<int16_t>(kBoard + 28), 2); a.stb(5, static_cast<int16_t>(kBoard + 35), 2);
    a.li(3, 1); a.stw(3, kTurn, 2);
    a.li(3, 0); a.stw(3, kGameOver, 2); a.stw(3, kMoves, 2); a.stw(3, kUndoTop, 2); a.stw(3, kAiDelay, 2);
    a.li(3, -1); a.stw(3, kLastIdx, 2);
    a.bl("count_discs");
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // push_undo()
    a.label("push_undo");
    a.lwz(19, kUndoTop, 2); a.cmpwi(19, 64); a.bge("pu_end");
    a.mulli(20, 19, 64); a.addi(20, 20, kUndoBoards); a.add(20, 2, 20);
    a.addi(21, 2, kBoard); a.li(22, 0);
    a.label("pu_cp"); lbzx(23, 21, 22); a.stbx(23, 20, 22); a.addi(22, 22, 1); a.cmpwi(22, 64); a.blt("pu_cp");
    a.slwi(20, 19, 2);
    a.lwz(23, kTurn, 2);    a.addi(21, 2, kUndoTurn); stwx(23, 21, 20);
    a.lwz(23, kLastIdx, 2); a.addi(21, 2, kUndoLast); stwx(23, 21, 20);
    a.addi(19, 19, 1); a.stw(19, kUndoTop, 2);
    a.label("pu_end");
    a.blr();

    // do_undo()
    a.label("do_undo");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(19, kUndoTop, 2); a.cmpwi(19, 0); a.ble("du_end");
    a.addi(19, 19, -1); a.stw(19, kUndoTop, 2);
    a.mulli(20, 19, 64); a.addi(20, 20, kUndoBoards); a.add(20, 2, 20);
    a.addi(21, 2, kBoard); a.li(22, 0);
    a.label("du_cp"); lbzx(23, 20, 22); a.stbx(23, 21, 22); a.addi(22, 22, 1); a.cmpwi(22, 64); a.blt("du_cp");
    a.slwi(20, 19, 2);
    a.addi(21, 2, kUndoTurn); a.lwzx(23, 21, 20); a.stw(23, kTurn, 2);
    a.addi(21, 2, kUndoLast); a.lwzx(23, 21, 20); a.stw(23, kLastIdx, 2);
    a.lwz(23, kMoves, 2); a.cmpwi(23, 0); a.ble("du_nm"); a.addi(23, 23, -1); a.stw(23, kMoves, 2); a.label("du_nm");
    a.li(23, 0); a.stw(23, kGameOver, 2);
    a.bl("count_discs");
    a.bl("render_and_hud");
    a.label("du_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // count_discs()
    a.label("count_discs");
    a.addi(7, 2, kBoard); a.li(8, 0); a.li(9, 0); a.li(10, 0);
    a.label("cd_lp"); lbzx(11, 7, 10);
    a.cmpwi(11, 1); a.bne("cd_w"); a.addi(8, 8, 1); a.b("cd_n");
    a.label("cd_w"); a.cmpwi(11, 2); a.bne("cd_n"); a.addi(9, 9, 1);
    a.label("cd_n"); a.addi(10, 10, 1); a.cmpwi(10, 64); a.blt("cd_lp");
    a.stw(8, kBlackCnt, 2); a.stw(9, kWhiteCnt, 2);
    a.blr();

    // eval_or_apply(r3=x, r4=y, r5=player, r6=doApply) -> r3=totalFlips
    // Preserves r14, r15, r19..r25! Uses r7..r12, r26..r31.
    a.label("eval_or_apply");
    a.mulli(7, 4, 8); a.add(7, 7, 3);
    a.addi(8, 2, kBoard); lbzx(9, 8, 7);
    a.cmpwi(9, 0); a.beq("ea_ok"); a.li(3, 0); a.blr();
    a.label("ea_ok");
    a.li(26, 3); a.subf(26, 5, 26); // opp = 3 - player
    a.li(27, 0); // totalFlips
    a.li(28, 0); // dirIdx 0..7
    a.label("ea_dir");
    a.slwi(9, 28, 1); a.addi(10, 2, kDirs);
    lbzx(29, 10, 9); extsb(29, 29); // dx
    a.addi(9, 9, 1); lbzx(30, 10, 9); extsb(30, 30); // dy
    a.add(11, 3, 29); a.add(12, 4, 30); // cx, cy
    a.li(31, 0); // steps
    a.label("ea_walk");
    a.cmpwi(11, 0); a.blt("ea_nd"); a.cmpwi(11, 8); a.bge("ea_nd");
    a.cmpwi(12, 0); a.blt("ea_nd"); a.cmpwi(12, 8); a.bge("ea_nd");
    a.mulli(9, 12, 8); a.add(9, 9, 11); lbzx(10, 8, 9);
    a.cmpw(10, 26); a.bne("ea_hit");
    a.addi(31, 31, 1); a.add(11, 11, 29); a.add(12, 12, 30); a.b("ea_walk");
    a.label("ea_hit");
    a.cmpw(10, 5); a.bne("ea_nd"); a.cmpwi(31, 0); a.ble("ea_nd");
    a.add(27, 27, 31);
    a.cmpwi(6, 0); a.beq("ea_nd");
    // Flip along ray from (x+dx, y+dy) for r31 steps
    a.add(11, 3, 29); a.add(12, 4, 30);
    a.label("ea_fl");
    a.mulli(9, 12, 8); a.add(9, 9, 11); a.stbx(5, 8, 9);
    a.add(11, 11, 29); a.add(12, 12, 30);
    a.addi(31, 31, -1); a.cmpwi(31, 0); a.bgt("ea_fl");
    a.label("ea_nd");
    a.addi(28, 28, 1); a.cmpwi(28, 8); a.blt("ea_dir");
    a.cmpwi(6, 0); a.beq("ea_ret"); a.cmpwi(27, 0); a.ble("ea_ret");
    a.stbx(5, 8, 7);
    a.label("ea_ret");
    a.mr(3, 27);
    a.blr();

    // has_any_move(r3=player) -> r3=1/0
    a.label("has_any_move");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.li(21, 0);
    a.label("hm_y"); a.li(22, 0);
    a.label("hm_x");
    a.mr(3, 22); a.mr(4, 21); a.mr(5, 20); a.li(6, 0); a.bl("eval_or_apply");
    a.cmpwi(3, 0); a.bgt("hm_yes");
    a.addi(22, 22, 1); a.cmpwi(22, 8); a.blt("hm_x");
    a.addi(21, 21, 1); a.cmpwi(21, 8); a.blt("hm_y");
    a.li(3, 0); a.b("hm_out");
    a.label("hm_yes"); a.li(3, 1);
    a.label("hm_out");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // advance_turn()
    a.label("advance_turn");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.bl("count_discs");
    a.lwz(3, kTurn, 2); a.li(4, 3); a.subf(19, 3, 4); // opp
    a.mr(3, 19); a.bl("has_any_move");
    a.cmpwi(3, 0); a.beq("at_chk");
    a.stw(19, kTurn, 2); a.b("at_end");
    a.label("at_chk");
    a.lwz(3, kTurn, 2); a.bl("has_any_move");
    a.cmpwi(3, 0); a.bne("at_end");
    a.li(3, 1); a.stw(3, kGameOver, 2);
    a.label("at_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // ai_step(): pick highest (kWeights[y*8+x] + flips*3) legal move!
    a.label("ai_step");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kGameOver, 2); a.cmpwi(3, 0); a.bne("ai_end");
    a.lis(3, static_cast<uint16_t>(0x8000u)); a.stw(3, kBestScore, 2);
    a.li(3, -1); a.stw(3, kBestX, 2); a.stw(3, kBestY, 2);
    a.lwz(20, kTurn, 2);
    a.li(21, 0); // y
    a.label("ai_ry"); a.li(22, 0); // x
    a.label("ai_rx");
    a.mr(3, 22); a.mr(4, 21); a.mr(5, 20); a.li(6, 0); a.bl("eval_or_apply");
    a.cmpwi(3, 0); a.ble("ai_nr");
    a.mulli(23, 21, 8); a.add(23, 23, 22);
    a.addi(24, 2, kWeights); lbzx(24, 24, 23); extsb(24, 24);
    a.mulli(3, 3, 3); a.add(24, 24, 3);
    a.lwz(25, kBestScore, 2); a.cmpw(24, 25); a.ble("ai_nr");
    a.stw(24, kBestScore, 2); a.stw(22, kBestX, 2); a.stw(21, kBestY, 2);
    a.label("ai_nr");
    a.addi(22, 22, 1); a.cmpwi(22, 8); a.blt("ai_rx");
    a.addi(21, 21, 1); a.cmpwi(21, 8); a.blt("ai_ry");
    a.lwz(14, kBestX, 2); a.lwz(15, kBestY, 2);
    a.cmpwi(14, 0); a.blt("ai_pass");
    a.bl("push_undo");
    a.mr(3, 14); a.mr(4, 15); a.lwz(5, kTurn, 2); a.li(6, 1); a.bl("eval_or_apply");
    a.mulli(3, 15, 8); a.add(3, 3, 14); a.stw(3, kLastIdx, 2);
    a.lwz(3, kMoves, 2); a.addi(3, 3, 1); a.stw(3, kMoves, 2);
    a.label("ai_pass");
    a.bl("advance_turn");
    a.label("ai_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // render_and_hud()
    a.label("render_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // Always restore window port & origin!
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);

    // 1. Dark walnut background + beveled mahogany frame around (18,10..190,182)
    a.li(16, 0);
    a.label("bg_y");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.li(22, 0);
    a.label("bg_x");
    a.lis(3, 0x001A); a.ori(3, 3, 0x1E28);
    // Mahogany frame check
    a.cmpwi(22, 18); a.blt("bg_put"); a.cmpwi(22, 190); a.bgt("bg_put");
    a.cmpwi(16, 10); a.blt("bg_put"); a.cmpwi(16, 182); a.bgt("bg_put");
    a.lis(3, 0x0078); a.ori(3, 3, 0x3C18);
    a.cmpwi(16, 11); a.ble("mh_hi"); a.cmpwi(22, 19); a.ble("mh_hi");
    a.cmpwi(16, 181); a.bge("mh_sh"); a.cmpwi(22, 189); a.bge("mh_sh");
    a.cmpwi(16, 15); a.beq("mh_gd"); a.cmpwi(16, 176); a.beq("mh_gd");
    a.cmpwi(22, 23); a.beq("mh_gd"); a.cmpwi(22, 184); a.beq("mh_gd");
    a.b("bg_put");
    a.label("mh_hi"); a.lis(3, 0x00B8); a.ori(3, 3, 0x7038); a.b("bg_put");
    a.label("mh_sh"); a.lis(3, 0x0038); a.ori(3, 3, 0x1808); a.b("bg_put");
    a.label("mh_gd"); a.lis(3, 0x00D8); a.ori(3, 3, 0xA838);
    a.label("bg_put");
    a.slwi(23, 22, 2); stwx(3, 17, 23);
    a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("bg_x");
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("bg_y");

    // 2. Emerald baize 8x8 board + grid lines + 4 star points + 3D glossy discs + legal dots + gold ring!
    a.li(21, 0); // row
    a.label("br_y");
    a.li(22, 0); // col
    a.label("br_x");
    // Draw square (20x20)
    a.mulli(24, 22, kCell); a.addi(24, 24, kBX0);
    a.mulli(25, 21, kCell); a.addi(25, 25, kBY0);
    a.add(3, 22, 21); a.andi_(3, 3, 1);
    a.lis(19, 0x0014); a.ori(19, 19, 0x7A3E);
    a.cmpwi(3, 0); a.beq("sq_ev"); a.lis(19, 0x0010); a.ori(19, 19, 0x6A34); a.label("sq_ev");
    // Gold last-move highlight ring
    a.mulli(23, 21, 8); a.add(23, 23, 22);
    a.lwz(20, kLastIdx, 2); a.subf(20, 23, 20); // 0 if last move!
    a.li(29, 0);
    a.label("sq_py");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("sq_px");
    a.mr(3, 19);
    a.cmpwi(29, 0); a.beq("sq_gr"); a.cmpwi(31, 0); a.beq("sq_gr");
    a.cmpwi(20, 0); a.bne("sq_pt");
    a.cmpwi(29, 1); a.beq("sq_gd"); a.cmpwi(29, 19); a.beq("sq_gd");
    a.cmpwi(31, 1); a.beq("sq_gd"); a.cmpwi(31, 19); a.beq("sq_gd");
    a.b("sq_pt");
    a.label("sq_gr"); a.lis(3, 0x0008); a.ori(3, 3, 0x4220); a.b("sq_pt");
    a.label("sq_gd"); a.lis(3, 0x00FF); a.ori(3, 3, 0xD840);
    a.label("sq_pt");
    a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.addi(31, 31, 1); a.cmpwi(31, kCell); a.blt("sq_px");
    a.addi(29, 29, 1); a.cmpwi(29, kCell); a.blt("sq_py");

    // Check cell piece
    a.addi(7, 2, kBoard); lbzx(19, 7, 23);
    a.cmpwi(19, 0); a.beq("sq_empty");
    // Draw 3D shaded glossy disc (center +10, +10, r=7.5 -> d2<=60, shadow offset +1,+2)
    a.li(29, -8);
    a.label("ds_y");
    a.addi(30, 29, 10); a.add(30, 25, 30); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -8);
    a.label("ds_x");
    a.addi(4, 31, 10); a.add(4, 24, 4); a.slwi(4, 4, 2);
    // Drop shadow check
    a.addi(5, 31, -1); a.addi(6, 29, -2); mullw(5, 5, 5); mullw(6, 6, 6); a.add(5, 5, 6);
    a.cmpwi(5, 58); a.bgt("ds_nsh"); a.lis(3, 0x0006); a.ori(3, 3, 0x2812); stwx(3, 30, 4); a.label("ds_nsh");
    // Disc circle check
    mullw(5, 31, 31); mullw(6, 29, 29); a.add(5, 5, 6);
    a.cmpwi(5, 60); a.bgt("ds_nx");
    // Glossy specular highlight distance from (-2, -2)
    a.addi(7, 31, 2); a.addi(8, 29, 2); mullw(7, 7, 7); mullw(8, 8, 8); a.add(7, 7, 8);
    a.cmpwi(19, 1); a.bne("ds_wh");
    // Obsidian-Black disc
    a.lis(3, 0x0018); a.ori(3, 3, 0x1E28);
    a.cmpwi(5, 46); a.ble("db_nr"); a.lis(3, 0x0008); a.ori(3, 3, 0x0A10); a.label("db_nr");
    a.cmpwi(7, 14); a.bgt("db_nh"); a.lis(3, 0x005C); a.ori(3, 3, 0x6A84); a.label("db_nh");
    a.cmpwi(7, 4);  a.bgt("ds_pt"); a.lis(3, 0x00D8); a.ori(3, 3, 0xE8FF); a.b("ds_pt");
    a.label("ds_wh");
    // Ivory-White disc
    a.lis(3, 0x00E8); a.ori(3, 3, 0xE2D0);
    a.cmpwi(5, 46); a.ble("dw_nr"); a.lis(3, 0x009C); a.ori(3, 3, 0x9888); a.label("dw_nr");
    a.cmpwi(7, 14); a.bgt("ds_pt"); a.lis(3, 0x00FF); a.ori(3, 3, 0xFFFF);
    a.label("ds_pt"); stwx(3, 30, 4);
    a.label("ds_nx"); a.addi(31, 31, 1); a.cmpwi(31, 9); a.ble("ds_x");
    a.addi(29, 29, 1); a.cmpwi(29, 9); a.ble("ds_y");
    a.b("sq_done");

    // Empty square: draw glowing legal-move dot if valid for kTurn
    a.label("sq_empty");
    a.mr(3, 22); a.mr(4, 21); a.lwz(5, kTurn, 2); a.li(6, 0); a.bl("eval_or_apply");
    a.cmpwi(3, 0); a.ble("sq_done");
    a.li(29, -2);
    a.label("lm_y");
    a.addi(30, 29, 10); a.add(30, 25, 30); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -2);
    a.label("lm_x");
    mullw(5, 31, 31); mullw(6, 29, 29); a.add(5, 5, 6);
    a.cmpwi(5, 5); a.bgt("lm_nx");
    a.addi(4, 31, 10); a.add(4, 24, 4); a.slwi(4, 4, 2);
    a.lis(3, 0x0068); a.ori(3, 3, 0xFFB0); stwx(3, 30, 4);
    a.label("lm_nx"); a.addi(31, 31, 1); a.cmpwi(31, 2); a.ble("lm_x");
    a.addi(29, 29, 1); a.cmpwi(29, 2); a.ble("lm_y");

    a.label("sq_done");
    a.addi(22, 22, 1); a.cmpwi(22, 8); a.blt("br_x");
    a.addi(21, 21, 1); a.cmpwi(21, 8); a.blt("br_y");

    // 3. Blit GWorld 2x to window via CopyBits
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Crisp right side panel HUD card
    setRGB(0x2800, 0x2000, 0x1800);
    paintRect(410, 54, 566, 398);
    setRGB(0xD800, 0xA800, 0x3800);
    frameRect(410, 54, 566, 398);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xF800, 0xD800, 0x6000);
    a.li(3, 428); a.li(4, 88);  a.callTVector(impOff(18)); a.addi(3, 2, kStrBlackP); a.callTVector(impOff(23));
    a.li(3, 428); a.li(4, 152); a.callTVector(impOff(18)); a.addi(3, 2, kStrWhiteP); a.callTVector(impOff(23));
    a.li(3, 428); a.li(4, 224); a.callTVector(impOff(18)); a.addi(3, 2, kStrTurnP);  a.callTVector(impOff(23));
    a.li(3, 428); a.li(4, 288); a.callTVector(impOff(18)); a.addi(3, 2, kStrMovesP); a.callTVector(impOff(23));
    a.li(3, 428); a.li(4, 352); a.callTVector(impOff(18)); a.addi(3, 2, kStrModeP);  a.callTVector(impOff(23));

    auto drawSideNum = [&](int16_t dataOff, int16_t yPos, const char* tag) {
        a.addi(3, 2, kCStr); a.addi(4, 2, kStrFmtUC); a.lwz(5, dataOff, 2);
        a.callTVector(impOff(37));
        a.addi(3, 2, kCStr); a.callTVector(impOff(38));
        a.cmpwi(3, 16); a.ble(std::string(tag) + "o"); a.li(3, 16); a.label(std::string(tag) + "o");
        a.stb(3, kPStr, 2);
        a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
        a.label(std::string(tag) + "c"); a.cmpw(4, 3); a.bge(std::string(tag) + "d");
        a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b(std::string(tag) + "c");
        a.label(std::string(tag) + "d");
        a.li(3, 428); a.li(4, yPos); a.callTVector(impOff(18));
        a.addi(3, 2, kPStr); a.callTVector(impOff(23));
    };
    auto drawSideCStr = [&](int16_t cOff, int16_t yPos, const char* tag) {
        a.addi(3, 2, cOff); a.callTVector(impOff(38));
        a.cmpwi(3, 20); a.ble(std::string(tag) + "o"); a.li(3, 20); a.label(std::string(tag) + "o");
        a.stb(3, kPStr, 2);
        a.li(4, 0); a.addi(5, 2, cOff); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
        a.label(std::string(tag) + "c"); a.cmpw(4, 3); a.bge(std::string(tag) + "d");
        a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b(std::string(tag) + "c");
        a.label(std::string(tag) + "d");
        a.li(3, 428); a.li(4, yPos); a.callTVector(impOff(18));
        a.addi(3, 2, kPStr); a.callTVector(impOff(23));
    };
    setRGB(0xE800, 0xF800, 0xFF00);
    drawSideNum(kBlackCnt, 108, "rb");
    drawSideNum(kWhiteCnt, 172, "rw");
    drawSideNum(kMoves,    308, "rm");
    a.lwz(3, kGameOver, 2); a.cmpwi(3, 0); a.beq("rt_a");
    drawSideCStr(kStrDoneC, 244, "td"); a.b("rt_m");
    a.label("rt_a");
    a.lwz(3, kTurn, 2); a.cmpwi(3, 1); a.bne("rt_w");
    drawSideCStr(kStrBlackC, 244, "tb"); a.b("rt_m");
    a.label("rt_w");
    drawSideCStr(kStrWhiteC, 244, "tw");
    a.label("rt_m");
    a.lwz(3, kAiDemo, 2); a.cmpwi(3, 0); a.beq("rm_h");
    drawSideCStr(kStrAiC, 372, "ma"); a.b("rv_mips");
    a.label("rm_h");
    drawSideCStr(kStrHumC, 372, "mh");

    // Measure MIPS & draw bottom HUD bar
    a.label("rv_mips");
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("rv_us"); a.li(3, 1); a.label("rv_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1400, 0x1800, 0x2200);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kBlackCnt, 2); a.lwz(6, kWhiteCnt, 2);
    a.lwz(7, kGameOver, 2); a.cmpwi(7, 0); a.beq("rh_a");
    a.addi(7, 2, kStrDoneC); a.b("rh_t");
    a.label("rh_a");
    a.lwz(7, kTurn, 2); a.cmpwi(7, 1); a.bne("rh_w"); a.addi(7, 2, kStrBlackC); a.b("rh_t");
    a.label("rh_w"); a.addi(7, 2, kStrWhiteC);
    a.label("rh_t");
    a.lwz(8, kMoves, 2);
    a.lwz(9, kAiDemo, 2); a.cmpwi(9, 0); a.beq("rh_h"); a.addi(9, 2, kStrAiC); a.b("rh_m");
    a.label("rh_h"); a.addi(9, 2, kStrHumC);
    a.label("rh_m");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("rvh_ok"); a.li(3, 76); a.label("rvh_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("rvh_cp"); a.cmpw(4, 3); a.bge("rvh_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("rvh_cp");
    a.label("rvh_dr");
    setRGB(0xF800, 0xD800, 0x6000);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRGB(0x1800, 0x1C00, 0x2400);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    for (int i = 0; i < 4; ++i) {
        setRGB(0x2800, 0x3600, 0x3000); paintRect(kBL[i], 5, kBR[i], 24);
        setRGB(0x7000, 0xF800, 0xA800);
        a.li(3, static_cast<int16_t>(kBL[i] + 10)); a.li(4, 18); a.callTVector(impOff(18));
        a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        setRGB(0x5200, 0x7800, 0x5A00);
        frameRect(kBL[i], 5, kBR[i], 24);
    }
    setRGB(0xD800, 0xA800, 0x3800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Classic Reversi AI (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Neon Snake & Maze Nibbles (PPC)
// 32x22 cyber-grid rendered in a 288x192 32-bit GWorld scaled 2x via CopyBits:
// beveled emerald-to-cyan segmented neon snake with eyes, pulsing ruby apples +
// timed golden bonus stars, 3 arenas (Open, Box Walls, Cross Maze), radial
// sparkle bursts, Smart look-ahead Auto-Play AI (A, ON by default), Space/R.
// =============================================================================
bool buildSnakePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"TEInit",          kPEFTVectorSymbol}, // 4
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
        {"SysBeep",         kPEFTVectorSymbol}, // 39
        {"Random",          kPEFTVectorSymbol}, // 40
        {"qd",              kPEFDataSymbol},    // 41
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW    = 288;
    constexpr int16_t kH    = 192;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;
    constexpr int16_t kGW   = 32;
    constexpr int16_t kGH   = 22;
    constexpr int16_t kCell = 8;
    constexpr int16_t kGX0  = 16; // 16 + 32*8 = 272 (16px margins!)
    constexpr int16_t kGY0  = 8;  // 8  + 22*8 = 184 (8px margins!)
    constexpr int16_t kMaxS = 160;
    constexpr int16_t kSpkN = 32;

    // ---- RTOC Data Layout (kBiasPos=4928 avoids import table!) ----
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;

    constexpr int16_t kCurArena     = 224; // 0..2
    constexpr int16_t kAutoAI       = 228; // 1=ON
    constexpr int16_t kPaused       = 232;
    constexpr int16_t kScore        = 236;
    constexpr int16_t kLen          = 240;
    constexpr int16_t kDir          = 244; // 0=R, 1=D, 2=L, 3=U
    constexpr int16_t kAppleX       = 248;
    constexpr int16_t kAppleY       = 252;
    constexpr int16_t kStarX        = 256; // -1 inactive
    constexpr int16_t kStarY        = 260;
    constexpr int16_t kStarTimer    = 264;
    constexpr int16_t kFrameCnt     = 268;
    constexpr int16_t kStepTick     = 272;
    constexpr int16_t kBestDir      = 276;
    constexpr int16_t kBestScore    = 280;
    constexpr int16_t kWinPtr       = 284;
    constexpr int16_t kGwPtr        = 288;
    constexpr int16_t kGwRowBytes   = 292;
    constexpr int16_t kGwBase       = 296;
    constexpr int16_t kOutWin       = 300;
    constexpr int16_t kEvt          = 304; // 16B
    constexpr int16_t kRect         = 320; // 8B
    constexpr int16_t kSrcRect      = 328; // 8B
    constexpr int16_t kRGB          = 336; // 6B
    constexpr int16_t kMousePt      = 344; // 4B
    constexpr int16_t kCStr         = 352; // 80B
    constexpr int16_t kPStr         = 432; // 84B

    constexpr int16_t kStrTitle     = 520;
    constexpr int16_t kStrApple     = 560;
    constexpr int16_t kStrAppleIt   = 568;
    constexpr int16_t kStrFile      = 608;
    constexpr int16_t kStrFileIt    = 616;
    constexpr int16_t kStrArena     = 632;
    constexpr int16_t kStrArenaIt   = 640; // 56B
    constexpr int16_t kStrPlay      = 696;
    constexpr int16_t kStrPlayIt    = 704; // 48B
    constexpr int16_t kStrHudFmt    = 752; // 64B
    constexpr int16_t kBtnStr       = 816; // 6 x 12B = 72B
    constexpr int16_t kArenaNameC   = 888; // 3 x 12B = 36B
    constexpr int16_t kStrOnC       = 928;
    constexpr int16_t kStrOffC      = 936;
    constexpr int16_t kDirs         = 944; // 4 x 2B signed int8 (dx, dy): R, D, L, U
    constexpr int16_t kSegCol       = 960; // 8 x 4B emerald-to-cyan gradient
    constexpr int16_t kSnakeX       = 992; // 160B (uint8) -> 1152
    constexpr int16_t kSnakeY       = 1152; // 160B (uint8) -> 1312
    // 3 arenas x 32x22 = 2112B -> 3424
    constexpr int16_t kArenas       = 1312;
    // 32 sparks x 40B = 1280B -> 4720
    constexpr int16_t kSparks       = 3440;
    constexpr int16_t kSpkHead      = 4728;
    constexpr int16_t kRng          = 4732;
    constexpr int16_t kBiasPos      = 4736;
    constexpr int16_t kDataSize     = 4752;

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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kInsnPerFrame, 260000.0);
    putBE32(kAutoAI,      1u);
    putBE32(kStarX,       0xFFFFFFFFu);
    putBE32(kRng,         0x2F6E2B15u);

    putPStr(kStrTitle,   "Neon Snake & Maze Nibbles (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Neon Snake (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrArena,   "Arena");
    putPStr(kStrArenaIt, "1: Open/1;2: Box Walls/2;3: Cross Maze/3");
    putPStr(kStrPlay,    "Play");
    putPStr(kStrPlayIt,  "Auto-Play/A;Pause/ ;Reset/R");
    putCStr(kStrHudFmt,  "Score:%u Len:%u Arena:%s Auto:%s %.0f MIPS");
    static const char* const kBtns[6]   = {"1:Open", "2:Box", "3:Cross", "Auto", "Pause", "Reset"};
    static const char* const kANames[3] = {"Open", "Box", "Cross"};
    for (int i = 0; i < 6; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    for (int i = 0; i < 3; ++i) putCStr(static_cast<int16_t>(kArenaNameC + i * 12), kANames[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");

    static const int8_t kD[4][2] = {{1,0},{0,1},{-1,0},{0,-1}}; // R, D, L, U
    std::memcpy(data.data() + kDirs, &kD[0][0], 8);
    static const uint32_t kGrad[8] = {
        0x0030FFD0u, 0x0024F0A8u, 0x0020E488u, 0x0020D8E0u,
        0x0020B8F0u, 0x002898E8u, 0x0020D098u, 0x0038F888u
    };
    for (int i = 0; i < 8; ++i) putBE32(static_cast<int16_t>(kSegCol + i * 4), kGrad[i]);

    // Prebuild 3 arenas (32x22): 0=Open, 1=Box Walls, 2=Cross Maze
    for (int ar = 0; ar < 3; ++ar) {
        uint8_t* m = data.data() + kArenas + ar * (kGW * kGH);
        for (int y = 0; y < kGH; ++y) {
            for (int x = 0; x < kGW; ++x) {
                bool wall = false;
                if (ar >= 1) wall = (x == 0 || y == 0 || x == kGW - 1 || y == kGH - 1);
                if (ar == 2) {
                    if ((x == 15 || x == 16) && y >= 5 && y <= 16 && (y < 9 || y > 12)) wall = true;
                    if ((y == 10 || y == 11) && x >= 7 && x <= 24 && (x < 13 || x > 18)) wall = true;
                }
                m[y * kGW + x] = wall ? 1u : 0u;
            }
        }
    }

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto extsb = [&](uint32_t ra, uint32_t s) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (954u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto mullw = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (235u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dP  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto d2i = [&](uint32_t rDst, uint32_t fSrc) {
        a.fctiwz(0, fSrc); a.stfd(0, kTmpDbl, 2);
        a.lwz(rDst, static_cast<int16_t>(kTmpDbl + 4), 2);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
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
    a.lwz(3, impOff(41), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrArena, kStrArenaIt);
    addMenu(4, kStrPlay,  kStrPlayIt);
    a.callTVector(impOff(8));

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kW); a.li(7, kH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.li(3, 2); a.stw(3, kCurArena, 2); // Default Cross Maze looks stunning!
    a.bl("reset_game");

    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("ev_loop");
    a.bl("step_game");
    a.bl("render_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(5, 2, kRect); a.li(6, 0); a.stw(6, kRect, 2);
    a.li(6, 1024); a.sth(6, static_cast<int16_t>(kRect + 4), 2); a.sth(6, static_cast<int16_t>(kRect + 6), 2);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.b("do_quit");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(14, 3); a.srwi(15, 14, 16); a.andi_(16, 14, 0xFFFF);
    a.li(3, 0); a.callTVector(impOff(11));
    a.cmpwi(15, 2); a.bne("hm_notf");
    a.cmpwi(16, 1); a.beq("do_quit");
    a.label("hm_notf");
    a.cmpwi(15, 3); a.bne("hm_notar");
    a.addi(16, 16, -1); a.cmpwi(16, 0); a.blt("hm_done"); a.cmpwi(16, 2); a.bgt("hm_done");
    a.stw(16, kCurArena, 2); a.bl("reset_game"); a.b("hm_done");
    a.label("hm_notar");
    a.cmpwi(15, 4); a.bne("hm_done");
    a.cmpwi(16, 1); a.beq("hm_auto");
    a.cmpwi(16, 2); a.beq("hm_pause");
    a.cmpwi(16, 3); a.beq("hm_reset");
    a.b("hm_done");
    a.label("hm_auto");  a.bl("toggle_auto");  a.b("hm_done");
    a.label("hm_pause"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hm_reset"); a.bl("reset_game");   a.b("hm_done");
    a.label("hm_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.b("do_quit");

    static const int16_t kBL[6] = {8, 72, 136, 200, 260, 320};
    static const int16_t kBR[6] = {68, 132, 196, 256, 316, 376};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2); a.stw(3, kMousePt, 2);
    a.addi(3, 2, kMousePt); a.callTVector(impOff(28));
    a.lhz(14, static_cast<int16_t>(kMousePt + 2), 2);
    a.lhz(15, kMousePt, 2);
    a.cmpwi(15, 4); a.blt("ev_loop"); a.cmpwi(15, 28); a.bgt("ev_loop");
    for (int i = 0; i < 6; ++i) {
        std::string nxt = "snbn" + std::to_string(i);
        a.cmpwi(14, kBL[i]); a.blt(nxt); a.cmpwi(14, kBR[i]); a.bgt(nxt);
        if (i < 3) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurArena, 2); a.bl("reset_game"); }
        else if (i == 3) a.bl("toggle_auto");
        else if (i == 4) a.bl("toggle_pause");
        else a.bl("reset_game");
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 'a'); a.beq("kd_auto"); a.cmpwi(14, 'A'); a.beq("kd_auto");
    a.cmpwi(14, ' '); a.beq("kd_pause");
    a.cmpwi(14, 'r'); a.beq("kd_reset"); a.cmpwi(14, 'R'); a.beq("kd_reset");
    a.cmpwi(14, 'd'); a.beq("kd_dr"); a.cmpwi(14, 'D'); a.beq("kd_dr"); a.cmpwi(14, 0x1D); a.beq("kd_dr");
    a.cmpwi(14, 's'); a.beq("kd_dd"); a.cmpwi(14, 'S'); a.beq("kd_dd"); a.cmpwi(14, 0x1F); a.beq("kd_dd");
    a.cmpwi(14, 'l'); a.beq("kd_dl"); a.cmpwi(14, 'L'); a.beq("kd_dl"); a.cmpwi(14, 0x1C); a.beq("kd_dl");
    a.cmpwi(14, 'w'); a.beq("kd_du"); a.cmpwi(14, 'W'); a.beq("kd_du"); a.cmpwi(14, 0x1E); a.beq("kd_du");
    for (int i = 0; i < 3; ++i) { a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_ar" + std::to_string(i)); }
    a.b("ev_loop");

    a.label("kd_auto");  a.bl("toggle_auto");  a.b("ev_loop");
    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_reset"); a.bl("reset_game");   a.b("ev_loop");
    auto setDir = [&](const char* lbl, int16_t d, int16_t opp) {
        a.label(lbl); a.lwz(3, kDir, 2); a.cmpwi(3, opp); a.beq("ev_loop");
        a.li(3, d); a.stw(3, kDir, 2); a.b("ev_loop");
    };
    setDir("kd_dr", 0, 2); setDir("kd_dd", 1, 3); setDir("kd_dl", 2, 0); setDir("kd_du", 3, 1);
    for (int i = 0; i < 3; ++i) {
        a.label("kd_ar" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurArena, 2); a.bl("reset_game"); a.b("ev_loop");
    }

    a.label("toggle_auto");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoAI, 2); a.cmpwi(3, 0); a.bne("ta0"); a.li(3, 1); a.b("tas"); a.label("ta0"); a.li(3, 0);
    a.label("tas"); a.stw(3, kAutoAI, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps"); a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // rng_byte() -> r3 in 0..255
    a.label("rng_byte");
    a.lwz(9, kRng, 2); a.mulli(9, 9, 16645); a.addi(9, 9, 10139); a.stw(9, kRng, 2);
    a.srwi(3, 9, 16); a.andi_(3, 3, 0xFF);
    a.blr();

    // is_blocked(r3=x, r4=y) -> r3=1 blocked / 0 free (wraps coordinates cleanly in Open arena!)
    // Preserves r19..r25! Uses r7..r11.
    a.label("is_blocked");
    a.lwz(7, kCurArena, 2); a.mulli(7, 7, kGW * kGH); a.addi(7, 7, kArenas); a.add(7, 2, 7);
    a.mulli(8, 4, kGW); a.add(8, 8, 3); lbzx(9, 7, 8);
    a.cmpwi(9, 0); a.bne("ib_yes");
    // Check snake body segments 0..len-1
    a.lwz(8, kLen, 2); a.addi(9, 2, kSnakeX); a.addi(10, 2, kSnakeY); a.li(11, 0);
    a.label("ib_lp");
    a.cmpw(11, 8); a.bge("ib_no");
    lbzx(7, 9, 11); a.cmpw(7, 3); a.bne("ib_nx");
    lbzx(7, 10, 11); a.cmpw(7, 4); a.beq("ib_yes");
    a.label("ib_nx"); a.addi(11, 11, 1); a.b("ib_lp");
    a.label("ib_yes"); a.li(3, 1); a.blr();
    a.label("ib_no");  a.li(3, 0); a.blr();

    // spawn_apple(r3=isStar)
    a.label("spawn_food");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.li(21, 0);
    a.label("sf_try");
    a.bl("rng_byte"); a.andi_(22, 3, 31); // x 0..31
    a.bl("rng_byte"); a.li(4, kGH); a.divw(5, 3, 4); a.mulli(5, 5, kGH); a.subf(23, 5, 3);
    a.mr(3, 22); a.mr(4, 23); a.bl("is_blocked");
    a.cmpwi(3, 0); a.beq("sf_ok");
    a.addi(21, 21, 1); a.cmpwi(21, 64); a.blt("sf_try");
    a.li(22, 22); a.li(23, 6);
    a.label("sf_ok");
    a.cmpwi(20, 0); a.bne("sf_star");
    a.stw(22, kAppleX, 2); a.stw(23, kAppleY, 2); a.b("sf_end");
    a.label("sf_star");
    a.stw(22, kStarX, 2); a.stw(23, kStarY, 2); a.li(3, 70); a.stw(3, kStarTimer, 2);
    a.label("sf_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // spawn_sparks(r3=px, r4=py, r5=rgb, r6=cnt)
    a.label("spawn_sparks");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.mr(20, 3); a.mr(21, 4); a.mr(22, 5); a.mr(23, 6); a.li(24, 0);
    a.label("sp_lp");
    a.lwz(7, kSpkHead, 2); a.mulli(8, 7, 40); a.addi(8, 8, kSparks); a.add(8, 2, 8);
    a.addi(7, 7, 1); a.cmpwi(7, kSpkN); a.blt("sp_w"); a.li(7, 0); a.label("sp_w"); a.stw(7, kSpkHead, 2);
    i2dP(1, 20, 9); a.stfd(1, 0, 8);
    i2dP(1, 21, 9); a.stfd(1, 8, 8);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.li(9, 48); i2dP(3, 9, 10); a.fdiv(1, 1, 3); a.stfd(1, 16, 8);
    a.bl("rng_byte"); i2dP(1, 3, 9); a.li(9, 128); i2dP(2, 9, 10); a.fsub(1, 1, 2);
    a.fdiv(1, 1, 3); a.stfd(1, 24, 8);
    a.stw(22, 32, 8); a.li(9, 24); a.stw(9, 36, 8);
    a.addi(24, 24, 1); a.cmpw(24, 23); a.blt("sp_lp");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("reset_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.li(3, 0); a.stw(3, kScore, 2); a.stw(3, kPaused, 2); a.stw(3, kDir, 2); a.stw(3, kStepTick, 2);
    a.li(3, -1); a.stw(3, kStarX, 2); a.li(3, 0); a.stw(3, kStarTimer, 2);
    // Start with a vibrant 10-segment snake cruising horizontally at y=4!
    a.li(3, 10); a.stw(3, kLen, 2);
    a.addi(4, 2, kSnakeX); a.addi(5, 2, kSnakeY); a.li(6, 0); a.li(7, 4);
    a.label("rs_lp");
    a.li(8, 13); a.subf(8, 6, 8); a.stbx(8, 4, 6); a.stbx(7, 5, 6);
    a.addi(6, 6, 1); a.cmpwi(6, 10); a.blt("rs_lp");
    // clear sparks
    a.addi(4, 2, kSparks); a.li(5, 0); a.li(6, 0);
    a.label("rs_sp"); a.stw(6, 36, 4); a.addi(4, 4, 40); a.addi(5, 5, 1); a.cmpwi(5, kSpkN); a.blt("rs_sp");
    a.li(3, 0); a.bl("spawn_food");
    a.li(3, 1); a.bl("spawn_food"); // Golden bonus star active right away!
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // step_game()
    a.label("step_game");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kFrameCnt, 2); a.addi(3, 3, 1); a.stw(3, kFrameCnt, 2);
    // Update sparks every frame
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("su_lp");
    a.lwz(9, 36, 19); a.cmpwi(9, 0); a.ble("su_nx");
    a.addi(9, 9, -1); a.stw(9, 36, 19);
    a.lfd(1, 0, 19); a.lfd(2, 16, 19); a.fadd(1, 1, 2); a.stfd(1, 0, 19);
    a.lfd(3, 8, 19); a.lfd(4, 24, 19); a.fadd(3, 3, 4); a.stfd(3, 8, 19);
    a.label("su_nx"); a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSpkN); a.blt("su_lp");
    // Star timer
    a.lwz(3, kStarTimer, 2); a.cmpwi(3, 0); a.ble("st_no");
    a.addi(3, 3, -1); a.stw(3, kStarTimer, 2); a.cmpwi(3, 0); a.bgt("st_no");
    a.li(3, -1); a.stw(3, kStarX, 2);
    a.label("st_no");

    // Step snake every 2 frames
    a.lwz(3, kStepTick, 2); a.addi(3, 3, 1); a.stw(3, kStepTick, 2);
    a.cmpwi(3, 2); a.blt("sg_end");
    a.li(3, 0); a.stw(3, kStepTick, 2);

    // Smart look-ahead Auto-Play AI
    a.lwz(3, kAutoAI, 2); a.cmpwi(3, 0); a.beq("sg_move");
    a.lwz(19, kDir, 2);
    a.addi(4, 2, kSnakeX); a.lbz(20, 0, 4); // headX
    a.addi(4, 2, kSnakeY); a.lbz(21, 0, 4); // headY
    // Aim for golden star if active, else ruby apple
    a.lwz(22, kStarX, 2); a.lwz(23, kStarY, 2);
    a.cmpwi(22, 0); a.bge("ai_tgt");
    a.lwz(22, kAppleX, 2); a.lwz(23, kAppleY, 2);
    a.label("ai_tgt");
    a.lis(3, static_cast<uint16_t>(0x8000u)); a.stw(3, kBestScore, 2);
    a.stw(19, kBestDir, 2);
    a.li(24, 0); // candidate dir 0..3
    a.label("ai_d");
    a.addi(3, 19, 2); a.andi_(3, 3, 3); a.cmpw(24, 3); a.beq("ai_nd"); // forbid 180 deg reverse
    a.slwi(4, 24, 1); a.addi(5, 2, kDirs);
    lbzx(6, 5, 4); extsb(6, 6); a.addi(4, 4, 1); lbzx(7, 5, 4); extsb(7, 7);
    a.add(14, 20, 6); a.add(15, 21, 7);
    // Wrap candidate cell
    a.cmpwi(14, 0); a.bge("ac_x1"); a.addi(14, 14, kGW); a.label("ac_x1");
    a.cmpwi(14, kGW); a.blt("ac_x2"); a.addi(14, 14, -kGW); a.label("ac_x2");
    a.cmpwi(15, 0); a.bge("ac_y1"); a.addi(15, 15, kGH); a.label("ac_y1");
    a.cmpwi(15, kGH); a.blt("ac_y2"); a.addi(15, 15, -kGH); a.label("ac_y2");
    a.mr(3, 14); a.mr(4, 15); a.bl("is_blocked");
    a.cmpwi(3, 0); a.bne("ai_nd");
    // Score = 1000 - manhattan*8 + escapeExits*25
    a.subf(3, 22, 14); a.cmpwi(3, 0); a.bge("md_x"); a.neg(3, 3); a.label("md_x");
    a.subf(4, 23, 15); a.cmpwi(4, 0); a.bge("md_y"); a.neg(4, 4); a.label("md_y");
    a.add(3, 3, 4); a.mulli(3, 3, -8); a.addi(25, 3, 1000);
    // 1-step look-ahead: count free neighbors around (r14, r15)
    a.li(16, 0); a.li(17, 0);
    a.label("lk_lp");
    a.slwi(4, 16, 1); a.addi(5, 2, kDirs);
    lbzx(6, 5, 4); extsb(6, 6); a.addi(4, 4, 1); lbzx(7, 5, 4); extsb(7, 7);
    a.add(3, 14, 6); a.add(4, 15, 7);
    a.cmpwi(3, 0); a.bge("lx1"); a.addi(3, 3, kGW); a.label("lx1");
    a.cmpwi(3, kGW); a.blt("lx2"); a.addi(3, 3, -kGW); a.label("lx2");
    a.cmpwi(4, 0); a.bge("ly1"); a.addi(4, 4, kGH); a.label("ly1");
    a.cmpwi(4, kGH); a.blt("ly2"); a.addi(4, 4, -kGH); a.label("ly2");
    a.bl("is_blocked"); a.cmpwi(3, 0); a.bne("lk_b"); a.addi(17, 17, 1); a.label("lk_b");
    a.addi(16, 16, 1); a.cmpwi(16, 4); a.blt("lk_lp");
    a.mulli(17, 17, 25); a.add(25, 25, 17);
    a.lwz(3, kBestScore, 2); a.cmpw(25, 3); a.ble("ai_nd");
    a.stw(25, kBestScore, 2); a.stw(24, kBestDir, 2);
    a.label("ai_nd"); a.addi(24, 24, 1); a.cmpwi(24, 4); a.blt("ai_d");
    a.lwz(3, kBestDir, 2); a.stw(3, kDir, 2);

    // Move snake head
    a.label("sg_move");
    a.lwz(19, kDir, 2); a.slwi(4, 19, 1); a.addi(5, 2, kDirs);
    lbzx(6, 5, 4); extsb(6, 6); a.addi(4, 4, 1); lbzx(7, 5, 4); extsb(7, 7);
    a.addi(4, 2, kSnakeX); a.lbz(20, 0, 4); a.add(20, 20, 6);
    a.addi(4, 2, kSnakeY); a.lbz(21, 0, 4); a.add(21, 21, 7);
    a.cmpwi(20, 0); a.bge("mx1"); a.addi(20, 20, kGW); a.label("mx1");
    a.cmpwi(20, kGW); a.blt("mx2"); a.addi(20, 20, -kGW); a.label("mx2");
    a.cmpwi(21, 0); a.bge("my1"); a.addi(21, 21, kGH); a.label("my1");
    a.cmpwi(21, kGH); a.blt("my2"); a.addi(21, 21, -kGH); a.label("my2");
    a.mr(3, 20); a.mr(4, 21); a.bl("is_blocked");
    a.cmpwi(3, 0); a.beq("sg_ok");
    a.bl("reset_game"); a.b("sg_end");

    a.label("sg_ok");
    // Shift body tail backward
    a.lwz(22, kLen, 2);
    a.addi(4, 2, kSnakeX); a.addi(5, 2, kSnakeY);
    a.mr(6, 22); a.cmpwi(6, static_cast<int16_t>(kMaxS - 1)); a.blt("sh_lp"); a.li(6, static_cast<int16_t>(kMaxS - 2));
    a.label("sh_lp");
    a.cmpwi(6, 0); a.ble("sh_hd");
    a.addi(7, 6, -1); lbzx(8, 4, 7); a.stbx(8, 4, 6);
    lbzx(8, 5, 7); a.stbx(8, 5, 6);
    a.addi(6, 6, -1); a.b("sh_lp");
    a.label("sh_hd");
    a.stb(20, 0, 4); a.stb(21, 0, 5);

    // Check ruby apple eat
    a.lwz(3, kAppleX, 2); a.cmpw(20, 3); a.bne("chk_star");
    a.lwz(3, kAppleY, 2); a.cmpw(21, 3); a.bne("chk_star");
    a.lwz(3, kScore, 2); a.addi(3, 3, 10); a.stw(3, kScore, 2);
    a.lwz(3, kLen, 2); a.cmpwi(3, static_cast<int16_t>(kMaxS - 1)); a.bge("ap_ng"); a.addi(3, 3, 1); a.stw(3, kLen, 2); a.label("ap_ng");
    a.mulli(3, 20, kCell); a.addi(3, 3, static_cast<int16_t>(kGX0 + 4));
    a.mulli(4, 21, kCell); a.addi(4, 4, static_cast<int16_t>(kGY0 + 4));
    a.lis(5, 0x00FF); a.ori(5, 5, 0x3858); a.li(6, 10); a.bl("spawn_sparks");
    a.li(3, 1); a.callTVector(impOff(39));
    a.li(3, 0); a.bl("spawn_food");
    a.lwz(3, kStarX, 2); a.cmpwi(3, 0); a.bge("chk_star");
    a.li(3, 1); a.bl("spawn_food");

    a.label("chk_star");
    a.lwz(3, kStarX, 2); a.cmpwi(3, 0); a.blt("sg_end");
    a.cmpw(20, 3); a.bne("sg_end");
    a.lwz(3, kStarY, 2); a.cmpw(21, 3); a.bne("sg_end");
    a.lwz(3, kScore, 2); a.addi(3, 3, 50); a.stw(3, kScore, 2);
    a.lwz(3, kLen, 2); a.cmpwi(3, static_cast<int16_t>(kMaxS - 2)); a.bge("st_ng"); a.addi(3, 3, 2); a.stw(3, kLen, 2); a.label("st_ng");
    a.mulli(3, 20, kCell); a.addi(3, 3, static_cast<int16_t>(kGX0 + 4));
    a.mulli(4, 21, kCell); a.addi(4, 4, static_cast<int16_t>(kGY0 + 4));
    a.lis(5, 0x00FF); a.ori(5, 5, 0xE040); a.li(6, 12); a.bl("spawn_sparks");
    a.li(3, -1); a.stw(3, kStarX, 2); a.li(3, 0); a.stw(3, kStarTimer, 2);

    a.label("sg_end");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // render_and_hud()
    a.label("render_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // MANDATORY SetPort(kWinPtr)!
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);

    // 1. Cyber-grid backdrop
    a.li(16, 0);
    a.label("cg_y");
    mullw(17, 16, 15); a.add(17, 14, 17);
    a.li(22, 0);
    a.label("cg_x");
    a.lis(3, 0x0006); a.ori(3, 3, 0x0A18);
    a.cmpwi(22, kGX0); a.blt("cg_pt"); a.cmpwi(22, static_cast<int16_t>(kGX0 + kGW * kCell)); a.bge("cg_pt");
    a.cmpwi(16, kGY0); a.blt("cg_pt"); a.cmpwi(16, static_cast<int16_t>(kGY0 + kGH * kCell)); a.bge("cg_pt");
    a.andi_(4, 22, 7); a.cmpwi(4, 0); a.beq("cg_ln");
    a.andi_(4, 16, 7); a.cmpwi(4, 0); a.bne("cg_pt");
    a.label("cg_ln"); a.lis(3, 0x0010); a.ori(3, 3, 0x2038);
    a.label("cg_pt"); a.slwi(23, 22, 2); stwx(3, 17, 23);
    a.addi(22, 22, 1); a.cmpwi(22, kW); a.blt("cg_x");
    a.addi(16, 16, 1); a.cmpwi(16, kH); a.blt("cg_y");

    // 2. Draw arena walls (beveled indigo-blue cyber blocks)
    a.lwz(19, kCurArena, 2); a.mulli(19, 19, kGW * kGH); a.addi(19, 19, kArenas); a.add(19, 2, 19);
    a.li(20, 0);
    a.label("wl_y"); a.li(21, 0);
    a.label("wl_x");
    a.mulli(22, 20, kGW); a.add(22, 22, 21); lbzx(3, 19, 22);
    a.cmpwi(3, 0); a.beq("wl_nx");
    a.mulli(24, 21, kCell); a.addi(24, 24, kGX0);
    a.mulli(25, 20, kCell); a.addi(25, 25, kGY0);
    a.li(29, 0);
    a.label("wp_y");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("wp_x");
    a.lis(3, 0x0028); a.ori(3, 3, 0x4888);
    a.cmpwi(29, 0); a.beq("wp_hi"); a.cmpwi(31, 0); a.beq("wp_hi");
    a.cmpwi(29, 7); a.beq("wp_sh"); a.cmpwi(31, 7); a.beq("wp_sh"); a.b("wp_pt");
    a.label("wp_hi"); a.lis(3, 0x0058); a.ori(3, 3, 0x98F0); a.b("wp_pt");
    a.label("wp_sh"); a.lis(3, 0x0014); a.ori(3, 3, 0x2448);
    a.label("wp_pt"); a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.addi(31, 31, 1); a.cmpwi(31, kCell); a.blt("wp_x");
    a.addi(29, 29, 1); a.cmpwi(29, kCell); a.blt("wp_y");
    a.label("wl_nx"); a.addi(21, 21, 1); a.cmpwi(21, kGW); a.blt("wl_x");
    a.addi(20, 20, 1); a.cmpwi(20, kGH); a.blt("wl_y");

    // 3. Draw pulsing ruby apple
    a.lwz(24, kAppleX, 2); a.mulli(24, 24, kCell); a.addi(24, 24, static_cast<int16_t>(kGX0 + 4));
    a.lwz(25, kAppleY, 2); a.mulli(25, 25, kCell); a.addi(25, 25, static_cast<int16_t>(kGY0 + 4));
    a.lwz(19, kFrameCnt, 2); a.andi_(19, 19, 8);
    a.li(29, -3);
    a.label("ap_y");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -3);
    a.label("ap_x");
    mullw(5, 29, 29); mullw(6, 31, 31); a.add(5, 5, 6);
    a.cmpwi(5, 10); a.bgt("ap_nx");
    a.lis(3, 0x00F8); a.ori(3, 3, 0x2048);
    a.cmpwi(19, 0); a.beq("ap_np"); a.cmpwi(5, 4); a.bgt("ap_np"); a.lis(3, 0x00FF); a.ori(3, 3, 0x98B0); a.label("ap_np");
    a.cmpwi(29, -2); a.bne("ap_pt"); a.cmpwi(31, -1); a.bne("ap_pt"); a.lis(3, 0x00FF); a.ori(3, 3, 0xFFFF);
    a.label("ap_pt"); a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.label("ap_nx"); a.addi(31, 31, 1); a.cmpwi(31, 3); a.ble("ap_x");
    a.addi(29, 29, 1); a.cmpwi(29, 3); a.ble("ap_y");

    // 4. Draw timed golden bonus star (diamond-plus shape!)
    a.lwz(24, kStarX, 2); a.cmpwi(24, 0); a.blt("sn_dr");
    a.mulli(24, 24, kCell); a.addi(24, 24, static_cast<int16_t>(kGX0 + 4));
    a.lwz(25, kStarY, 2); a.mulli(25, 25, kCell); a.addi(25, 25, static_cast<int16_t>(kGY0 + 4));
    a.li(29, -3);
    a.label("st_y");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, -3);
    a.label("st_x");
    a.mr(5, 29); a.cmpwi(5, 0); a.bge("sa1"); a.neg(5, 5); a.label("sa1");
    a.mr(6, 31); a.cmpwi(6, 0); a.bge("sa2"); a.neg(6, 6); a.label("sa2");
    a.add(5, 5, 6); a.cmpwi(5, 3); a.bgt("st_nx");
    a.lis(3, 0x00FF); a.ori(3, 3, 0xD020);
    a.cmpwi(5, 1); a.bgt("st_pt"); a.lis(3, 0x00FF); a.ori(3, 3, 0xFFA8);
    a.label("st_pt"); a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.label("st_nx"); a.addi(31, 31, 1); a.cmpwi(31, 3); a.ble("st_x");
    a.addi(29, 29, 1); a.cmpwi(29, 3); a.ble("st_y");

    // 5. Draw glowing beveled emerald-to-cyan segmented snake (eyes on head!)
    a.label("sn_dr");
    a.lwz(19, kLen, 2); a.addi(20, 2, kSnakeX); a.addi(21, 2, kSnakeY);
    a.addi(22, 19, -1); // tail to head so head sits cleanly on top
    a.label("sn_lp");
    a.cmpwi(22, 0); a.blt("sn_done");
    lbzx(24, 20, 22); a.mulli(24, 24, kCell); a.addi(24, 24, kGX0);
    lbzx(25, 21, 22); a.mulli(25, 25, kCell); a.addi(25, 25, kGY0);
    a.andi_(3, 22, 7); a.slwi(3, 3, 2); a.addi(4, 2, kSegCol); a.lwzx(26, 4, 3);
    a.li(29, 0);
    a.label("sg_y");
    a.add(30, 25, 29); mullw(30, 30, 15); a.add(30, 14, 30);
    a.li(31, 0);
    a.label("sg_x");
    a.mr(3, 26);
    a.cmpwi(29, 0); a.beq("sg_hi"); a.cmpwi(31, 0); a.beq("sg_hi");
    a.cmpwi(29, 7); a.beq("sg_sh"); a.cmpwi(31, 7); a.beq("sg_sh"); a.b("sg_pt");
    a.label("sg_hi"); a.lis(3, 0x00A8); a.ori(3, 3, 0xFFE8); a.b("sg_pt");
    a.label("sg_sh"); a.lis(3, 0x0008); a.ori(3, 3, 0x5848);
    a.label("sg_pt"); a.add(4, 24, 31); a.slwi(4, 4, 2); stwx(3, 30, 4);
    a.addi(31, 31, 1); a.cmpwi(31, kCell); a.blt("sg_x");
    a.addi(29, 29, 1); a.cmpwi(29, kCell); a.blt("sg_y");
    // Eyes on head segment (idx == 0)
    a.cmpwi(22, 0); a.bne("sn_nx");
    a.lis(3, 0x00FF); a.ori(3, 3, 0xFFFF); a.lis(5, 0x0008); a.ori(5, 5, 0x1018);
    a.addi(30, 25, 2); mullw(30, 30, 15); a.add(30, 14, 30);
    a.addi(4, 24, 2); a.slwi(4, 4, 2); stwx(3, 30, 4); a.addi(4, 4, 4); stwx(5, 30, 4);
    a.addi(30, 25, 5); mullw(30, 30, 15); a.add(30, 14, 30);
    a.addi(4, 24, 2); a.slwi(4, 4, 2); stwx(3, 30, 4); a.addi(4, 4, 4); stwx(5, 30, 4);
    a.label("sn_nx"); a.addi(22, 22, -1); a.b("sn_lp");
    a.label("sn_done");

    // 6. Draw radial sparkle bursts
    a.addi(19, 2, kSparks); a.li(20, 0);
    a.label("ds_lp");
    a.lwz(9, 36, 19); a.cmpwi(9, 0); a.ble("ds_nx");
    a.lfd(1, 0, 19); d2i(3, 1); a.lfd(1, 8, 19); d2i(4, 1);
    a.cmpwi(3, 1); a.blt("ds_nx"); a.cmpwi(3, static_cast<int16_t>(kW - 3)); a.bgt("ds_nx");
    a.cmpwi(4, 1); a.blt("ds_nx"); a.cmpwi(4, static_cast<int16_t>(kH - 3)); a.bgt("ds_nx");
    a.lwz(21, 32, 19);
    mullw(17, 4, 15); a.add(17, 14, 17); a.slwi(23, 3, 2); stwx(21, 17, 23);
    a.addi(23, 23, 4); stwx(21, 17, 23);
    a.add(17, 17, 15); stwx(21, 17, 23);
    a.addi(23, 23, -4); stwx(21, 17, 23);
    a.label("ds_nx"); a.addi(19, 19, 40); a.addi(20, 20, 1); a.cmpwi(20, kSpkN); a.blt("ds_lp");

    // 7. Blit GWorld 2x to window via CopyBits
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Measure MIPS & draw bottom HUD bar
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("sn_us"); a.li(3, 1); a.label("sn_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1000, 0x1800, 0x2400);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kScore, 2); a.lwz(6, kLen, 2);
    a.lwz(7, kCurArena, 2); a.mulli(7, 7, 12); a.addi(9, 2, kArenaNameC); a.add(7, 9, 7);
    a.lwz(8, kAutoAI, 2); a.cmpwi(8, 0); a.bne("sn_ao"); a.addi(8, 2, kStrOffC); a.b("sn_ag");
    a.label("sn_ao"); a.addi(8, 2, kStrOnC);
    a.label("sn_ag");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("snh_ok"); a.li(3, 76); a.label("snh_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("snh_cp"); a.cmpw(4, 3); a.bge("snh_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("snh_cp");
    a.label("snh_dr");
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x4000, 0xF800, 0xC800);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRGB(0x1000, 0x1600, 0x2400);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    a.lwz(18, kCurArena, 2);
    for (int i = 0; i < 6; ++i) {
        if (i < 3) {
            std::string offLbl = "snb_o" + std::to_string(i), txtLbl = "snb_t" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x2800, 0xE800, 0xA800); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1800, 0x1000); a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x1E00, 0x2A00, 0x4000); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xD800, 0xF000, 0xFF00);
            a.label(txtLbl);
        } else if (i == 3) {
            a.lwz(3, kAutoAI, 2); a.cmpwi(3, 0); a.beq("snb_aof");
            setRGB(0x1800, 0xB800, 0xD800); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0600, 0x1600, 0x1E00); a.b("snb_at");
            a.label("snb_aof");
            setRGB(0x1E00, 0x3000, 0x4400); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x4000, 0xF800, 0xD800);
            a.label("snb_at");
        } else if (i == 4) {
            a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.beq("snb_pof");
            setRGB(0xF000, 0xB000, 0x2800); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x1800, 0x1000, 0x0400); a.b("snb_pt");
            a.label("snb_pof");
            setRGB(0x1E00, 0x3000, 0x4400); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x4000, 0xF800, 0xD800);
            a.label("snb_pt");
        } else {
            setRGB(0x1E00, 0x3000, 0x4400); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x4000, 0xF800, 0xD800);
        }
        a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
        a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        setRGB(0x3800, 0x7000, 0x8800);
        frameRect(kBL[i], 5, kBR[i], 24);
    }
    setRGB(0x2800, 0xC800, 0xA800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Neon Snake & Maze Nibbles (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

} // namespace mac
