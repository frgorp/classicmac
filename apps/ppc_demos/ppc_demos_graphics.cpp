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

// =========================================================================
// Built-in Native 32-bit Big-Endian PowerPC FPU Showcase: Mandelbrot (PPC)!
// =========================================================================
bool buildMandelbrotPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    struct Imp { const char* name; uint8_t cls; };
    const std::vector<Imp> imps = {
        {"InitGraf",         kPEFTVectorSymbol}, // 0
        {"InitFonts",        kPEFTVectorSymbol}, // 1
        {"InitWindows",      kPEFTVectorSymbol}, // 2
        {"InitMenus",        kPEFTVectorSymbol}, // 3
        {"InitCursor",       kPEFTVectorSymbol}, // 4
        {"NewMenu",          kPEFTVectorSymbol}, // 5
        {"AppendMenu",       kPEFTVectorSymbol}, // 6
        {"InsertMenu",       kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",      kPEFTVectorSymbol}, // 8
        {"MenuSelect",       kPEFTVectorSymbol}, // 9
        {"MenuKey",          kPEFTVectorSymbol}, // 10
        {"HiliteMenu",       kPEFTVectorSymbol}, // 11
        {"NewCWindow",       kPEFTVectorSymbol}, // 12
        {"SetPort",          kPEFTVectorSymbol}, // 13
        {"SetRect",          kPEFTVectorSymbol}, // 14
        {"EraseRect",        kPEFTVectorSymbol}, // 15
        {"FrameRoundRect",   kPEFTVectorSymbol}, // 16
        {"MoveTo",           kPEFTVectorSymbol}, // 17
        {"LineTo",           kPEFTVectorSymbol}, // 18
        {"TextFont",         kPEFTVectorSymbol}, // 19
        {"TextSize",         kPEFTVectorSymbol}, // 20
        {"DrawString",       kPEFTVectorSymbol}, // 21
        {"WaitNextEvent",    kPEFTVectorSymbol}, // 22
        {"BeginUpdate",      kPEFTVectorSymbol}, // 23
        {"EndUpdate",        kPEFTVectorSymbol}, // 24
        {"FindWindow",       kPEFTVectorSymbol}, // 25
        {"GlobalToLocal",    kPEFTVectorSymbol}, // 26
        {"DragWindow",       kPEFTVectorSymbol}, // 27
        {"TrackGoAway",      kPEFTVectorSymbol}, // 28
        {"TrackBox",         kPEFTVectorSymbol}, // 29
        {"ZoomWindow",       kPEFTVectorSymbol}, // 30
        {"ExitToShell",      kPEFTVectorSymbol}, // 31
        {"NewHandle",        kPEFTVectorSymbol}, // 32
        {"BlockMove",        kPEFTVectorSymbol}, // 33
        {"NewGWorld",        kPEFTVectorSymbol}, // 34
        {"GetGWorldPixMap",  kPEFTVectorSymbol}, // 35
        {"GetPixBaseAddr",   kPEFTVectorSymbol}, // 36
        {"CopyBits",         kPEFTVectorSymbol}, // 37
        {"Microseconds",     kPEFTVectorSymbol}, // 38
        {"sprintf",          kPEFTVectorSymbol}, // 39
        {"strlen",           kPEFTVectorSymbol}, // 40
        {"qd",               kPEFDataSymbol},    // 41
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // Fractal internal resolution: 320x240 (4:3), scaled crisply into 640x480+ window via CopyBits!
    constexpr int16_t kFracW = 320;
    constexpr int16_t kFracH = 240;
    constexpr int16_t kHudH  = 28;

    // Data Section Layout (RTOC = r2)
    constexpr int16_t kCurCxOff    = 200; // double: center X (-0.5)
    constexpr int16_t kCurCyOff    = 208; // double: center Y (0.0)
    constexpr int16_t kCurScaleOff = 216; // double: width in complex plane (3.2)
    constexpr int16_t kInitCxOff   = 224;
    constexpr int16_t kInitCyOff   = 232;
    constexpr int16_t kInitScOff   = 240;
    constexpr int16_t kFourOff     = 248; // 4.0
    constexpr int16_t kTwoOff      = 256; // 2.0
    constexpr int16_t kHalfOff     = 264; // 0.5
    constexpr int16_t kZeroOff     = 272; // 0.0
    constexpr int16_t kAspectOff   = 280; // 0.75
    constexpr int16_t kInvWOff     = 288; // 1.0 / 320.0
    constexpr int16_t kInvHOff     = 296; // 1.0 / 240.0
    constexpr int16_t kIntBiasOff  = 304; // 0x4330000080000000 (2^52 + 2^31)
    constexpr int16_t kIntTmpOff   = 312; // 8-byte int->double conversion slot
    constexpr int16_t kEvtOff      = 320; // EventRecord (16B)
    constexpr int16_t kSrcRectOff  = 336; // Rect (8B)
    constexpr int16_t kDstRectOff  = 344; // Rect (8B)
    constexpr int16_t kPtOff       = 352; // Point (4B)
    constexpr int16_t kHitWinOff   = 356; // WindowPtr (4B)
    constexpr int16_t kGwOutOff    = 360; // GWorldPtr (4B)
    constexpr int16_t kT0Off       = 368; // UnsignedWide (8B)
    constexpr int16_t kT1Off       = 376; // UnsignedWide (8B)
    constexpr int16_t kClutsOff    = 384; // 4 x CTabHandle (16B)
    constexpr int16_t kHudBufOff   = 416; // 128B Pascal string buffer
    constexpr int16_t kJuliaOff    = 544; // word: 0 = Mandelbrot, 1 = Julia set
    constexpr int16_t kCycleOff    = 548; // word: palette color cycling animation on/off
    constexpr int16_t kJrOff       = 552; // double: Julia c (real)
    constexpr int16_t kJiOff       = 560; // double: Julia c (imag)
    constexpr int16_t kJInitCxOff  = 568; // double: Julia default center X (0.0)
    constexpr int16_t kJInitScOff  = 576; // double: Julia default width (3.0)
    constexpr int16_t kTmpEntryOff = 584; // 8B ColorSpec scratch for palette rotation
    constexpr int16_t kStatusH     = 20;  // bottom status bar (zoom / center / timing)

    std::vector<uint8_t> data(592, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    putDouble(kCurCxOff,    -0.5);
    putDouble(kCurCyOff,     0.0);
    putDouble(kCurScaleOff,  3.2);
    putDouble(kInitCxOff,   -0.5);
    putDouble(kInitCyOff,    0.0);
    putDouble(kInitScOff,    3.2);
    putDouble(kFourOff,      4.0);
    putDouble(kTwoOff,       2.0);
    putDouble(kHalfOff,      0.5);
    putDouble(kZeroOff,      0.0);
    putDouble(kAspectOff,    0.75);
    putDouble(kInvWOff,      1.0 / static_cast<double>(kFracW));
    putDouble(kInvHOff,      1.0 / static_cast<double>(kFracH));
    putDouble(kJrOff,       -0.8);
    putDouble(kJiOff,        0.156);
    putDouble(kJInitCxOff,   0.0);
    putDouble(kJInitScOff,   3.0);
    {
        uint64_t biasBits = 0x4330000080000000ULL;
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(kIntBiasOff + i)] = static_cast<uint8_t>((biasBits >> (56 - i * 8)) & 0xFFu);
        }
    }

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

    int16_t sTitle    = addPStr("Mandelbrot (PowerPC IEEE-754 FPU Showcase)");
    int16_t sMApple   = addPStr("\x14");
    int16_t sMAppleIt = addPStr("About Mandelbrot (PPC)...");
    int16_t sMFile    = addPStr("File");
    int16_t sMFileIt  = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMView    = addPStr("View");
    int16_t sMViewIt  = addPStr("Cycle Palette/P;Zoom Out/-;Julia Set/J;Color Cycling/C");
    int16_t sBPal     = addPStr("Palette (P)");
    int16_t sBReset   = addPStr("Reset (R)");
    int16_t sBOut     = addPStr("Zoom Out (-)");
    int16_t sBJuliaOn = addPStr("Julia: On");
    int16_t sBJuliaOff= addPStr("Julia: Off");
    int16_t sBCycOn   = addPStr("Cycle: On");
    int16_t sBCycOff  = addPStr("Cycle: Off");
    int16_t cFmt      = addCStr("%s | %s%s | Zoom %dx | %dms (%d FPS) | Center %.6f, %+.6fi | Click:Zoom In  Shift-Click:Zoom Out");
    int16_t cModeM    = addCStr("Mandelbrot z^2+c");
    int16_t cModeJ    = addCStr("Julia c=-0.8+0.156i");
    int16_t cCycling  = addCStr(" (cycling)");
    int16_t cEmpty    = addCStr("");
    int16_t cPal0     = addCStr("Electric");
    int16_t cPal1     = addCStr("Solar Fire");
    int16_t cPal2     = addCStr("Emerald");
    int16_t cPal3     = addCStr("Rainbow");

    // Append 4 complete 256-entry Mac ColorTables (2056 bytes each = 8224 bytes)
    while (data.size() & 7u) data.push_back(0);
    int16_t clutDataOff[4] = {};
    for (int pIdx = 0; pIdx < 4; ++pIdx) {
        clutDataOff[pIdx] = static_cast<int16_t>(data.size());
        pushPEFBE32(data, static_cast<uint32_t>(0x00001100u + pIdx)); // unique ctSeed
        pushPEFBE16(data, 0u);   // ctFlags
        pushPEFBE16(data, 255u); // ctSize (256 entries)
        for (int i = 0; i < 256; ++i) {
            uint8_t r = 0, g = 0, b = 0;
            if (i > 0) {
                double t = static_cast<double>(i) / 255.0;
                double pi2 = 6.283185307179586;
                if (pIdx == 0) { // Electric Ultra-Fractal Blue -> Cyan -> Gold -> White
                    r = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.62))), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.78))), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.96))), 0.0, 255.0));
                } else if (pIdx == 1) { // Solar Fire: Black -> Crimson -> Orange -> Gold -> White
                    r = static_cast<uint8_t>(std::clamp(255.0 * std::min(1.0, t * 2.6), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.28) * 1.8), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.68) * 3.1), 0.0, 255.0));
                } else if (pIdx == 2) { // Emerald & Cyan Aurora
                    r = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.55) * 2.1), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.15 + 0.85 * std::sin(t * 3.14159265 * 0.85)), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.25 + 0.75 * std::sin(t * 3.14159265 * 0.65 + 0.3)), 0.0, 255.0));
                } else { // Classic Macintosh Rainbow Spectrum
                    r = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 0.0)), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 2.094)), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 4.188)), 0.0, 255.0));
                }
            }
            pushPEFBE16(data, static_cast<uint16_t>(i));
            pushPEFBE16(data, static_cast<uint16_t>(r * 257u));
            pushPEFBE16(data, static_cast<uint16_t>(g * 257u));
            pushPEFBE16(data, static_cast<uint16_t>(b * 257u));
        }
    }

    // Emit genuine 32-bit Big-Endian PowerPC FPU code!
    // Non-volatile register map:
    //   r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase
    //   r24 = gwPtr,  r25 = gwPixMapH, r26 = pixBaseAddr
    //   r27 = palIdx (0..3), r28 = zoomFactor (1,2,4,...)
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    a.lwz(23, impOff(41), 2); // qdBase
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
    addMenu(130, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // Allocate 4 CTabHandles & copy our 4 smooth 256-entry ColorTables into Mac heap
    for (int pIdx = 0; pIdx < 4; ++pIdx) {
        a.li(3, 2056);
        a.callTVector(impOff(32)); // NewHandle(2056) -> r3 = h
        a.stw(3, static_cast<int16_t>(kClutsOff + pIdx * 4), 2);
        a.lwz(4, 0, 3);            // *h (master ptr)
        a.addi(3, 2, clutDataOff[pIdx]);
        a.li(5, 2056);
        a.callTVector(impOff(33)); // BlockMove(src, dst, 2056)
    }

    // Create 8-bit 320x240 offscreen GWorld with Palette 0
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kFracW); a.li(7, kFracH);
    a.callTVector(impOff(14)); // SetRect(&srcRect, 0, 0, 320, 240)
    a.addi(3, 2, kGwOutOff);
    a.li(4, 8);
    a.addi(5, 2, kSrcRectOff);
    a.lwz(6, kClutsOff, 2);
    a.li(7, 0);
    a.li(8, 0);
    a.callTVector(impOff(34)); // NewGWorld(&gw, 8, &srcRect, clut0, 0, 0)
    a.lwz(24, kGwOutOff, 2);
    a.mr(3, 24); a.callTVector(impOff(35)); // GetGWorldPixMap -> r25
    a.mr(25, 3);
    a.mr(3, 25); a.callTVector(impOff(36)); // GetPixBaseAddr -> r26
    a.mr(26, 3);

    // Compute window size from screenBits.bounds (fits 640x480 OR 1024x684 cleanly!)
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40); // winW
    a.addi(22, 30, -64); // winH
    a.cmpwi(21, 640); a.ble("w_ok"); a.li(21, 640); a.label("w_ok");
    a.cmpwi(22, 508); a.ble("h_ok"); a.li(22, 508); a.label("h_ok");

    // Center horizontally: left = (screenW - winW)/2, top = 46
    a.subf(3, 21, 29);
    a.srwi(3, 3, 1); // r3 = left
    a.add(6, 3, 21); // r6 = right
    a.addi(7, 22, 46); // r7 = bottom
    a.mr(4, 3);
    a.li(5, 46);
    a.addi(3, 2, kDstRectOff);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0); a.addi(4, 2, kDstRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow -> r20
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    a.li(27, 0); // palIdx = 0 (Electric)
    a.li(28, 1); // zoomFactor = 1

    // =========================================================================
    // COMPUTE MANDELBROT FRACTAL USING GENUINE IEEE-754 PPC FPU INSTRUCTIONS!
    // =========================================================================
    a.label("compute_fractal");
    a.addi(3, 2, kT0Off); a.callTVector(impOff(38)); // Microseconds(&t0)

    // Load IEEE-754 FPU constants:
    //   f1 = curScale, f2 = 2.0, f3 = 0.5, f4 = 4.0, f5 = 0.0
    //   f14 = dx = curScale / 320.0
    //   f15 = dy = (curScale * 0.75) / 240.0
    //   f16 = xMin = curCx - curScale * 0.5
    //   f17 = yMin = curCy - (curScale * 0.75) * 0.5
    a.lfd(1,  kCurScaleOff, 2);
    a.lfd(2,  kTwoOff,      2);
    a.lfd(3,  kHalfOff,     2);
    a.lfd(4,  kFourOff,     2);
    a.lfd(5,  kZeroOff,     2);
    a.lfd(18, kInvWOff,     2);
    a.lfd(19, kInvHOff,     2);
    a.lfd(20, kAspectOff,   2);
    a.lfd(21, kCurCxOff,    2);
    a.lfd(22, kCurCyOff,    2);

    a.fmul(14, 1, 18);   // f14 = dx = scale * (1/320)
    a.fmul(23, 1, 20);   // f23 = scaleY = scale * 0.75
    a.fmul(15, 23, 19);  // f15 = dy = scaleY * (1/240)
    a.fmul(24, 1, 3);    // halfW = scale * 0.5
    a.fsub(16, 21, 24);  // f16 = xMin = curCx - halfW
    a.fmul(24, 23, 3);   // halfH = scaleY * 0.5
    a.fsub(17, 22, 24);  // f17 = yMin = curCy - halfH

    // Outer loop: r5 = py (0..239), f7 = cy, r6 = dstPtr (starts at pixBaseAddr)
    // r12 = Julia flag; f24/f25 = additive c (pixel for Mandelbrot, constant for Julia); f26/f27 = Julia c
    a.lwz(12, kJuliaOff, 2);
    a.lfd(26, kJrOff, 2);
    a.lfd(27, kJiOff, 2);
    a.mr(6, 26);         // r6 = pixBaseAddr
    a.fmr(7, 17);        // f7 = cy = yMin
    a.li(5, kFracH);     // row counter = 240

    a.label("row_loop");
    a.fmr(6, 16);        // f6 = cx = xMin
    a.li(7, kFracW);     // col counter = 320

    a.label("col_loop");
    // Mandelbrot: z0 = 0, c = pixel   |   Julia: z0 = pixel, c = constant (f26, f27)
    a.cmpwi(12, 0);
    a.beq("mand_init");
    a.fmr(8, 6); a.fmr(9, 7); a.fmr(24, 26); a.fmr(25, 27);
    a.b("iter_init");
    a.label("mand_init");
    a.fmr(8, 5);         // zx = 0.0
    a.fmr(9, 5);         // zy = 0.0
    a.fmr(24, 6); a.fmr(25, 7);
    a.label("iter_init");
    a.li(8, 64);
    a.mtctr(8);
    a.li(9, 0);          // iter = 0

    a.label("iter_loop");
    a.fmul(10, 8, 8);        // f10 = zx^2
    a.fmul(11, 9, 9);        // f11 = zy^2
    a.fadd(12, 10, 11);      // f12 = zx^2 + zy^2
    a.fcmpu(0, 12, 4);       // > 4.0?
    a.bgt("iter_escaped");
    a.fmul(13, 8, 9);        // f13 = zx * zy
    a.fmadd(9, 13, 2, 25);   // f9  = zy = 2*zx*zy + c.y  (REAL PPC FMA!)
    a.fsub(8, 10, 11);       // f8  = zx^2 - zy^2
    a.fadd(8, 8, 24);        // f8  = zx = zx^2 - zy^2 + c.x
    a.addi(9, 9, 1);         // ++iter
    a.bdnz("iter_loop");

    // Inside Mandelbrot set -> color index 0 (velvet black)
    a.li(10, 0);
    a.b("store_px");

    a.label("iter_escaped");
    // Escaped at iter (0..63) -> smooth color index 1 + iter*4 (1..253)
    a.slwi(10, 9, 2);
    a.addi(10, 10, 1);

    a.label("store_px");
    a.stb(10, 0, 6);
    a.addi(6, 6, 1);
    a.fadd(6, 6, 14);    // cx += dx
    a.addi(7, 7, -1);
    a.cmpwi(7, 0);
    a.bne("col_loop");

    a.fadd(7, 7, 15);    // cy += dy
    a.addi(5, 5, -1);
    a.cmpwi(5, 0);
    a.bne("row_loop");

    // Measure elapsed microseconds -> dtMs (r29) & fps (r30)
    a.addi(3, 2, kT1Off); a.callTVector(impOff(38)); // Microseconds(&t1)
    a.lwz(3, static_cast<int16_t>(kT0Off + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1Off + 4), 2);
    a.subf(3, 3, 4);     // dtUs = t1.lo - t0.lo
    a.li(4, 1000);
    a.divw(29, 3, 4);    // r29 = dtMs
    a.cmpwi(29, 1); a.bge("ms_ok"); a.li(29, 1); a.label("ms_ok");
    a.li(3, 1000);
    a.divw(30, 3, 29);   // r30 = fps

    // =========================================================================
    // BLIT FRACTAL + DRAW HUD TOOLBAR (no fractal recompute needed on palette change!)
    // =========================================================================
    a.label("blit_and_hud");
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort(winPtr)

    // Install active palette CTabHandle into gwPixMap->pmTable (+42)
    a.slwi(3, 27, 2);
    a.addi(4, 2, kClutsOff);
    a.lwzx(5, 4, 3);     // r5 = clutHandles[palIdx]
    a.lwz(6, 0, 25);     // *gwPixMapH
    a.stw(5, 42, 6);     // pm->pmTable = clutHandles[palIdx]

    // Draw HUD Toolbar (0, 0, winW, kHudH)
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kHudH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(15)); // EraseRect

    a.li(3, 3); a.callTVector(impOff(19));  // TextFont(Geneva)
    a.li(3, 12); a.callTVector(impOff(20));
    auto drawBtn = [&](int16_t l, int16_t r, int16_t lbl) {
        a.addi(3, 2, kDstRectOff); a.li(4, l); a.li(5, 4); a.li(6, r); a.li(7, 22);
        a.callTVector(impOff(14));
        a.addi(3, 2, kDstRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(16));
        a.li(3, static_cast<int16_t>(l + 6)); a.li(4, 16); a.callTVector(impOff(17));
        a.addi(3, 2, lbl); a.callTVector(impOff(21));
    };
    drawBtn(6,   82, sBPal);
    drawBtn(88, 154, sBReset);
    drawBtn(160, 242, sBOut);
    auto drawBtnReg = [&](int16_t l, int16_t r, uint32_t lblReg) {
        a.addi(3, 2, kDstRectOff); a.li(4, l); a.li(5, 4); a.li(6, r); a.li(7, 22);
        a.callTVector(impOff(14));
        a.addi(3, 2, kDstRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(16));
        a.li(3, static_cast<int16_t>(l + 6)); a.li(4, 16); a.callTVector(impOff(17));
        a.mr(3, lblReg); a.callTVector(impOff(21));
    };
    a.lwz(3, kJuliaOff, 2);
    a.addi(31, 2, sBJuliaOff);
    a.cmpwi(3, 0); a.beq("lbl_j_off"); a.addi(31, 2, sBJuliaOn); a.label("lbl_j_off");
    drawBtnReg(248, 318, 31);
    a.lwz(3, kCycleOff, 2);
    a.addi(31, 2, sBCycOff);
    a.cmpwi(3, 0); a.beq("lbl_c_off"); a.addi(31, 2, sBCycOn); a.label("lbl_c_off");
    drawBtnReg(324, 396, 31);

    // Bottom status bar (0, winH - kStatusH, winW, winH): mode | palette | zoom | timing | center
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.addi(5, 22, static_cast<int16_t>(-kStatusH)); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(15)); // EraseRect
    a.li(3, 0); a.addi(4, 22, static_cast<int16_t>(-kStatusH)); a.callTVector(impOff(17));
    a.mr(3, 21); a.addi(4, 22, static_cast<int16_t>(-kStatusH)); a.callTVector(impOff(18));
    a.lwz(3, kJuliaOff, 2);
    a.addi(5, 2, cModeM);
    a.cmpwi(3, 0); a.beq("st_mode"); a.addi(5, 2, cModeJ); a.label("st_mode");
    a.addi(6, 2, cPal0);
    a.cmpwi(27, 1); a.bne("pn_not1"); a.addi(6, 2, cPal1); a.label("pn_not1");
    a.cmpwi(27, 2); a.bne("pn_not2"); a.addi(6, 2, cPal2); a.label("pn_not2");
    a.cmpwi(27, 3); a.bne("pn_not3"); a.addi(6, 2, cPal3); a.label("pn_not3");
    a.lwz(3, kCycleOff, 2);
    a.addi(7, 2, cEmpty);
    a.cmpwi(3, 0); a.beq("st_cyc"); a.addi(7, 2, cCycling); a.label("st_cyc");
    // sprintf(hudBuf+1, fmt, mode, pal, cyc, zoom, ms, fps, (double)cx, (double)cy)
    a.mr(8, 28);
    a.mr(9, 29);
    a.mr(10, 30);
    a.lfd(1, kCurCxOff, 2);
    a.lfd(2, kCurCyOff, 2);
    a.fsub(3, 2, 2); // f3 = +0.0
    a.fsub(2, 3, 2); // f2 = 0 - cy: display imaginary axis upward (screen y grows downward), never "-0.000000"
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.addi(4, 2, cFmt);
    a.callTVector(impOff(39)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.callTVector(impOff(40)); // strlen
    a.cmpwi(3, 126); a.ble("st_len_ok"); a.li(3, 126); a.label("st_len_ok");
    a.stb(3, kHudBufOff, 2);
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(17));
    a.addi(3, 2, kHudBufOff); a.callTVector(impOff(21)); // DrawString

    // Divider line at y = kHudH - 1
    a.li(3, 0); a.li(4, static_cast<int16_t>(kHudH - 1)); a.callTVector(impOff(17));
    a.mr(3, 21); a.li(4, static_cast<int16_t>(kHudH - 1)); a.callTVector(impOff(18));

    // CopyBits(gw + 2, winPtr + 2, &srcRect(0,0,320,240), &dstRect(0,kHudH,winW,winH), srcCopy, 0)
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kFracW); a.li(7, kFracH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.li(5, kHudH); a.mr(6, 21); a.addi(7, 22, static_cast<int16_t>(-kStatusH));
    a.callTVector(impOff(14));
    a.addi(3, 24, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff);
    a.addi(6, 2, kDstRectOff);
    a.li(7, 0); // srcCopy
    a.li(8, 0);
    a.callTVector(impOff(37)); // CopyBits!

    // =========================================================================
    // EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 2); a.li(6, 0);
    a.callTVector(impOff(22)); // WaitNextEvent
    a.cmpwi(3, 0); a.beq("ev_idle");

    a.lhz(3, kEvtOff + 0, 2); // evt.what
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(23)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(24)); // EndUpdate
    a.b("blit_and_hud");

    a.label("ev_keydown");
    a.lwz(3, kEvtOff + 2, 2);
    a.andi_(3, 3, 0x00FFu);
    a.lhz(4, kEvtOff + 14, 2);
    a.andi_(4, 4, 0x0100u);
    a.cmpwi(4, 0);
    a.beq("key_plain");
    a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0);
    a.bne("dispatch_menu");
    a.b("ev_loop");

    a.label("key_plain");
    a.cmpwi(3, 'p'); a.beq("act_palette");
    a.cmpwi(3, 'P'); a.beq("act_palette");
    a.cmpwi(3, 'r'); a.beq("act_reset");
    a.cmpwi(3, 'R'); a.beq("act_reset");
    a.cmpwi(3, '-'); a.beq("act_zoomout");
    a.cmpwi(3, 'j'); a.beq("act_julia");
    a.cmpwi(3, 'J'); a.beq("act_julia");
    a.cmpwi(3, 'c'); a.beq("act_cycle");
    a.cmpwi(3, 'C'); a.beq("act_cycle");
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 'Q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2);
    a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(25)); // FindWindow
    a.mr(5, 3);
    a.cmpwi(5, 1); a.beq("do_menu");
    a.cmpwi(5, 6); a.beq("do_goaway");
    a.cmpwi(5, 4); a.beq("do_drag");
    a.cmpwi(5, 7); a.beq("do_zoom");
    a.cmpwi(5, 8); a.beq("do_zoom");
    a.cmpwi(5, 3); a.bne("ev_loop");

    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvtOff + 10, 2); a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff); a.callTVector(impOff(26)); // GlobalToLocal
    a.lha(4, kPtOff + 0, 2); // localY
    a.lha(3, kPtOff + 2, 2); // localX

    // HUD Toolbar buttons (localY < kHudH)?
    a.cmpwi(4, kHudH); a.bge("click_fractal");
    a.cmpwi(3, 85);  a.blt("act_palette");
    a.cmpwi(3, 157); a.blt("act_reset");
    a.cmpwi(3, 245); a.blt("act_zoomout");
    a.cmpwi(3, 321); a.blt("act_julia");
    a.cmpwi(3, 399); a.blt("act_cycle");
    a.b("ev_loop");

    // Click inside fractal -> 2x zoom centered at clicked complex coordinate!
    // Uses classic Apple PPC IEEE-754 int->double bias conversion (0x43300000 ^ 0x80000000)
    a.label("click_fractal");
    // Ignore clicks on the bottom status bar
    a.addi(5, 22, static_cast<int16_t>(-kStatusH));
    a.cmpw(4, 5); a.bge("ev_loop");
    // localX in r3, fracY = localY - kHudH in r4, fracH = winH - kHudH - kStatusH in r5
    a.addi(4, 4, static_cast<int16_t>(-kHudH));
    a.addi(5, 22, static_cast<int16_t>(-(kHudH + kStatusH)));
    a.lfd(10, kIntBiasOff, 2);
    a.lis(6, 0x4330);
    a.stw(6, kIntTmpOff, 2);

    auto intRegToFpr = [&](uint32_t gprIn, uint32_t fprOut) {
        a.xoris(7, gprIn, 0x8000u);
        a.stw(7, static_cast<int16_t>(kIntTmpOff + 4), 2);
        a.lfd(fprOut, kIntTmpOff, 2);
        a.fsub(fprOut, fprOut, 10);
    };
    intRegToFpr(3,  1); // f1 = (double)localX
    intRegToFpr(21, 2); // f2 = (double)winW
    intRegToFpr(4,  3); // f3 = (double)fracY
    intRegToFpr(5,  4); // f4 = (double)fracH

    a.lfd(5, kCurCxOff,    2);
    a.lfd(6, kCurCyOff,    2);
    a.lfd(7, kCurScaleOff, 2);
    a.lfd(8, kHalfOff,     2);
    a.lfd(9, kAspectOff,   2);

    // newCx = curCx + (localX/winW - 0.5) * curScale
    a.fdiv(1, 1, 2); a.fsub(1, 1, 8); a.fmadd(5, 1, 7, 5);
    // newCy = curCy + (fracY/fracH - 0.5) * (curScale * 0.75)
    a.fdiv(3, 3, 4); a.fsub(3, 3, 8); a.fmul(11, 7, 9); a.fmadd(6, 3, 11, 6);
    // newScale = curScale * 0.5 (click) or * 2.0 (Shift+click zooms OUT around the clicked point)
    a.lhz(3, kEvtOff + 14, 2);
    a.andi_(3, 3, 0x0200u);
    a.cmpwi(3, 0);
    a.bne("click_zoom_out");
    a.fmul(7, 7, 8);
    a.stfd(5, kCurCxOff,    2);
    a.stfd(6, kCurCyOff,    2);
    a.stfd(7, kCurScaleOff, 2);
    a.add(28, 28, 28); // zoomFactor *= 2
    a.b("compute_fractal");
    a.label("click_zoom_out");
    a.lfd(12, kTwoOff, 2);
    a.fmul(7, 7, 12);
    a.stfd(5, kCurCxOff,    2);
    a.stfd(6, kCurCyOff,    2);
    a.stfd(7, kCurScaleOff, 2);
    a.cmpwi(28, 1); a.ble("compute_fractal");
    a.srwi(28, 28, 1);
    a.b("compute_fractal");

    // Palette color cycling: rotate CLUT entries 1..255 by one slot per idle tick (entry 0 = set interior)
    a.label("ev_idle");
    a.lwz(3, kCycleOff, 2);
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.slwi(3, 27, 2);
    a.addi(4, 2, kClutsOff);
    a.lwzx(5, 4, 3);          // r5 = active CTabHandle
    a.lwz(31, 0, 5);          // r31 = *h (ColorTable)
    a.lwz(3, 16, 31); a.stw(3, kTmpEntryOff, 2);        // save entry 1 (8 bytes @ +16)
    a.lwz(3, 20, 31); a.stw(3, static_cast<int16_t>(kTmpEntryOff + 4), 2);
    a.addi(3, 31, 24);        // src = entry 2
    a.addi(4, 31, 16);        // dst = entry 1
    a.li(5, 254 * 8);
    a.callTVector(impOff(33)); // BlockMove (overlap-safe)
    a.lwz(3, kTmpEntryOff, 2); a.stw(3, static_cast<int16_t>(8 + 255 * 8), 31);
    a.lwz(3, static_cast<int16_t>(kTmpEntryOff + 4), 2); a.stw(3, static_cast<int16_t>(8 + 255 * 8 + 4), 31);
    a.lwz(3, 0, 31); a.addi(3, 3, 1); a.stw(3, 0, 31); // bump ctSeed -> invalidate color caches
    // Mark as a device table (ctFlags bit 15) so entries are positional, not keyed by their (rotated) value field
    a.lhz(3, 4, 31); a.ori(3, 3, 0x8000u); a.sth(3, 4, 31);
    a.b("blit_and_hud");

    a.label("act_julia");
    a.lwz(3, kJuliaOff, 2);
    a.li(4, 1);
    a.cmpwi(3, 0); a.beq("julia_set"); a.li(4, 0); a.label("julia_set");
    a.stw(4, kJuliaOff, 2);
    a.b("act_reset");

    a.label("act_cycle");
    a.lwz(3, kCycleOff, 2);
    a.li(4, 1);
    a.cmpwi(3, 0); a.beq("cycle_set"); a.li(4, 0); a.label("cycle_set");
    a.stw(4, kCycleOff, 2);
    a.b("blit_and_hud");

    a.label("act_palette");
    a.addi(27, 27, 1);
    a.andi_(27, 27, 3u);
    a.b("blit_and_hud"); // Instant 60 FPS palette switch!

    a.label("act_reset");
    a.lwz(3, kJuliaOff, 2);
    a.cmpwi(3, 0);
    a.bne("reset_julia");
    a.lfd(1, kInitCxOff, 2); a.stfd(1, kCurCxOff,    2);
    a.lfd(1, kInitCyOff, 2); a.stfd(1, kCurCyOff,    2);
    a.lfd(1, kInitScOff, 2); a.stfd(1, kCurScaleOff, 2);
    a.li(28, 1);
    a.b("compute_fractal");
    a.label("reset_julia");
    a.lfd(1, kJInitCxOff, 2); a.stfd(1, kCurCxOff,    2);
    a.lfd(1, kZeroOff,    2); a.stfd(1, kCurCyOff,    2);
    a.lfd(1, kJInitScOff, 2); a.stfd(1, kCurScaleOff, 2);
    a.li(28, 1);
    a.b("compute_fractal");

    a.label("act_zoomout");
    a.cmpwi(28, 1); a.ble("ev_loop");
    a.lfd(1, kCurScaleOff, 2); a.lfd(2, kTwoOff, 2);
    a.fmul(1, 1, 2); a.stfd(1, kCurScaleOff, 2);
    a.srwi(28, 28, 1);
    a.b("compute_fractal");

    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2); a.callTVector(impOff(9));
    a.label("dispatch_menu");
    a.mr(31, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(31, 0); a.beq("ev_loop");
    a.srwi16(6, 31); a.andi_(7, 31, 0xFFFFu);
    a.cmpwi(6, 129); a.beq("m_file");
    a.cmpwi(6, 130); a.beq("m_view");
    a.b("ev_loop");
    a.label("m_file");
    a.cmpwi(7, 1); a.beq("act_reset");
    a.cmpwi(7, 3); a.beq("do_exit");
    a.b("ev_loop");
    a.label("m_view");
    a.cmpwi(7, 1); a.beq("act_palette");
    a.cmpwi(7, 2); a.beq("act_zoomout");
    a.cmpwi(7, 3); a.beq("act_julia");
    a.cmpwi(7, 4); a.beq("act_cycle");
    a.b("ev_loop");

    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(28));
    a.cmpwi(3, 0); a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(27));
    a.b("blit_and_hud");

    a.label("do_zoom");
    a.mr(31, 5);
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.mr(5, 31);
    a.callTVector(impOff(29));
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2); a.mr(4, 31); a.li(5, 1);
    a.callTVector(impOff(30));
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("blit_and_hud");

    a.label("do_exit");
    a.callTVector(impOff(31)); // ExitToShell
    a.blr();

    if (!a.resolve()) return false;

    // Assemble genuine Apple PEF ('Joy!peff', 'pwpc') binary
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

    std::vector<uint16_t> relocs = {
        0x4600u,
        static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))
    };

    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u);
    pushPEFBE32(ldr, relocInstrOff);
    pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);

    pushPEFBE32(ldr, libNameOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);

    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].cls) << 24) | (symNameOffs[i] & 0x00FFFFFFu));
    }
    pushPEFBE16(ldr, 1u); pushPEFBE16(ldr, 0u);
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
    pushPEFBE16(outDataFork, 3u);
    pushPEFBE16(outDataFork, 2u);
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

    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1);
    const std::string fragName = "Mandelbrot (PPC)";
    uint16_t memberSize = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u);
    pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); cfrg.push_back(1);
    pushPEFBE32(cfrg, 0u);
    pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u);
    pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, memberSize);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + memberSize) cfrg.push_back(0);

    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, "Mandelbrot (PPC)");
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u);
    pushPEFBE32(sizeRes, 4u * 1024u * 1024u);
    pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");

    return true;
}

// Built-in PowerPC QuickDraw Styled Text & Color Shapes Showcase
bool buildQuickDrawPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",         kPEFTVectorSymbol}, // 0
        {"InitFonts",        kPEFTVectorSymbol}, // 1
        {"InitWindows",      kPEFTVectorSymbol}, // 2
        {"InitMenus",        kPEFTVectorSymbol}, // 3
        {"InitCursor",       kPEFTVectorSymbol}, // 4
        {"NewCWindow",       kPEFTVectorSymbol}, // 5
        {"SetPort",          kPEFTVectorSymbol}, // 6
        {"SetRect",          kPEFTVectorSymbol}, // 7
        {"EraseRect",        kPEFTVectorSymbol}, // 8
        {"PaintRect",        kPEFTVectorSymbol}, // 9
        {"FrameRect",        kPEFTVectorSymbol}, // 10
        {"FrameRoundRect",   kPEFTVectorSymbol}, // 11
        {"PaintOval",        kPEFTVectorSymbol}, // 12
        {"RGBForeColor",     kPEFTVectorSymbol}, // 13
        {"TextFont",         kPEFTVectorSymbol}, // 14
        {"TextFace",         kPEFTVectorSymbol}, // 15
        {"TextSize",         kPEFTVectorSymbol}, // 16
        {"MoveTo",           kPEFTVectorSymbol}, // 17
        {"LineTo",           kPEFTVectorSymbol}, // 18
        {"DrawString",       kPEFTVectorSymbol}, // 19
        {"PenSize",          kPEFTVectorSymbol}, // 20
        {"OpenPoly",         kPEFTVectorSymbol}, // 21
        {"ClosePoly",        kPEFTVectorSymbol}, // 22
        {"PaintPoly",        kPEFTVectorSymbol}, // 23
        {"FramePoly",        kPEFTVectorSymbol}, // 24
        {"KillPoly",         kPEFTVectorSymbol}, // 25
        {"NewGWorld",        kPEFTVectorSymbol}, // 26
        {"GetGWorldPixMap",  kPEFTVectorSymbol}, // 27
        {"LockPixels",       kPEFTVectorSymbol}, // 28
        {"GetPixBaseAddr",   kPEFTVectorSymbol}, // 29
        {"GetPixRowBytes",   kPEFTVectorSymbol}, // 30
        {"CopyBits",         kPEFTVectorSymbol}, // 31
        {"NewPixPat",        kPEFTVectorSymbol}, // 32
        {"NewPixMap",        kPEFTVectorSymbol}, // 33
        {"NewHandle",        kPEFTVectorSymbol}, // 34
        {"FillCRect",        kPEFTVectorSymbol}, // 35
        {"FillCOval",        kPEFTVectorSymbol}, // 36
        {"NewPalette",       kPEFTVectorSymbol}, // 37
        {"SetPalette",       kPEFTVectorSymbol}, // 38
        {"ActivatePalette",  kPEFTVectorSymbol}, // 39
        {"AnimatePalette",   kPEFTVectorSymbol}, // 40
        {"BlockMove",        kPEFTVectorSymbol}, // 41
        {"WaitNextEvent",    kPEFTVectorSymbol}, // 42
        {"FindWindow",       kPEFTVectorSymbol}, // 43
        {"DragWindow",       kPEFTVectorSymbol}, // 44
        {"TrackGoAway",      kPEFTVectorSymbol}, // 45
        {"ExitToShell",      kPEFTVectorSymbol}, // 46
        {"qd",               kPEFDataSymbol},    // 47
    };
    auto impOff = [](int i) -> int16_t { return static_cast<int16_t>(8 + i * 4); };

    // Data section layout (RTOC + off):
    //   [8..199]:   48 import slots
    //   [208..223]: EventRecord
    //   [224..231]: scratch Rect
    //   [232..239]: srcRect
    //   [240..247]: dstRect
    //   [248..251]: hitWin
    //   [252..255]: gw32 ptr
    //   [256..259]: gw8 ptr
    //   [260..263]: gw8 pmH
    //   [264..267]: pixPatH
    //   [268..271]: starPolyH
    //   [272..275]: palH
    //   [276..279]: ctStripH (64-entry doubled rainbow CTabHandle for AnimatePalette)
    //   [280..283]: ctLiveH (32-entry rotating CTabHandle for 8-bit palette strip GWorld)
    //   [284..287]: cycleOn (1 = cycling active)
    //   [288..295]: tmpEntry (8 B)
    //   [296..343]: 6 RGBColor slots (8 B stride)
    //   [344..399]: 8x8 32-bit PixPat tile? Placed dynamically after strings (256 B)
    constexpr int16_t kEvtOff     = 208;
    constexpr int16_t kRectOff    = 224;
    constexpr int16_t kSrcRectOff = 232;
    constexpr int16_t kDstRectOff = 240;
    constexpr int16_t kHitOff     = 248;
    constexpr int16_t kGw32Off    = 252;
    constexpr int16_t kGw8Off     = 256;
    constexpr int16_t kGw8PmOff   = 260;
    constexpr int16_t kPixPatOff  = 264;
    constexpr int16_t kStarOff    = 268;
    constexpr int16_t kPalOff     = 272;
    constexpr int16_t kCtDblOff   = 276;
    constexpr int16_t kCtLiveOff  = 280;
    constexpr int16_t kCycleOff   = 284;
    constexpr int16_t kTmpEntOff  = 288;
    constexpr int16_t kRgbOff     = 296;
    static_assert(8 + 48 * 4 <= kEvtOff, "import slots overlap EventRecord");

    std::vector<uint8_t> data(352, 0);
    auto putRgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        data[off] = static_cast<uint8_t>(r >> 8); data[off + 1] = static_cast<uint8_t>(r & 0xFF);
        data[off + 2] = static_cast<uint8_t>(g >> 8); data[off + 3] = static_cast<uint8_t>(g & 0xFF);
        data[off + 4] = static_cast<uint8_t>(b >> 8); data[off + 5] = static_cast<uint8_t>(b & 0xFF);
    };
    putRgb(kRgbOff +  0, 0x0000, 0x0000, 0x0000); // Black
    putRgb(kRgbOff +  8, 0x1A1A, 0x4C4C, 0xB8B8); // Classic Mac Blue
    putRgb(kRgbOff + 16, 0xCCCC, 0x2222, 0x3333); // Crimson
    putRgb(kRgbOff + 24, 0x1E1E, 0x8888, 0x3E3E); // Emerald
    putRgb(kRgbOff + 32, 0x6666, 0x3333, 0x9999); // Royal Purple
    putRgb(kRgbOff + 40, 0xEEEE, 0x9999, 0x1111); // Amber Gold

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.push_back(static_cast<uint8_t>(s.size()));
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    int16_t sTitle   = addPStr("QuickDraw Direct-Color & Polygons Showcase (PPC)");
    int16_t sLblGW   = addPStr("32-bit GWorld (ditherCopy)");
    int16_t sLblStar = addPStr("Even-Odd Star Poly");
    int16_t sLblPat  = addPStr("32-bit PixPat Fill");
    int16_t sLblPal  = addPStr("AnimatePalette Live Color-Cycling (C: Pause/Play, P: Step, Q: Quit)");

    struct Sample { int16_t font; uint8_t face; int16_t rgbOff; int16_t y; int16_t strOff; };
    const Sample samples[] = {
        {FONT_CHICAGO, STYLE_PLAIN,                               0,  26, addPStr("Chicago 12 - Plain System Font")},
        {FONT_CHICAGO, STYLE_BOLD,                                8,  48, addPStr("Chicago 12 - Bold Face (0x01)")},
        {FONT_CHICAGO, STYLE_ITALIC,                             16,  70, addPStr("Chicago 12 - Slanted Italic (0x02)")},
        {FONT_CHICAGO, STYLE_UNDERLINE,                          24,  92, addPStr("Chicago 12 - Underlined (0x04)")},
        {FONT_CHICAGO, STYLE_OUTLINE,                             8, 116, addPStr("Chicago 12 - Hollow Outline (0x08)")},
        {FONT_CHICAGO, STYLE_SHADOW,                             32, 142, addPStr("Chicago 12 - Drop Shadow (0x10)")},
        {FONT_CHICAGO, STYLE_CONDENSE,                            0, 166, addPStr("Chicago 12 - Condensed (0x20)")},
        {FONT_CHICAGO, STYLE_EXTEND,                             16, 188, addPStr("Chicago 12 - Extended (0x40)")},
        {FONT_CHICAGO, STYLE_BOLD | STYLE_ITALIC | STYLE_UNDERLINE, 24, 212, addPStr("Bold + Italic + Underline")},
        {FONT_CHICAGO, STYLE_ITALIC | STYLE_SHADOW,              32, 238, addPStr("Italic + Drop Shadow")},
        {FONT_GENEVA,  STYLE_OUTLINE,                             8, 264, addPStr("Geneva 9 - Outline Specimen")},
        {FONT_MONACO,  STYLE_SHADOW | STYLE_UNDERLINE,            0, 286, addPStr("Monaco 9 - Shadow + Underline")},
    };

    // Embed 32-entry rainbow ColorTable entries (256 B) for initializing ctLiveH and ctDblH
    auto putBe16 = [&](uint16_t v) {
        data.push_back(static_cast<uint8_t>(v >> 8));
        data.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto putBe32 = [&](uint32_t v) {
        putBe16(static_cast<uint16_t>(v >> 16));
        putBe16(static_cast<uint16_t>(v & 0xFFFF));
    };
    auto hsvToMac16 = [](double h, double s, double v, uint16_t& outR, uint16_t& outG, uint16_t& outB) {
        double c = v * s;
        double x = c * (1.0 - std::fabs(std::fmod(h / 60.0, 2.0) - 1.0));
        double m = v - c;
        double r = 0, g = 0, b = 0;
        if (h < 60) { r = c; g = x; }
        else if (h < 120) { r = x; g = c; }
        else if (h < 180) { g = c; b = x; }
        else if (h < 240) { g = x; b = c; }
        else if (h < 300) { r = x; b = c; }
        else { r = c; b = x; }
        auto q = [](double d) { return static_cast<uint16_t>(std::clamp(d * 65535.0, 0.0, 65535.0)); };
        outR = q(r + m); outG = q(g + m); outB = q(b + m);
    };
    constexpr int kPalN = 32;
    int16_t kCtLiveDataOff = static_cast<int16_t>(data.size());
    putBe32(0x0000A700u); putBe16(0x8000u); putBe16(static_cast<uint16_t>(kPalN - 1));
    for (int i = 0; i < kPalN; ++i) {
        uint16_t rr = 0, gg = 0, bb = 0;
        hsvToMac16((360.0 * i) / kPalN, 0.92, 0.98, rr, gg, bb);
        putBe16(static_cast<uint16_t>(i)); putBe16(rr); putBe16(gg); putBe16(bb);
    }
    int16_t kCtDblDataOff = static_cast<int16_t>(data.size());
    putBe32(0x0000A701u); putBe16(0x8000u); putBe16(static_cast<uint16_t>(kPalN * 2 - 1));
    for (int i = 0; i < kPalN * 2; ++i) {
        uint16_t rr = 0, gg = 0, bb = 0;
        hsvToMac16((360.0 * (i % kPalN)) / kPalN, 0.92, 0.98, rr, gg, bb);
        putBe16(static_cast<uint16_t>(i)); putBe16(rr); putBe16(gg); putBe16(bb);
    }
    // Embed 8x8 32-bit colorful PixPat tile (256 B: diagonal blue/gold/crimson/white weave)
    int16_t kTileOff = static_cast<int16_t>(data.size());
    const uint32_t tileCols[4] = {0x001A4CB8u, 0x00EE9911u, 0x00CC2233u, 0x00F4F6FAu};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            putBe32(tileCols[((x / 2) + (y / 2)) & 3]);
        }
    }

    constexpr int16_t kWinW = 600, kWinH = 408;
    constexpr int16_t kGwW = 160, kGwH = 100;
    constexpr int16_t kStripW = 256, kStripH = 48;

    PPCAsm a;
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(23, impOff(47), 2); // &qd
    a.addi(3, 23, 202); a.callTVector(impOff(0));
    a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    // Create main color window {44, 20, 452, 620} (600x408)
    a.addi(3, 2, kRectOff); a.li(4, 20); a.li(5, 44); a.li(6, 620); a.li(7, 452);
    a.callTVector(impOff(7));
    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(5)); a.mr(20, 3);
    a.callTVector(impOff(6));

    // 1. Allocate 32-bit direct-color offscreen GWorld (160x100) and fill gradient in pure PPC asm
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH);
    a.callTVector(impOff(7));
    a.addi(3, 2, kGw32Off); a.li(4, 32); a.addi(5, 2, kSrcRectOff); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(26));
    a.lwz(3, kGw32Off, 2); a.callTVector(impOff(27)); a.mr(24, 3); // pmH
    a.mr(3, 24); a.callTVector(impOff(28));
    a.mr(3, 24); a.callTVector(impOff(29)); a.mr(25, 3); // basePtr
    a.mr(3, 24); a.callTVector(impOff(30)); a.mr(26, 3); // rowBytes

    // Fill 32-bit RGB gradient: R = x * 255 / 159, G = y * 255 / 99, B = ((x ^ y) * 3) & 255
    // Keep current row base in r27, pixel cursor in r28
    a.mr(27, 25);
    a.li(21, 0); // y
    a.label("gw32_y");
    a.mr(28, 27);
    a.li(22, 0); // x
    a.label("gw32_x");
    a.mulli(3, 22, 255); a.li(4, kGwW - 1); a.divw(3, 3, 4); // R
    a.mulli(5, 21, 255); a.li(4, kGwH - 1); a.divw(5, 5, 4); // G
    a.subf(6, 22, 21); a.cmpwi(6, 0); a.bge("gw32_bpos"); a.neg(6, 6); a.label("gw32_bpos");
    a.mulli(6, 6, 3); a.andi_(6, 6, 0xFFu); // B = abs(y - x) * 3 & 0xFF
    a.slwi(3, 3, 16); a.slwi(5, 5, 8); a.add(3, 3, 5); a.add(3, 3, 6);
    a.stw(3, 0, 28);
    a.addi(28, 28, 4);
    a.addi(22, 22, 1);
    a.cmpwi(22, kGwW); a.blt("gw32_x");
    a.add(27, 27, 26);
    a.addi(21, 21, 1);
    a.cmpwi(21, kGwH); a.blt("gw32_y");

    // 2. Build 32-entry live CTabHandle + 64-entry doubled CTabHandle & attach Palette
    a.li(3, 8 + kPalN * 8); a.callTVector(impOff(34)); a.stw(3, kCtLiveOff, 2);
    a.lwz(4, 0, 3); a.addi(3, 2, kCtLiveDataOff); a.li(5, 8 + kPalN * 8); a.callTVector(impOff(41));
    a.li(3, 8 + kPalN * 2 * 8); a.callTVector(impOff(34)); a.stw(3, kCtDblOff, 2);
    a.lwz(4, 0, 3); a.addi(3, 2, kCtDblDataOff); a.li(5, 8 + kPalN * 2 * 8); a.callTVector(impOff(41));
    a.li(3, kPalN); a.lwz(4, kCtLiveOff, 2); a.li(5, 4); a.li(6, 0);
    a.callTVector(impOff(37)); a.stw(3, kPalOff, 2); // NewPalette(32, ctLiveH, pmAnimated, 0)
    a.mr(4, 3); a.mr(3, 20); a.li(5, 1);
    a.callTVector(impOff(38)); // SetPalette(win, palH, true)

    // 3. Allocate 8-bit offscreen GWorld (256x48) filled with 32 stripes (indices 0..31)
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kStripW); a.li(7, kStripH);
    a.callTVector(impOff(7));
    a.addi(3, 2, kGw8Off); a.li(4, 8); a.addi(5, 2, kSrcRectOff); a.lwz(6, kCtLiveOff, 2); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(26));
    a.lwz(3, kGw8Off, 2); a.callTVector(impOff(27)); a.stw(3, kGw8PmOff, 2); a.mr(24, 3);
    a.mr(3, 24); a.callTVector(impOff(28));
    a.mr(3, 24); a.callTVector(impOff(29)); a.mr(25, 3);
    a.mr(3, 24); a.callTVector(impOff(30)); a.mr(26, 3);
    a.mr(27, 25); a.li(21, 0);
    a.label("gw8_y");
    a.li(22, 0);
    a.label("gw8_x");
    a.srwi(3, 22, 3); // stripe = x / 8 in 0..31
    a.stbx(3, 27, 22);
    a.addi(22, 22, 1);
    a.cmpwi(22, kStripW); a.blt("gw8_x");
    a.add(27, 27, 26); a.addi(21, 21, 1);
    a.cmpwi(21, kStripH); a.blt("gw8_y");

    // 4. Build 32-bit patType=1 8x8 PixPatHandle
    a.callTVector(impOff(32)); a.stw(3, kPixPatOff, 2); // ppH
    a.callTVector(impOff(33)); a.mr(24, 3);             // pmH
    a.li(3, 256); a.callTVector(impOff(34)); a.mr(25, 3); // dataH
    a.lwz(4, 0, 25); a.addi(3, 2, kTileOff); a.li(5, 256); a.callTVector(impOff(41));
    a.lwz(6, 0, 24); // *pmH
    a.lis(3, static_cast<int16_t>(0x8000u)); a.ori(3, 3, 32u); a.sth(3, 4, 6); // rowBytes = 0x8020
    a.li(3, 0); a.sth(3, 6, 6); a.sth(3, 8, 6); a.li(3, 8); a.sth(3, 10, 6); a.sth(3, 12, 6); // bounds {0,0,8,8}
    a.li(3, 16); a.sth(3, 30, 6); // pixelType = RGBDirect
    a.li(3, 32); a.sth(3, 32, 6); // pixelSize = 32
    a.li(3, 3);  a.sth(3, 34, 6); // cmpCount = 3
    a.li(3, 8);  a.sth(3, 36, 6); // cmpSize = 8
    a.lwz(7, kPixPatOff, 2); a.lwz(7, 0, 7); // *ppH
    a.li(3, 1); a.sth(3, 0, 7);   // patType = 1
    a.stw(24, 2, 7);              // patMap = pmH
    a.stw(25, 6, 7);              // patData = dataH

    // 5. Record self-intersecting 5-point even-odd star polygon (centered in right-middle left box)
    a.callTVector(impOff(21)); a.stw(3, kStarOff, 2); // OpenPoly
    const int16_t starPts[6][2] = {
        {398, 168}, {429, 256}, {350, 200}, {446, 200}, {367, 256}, {398, 168}
    };
    a.li(3, starPts[0][0]); a.li(4, starPts[0][1]); a.callTVector(impOff(17));
    for (int i = 1; i < 6; ++i) {
        a.li(3, starPts[i][0]); a.li(4, starPts[i][1]); a.callTVector(impOff(18));
    }
    a.callTVector(impOff(22)); // ClosePoly

    // Initialize cycling state: cycleOn = 1, r28 = shift = 0
    a.li(3, 1); a.stw(3, kCycleOff, 2);
    a.li(29, 0); // palette shift counter (preserved across event loop)

    // =========================================================================
    // FULL REDRAW
    // =========================================================================
    a.label("redraw");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kWinW); a.li(7, kWinH);
    a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(8));

    // Left panel: styled QuickDraw text specimens
    for (const auto& sp : samples) {
        a.addi(3, 2, static_cast<int16_t>(kRgbOff + sp.rgbOff)); a.callTVector(impOff(13));
        a.li(3, sp.font); a.callTVector(impOff(14));
        a.li(3, sp.face); a.callTVector(impOff(15));
        a.li(3, 16); a.li(4, sp.y); a.callTVector(impOff(17));
        a.addi(3, 2, sp.strOff); a.callTVector(impOff(19));
    }
    a.addi(3, 2, kRgbOff); a.callTVector(impOff(13));
    a.li(3, FONT_CHICAGO); a.callTVector(impOff(14));
    a.li(3, STYLE_PLAIN); a.callTVector(impOff(15));

    // Subtle divider between left text column and right graphics panels
    a.li(3, 330); a.li(4, 10); a.callTVector(impOff(17));
    a.li(3, 330); a.li(4, 294); a.callTVector(impOff(18));

    // Right-top: 32-bit GWorld blitted via Bayer ditherCopy (mode 64)
    a.li(3, 344); a.li(4, 22); a.callTVector(impOff(17));
    a.addi(3, 2, sLblGW); a.callTVector(impOff(19));
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH); a.callTVector(impOff(7));
    a.addi(3, 2, kDstRectOff); a.li(4, 344); a.li(5, 30); a.li(6, 584); a.li(7, 134); a.callTVector(impOff(7));
    a.lwz(3, kGw32Off, 2); a.addi(3, 3, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff); a.addi(6, 2, kDstRectOff);
    a.li(7, 64); // ditherCopy!
    a.li(8, 0);
    a.callTVector(impOff(31));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(10));

    // Right-middle left: even-odd 5-point star polygon (crimson fill + black 2px frame)
    a.li(3, 344); a.li(4, 158); a.callTVector(impOff(17));
    a.addi(3, 2, sLblStar); a.callTVector(impOff(19));
    a.addi(3, 2, static_cast<int16_t>(kRgbOff + 16)); a.callTVector(impOff(13));
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(23)); // PaintPoly
    a.addi(3, 2, kRgbOff); a.callTVector(impOff(13));
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(20));
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(24)); // FramePoly
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(20));

    // Right-middle right: 32-bit multi-color PixPat fill (FillCRect + FillCOval)
    a.li(3, 472); a.li(4, 158); a.callTVector(impOff(17));
    a.addi(3, 2, sLblPat); a.callTVector(impOff(19));
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 168); a.li(6, 584); a.li(7, 212); a.callTVector(impOff(7));
    a.addi(3, 2, kRectOff); a.lwz(4, kPixPatOff, 2); a.callTVector(impOff(35)); // FillCRect
    a.addi(3, 2, kRectOff); a.callTVector(impOff(10));
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 220); a.li(6, 584); a.li(7, 266); a.callTVector(impOff(7));
    a.addi(3, 2, kRectOff); a.lwz(4, kPixPatOff, 2); a.callTVector(impOff(36)); // FillCOval

    // Bottom panel caption
    a.li(3, 16); a.li(4, 314); a.callTVector(impOff(17));
    a.addi(3, 2, sLblPal); a.callTVector(impOff(19));

    // Blit palette strip (and re-run on every color-cycle tick!)
    a.label("blit_strip");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kStripW); a.li(7, kStripH); a.callTVector(impOff(7));
    a.addi(3, 2, kDstRectOff); a.li(4, 16); a.li(5, 324); a.li(6, 584); a.li(7, 376); a.callTVector(impOff(7));
    a.lwz(3, kGw8Off, 2); a.addi(3, 3, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff); a.addi(6, 2, kDstRectOff);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(31));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(10));

    // =========================================================================
    // EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 2); a.li(6, 0);
    a.callTVector(impOff(42));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvtOff, 2);
    a.cmpwi(3, 6); a.beq("redraw");
    a.cmpwi(3, 3); a.beq("do_key");
    a.cmpwi(3, 1); a.bne("ev_loop");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitOff); a.callTVector(impOff(43));
    a.cmpwi(3, 6); a.beq("do_goaway");
    a.cmpwi(3, 4); a.bne("ev_loop");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(44)); a.b("redraw");

    a.label("ev_idle");
    a.lwz(3, kCycleOff, 2);
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.label("step_cycle");
    // Rotate live CTabHandle entries 0..31 by one slot & bump ctSeed + call AnimatePalette
    a.lwz(3, kCtLiveOff, 2); a.lwz(31, 0, 3); // *ctLiveH
    a.lwz(3, 8, 31); a.stw(3, kTmpEntOff, 2);
    a.lwz(3, 12, 31); a.stw(3, static_cast<int16_t>(kTmpEntOff + 4), 2);
    a.addi(3, 31, 16); a.addi(4, 31, 8); a.li(5, (kPalN - 1) * 8);
    a.callTVector(impOff(41)); // BlockMove
    a.lwz(3, kTmpEntOff, 2); a.stw(3, static_cast<int16_t>(8 + (kPalN - 1) * 8), 31);
    a.lwz(3, static_cast<int16_t>(kTmpEntOff + 4), 2); a.stw(3, static_cast<int16_t>(8 + (kPalN - 1) * 8 + 4), 31);
    a.lwz(3, 0, 31); a.addi(3, 3, 1); a.stw(3, 0, 31); // bump ctSeed
    a.addi(29, 29, 1); a.andi_(29, 29, static_cast<uint16_t>(kPalN - 1));
    a.mr(3, 20); a.lwz(4, kCtDblOff, 2); a.mr(5, 29); a.li(6, 16); a.li(7, kPalN);
    a.callTVector(impOff(40)); // AnimatePalette(win, ctDblH, shift, 16, 32)
    a.b("blit_strip");

    a.label("do_goaway");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.callTVector(impOff(45));
    a.cmpwi(3, 0); a.bne("do_exit"); a.b("ev_loop");
    a.label("do_key");
    a.lwz(3, kEvtOff + 2, 2); a.andi_(3, 3, 0xFFu);
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.cmpwi(3, 'p'); a.beq("step_cycle");
    a.cmpwi(3, 'P'); a.beq("step_cycle");
    a.cmpwi(3, 'c'); a.beq("tog_cycle");
    a.cmpwi(3, 'C'); a.beq("tog_cycle");
    a.b("ev_loop");
    a.label("tog_cycle");
    a.lwz(3, kCycleOff, 2); a.li(4, 1);
    a.cmpwi(3, 0); a.beq("tc_set"); a.li(4, 0); a.label("tc_set");
    a.stw(4, kCycleOff, 2); a.b("ev_loop");
    a.label("do_exit");
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(25)); // KillPoly
    a.callTVector(impOff(46)); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("QuickDraw (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =========================================================================
// Built-in Native PowerPC G3 32-bit Direct Color Raytracer (PPC)!
// Genuine 32-bit Big-Endian PowerPC IEEE-754 FPU code (fmadd / fmsub / fnmsub / fsel /
// fsqrt / fdiv / fctiwz) traces reflective chrome & colored spheres with Phong specular
// highlights, hard cast shadows, 1-bounce reflections, an infinite perspective
// checkerboard floor with distance fog and a gradient sky + sun glow, directly into a
// 32-bit xRGB8888 offscreen GWorld PixMap, then blits to screen via CopyBits with
// QuickDraw ditherCopy (4x4 Bayer ordered dither + bilinear scaling) toggle!
// =========================================================================
bool buildRaytracerPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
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
        {"FrameRoundRect",  kPEFTVectorSymbol}, // 17
        {"PaintRoundRect",  kPEFTVectorSymbol}, // 18
        {"MoveTo",          kPEFTVectorSymbol}, // 19
        {"LineTo",          kPEFTVectorSymbol}, // 20
        {"RGBForeColor",    kPEFTVectorSymbol}, // 21
        {"TextFont",        kPEFTVectorSymbol}, // 22
        {"TextSize",        kPEFTVectorSymbol}, // 23
        {"DrawString",      kPEFTVectorSymbol}, // 24
        {"WaitNextEvent",   kPEFTVectorSymbol}, // 25
        {"BeginUpdate",     kPEFTVectorSymbol}, // 26
        {"EndUpdate",       kPEFTVectorSymbol}, // 27
        {"FindWindow",      kPEFTVectorSymbol}, // 28
        {"GlobalToLocal",   kPEFTVectorSymbol}, // 29
        {"DragWindow",      kPEFTVectorSymbol}, // 30
        {"TrackGoAway",     kPEFTVectorSymbol}, // 31
        {"TrackBox",        kPEFTVectorSymbol}, // 32
        {"ZoomWindow",      kPEFTVectorSymbol}, // 33
        {"GetMouse",        kPEFTVectorSymbol}, // 34
        {"Button",          kPEFTVectorSymbol}, // 35
        {"ExitToShell",     kPEFTVectorSymbol}, // 36
        {"NewGWorld",       kPEFTVectorSymbol}, // 37
        {"GetGWorldPixMap", kPEFTVectorSymbol}, // 38
        {"GetPixBaseAddr",  kPEFTVectorSymbol}, // 39
        {"CopyBits",        kPEFTVectorSymbol}, // 40
        {"Microseconds",    kPEFTVectorSymbol}, // 41
        {"sprintf",         kPEFTVectorSymbol}, // 42
        {"strlen",          kPEFTVectorSymbol}, // 43
        {"sin",             kPEFTVectorSymbol}, // 44
        {"cos",             kPEFTVectorSymbol}, // 45
        {"qd",              kPEFDataSymbol},    // 46
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // Internal 32-bit render target (scaled crisply into the window viewport by CopyBits)
    constexpr int16_t kRtW       = kRaytracerPPCRenderW; // 320
    constexpr int16_t kRtH       = kRaytracerPPCRenderH; // 200
    constexpr int16_t kToolbarH  = 30;
    constexpr int16_t kStatusH   = 20;
    constexpr int16_t kNumSph    = 5;
    constexpr int16_t kSphStride = 72;  // cx, cy, cz, r^2, 1/r, colR, colG, colB, refl
    constexpr int16_t kPresetStr = 128; // 16 doubles per lighting preset

    // ---- RTOC Data Layout (imports occupy 8..195) ----
    constexpr int16_t kZero       = 200;
    constexpr int16_t kOne        = 208;
    constexpr int16_t kHalf       = 216;
    constexpr int16_t kEps        = 224;
    constexpr int16_t kNegTiny    = 232;
    constexpr int16_t kBig        = 240;
    constexpr int16_t k255        = 248;
    constexpr int16_t kCheckBias  = 256;
    constexpr int16_t kFogK       = 264;
    constexpr int16_t kAngle      = 272;
    constexpr int16_t kInitAngle  = 280;
    constexpr int16_t kAngleStep  = 288;
    constexpr int16_t kTwoPi      = 296;
    constexpr int16_t kCosPitch   = 304;
    constexpr int16_t kSinPitch   = 312;
    constexpr int16_t kCamDist    = 320;
    constexpr int16_t kTargetY    = 328;
    constexpr int16_t kPixScale   = 336;
    constexpr int16_t kHalfW      = 344;
    constexpr int16_t kHalfH      = 352;
    constexpr int16_t kFloorRefl  = 360;
    constexpr int16_t kIntTmp     = 368;
    constexpr int16_t kDragScale  = 376;
    constexpr int16_t kIntBias    = 384;
    constexpr int16_t kIntCvt     = 392;
    constexpr int16_t kSinA       = 408;
    constexpr int16_t kEye        = 416; // 3 doubles
    constexpr int16_t kStepR      = 440; // 3 doubles
    constexpr int16_t kStepU      = 464; // 3 doubles
    constexpr int16_t kRow0       = 488; // 3 doubles
    constexpr int16_t kActL       = 512; // Active lighting block (15 doubles, mirrors preset layout)
    constexpr int16_t kActLC      = 536;
    constexpr int16_t kAmb        = 560;
    constexpr int16_t kSpecK      = 568;
    constexpr int16_t kHor        = 576;
    constexpr int16_t kSkyD       = 600;
    constexpr int16_t kSunK       = 624;
    constexpr int16_t kRayO       = 632;
    constexpr int16_t kRayD       = 656;
    constexpr int16_t kHitN       = 680;
    constexpr int16_t kHitR       = 704;
    constexpr int16_t kBase       = 728;
    constexpr int16_t kRefl       = 752;
    constexpr int16_t kHitT       = 760;
    constexpr int16_t kNdotL      = 768;
    constexpr int16_t kCosA       = 776;
    constexpr int16_t kEvt        = 784; // 16B EventRecord
    constexpr int16_t kRect       = 800;
    constexpr int16_t kSrcRect    = 808;
    constexpr int16_t kPt         = 816;
    constexpr int16_t kHitWin     = 820;
    constexpr int16_t kGwOut      = 824;
    constexpr int16_t kLastDragX  = 828;
    constexpr int16_t kT0         = 832;
    constexpr int16_t kT1         = 840;
    constexpr int16_t kRaysOff    = 852;
    constexpr int16_t kColToolbar = 856;
    constexpr int16_t kColBtnFill = 864;
    constexpr int16_t kColBtnAct  = 872;
    constexpr int16_t kColBlack   = 880;
    constexpr int16_t kColWhite   = 888;
    constexpr int16_t kColHair    = 896;
    constexpr int16_t kHudBuf     = 912; // 160B Pascal string
    constexpr int16_t kSphOff     = 1072; // 5 spheres x 72B = 360B -> 1072..1431
    constexpr int16_t kPresetOff  = 1440; // 3 presets x 128B = 384B -> 1440..1823
    constexpr int16_t kTileA      = 1824;
    constexpr int16_t kTileB      = 1848;
    constexpr int16_t kMsOff      = 1872;
    constexpr int16_t kFpsOff     = 1876;
    constexpr int16_t kMinW       = 1880;
    constexpr int16_t kRotStep    = 1888;
    constexpr int16_t kSkyMax     = 1896; // clamp for sky gradient parameter (reflections look straight up!)
    static_assert(kSphOff + kNumSph * kSphStride <= kPresetOff, "sphere table overlaps presets");
    static_assert(kPresetOff + 3 * kPresetStr <= kTileA, "presets overlap tiles");

    std::vector<uint8_t> data(1904, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    auto putU32 = [&](int16_t off, uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((v >> (24 - i * 8)) & 0xFFu);
        }
    };
    auto putRGB = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        data[static_cast<size_t>(off + 0)] = r; data[static_cast<size_t>(off + 1)] = r;
        data[static_cast<size_t>(off + 2)] = g; data[static_cast<size_t>(off + 3)] = g;
        data[static_cast<size_t>(off + 4)] = b; data[static_cast<size_t>(off + 5)] = b;
    };

    const double kPitch = 0.21;
    putDouble(kZero,      0.0);
    putDouble(kOne,       1.0);
    putDouble(kHalf,      0.5);
    putDouble(kEps,       1.0e-3);
    putDouble(kNegTiny,  -1.0e-6);
    putDouble(kBig,       1.0e30);
    putDouble(k255,       255.0);
    putDouble(kCheckBias, 4096.0);
    putDouble(kFogK,      26.0);
    putDouble(kAngle,     0.55);
    putDouble(kInitAngle, 0.55);
    putDouble(kAngleStep, 0.06);
    putDouble(kTwoPi,     6.283185307179586);
    putDouble(kCosPitch,  std::cos(kPitch));
    putDouble(kSinPitch,  std::sin(kPitch));
    putDouble(kCamDist,   7.4);
    putDouble(kTargetY,   0.85);
    putDouble(kPixScale,  2.0 * 0.56 / static_cast<double>(kRtW));
    putDouble(kHalfW,     static_cast<double>(kRtW) * 0.5 - 0.5);
    putDouble(kHalfH,     static_cast<double>(kRtH) * 0.5 - 0.5);
    putDouble(kFloorRefl, 0.18);
    putDouble(kDragScale, 0.012);
    putU32(kIntBias + 0, 0x43300000u);
    putU32(kIntBias + 4, 0x80000000u);
    putU32(kIntCvt + 0,  0x43300000u);
    putDouble(kMinW,      0.02);
    putDouble(kRotStep,   0.15);
    putDouble(kSkyMax,    1.0 / 3.2);

    putRGB(kColToolbar, 232, 232, 238);
    putRGB(kColBtnFill, 250, 250, 252);
    putRGB(kColBtnAct,   36,  98, 206);
    putRGB(kColBlack,     0,   0,   0);
    putRGB(kColWhite,   255, 255, 255);
    putRGB(kColHair,    120, 124, 134);

    // Scene: 5 spheres {center, radius, color, reflectivity}
    struct Sph { double x, y, z, r, cr, cg, cb, refl; };
    const Sph spheres[kNumSph] = {
        { 0.00, 1.00,  0.00, 1.00, 0.92, 0.93, 0.97, 0.78}, // Polished chrome centerpiece
        {-2.15, 0.65,  0.85, 0.65, 0.95, 0.17, 0.15, 0.16}, // Glossy Apple red
        { 1.95, 0.72,  1.05, 0.72, 0.16, 0.42, 0.98, 0.20}, // Cobalt blue
        { 0.70, 0.46, -1.95, 0.46, 1.00, 0.76, 0.16, 0.34}, // Gold
        {-1.05, 0.36, -1.70, 0.36, 0.22, 0.86, 0.34, 0.14}, // Emerald green
    };
    for (int i = 0; i < kNumSph; ++i) {
        int16_t b = static_cast<int16_t>(kSphOff + i * kSphStride);
        putDouble(static_cast<int16_t>(b +  0), spheres[i].x);
        putDouble(static_cast<int16_t>(b +  8), spheres[i].y);
        putDouble(static_cast<int16_t>(b + 16), spheres[i].z);
        putDouble(static_cast<int16_t>(b + 24), spheres[i].r * spheres[i].r);
        putDouble(static_cast<int16_t>(b + 32), 1.0 / spheres[i].r);
        putDouble(static_cast<int16_t>(b + 40), spheres[i].cr);
        putDouble(static_cast<int16_t>(b + 48), spheres[i].cg);
        putDouble(static_cast<int16_t>(b + 56), spheres[i].cb);
        putDouble(static_cast<int16_t>(b + 64), spheres[i].refl);
    }

    // Lighting presets: L(3, normalized), lightColor(3), ambient, specK, horizon(3), skyDelta(3), sunK
    struct Preset { double lx, ly, lz, lr, lg, lb, amb, spec, hr, hg, hb, zr, zg, zb, sun; };
    const Preset presets[3] = {
        {-0.70, 0.62,  0.30, 1.00, 0.97, 0.90, 0.22, 0.90, 0.80, 0.88, 1.00, 0.20, 0.42, 0.86, 0.55}, // Sun
        { 0.82, 0.30,  0.52, 1.00, 0.62, 0.34, 0.15, 0.80, 1.00, 0.60, 0.36, 0.16, 0.13, 0.40, 0.95}, // Sunset
        { 0.22, 1.00, -0.32, 1.00, 1.00, 1.00, 0.30, 1.00, 0.64, 0.66, 0.70, 0.15, 0.16, 0.20, 0.15}, // Studio
    };
    for (int p = 0; p < 3; ++p) {
        const Preset& s = presets[p];
        double len = std::sqrt(s.lx * s.lx + s.ly * s.ly + s.lz * s.lz);
        int16_t b = static_cast<int16_t>(kPresetOff + p * kPresetStr);
        const double vals[15] = {
            s.lx / len, s.ly / len, s.lz / len, s.lr, s.lg, s.lb, s.amb, s.spec,
            s.hr, s.hg, s.hb,
            (s.zr - s.hr) * 3.2, (s.zg - s.hg) * 3.2, (s.zb - s.hb) * 3.2, // sky gradient (scaled by view pitch)
            s.sun
        };
        for (int i = 0; i < 15; ++i) putDouble(static_cast<int16_t>(b + i * 8), vals[i]);
    }
    putDouble(kTileA + 0,  0.93); putDouble(kTileA + 8,  0.93); putDouble(kTileA + 16, 0.89);
    putDouble(kTileB + 0,  0.12); putDouble(kTileB + 8,  0.14); putDouble(kTileB + 16, 0.21);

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

    int16_t sTitle     = addPStr("Raytracer (PowerPC G3 FPU - 32-bit Direct Color)");
    int16_t sMApple    = addPStr("\x14");
    int16_t sMAppleIt  = addPStr("About Raytracer (PPC)...");
    int16_t sMFile     = addPStr("File");
    int16_t sMFileIt   = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMView     = addPStr("View");
    int16_t sMViewIt   = addPStr("Toggle Orbit/O;Cycle Lighting/L;Toggle Dither/D");
    int16_t sBOrbit    = addPStr("Orbit");
    int16_t sBLight0   = addPStr("Light: Sun");
    int16_t sBLight1   = addPStr("Light: Sunset");
    int16_t sBLight2   = addPStr("Light: Studio");
    int16_t sBDithOn   = addPStr("Dither: On");
    int16_t sBDithOff  = addPStr("Dither: Off");
    int16_t sBReset    = addPStr("Reset");
    int16_t cLight0    = addCStr("Sun");
    int16_t cLight1    = addCStr("Sunset");
    int16_t cLight2    = addCStr("Studio");
    int16_t cOn        = addCStr("On");
    int16_t cOff       = addCStr("Off");
    int16_t cHudFmt    = addCStr("%s light | Dither:%s | %dms (%d FPS) | %d rays/frame | Drag to orbit");

    // Register map (non-volatile, persistent across Toolbox calls):
    //   r16 = orbitOn, r17 = lightMode (0..2), r18 = ditherOn, r28 = dragging
    //   r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase, r24 = gwPtr, r25 = gwPixMapH, r26 = pixBase
    // Render loop scratch (no Toolbox calls inside!):
    //   r14 = bounce, r15 = hitId, r19 = rays, r29 = rows, r30 = dstPtr, r31 = cols
    //   f14..f16 = row dir, f17..f19 = column step, f20..f22 = pixel dir, f23..f25 = color acc, f26 = weight
    //   f27..f29 = hit point P
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    a.lwz(23, impOff(46), 2); // qdBase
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
    addMenu(130, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // 32-bit xRGB8888 offscreen GWorld (320 x 200)
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kGwOut); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(37)); // NewGWorld(&gw, 32, &bounds, nil, nil, 0)
    a.lwz(24, kGwOut, 2);
    a.mr(3, 24); a.callTVector(impOff(38)); a.mr(25, 3); // GetGWorldPixMap
    a.mr(3, 25); a.callTVector(impOff(39)); a.mr(26, 3); // GetPixBaseAddr

    // Window geometry: 640 x (30 + 400 + 20) on large screens, adaptive on 640x480
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40);
    a.addi(22, 30, -64);
    a.cmpwi(21, 2 * kRtW); a.ble("rt_w_ok"); a.li(21, 2 * kRtW); a.label("rt_w_ok");
    a.cmpwi(22, static_cast<int16_t>(kToolbarH + 2 * kRtH + kStatusH)); a.ble("rt_h_ok");
    a.li(22, static_cast<int16_t>(kToolbarH + 2 * kRtH + kStatusH)); a.label("rt_h_ok");
    a.subf(3, 21, 29); a.srwi(3, 3, 1);
    a.mr(4, 3); a.li(5, 44); a.add(6, 3, 21); a.addi(7, 22, 44);
    a.addi(3, 2, kRect);
    a.callTVector(impOff(14)); // SetRect
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort

    a.li(16, 1);  // orbitOn
    a.li(17, 0);  // lightMode = Sun
    a.li(18, 1);  // ditherOn
    a.li(28, 0);  // dragging

    // =========================================================================
    // RENDER FRAME (camera setup + per-pixel raytrace)
    // =========================================================================
    a.label("render_frame");
    a.addi(3, 2, kT0); a.callTVector(impOff(41)); // Microseconds(&t0)

    // Copy active lighting preset (15 doubles) -> kActL..kSunK
    a.mulli(4, 17, kPresetStr);
    a.addi(3, 2, kPresetOff);
    a.add(3, 3, 4);
    a.addi(4, 2, kActL);
    a.li(5, 15); a.mtctr(5);
    a.label("rt_preset_copy");
    a.lfd(0, 0, 3); a.stfd(0, 0, 4);
    a.addi(3, 3, 8); a.addi(4, 4, 8);
    a.bdnz("rt_preset_copy");

    // sin / cos of orbit angle via MathLib
    a.lfd(1, kAngle, 2); a.callTVector(impOff(45)); a.stfd(1, kCosA, 2);
    a.lfd(1, kAngle, 2); a.callTVector(impOff(44)); a.stfd(1, kSinA, 2);

    // Camera basis: F = (-s*cp, -sp, c*cp), R = (c, 0, s), U = (-s*sp, cp, c*sp)
    a.lfd(20, kCosA, 2); a.lfd(21, kSinA, 2);
    a.lfd(22, kCosPitch, 2); a.lfd(23, kSinPitch, 2);
    a.lfd(24, kCamDist, 2); a.lfd(25, kPixScale, 2); a.lfd(26, kTargetY, 2);
    a.fmul(1, 21, 22); a.fneg(1, 1);   // Fx
    a.fneg(2, 23);                     // Fy
    a.fmul(3, 20, 22);                 // Fz
    a.fmul(7, 21, 23); a.fneg(7, 7);   // Ux
    a.fmr(8, 22);                      // Uy
    a.fmul(9, 20, 23);                 // Uz
    // Eye = (0, ty, 0) - dist * F
    a.fmul(10, 24, 1); a.fneg(10, 10); a.stfd(10, kEye + 0, 2);
    a.fnmsub(10, 24, 2, 26);           a.stfd(10, kEye + 8, 2);
    a.fmul(10, 24, 3); a.fneg(10, 10); a.stfd(10, kEye + 16, 2);
    // StepR = R * s, StepU = U * s
    a.fmul(10, 20, 25); a.stfd(10, kStepR + 0, 2);
    a.lfd(10, kZero, 2); a.stfd(10, kStepR + 8, 2);
    a.fmul(10, 21, 25); a.stfd(10, kStepR + 16, 2);
    a.fmul(10, 7, 25);  a.stfd(10, kStepU + 0, 2);
    a.fmul(10, 8, 25);  a.stfd(10, kStepU + 8, 2);
    a.fmul(10, 9, 25);  a.stfd(10, kStepU + 16, 2);
    // Row0 = F - StepR * halfW + StepU * halfH
    a.lfd(27, kHalfW, 2); a.lfd(28, kHalfH, 2);
    for (int c = 0; c < 3; ++c) {
        a.lfd(10, static_cast<int16_t>(kStepR + c * 8), 2);
        a.lfd(11, static_cast<int16_t>(kStepU + c * 8), 2);
        a.fnmsub(12, 10, 27, static_cast<uint32_t>(1 + c));
        a.fmadd(12, 11, 28, 12);
        a.stfd(12, static_cast<int16_t>(kRow0 + c * 8), 2);
    }

    // Per-pixel raytrace loop
    a.li(19, 0);
    a.lfd(14, kRow0 + 0, 2);  a.lfd(15, kRow0 + 8, 2);  a.lfd(16, kRow0 + 16, 2);
    a.lfd(17, kStepR + 0, 2); a.lfd(18, kStepR + 8, 2); a.lfd(19, kStepR + 16, 2);
    a.mr(30, 26);
    a.li(29, kRtH);

    a.label("rt_row_loop");
    a.fmr(20, 14); a.fmr(21, 15); a.fmr(22, 16);
    a.li(31, kRtW);

    a.label("rt_pix_loop");
    // D = normalize(pixelDir) using genuine PPC fsqrt + fdiv!
    a.fmul(0, 20, 20); a.fmadd(0, 21, 21, 0); a.fmadd(0, 22, 22, 0);
    a.fsqrt(0, 0);
    a.lfd(8, kOne, 2); a.fdiv(0, 8, 0);
    a.fmul(4, 20, 0); a.fmul(5, 21, 0); a.fmul(6, 22, 0);
    a.stfd(4, kRayD + 0, 2); a.stfd(5, kRayD + 8, 2); a.stfd(6, kRayD + 16, 2);
    a.lfd(1, kEye + 0, 2); a.lfd(2, kEye + 8, 2); a.lfd(3, kEye + 16, 2);
    a.stfd(1, kRayO + 0, 2); a.stfd(2, kRayO + 8, 2); a.stfd(3, kRayO + 16, 2);
    a.lfd(23, kZero, 2); a.fmr(24, 23); a.fmr(25, 23);
    a.lfd(26, kOne, 2);
    a.li(14, 0);

    a.label("rt_bounce");
    a.lfd(1, kRayO + 0, 2); a.lfd(2, kRayO + 8, 2); a.lfd(3, kRayO + 16, 2);
    a.lfd(4, kRayD + 0, 2); a.lfd(5, kRayD + 8, 2); a.lfd(6, kRayD + 16, 2);
    a.bl("rt_isect");
    a.cmpwi(3, 0);
    a.blt("rt_miss");
    a.mr(15, 3);
    a.stfd(7, kHitT, 2);
    a.fmadd(27, 7, 4, 1); a.fmadd(28, 7, 5, 2); a.fmadd(29, 7, 6, 3); // P = O + t*D
    a.cmpwi(15, 0);
    a.bne("rt_hit_sphere");

    // Checkerboard floor (plane y = 0)
    a.lfd(0, kZero, 2); a.stfd(0, kHitN + 0, 2); a.stfd(0, kHitN + 16, 2);
    a.lfd(0, kOne, 2);  a.stfd(0, kHitN + 8, 2);
    a.lfd(8, kCheckBias, 2);
    a.fadd(9, 27, 8); a.fctiwz(9, 9); a.stfd(9, kIntTmp, 2); a.lwz(5, kIntTmp + 4, 2);
    a.fadd(9, 29, 8); a.fctiwz(9, 9); a.stfd(9, kIntTmp, 2); a.lwz(6, kIntTmp + 4, 2);
    a.add(5, 5, 6);
    a.andi_(5, 5, 1u);
    a.addi(6, 2, kTileA);
    a.beq("rt_tile_sel");
    a.addi(6, 2, kTileB);
    a.label("rt_tile_sel");
    a.lfd(0, 0, 6);  a.stfd(0, kBase + 0, 2);
    a.lfd(0, 8, 6);  a.stfd(0, kBase + 8, 2);
    a.lfd(0, 16, 6); a.stfd(0, kBase + 16, 2);
    a.lfd(0, kFloorRefl, 2); a.stfd(0, kRefl, 2);
    a.b("rt_shade");

    a.label("rt_hit_sphere"); // r4 = sphere record
    a.lfd(0, 32, 4); // 1/r
    a.lfd(8, 0, 4);  a.fsub(8, 27, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 0, 2);
    a.lfd(8, 8, 4);  a.fsub(8, 28, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 8, 2);
    a.lfd(8, 16, 4); a.fsub(8, 29, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 16, 2);
    a.lfd(0, 40, 4); a.stfd(0, kBase + 0, 2);
    a.lfd(0, 48, 4); a.stfd(0, kBase + 8, 2);
    a.lfd(0, 56, 4); a.stfd(0, kBase + 16, 2);
    a.lfd(0, 64, 4); a.stfd(0, kRefl, 2);

    a.label("rt_shade");
    a.lfd(8, kHitN + 0, 2); a.lfd(9, kHitN + 8, 2); a.lfd(10, kHitN + 16, 2);
    // R = D - 2(D.N)N via genuine PPC fnmsub!
    a.fmul(11, 4, 8); a.fmadd(11, 5, 9, 11); a.fmadd(11, 6, 10, 11);
    a.fadd(11, 11, 11);
    a.fnmsub(0, 11, 8, 4);  a.stfd(0, kHitR + 0, 2);
    a.fnmsub(0, 11, 9, 5);  a.stfd(0, kHitR + 8, 2);
    a.fnmsub(0, 11, 10, 6); a.stfd(0, kHitR + 16, 2);
    // N.L
    a.lfd(4, kActL + 0, 2); a.lfd(5, kActL + 8, 2); a.lfd(6, kActL + 16, 2);
    a.fmul(12, 8, 4); a.fmadd(12, 9, 5, 12); a.fmadd(12, 10, 6, 12);
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 12, 0);
    a.ble("rt_unlit");
    a.stfd(12, kNdotL, 2);
    // Hard shadow ray toward the light from P + N*eps
    a.lfd(0, kEps, 2);
    a.fmadd(1, 8, 0, 27); a.fmadd(2, 9, 0, 28); a.fmadd(3, 10, 0, 29);
    a.bl("rt_isect");
    a.cmpwi(3, 0);
    a.bge("rt_unlit");
    // Phong specular: max(R.L, 0)^32 * specK
    a.lfd(8, kHitR + 0, 2); a.lfd(9, kHitR + 8, 2); a.lfd(10, kHitR + 16, 2);
    a.fmul(11, 8, 4); a.fmadd(11, 9, 5, 11); a.fmadd(11, 10, 6, 11);
    a.lfd(0, kZero, 2);
    a.fsel(11, 11, 11, 0);
    for (int i = 0; i < 5; ++i) a.fmul(11, 11, 11);
    a.lfd(0, kSpecK, 2); a.fmul(13, 11, 0);
    a.lfd(12, kNdotL, 2);
    a.b("rt_combine");
    a.label("rt_unlit");
    a.lfd(12, kZero, 2);
    a.lfd(13, kZero, 2);

    a.label("rt_combine"); // local color -> f1, f2, f3
    a.lfd(8, kAmb, 2);
    for (int c = 0; c < 3; ++c) {
        a.lfd(0, static_cast<int16_t>(kActLC + c * 8), 2);
        a.fmadd(9, 12, 0, 8);                                  // ambient + N.L * lightColor
        a.lfd(10, static_cast<int16_t>(kBase + c * 8), 2);
        a.fmul(10, 10, 9);
        a.fmadd(static_cast<uint32_t>(1 + c), 13, 0, 10);      // + specular * lightColor
    }
    // Distance fog on the infinite floor
    a.cmpwi(15, 0);
    a.bne("rt_no_fog");
    a.lfd(0, kHitT, 2); a.lfd(9, kFogK, 2);
    a.fadd(9, 0, 9); a.fdiv(9, 0, 9); // fog = t / (t + K)
    for (int c = 0; c < 3; ++c) {
        uint32_t fc = static_cast<uint32_t>(1 + c);
        a.lfd(10, static_cast<int16_t>(kHor + c * 8), 2);
        a.fsub(10, 10, fc);
        a.fmadd(fc, 10, 9, fc);
    }
    a.label("rt_no_fog");
    // Accumulate: acc += w*(1-k)*local; w *= k (last bounce uses k = 0)
    a.lfd(9, kRefl, 2);
    a.cmpwi(14, 0);
    a.beq("rt_k_ok");
    a.lfd(9, kZero, 2);
    a.label("rt_k_ok");
    a.lfd(0, kOne, 2);
    a.fsub(10, 0, 9); a.fmul(10, 10, 26);
    a.fmadd(23, 10, 1, 23); a.fmadd(24, 10, 2, 24); a.fmadd(25, 10, 3, 25);
    a.fmul(26, 26, 9);
    a.lfd(0, kMinW, 2);
    a.fcmpu(0, 26, 0);
    a.blt("rt_px_done");
    // Reflection bounce: O = P + N*eps, D = R
    a.lfd(0, kEps, 2);
    a.lfd(8, kHitN + 0, 2); a.fmadd(1, 8, 0, 27); a.stfd(1, kRayO + 0, 2);
    a.lfd(8, kHitN + 8, 2); a.fmadd(2, 8, 0, 28); a.stfd(2, kRayO + 8, 2);
    a.lfd(8, kHitN + 16, 2); a.fmadd(3, 8, 0, 29); a.stfd(3, kRayO + 16, 2);
    a.lfd(0, kHitR + 0, 2);  a.stfd(0, kRayD + 0, 2);
    a.lfd(0, kHitR + 8, 2);  a.stfd(0, kRayD + 8, 2);
    a.lfd(0, kHitR + 16, 2); a.stfd(0, kRayD + 16, 2);
    a.addi(14, 14, 1);
    a.b("rt_bounce");

    // Sky gradient + sun glow (D still in f4..f6)
    a.label("rt_miss");
    a.lfd(0, kZero, 2);
    a.fsel(9, 5, 5, 0); // s = max(Dy, 0)
    a.lfd(10, kSkyMax, 2);
    a.fsub(11, 9, 10);
    a.fsel(9, 11, 10, 9); // s = min(s, skyMax) -> zenith color never overshoots
    a.lfd(10, kActL + 0, 2);  a.fmul(11, 4, 10);
    a.lfd(10, kActL + 8, 2);  a.fmadd(11, 5, 10, 11);
    a.lfd(10, kActL + 16, 2); a.fmadd(11, 6, 10, 11);
    a.fsel(11, 11, 11, 0);
    for (int i = 0; i < 6; ++i) a.fmul(11, 11, 11); // ^64
    a.lfd(0, kSunK, 2); a.fmul(11, 11, 0);
    for (int c = 0; c < 3; ++c) {
        a.lfd(10, static_cast<int16_t>(kSkyD + c * 8), 2);
        a.lfd(12, static_cast<int16_t>(kHor + c * 8), 2);
        a.fmadd(12, 9, 10, 12);
        a.lfd(10, static_cast<int16_t>(kActLC + c * 8), 2);
        a.fmadd(12, 11, 10, 12);
        uint32_t acc = static_cast<uint32_t>(23 + c);
        a.fmadd(acc, 26, 12, acc);
    }

    // Clamp via fsel, scale to 0..255 & store xRGB8888 pixel
    a.label("rt_px_done");
    a.lfd(0, kZero, 2); a.lfd(8, kOne, 2); a.lfd(9, k255, 2); a.lfd(10, kHalf, 2);
    for (int c = 0; c < 3; ++c) {
        uint32_t acc = static_cast<uint32_t>(23 + c);
        a.fsub(11, acc, 8);
        a.fsel(12, 11, 8, acc);  // min(acc, 1)
        a.fsel(12, 12, 12, 0);   // max(.., 0)
        a.fmadd(12, 12, 9, 10);  // * 255 + 0.5
        a.fctiwz(12, 12);
        a.stfd(12, kIntTmp, 2);
        a.lwz(5, kIntTmp + 4, 2);
        a.stb(5, static_cast<int16_t>(1 + c), 30);
    }
    a.addi(30, 30, 4);
    a.fadd(20, 20, 17); a.fadd(21, 21, 18); a.fadd(22, 22, 19);
    a.addi(31, 31, -1);
    a.cmpwi(31, 0);
    a.bne("rt_pix_loop");
    a.lfd(0, kStepU + 0, 2);  a.fsub(14, 14, 0);
    a.lfd(0, kStepU + 8, 2);  a.fsub(15, 15, 0);
    a.lfd(0, kStepU + 16, 2); a.fsub(16, 16, 0);
    a.addi(29, 29, -1);
    a.cmpwi(29, 0);
    a.bne("rt_row_loop");
    a.stw(19, kRaysOff, 2);

    // Frame timing -> ms / FPS
    a.addi(3, 2, kT1); a.callTVector(impOff(41));
    a.lwz(3, static_cast<int16_t>(kT0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1 + 4), 2);
    a.subf(5, 3, 4);
    a.li(6, 1000);
    a.divw(5, 5, 6);
    a.cmpwi(5, 1); a.bge("rt_ms_ok"); a.li(5, 1); a.label("rt_ms_ok");
    a.stw(5, kMsOff, 2);
    a.li(6, 1000);
    a.divw(6, 6, 5);
    a.stw(6, kFpsOff, 2);

    // =========================================================================
    // BLIT (CopyBits + optional ditherCopy) + PLATINUM TOOLBAR + STATUS HUD
    // =========================================================================
    a.label("blit_and_hud");
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.li(4, 0); a.li(5, kToolbarH); a.mr(6, 21); a.addi(7, 22, -kStatusH);
    a.callTVector(impOff(14));
    a.li(7, 0);                      // srcCopy
    a.cmpwi(18, 0);
    a.beq("rt_mode_set");
    a.li(7, 64);                     // srcCopy + ditherCopy (4x4 Bayer + bilinear scaling!)
    a.label("rt_mode_set");
    a.addi(3, 24, 2); a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(8, 0);
    a.callTVector(impOff(40));       // CopyBits

    a.addi(3, 2, kColToolbar); a.callTVector(impOff(21));
    a.addi(3, 2, kRect); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kToolbarH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect toolbar
    a.addi(3, 2, kRect); a.li(4, 0); a.addi(5, 22, -kStatusH); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect status bar
    a.addi(3, 2, kColHair); a.callTVector(impOff(21));
    a.li(3, 0); a.li(4, kToolbarH - 1); a.callTVector(impOff(19));
    a.mr(3, 21); a.li(4, kToolbarH - 1); a.callTVector(impOff(20));
    a.li(3, 0); a.addi(4, 22, -kStatusH); a.callTVector(impOff(19));
    a.mr(3, 21); a.addi(4, 22, -kStatusH); a.callTVector(impOff(20));

    a.li(3, 3); a.callTVector(impOff(22));  // Geneva
    a.li(3, 12); a.callTVector(impOff(23));

    // Toolbar button: label pointer in r27 (absolute), active when rTest != 0
    auto drawBtn = [&](int16_t l, int16_t r, uint32_t rTest, const std::string& pfx) {
        a.addi(3, 2, kRect); a.li(4, l); a.li(5, 5); a.li(6, r); a.li(7, 25);
        a.callTVector(impOff(14));
        if (rTest != 0) {
            a.cmpwi(rTest, 0);
            a.beq(pfx + "_off");
            a.addi(3, 2, kColBtnAct); a.callTVector(impOff(21));
            a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
            a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
            a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(17));
            a.addi(3, 2, kColWhite); a.callTVector(impOff(21));
            a.b(pfx + "_txt");
            a.label(pfx + "_off");
        }
        a.addi(3, 2, kColBtnFill); a.callTVector(impOff(21));
        a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
        a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
        a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(17));
        a.label(pfx + "_txt");
        a.li(3, static_cast<int16_t>(l + 9)); a.li(4, 19); a.callTVector(impOff(19));
        a.mr(3, 27); a.callTVector(impOff(24));
    };
    a.addi(27, 2, sBOrbit);
    drawBtn(8, 78, 16, "rb0");
    a.addi(27, 2, sBLight0);
    a.cmpwi(17, 1); a.bne("rt_lbl1"); a.addi(27, 2, sBLight1); a.label("rt_lbl1");
    a.cmpwi(17, 2); a.bne("rt_lbl2"); a.addi(27, 2, sBLight2); a.label("rt_lbl2");
    drawBtn(84, 200, 0, "rb1");
    a.addi(27, 2, sBDithOff);
    a.cmpwi(18, 0); a.beq("rt_lbl3"); a.addi(27, 2, sBDithOn); a.label("rt_lbl3");
    drawBtn(206, 306, 18, "rb2");
    a.addi(27, 2, sBReset);
    drawBtn(312, 372, 0, "rb3");

    // Status HUD: sprintf(&hud[1], fmt, lightName, ditherStr, ms, fps, rays)
    a.addi(5, 2, cLight0);
    a.cmpwi(17, 1); a.bne("rt_hn1"); a.addi(5, 2, cLight1); a.label("rt_hn1");
    a.cmpwi(17, 2); a.bne("rt_hn2"); a.addi(5, 2, cLight2); a.label("rt_hn2");
    a.addi(6, 2, cOff);
    a.cmpwi(18, 0); a.beq("rt_hd"); a.addi(6, 2, cOn); a.label("rt_hd");
    a.lwz(7, kMsOff, 2);
    a.lwz(8, kFpsOff, 2);
    a.lwz(9, kRaysOff, 2);
    a.addi(3, 2, static_cast<int16_t>(kHudBuf + 1));
    a.addi(4, 2, cHudFmt);
    a.callTVector(impOff(42)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBuf + 1));
    a.callTVector(impOff(43)); // strlen
    a.cmpwi(3, 150); a.ble("rt_hud_len"); a.li(3, 150); a.label("rt_hud_len");
    a.stb(3, kHudBuf, 2);
    a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(19));
    a.addi(3, 2, kHudBuf); a.callTVector(impOff(24));

    // =========================================================================
    // EVENT LOOP (auto-orbit, mouse-drag orbit, toolbar, menus, hotkeys)
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(25)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");
    a.lhz(3, kEvt + 0, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 2); a.beq("ev_mouseup");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_mouseup");
    a.li(28, 0);
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(26)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(27)); // EndUpdate
    a.b("blit_and_hud");

    a.label("ev_idle");
    a.cmpwi(28, 0);
    a.beq("ev_idle_orbit");
    a.callTVector(impOff(35)); // Button()
    a.cmpwi(3, 0);
    a.bne("ev_drag");
    a.li(28, 0);
    a.b("ev_loop");

    a.label("ev_drag");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.addi(3, 2, kPt); a.callTVector(impOff(34)); // GetMouse
    a.lha(5, kPt + 2, 2);
    a.lwz(6, kLastDragX, 2);
    a.subf(7, 6, 5);
    a.cmpwi(7, 0);
    a.beq("ev_loop");
    a.stw(5, kLastDragX, 2);
    a.xoris(7, 7, 0x8000u);
    a.stw(7, static_cast<int16_t>(kIntCvt + 4), 2);
    a.lfd(1, kIntCvt, 2);
    a.lfd(2, kIntBias, 2);
    a.fsub(1, 1, 2);            // dx as double
    a.lfd(2, kDragScale, 2);
    a.lfd(3, kAngle, 2);
    a.fmadd(3, 1, 2, 3);
    a.stfd(3, kAngle, 2);
    a.b("render_frame");

    a.label("ev_idle_orbit");
    a.cmpwi(16, 0);
    a.beq("ev_loop");
    a.lfd(1, kAngle, 2); a.lfd(2, kAngleStep, 2); a.lfd(3, kTwoPi, 2);
    a.fadd(1, 1, 2);
    a.fcmpu(0, 1, 3); a.blt("rt_wrap_ok"); a.fsub(1, 1, 3); a.label("rt_wrap_ok");
    a.stfd(1, kAngle, 2);
    a.b("render_frame");

    // Keyboard shortcuts
    a.label("ev_keydown");
    a.lwz(5, kEvt + 2, 2);
    a.andi_(5, 5, 0xFFu);
    a.lhz(6, kEvt + 14, 2);
    a.andi_(3, 6, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("rt_key_plain");
    a.mr(29, 5);
    a.mr(3, 5); a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0); a.bne("dispatch_menu");
    a.mr(5, 29);
    a.label("rt_key_plain");
    a.cmpwi(5, 'o'); a.beq("act_orbit");
    a.cmpwi(5, 'O'); a.beq("act_orbit");
    a.cmpwi(5, 'l'); a.beq("act_light");
    a.cmpwi(5, 'L'); a.beq("act_light");
    a.cmpwi(5, 'd'); a.beq("act_dither");
    a.cmpwi(5, 'D'); a.beq("act_dither");
    a.cmpwi(5, 'r'); a.beq("act_reset");
    a.cmpwi(5, 'R'); a.beq("act_reset");
    a.cmpwi(5, 28);  a.beq("act_rot_l");
    a.cmpwi(5, 29);  a.beq("act_rot_r");
    a.cmpwi(5, 'q'); a.beq("do_exit");
    a.cmpwi(5, 'Q'); a.beq("do_exit");
    a.cmpwi(5, 27);  a.beq("do_exit");
    a.b("ev_loop");

    // Mouse down
    a.label("ev_mousedown");
    a.lwz(3, kEvt + 10, 2); a.addi(4, 2, kHitWin);
    a.callTVector(impOff(28)); // FindWindow
    a.mr(29, 3);
    a.cmpwi(29, 1); a.beq("do_menu");
    a.cmpwi(29, 6); a.beq("do_goaway");
    a.cmpwi(29, 4); a.beq("do_drag");
    a.cmpwi(29, 7); a.beq("do_zoom");
    a.cmpwi(29, 8); a.beq("do_zoom");
    a.cmpwi(29, 3); a.bne("ev_loop");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvt + 10, 2); a.stw(3, kPt, 2);
    a.addi(3, 2, kPt); a.callTVector(impOff(29)); // GlobalToLocal
    a.lha(30, kPt + 0, 2); // localY
    a.lha(29, kPt + 2, 2); // localX
    a.cmpwi(30, kToolbarH);
    a.bge("rt_click_vp");
    a.cmpwi(29, 80);  a.blt("act_orbit");
    a.cmpwi(29, 203); a.blt("act_light");
    a.cmpwi(29, 309); a.blt("act_dither");
    a.cmpwi(29, 375); a.blt("act_reset");
    a.b("ev_loop");
    a.label("rt_click_vp");
    a.li(28, 1);
    a.stw(29, kLastDragX, 2);
    a.b("ev_loop");

    // Menus
    a.label("do_menu");
    a.lwz(3, kEvt + 10, 2); a.callTVector(impOff(9)); // MenuSelect
    a.label("dispatch_menu");
    a.mr(29, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(29, 0); a.beq("ev_loop");
    a.srwi16(30, 29); a.andi_(31, 29, 0xFFFFu);
    a.cmpwi(30, 129); a.beq("rt_m_file");
    a.cmpwi(30, 130); a.beq("rt_m_view");
    a.b("ev_loop");
    a.label("rt_m_file");
    a.cmpwi(31, 1); a.beq("act_reset");
    a.cmpwi(31, 3); a.beq("do_exit");
    a.b("ev_loop");
    a.label("rt_m_view");
    a.cmpwi(31, 1); a.beq("act_orbit");
    a.cmpwi(31, 2); a.beq("act_light");
    a.cmpwi(31, 3); a.beq("act_dither");
    a.b("ev_loop");

    // Actions
    a.label("act_orbit");
    a.cmpwi(16, 0); a.beq("rt_orbit_on");
    a.li(16, 0); a.b("blit_and_hud");
    a.label("rt_orbit_on");
    a.li(16, 1); a.b("blit_and_hud");
    a.label("act_light");
    a.addi(17, 17, 1);
    a.cmpwi(17, 3); a.blt("render_frame");
    a.li(17, 0); a.b("render_frame");
    a.label("act_dither");
    a.cmpwi(18, 0); a.beq("rt_dither_on");
    a.li(18, 0); a.b("blit_and_hud");
    a.label("rt_dither_on");
    a.li(18, 1); a.b("blit_and_hud");
    a.label("act_reset");
    a.lfd(1, kInitAngle, 2); a.stfd(1, kAngle, 2);
    a.li(16, 1); a.li(17, 0); a.li(18, 1);
    a.b("render_frame");
    a.label("act_rot_l");
    a.lfd(1, kAngle, 2); a.lfd(2, kRotStep, 2); a.fsub(1, 1, 2); a.stfd(1, kAngle, 2);
    a.b("render_frame");
    a.label("act_rot_r");
    a.lfd(1, kAngle, 2); a.lfd(2, kRotStep, 2); a.fadd(1, 1, 2); a.stfd(1, kAngle, 2);
    a.b("render_frame");

    // Window management
    a.label("do_drag");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(30));
    a.b("blit_and_hud");
    a.label("do_zoom");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2); a.mr(5, 29);
    a.callTVector(impOff(32)); // TrackBox
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWin, 2); a.mr(4, 29); a.li(5, 1);
    a.callTVector(impOff(33)); // ZoomWindow
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("blit_and_hud");
    a.label("do_goaway");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2);
    a.callTVector(impOff(31));
    a.cmpwi(3, 0); a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_exit");
    a.callTVector(impOff(36)); // ExitToShell
    a.blr();

    // =========================================================================
    // rt_isect: nearest hit for ray O = (f1,f2,f3), D = (f4,f5,f6) [preserved]
    //   -> r3 = hit id (-1 none, 0 floor, 1..N sphere), r4 = sphere record, f7 = t
    //   clobbers f0, f8..f13, r5, r6; counts rays in r19
    // =========================================================================
    a.label("rt_isect");
    a.addi(19, 19, 1);
    a.lfd(7, kBig, 2);
    a.li(3, -1);
    a.lfd(0, kNegTiny, 2);
    a.fcmpu(0, 5, 0);
    a.bge("rt_is_sph");
    a.fdiv(8, 2, 5); a.fneg(8, 8);       // t = -Oy / Dy
    a.lfd(0, kEps, 2);
    a.fcmpu(0, 8, 0);
    a.ble("rt_is_sph");
    a.fmr(7, 8);
    a.li(3, 0);
    a.label("rt_is_sph");
    a.addi(5, 2, kSphOff);
    a.li(6, 1);
    a.label("rt_is_loop");
    a.lfd(8, 0, 5);   a.fsub(8, 1, 8);
    a.lfd(9, 8, 5);   a.fsub(9, 2, 9);
    a.lfd(10, 16, 5); a.fsub(10, 3, 10);
    a.fmul(11, 8, 4); a.fmadd(11, 9, 5, 11); a.fmadd(11, 10, 6, 11); // b = oc.D
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 11, 0);
    a.bge("rt_is_next");
    a.fmul(12, 8, 8); a.fmadd(12, 9, 9, 12); a.fmadd(12, 10, 10, 12);
    a.lfd(13, 24, 5); a.fsub(12, 12, 13);                            // c = oc.oc - r^2
    a.fmsub(13, 11, 11, 12);                                         // disc = b*b - c (fmsub!)
    a.fcmpu(0, 13, 0);
    a.ble("rt_is_next");
    a.fsqrt(13, 13);                                                 // genuine PPC fsqrt!
    a.fadd(8, 11, 13); a.fneg(8, 8);                                 // t = -b - sqrt(disc)
    a.lfd(0, kEps, 2);
    a.fcmpu(0, 8, 0);
    a.ble("rt_is_next");
    a.fcmpu(0, 8, 7);
    a.bge("rt_is_next");
    a.fmr(7, 8);
    a.mr(3, 6);
    a.mr(4, 5);
    a.label("rt_is_next");
    a.addi(5, 5, kSphStride);
    a.addi(6, 6, 1);
    a.cmpwi(6, static_cast<int16_t>(kNumSph + 1));
    a.blt("rt_is_loop");
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Raytracer (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC 3D Solid Renderer (PPC): FPU Perspective + Backface Cull +
// Painter's Algorithm Flat-Shaded Lambertian/Specular Rim + Wireframe GWorld
// =============================================================================
bool buildCube3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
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
        {"sin",             kPEFTVectorSymbol}, // 39
        {"cos",             kPEFTVectorSymbol}, // 40
        {"GetMouse",        kPEFTVectorSymbol}, // 41
        {"Button",          kPEFTVectorSymbol}, // 42
        {"qd",              kPEFDataSymbol},    // 43
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kRtW  = 320;
    constexpr int16_t kRtH  = 216;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;

    // Build all 4 parametric 3D meshes with mathematically guaranteed outward CCW winding!
    struct Vec3 { double x, y, z; };
    struct Tri  { uint16_t a, b, c; uint8_t r, g, bcol; };
    struct MeshData { std::vector<Vec3> verts; std::vector<Tri> tris; };

    auto fixWinding = [](MeshData& m, size_t ti, const Vec3& outDir) {
        Tri& t = m.tris[ti];
        const Vec3& A = m.verts[t.a];
        const Vec3& B = m.verts[t.b];
        const Vec3& C = m.verts[t.c];
        Vec3 e1{B.x - A.x, B.y - A.y, B.z - A.z};
        Vec3 e2{C.x - A.x, C.y - A.y, C.z - A.z};
        Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
        if (n.x * outDir.x + n.y * outDir.y + n.z * outDir.z < 0.0) std::swap(t.b, t.c);
    };
    auto hsvRgb = [](double h, double s, double v, uint8_t& r, uint8_t& g, uint8_t& b) {
        h = std::fmod(std::fmod(h, 1.0) + 1.0, 1.0) * 6.0;
        int i = static_cast<int>(h);
        double f = h - i;
        double p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
        double rr = 0, gg = 0, bb = 0;
        switch (i % 6) {
            case 0: rr = v; gg = t; bb = p; break;
            case 1: rr = q; gg = v; bb = p; break;
            case 2: rr = p; gg = v; bb = t; break;
            case 3: rr = p; gg = q; bb = v; break;
            case 4: rr = t; gg = p; bb = v; break;
            default: rr = v; gg = p; bb = q; break;
        }
        r = static_cast<uint8_t>(std::clamp(static_cast<int>(rr * 255.0), 0, 255));
        g = static_cast<uint8_t>(std::clamp(static_cast<int>(gg * 255.0), 0, 255));
        b = static_cast<uint8_t>(std::clamp(static_cast<int>(bb * 255.0), 0, 255));
    };

    std::array<MeshData, 4> meshes;
    // Mesh 0: Cube (8 verts, 12 tris)
    {
        auto& m = meshes[0];
        m.verts = {
            {-0.95,-0.95,-0.95},{ 0.95,-0.95,-0.95},{ 0.95, 0.95,-0.95},{-0.95, 0.95,-0.95},
            {-0.95,-0.95, 0.95},{ 0.95,-0.95, 0.95},{ 0.95, 0.95, 0.95},{-0.95, 0.95, 0.95}
        };
        const uint16_t q[6][4] = {{0,3,2,1},{4,5,6,7},{0,1,5,4},{2,3,7,6},{1,2,6,5},{0,4,7,3}};
        const uint8_t col[6][3] = {{0x20,0xD8,0xFF},{0xFF,0x68,0x58},{0x38,0xE8,0x88},{0xFF,0xCC,0x38},{0xA8,0x78,0xFF},{0xFF,0x70,0xC8}};
        for (int f = 0; f < 6; ++f) {
            m.tris.push_back({q[f][0], q[f][1], q[f][2], col[f][0], col[f][1], col[f][2]});
            m.tris.push_back({q[f][0], q[f][2], q[f][3], col[f][0], col[f][1], col[f][2]});
            Vec3 ctr{0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                ctr.x += m.verts[q[f][k]].x; ctr.y += m.verts[q[f][k]].y; ctr.z += m.verts[q[f][k]].z;
            }
            fixWinding(m, m.tris.size() - 2, ctr);
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 1: Octahedron (6 verts, 8 tris)
    {
        auto& m = meshes[1];
        m.verts = {{1.35,0,0},{-1.35,0,0},{0,1.35,0},{0,-1.35,0},{0,0,1.35},{0,0,-1.35}};
        const uint16_t fs[8][3] = {{2,4,0},{2,0,5},{2,5,1},{2,1,4},{3,0,4},{3,5,0},{3,1,5},{3,4,1}};
        for (int i = 0; i < 8; ++i) {
            uint8_t r, g, b; hsvRgb(0.50 + i * 0.08, 0.78, 0.98, r, g, b);
            m.tris.push_back({fs[i][0], fs[i][1], fs[i][2], r, g, b});
            Vec3 ctr{m.verts[fs[i][0]].x + m.verts[fs[i][1]].x + m.verts[fs[i][2]].x,
                     m.verts[fs[i][0]].y + m.verts[fs[i][1]].y + m.verts[fs[i][2]].y,
                     m.verts[fs[i][0]].z + m.verts[fs[i][1]].z + m.verts[fs[i][2]].z};
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 2: Icosahedron (12 verts, 20 tris)
    {
        auto& m = meshes[2];
        const double phi = (1.0 + std::sqrt(5.0)) * 0.5;
        const double s = 1.25 / std::sqrt(1.0 + phi * phi);
        m.verts = {
            {-s, phi*s, 0},{s, phi*s, 0},{-s,-phi*s, 0},{s,-phi*s, 0},
            {0,-s, phi*s},{0, s, phi*s},{0,-s,-phi*s},{0, s,-phi*s},
            {phi*s, 0,-s},{phi*s, 0, s},{-phi*s, 0,-s},{-phi*s, 0, s}
        };
        const uint16_t fs[20][3] = {
            {0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},
            {1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
            {3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},
            {4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}
        };
        for (int i = 0; i < 20; ++i) {
            uint8_t r, g, b; hsvRgb(i / 20.0, 0.72, 0.98, r, g, b);
            m.tris.push_back({fs[i][0], fs[i][1], fs[i][2], r, g, b});
            Vec3 ctr{m.verts[fs[i][0]].x + m.verts[fs[i][1]].x + m.verts[fs[i][2]].x,
                     m.verts[fs[i][0]].y + m.verts[fs[i][1]].y + m.verts[fs[i][2]].y,
                     m.verts[fs[i][0]].z + m.verts[fs[i][1]].z + m.verts[fs[i][2]].z};
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 3: Parametric Torus (14 x 10 = 140 verts, 280 tris)
    {
        auto& m = meshes[3];
        constexpr int kU = 14, kV = 10;
        constexpr double kR = 0.92, kr = 0.38;
        constexpr double k2Pi = 6.28318530717958647692;
        for (int u = 0; u < kU; ++u) {
            double tu = u * k2Pi / kU;
            double cu = std::cos(tu), su = std::sin(tu);
            for (int v = 0; v < kV; ++v) {
                double tv = v * k2Pi / kV;
                double cv = std::cos(tv), sv = std::sin(tv);
                double rr = kR + kr * cv;
                m.verts.push_back({rr * cu, kr * sv, rr * su});
            }
        }
        for (int u = 0; u < kU; ++u) {
            int u1 = (u + 1) % kU;
            double tu = (u + 0.5) * k2Pi / kU;
            Vec3 ringCtr{kR * std::cos(tu), 0.0, kR * std::sin(tu)};
            for (int v = 0; v < kV; ++v) {
                int v1 = (v + 1) % kV;
                uint16_t i00 = static_cast<uint16_t>(u * kV + v);
                uint16_t i10 = static_cast<uint16_t>(u1 * kV + v);
                uint16_t i11 = static_cast<uint16_t>(u1 * kV + v1);
                uint16_t i01 = static_cast<uint16_t>(u * kV + v1);
                uint8_t r, g, b; hsvRgb(static_cast<double>(u) / kU + 0.15 * v / kV, 0.78, 0.98, r, g, b);
                Vec3 mid{(m.verts[i00].x + m.verts[i11].x) * 0.5 - ringCtr.x,
                         (m.verts[i00].y + m.verts[i11].y) * 0.5 - ringCtr.y,
                         (m.verts[i00].z + m.verts[i11].z) * 0.5 - ringCtr.z};
                m.tris.push_back({i00, i10, i11, r, g, b});
                fixWinding(m, m.tris.size() - 1, mid);
                m.tris.push_back({i00, i11, i01, r, g, b});
                fixWinding(m, m.tris.size() - 1, mid);
            }
        }
    }

    // ---- RTOC Data Layout (all offsets < 21000, safe for int16_t displacement!) ----
    constexpr int16_t kBiasPos      = 184;
    constexpr int16_t kBiasSigned   = 192;
    constexpr int16_t kZero         = 200;
    constexpr int16_t kOne          = 208;
    constexpr int16_t kHalf         = 216;
    constexpr int16_t k255          = 224;
    constexpr int16_t kFov          = 232;
    constexpr int16_t kCx           = 240;
    constexpr int16_t kCy           = 248;
    constexpr int16_t kCamDist      = 256;
    constexpr int16_t kMinDist      = 264;
    constexpr int16_t kMaxDist      = 272;
    constexpr int16_t kDistStep     = 280;
    constexpr int16_t kYaw          = 288;
    constexpr int16_t kPitch        = 296;
    constexpr int16_t kYawStep      = 304;
    constexpr int16_t kPitchStep    = 312;
    constexpr int16_t kDragScale    = 320;
    constexpr int16_t kAmb          = 328;
    constexpr int16_t kDiffW        = 336;
    constexpr int16_t kSpecW        = 344;
    constexpr int16_t kLx           = 352;
    constexpr int16_t kLy           = 360;
    constexpr int16_t kLz           = 368;
    constexpr int16_t kEps          = 376;
    constexpr int16_t kInsnPerFrame = 384;
    constexpr int16_t kLastMips     = 392;
    constexpr int16_t kCosY         = 400;
    constexpr int16_t kSinY         = 408;
    constexpr int16_t kCosX         = 416;
    constexpr int16_t kSinX         = 424;
    constexpr int16_t kUs0          = 432;
    constexpr int16_t kUs1          = 440;
    constexpr int16_t kTmpDbl       = 448;
    constexpr int16_t kThree        = 456;

    constexpr int16_t kCurMesh      = 464;
    constexpr int16_t kWireMode     = 468;
    constexpr int16_t kAutoSpin     = 472;
    constexpr int16_t kVisCount     = 476;
    constexpr int16_t kTotTris      = 480;
    constexpr int16_t kWinPtr       = 484;
    constexpr int16_t kGwPtr        = 488;
    constexpr int16_t kGwRowBytes   = 492;
    constexpr int16_t kGwBase       = 496;
    constexpr int16_t kOutWin       = 500;
    constexpr int16_t kEvt          = 504; // 16B
    constexpr int16_t kRect         = 520; // 8B
    constexpr int16_t kSrcRect      = 528; // 8B
    constexpr int16_t kRGB          = 536; // 6B
    constexpr int16_t kPt           = 544; // 4B
    constexpr int16_t kPrevPt       = 548; // 4B
    constexpr int16_t kCStr         = 552; // 80B
    constexpr int16_t kPStr         = 632; // 84B

    constexpr int16_t kStrTitle     = 720; // 32B
    constexpr int16_t kStrApple     = 752;
    constexpr int16_t kStrAppleIt   = 760;
    constexpr int16_t kStrFile      = 792;
    constexpr int16_t kStrFileIt    = 800;
    constexpr int16_t kStrMesh      = 816;
    constexpr int16_t kStrMeshIt    = 824; // 64B
    constexpr int16_t kStrView      = 888;
    constexpr int16_t kStrViewIt    = 896; // 64B
    constexpr int16_t kStrHudFmt    = 960; // 64B C
    constexpr int16_t kBtnStr       = 1024; // 8 x 12B Pascal (96B)
    constexpr int16_t kMeshNameC    = 1120; // 4 x 16B C (64B)
    constexpr int16_t kStrShadedC   = 1184;
    constexpr int16_t kStrWireC     = 1192;
    constexpr int16_t kStrBtnWire   = 1200;
    constexpr int16_t kStrBtnShade  = 1212;
    constexpr int16_t kStrBtnSpin   = 1224;
    constexpr int16_t kStrBtnHold   = 1236;
    constexpr int16_t kMeshDesc     = 1248; // 4 x 16B (vertOff, triOff, nVerts, nTris)
    constexpr int16_t kVertsBase    = 1312; // 166 * 24B = 3984B -> 5296
    constexpr int16_t kTrisBase     = 5296; // 320 * 12B = 3840B -> 9136 (a,b,c u16 + pad u16 + r,g,b,0)
    constexpr int16_t kXformBase    = 9136; // 140 * 40B = 5600B -> 14736 (rx,ry,rz,sx,sy doubles)
    constexpr int16_t kVisBase      = 14736; // 280 * 16B = 4480B -> 19216 (avgZ dbl@0, rgb u32@8, triIdx u32@12)
    constexpr int16_t kDataSize     = 19232;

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

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kBiasSigned,   4503601774854144.0);
    putF64(kZero,         0.0);
    putF64(kOne,          1.0);
    putF64(kHalf,         0.5);
    putF64(kThree,        3.0);
    putF64(k255,          255.0);
    putF64(kFov,          270.0);
    putF64(kCx,           160.0);
    putF64(kCy,           108.0);
    putF64(kCamDist,      3.7);
    putF64(kMinDist,      2.2);
    putF64(kMaxDist,      7.5);
    putF64(kDistStep,     0.35);
    putF64(kYaw,          0.55);
    putF64(kPitch,        0.62); // dramatic 3/4 view showing Torus hole & full shaded ring!
    putF64(kYawStep,      0.045);
    putF64(kPitchStep,    0.018);
    putF64(kDragScale,    0.014);
    putF64(kAmb,          0.22);
    putF64(kDiffW,        0.78);
    putF64(kSpecW,        0.52);
    putF64(kLx,          -0.45);
    putF64(kLy,           0.72);
    putF64(kLz,          -0.53);
    putF64(kEps,          1e-6);
    putF64(kInsnPerFrame, 420000.0);
    putF64(kLastMips,     0.0);

    putBE32(kCurMesh,  3u); // Start on Torus!
    putBE32(kWireMode, 0u); // Flat-shaded Lambertian + specular rim
    putBE32(kAutoSpin, 1u); // Auto-spin ON

    putPStr(kStrTitle,    "3D Solid Renderer (PPC)");
    putPStr(kStrApple,    "\x14");
    putPStr(kStrAppleIt,  "About 3D Solid (PPC)...");
    putPStr(kStrFile,     "File");
    putPStr(kStrFileIt,   "Quit/Q");
    putPStr(kStrMesh,     "Mesh");
    putPStr(kStrMeshIt,   "1: Cube/1;2: Octahedron/2;3: Icosahedron/3;4: Torus/4");
    putPStr(kStrView,     "View");
    putPStr(kStrViewIt,   "Wireframe/W;Auto-Spin/ ;Zoom In/+;Zoom Out/-");
    putCStr(kStrHudFmt,   "Mesh: %s  Faces: %u/%u  %s  %.0f MIPS");
    static const char* const kBtns[8] = {"1:Cube", "2:Octa", "3:Icosa", "4:Torus", "Wire", "Hold", "-", "+"};
    for (int i = 0; i < 8; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    static const char* const kMNames[4] = {"Cube", "Octahedron", "Icosahedron", "Torus"};
    for (int i = 0; i < 4; ++i) putCStr(static_cast<int16_t>(kMeshNameC + i * 16), kMNames[i]);
    putCStr(kStrShadedC, "SHADED");
    putCStr(kStrWireC,   "WIRE");
    putPStr(kStrBtnWire,  "Wire");
    putPStr(kStrBtnShade, "Shade");
    putPStr(kStrBtnSpin,  "Spin");
    putPStr(kStrBtnHold,  "Hold");

    // Pack meshes
    int16_t vCursor = kVertsBase, tCursor = kTrisBase;
    for (int mi = 0; mi < 4; ++mi) {
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 0), static_cast<uint32_t>(vCursor));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 4), static_cast<uint32_t>(tCursor));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 8), static_cast<uint32_t>(meshes[mi].verts.size()));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 12), static_cast<uint32_t>(meshes[mi].tris.size()));
        for (const auto& v : meshes[mi].verts) {
            putF64(vCursor, v.x); putF64(static_cast<int16_t>(vCursor + 8), v.y);
            putF64(static_cast<int16_t>(vCursor + 16), v.z);
            vCursor = static_cast<int16_t>(vCursor + 24);
        }
        for (const auto& t : meshes[mi].tris) {
            putBE16(tCursor, t.a);
            putBE16(static_cast<int16_t>(tCursor + 2), t.b);
            putBE16(static_cast<int16_t>(tCursor + 4), t.c);
            putBE16(static_cast<int16_t>(tCursor + 6), 0);
            data[tCursor + 8]  = t.r;
            data[tCursor + 9]  = t.g;
            data[tCursor + 10] = t.bcol;
            data[tCursor + 11] = 0;
            tCursor = static_cast<int16_t>(tCursor + 12);
        }
    }

    PPCAsm a;
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto fabs_ = [&](uint32_t d, uint32_t b) { a.emit((63u << 26) | (d << 21) | (b << 11) | (264u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dS  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.xoris(rScr, rVal, 0x8000); a.stw(rScr, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasSigned, 2); a.fsub(fd, fd, 0);
    };
    auto i2dP = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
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
    a.lwz(3, impOff(43), 2); a.addi(3, 3, 202);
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
    addMenu(3, kStrMesh,  kStrMeshIt);
    addMenu(4, kStrView,  kStrViewIt);
    a.callTVector(impOff(8));

    // 320 x 216 32-bit GWorld
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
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
    a.bl("draw_ui");

    // Event loop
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
    a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.beq("ev_loop");
    a.lfd(1, kYaw, 2); a.lfd(0, kYawStep, 2); a.fadd(1, 1, 0); a.stfd(1, kYaw, 2);
    a.bl("render_3d_and_hud");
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
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect); a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2); a.addi(3, 2, kPt); a.callTVector(impOff(28));
    a.lha(14, kPt, 2);
    a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    static const int16_t kBL[8] = {8, 70, 128, 194, 260, 320, 380, 412};
    static const int16_t kBR[8] = {66, 124, 190, 254, 316, 376, 408, 440};
    a.cmpwi(14, 5); a.blt("md_trackball");
    a.cmpwi(14, 24); a.bgt("md_trackball");
    for (int i = 0; i < 8; ++i) {
        std::string nxt = "c3_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 4) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); }
        else if (i == 4) { a.bl("toggle_wire"); }
        else if (i == 5) { a.bl("toggle_spin"); }
        else if (i == 6) { a.bl("zoom_out"); }
        else             { a.bl("zoom_in"); }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    // Live click-drag 3D trackball rotation
    a.label("md_trackball");
    a.lwz(3, kPt, 2); a.stw(3, kPrevPt, 2);
    a.label("tb_loop");
    a.callTVector(impOff(42)); // Button()
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.addi(3, 2, kPt); a.callTVector(impOff(41)); // GetMouse(&pt)
    a.lha(14, kPt, 2); a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    a.lha(16, kPrevPt, 2); a.lha(17, static_cast<int16_t>(kPrevPt + 2), 2);
    a.subf(18, 17, 15); // dx
    a.subf(19, 16, 14); // dy
    a.cmpwi(18, 0); a.bne("tb_upd");
    a.cmpwi(19, 0); a.beq("tb_loop");
    a.label("tb_upd");
    a.lwz(3, kPt, 2); a.stw(3, kPrevPt, 2);
    i2dS(1, 18, 5); a.lfd(0, kDragScale, 2); a.lfd(2, kYaw, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kYaw, 2);
    i2dS(1, 19, 5); a.lfd(0, kDragScale, 2); a.lfd(2, kPitch, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kPitch, 2);
    a.bl("render_3d_and_hud");
    a.b("tb_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    a.cmpwi(14, 'w'); a.beq("kd_wire");
    a.cmpwi(14, 'W'); a.beq("kd_wire");
    a.cmpwi(14, ' '); a.beq("kd_spin");
    a.cmpwi(14, '+'); a.beq("kd_zin");
    a.cmpwi(14, '='); a.beq("kd_zin");
    a.cmpwi(14, '-'); a.beq("kd_zout");
    for (int i = 0; i < 4; ++i) {
        a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_m" + std::to_string(i));
    }
    a.b("ev_loop");
    a.label("kd_wire"); a.bl("toggle_wire"); a.b("ev_loop");
    a.label("kd_spin"); a.bl("toggle_spin"); a.b("ev_loop");
    a.label("kd_zin");  a.bl("zoom_in"); a.b("ev_loop");
    a.label("kd_zout"); a.bl("zoom_out"); a.b("ev_loop");
    for (int i = 0; i < 4; ++i) {
        a.label("kd_m" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("toggle_wire");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWireMode, 2); a.cmpwi(3, 0); a.bne("tw0"); a.li(3, 1); a.b("tws");
    a.label("tw0"); a.li(3, 0);
    a.label("tws"); a.stw(3, kWireMode, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_spin");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.bne("ts0"); a.li(3, 1); a.b("tss");
    a.label("ts0"); a.li(3, 0);
    a.label("tss"); a.stw(3, kAutoSpin, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("zoom_in");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kCamDist, 2); a.lfd(0, kDistStep, 2); a.fsub(1, 1, 0);
    a.lfd(0, kMinDist, 2); a.fcmpu(0, 1, 0); a.bge("zi_ok"); a.fmr(1, 0);
    a.label("zi_ok"); a.stfd(1, kCamDist, 2); a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("zoom_out");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kCamDist, 2); a.lfd(0, kDistStep, 2); a.fadd(1, 1, 0);
    a.lfd(0, kMaxDist, 2); a.fcmpu(0, 1, 0); a.ble("zo_ok"); a.fmr(1, 0);
    a.label("zo_ok"); a.stfd(1, kCamDist, 2); a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_m"); a.cmpwi(15, 1); a.beq("do_quit"); a.b("hm_d");
    a.label("hm_m"); a.cmpwi(14, 3); a.bne("hm_v");
    a.cmpwi(15, 1); a.blt("hm_d"); a.cmpwi(15, 4); a.bgt("hm_d");
    a.addi(3, 15, -1); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); a.b("hm_d");
    a.label("hm_v"); a.cmpwi(14, 4); a.bne("hm_d");
    a.cmpwi(15, 1); a.beq("hmv_w"); a.cmpwi(15, 2); a.beq("hmv_s");
    a.cmpwi(15, 3); a.beq("hmv_i"); a.cmpwi(15, 4); a.beq("hmv_o"); a.b("hm_d");
    a.label("hmv_w"); a.bl("toggle_wire"); a.b("hm_d");
    a.label("hmv_s"); a.bl("toggle_spin"); a.b("hm_d");
    a.label("hmv_i"); a.bl("zoom_in"); a.b("hm_d");
    a.label("hmv_o"); a.bl("zoom_out");
    a.label("hm_d"); a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // render_3d_and_hud()
    // =========================================================================
    a.label("render_3d_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    // Clear 320x216 GWorld to clean deep midnight-blue backdrop (zero 8-bit CLUT banding)
    a.lwz(14, kGwBase, 2);
    a.lwz(15, kGwRowBytes, 2);
    a.lis(5, 0x000A); a.ori(5, 5, 0x1028);
    a.li(16, 0);
    a.label("cl_y");
    a.li(17, 0);
    a.label("cl_x");
    a.slwi(6, 17, 2);
    stwx(5, 14, 6);
    a.addi(17, 17, 1); a.cmpwi(17, kRtW); a.blt("cl_x");
    a.add(14, 14, 15);
    a.addi(16, 16, 1); a.cmpwi(16, kRtH); a.blt("cl_y");

    // Precompute sin/cos(yaw), sin/cos(pitch) via MathLib
    a.lfd(1, kYaw, 2); a.callTVector(impOff(40)); a.stfd(1, kCosY, 2);
    a.lfd(1, kYaw, 2); a.callTVector(impOff(39)); a.stfd(1, kSinY, 2);
    a.lfd(1, kPitch, 2); a.callTVector(impOff(40)); a.stfd(1, kCosX, 2);
    a.lfd(1, kPitch, 2); a.callTVector(impOff(39)); a.stfd(1, kSinX, 2);

    // Load active mesh descriptor
    a.lwz(3, kCurMesh, 2); a.slwi(3, 3, 4); a.addi(4, 2, kMeshDesc); a.add(4, 4, 3);
    a.lwz(14, 0, 4); a.add(14, 2, 14); // verts ptr
    a.lwz(15, 4, 4); a.add(15, 2, 15); // tris ptr
    a.lwz(16, 8, 4);                   // nVerts
    a.lwz(17, 12, 4);                  // nTris
    a.stw(17, kTotTris, 2);

    // Transform & perspective-project all vertices into kXformBase (stride 40: rx,ry,rz,sx,sy)
    a.lfd(14, kCosY, 2); a.lfd(15, kSinY, 2); a.lfd(16, kCosX, 2); a.lfd(17, kSinX, 2);
    a.lfd(18, kCamDist, 2); a.lfd(19, kFov, 2); a.lfd(20, kCx, 2); a.lfd(21, kCy, 2);
    a.addi(18, 2, kXformBase);
    a.li(19, 0);
    a.label("xf_loop");
    a.lfd(1, 0, 14); a.lfd(2, 8, 14); a.lfd(3, 16, 14); // vx, vy, vz
    a.fmul(4, 1, 14); a.fmadd(4, 3, 15, 4);             // x1 = vx*cy + vz*sy
    a.fmul(5, 3, 14); a.fnmsub(5, 1, 15, 5);            // z1 = vz*cy - vx*sy
    a.fmul(6, 2, 16); a.fnmsub(6, 5, 17, 6);            // y2 = vy*cx - z1*sx
    a.fmul(7, 5, 16); a.fmadd(7, 2, 17, 7);             // z2 = z1*cx + vy*sx
    a.stfd(4, 0, 18); a.stfd(6, 8, 18); a.stfd(7, 16, 18);
    a.fadd(8, 7, 18); a.fdiv(8, 19, 8);                 // scale = fov / (z2 + camDist)
    a.fmadd(9, 4, 8, 20);                               // sx = cx + x1*scale
    a.fnmsub(10, 6, 8, 21);                             // sy = cy - y2*scale
    a.stfd(9, 24, 18); a.stfd(10, 32, 18);
    a.addi(14, 14, 24); a.addi(18, 18, 40);
    a.addi(19, 19, 1); a.cmpw(19, 16); a.blt("xf_loop");

    // Build visible face list: backface cull + Lambertian diffuse + Fresnel specular rim
    a.li(20, 0); // visCount
    a.addi(21, 2, kVisBase);
    a.addi(22, 2, kXformBase);
    a.li(23, 0); // ti
    a.label("fc_loop");
    a.lhz(3, 0, 15); a.lhz(4, 2, 15); a.lhz(5, 4, 15);
    a.mulli(3, 3, 40); a.add(3, 22, 3); // ptr A
    a.mulli(4, 4, 40); a.add(4, 22, 4); // ptr B
    a.mulli(5, 5, 40); a.add(5, 22, 5); // ptr C

    // View-space edge vectors e1 = B - A, e2 = C - A
    a.lfd(1, 0, 3); a.lfd(2, 8, 3); a.lfd(3, 16, 3);
    a.lfd(4, 0, 4); a.lfd(5, 8, 4); a.lfd(6, 16, 4);
    a.lfd(7, 0, 5); a.lfd(8, 8, 5); a.lfd(9, 16, 5);
    a.fsub(4, 4, 1); a.fsub(5, 5, 2); a.fsub(6, 6, 3); // e1 = (f4,f5,f6)
    a.fsub(7, 7, 1); a.fsub(8, 8, 2); a.fsub(9, 9, 3); // e2 = (f7,f8,f9)
    // Cross product N = e1 x e2 -> (f10, f11, f12)
    a.fmul(10, 5, 9); a.fnmsub(10, 6, 8, 10);
    a.fmul(11, 6, 7); a.fnmsub(11, 4, 9, 11);
    a.fmul(12, 4, 8); a.fnmsub(12, 5, 7, 12);

    // Backface cull in shaded mode (skip if N.z >= 0; keep all edges in wireframe? cull backfaces too for clean CAD look!)
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 12, 0);
    a.bge("fc_next");

    // Normalize N
    a.fmul(13, 10, 10); a.fmadd(13, 11, 11, 13); a.fmadd(13, 12, 12, 13);
    a.lfd(0, kEps, 2); a.fcmpu(0, 13, 0); a.ble("fc_next");
    a.fsqrt(13, 13);
    a.fdiv(10, 10, 13); a.fdiv(11, 11, 13); a.fdiv(12, 12, 13);

    // Lambertian diffuse = max(0, dot(N, L))
    a.lfd(0, kLx, 2); a.fmul(13, 10, 0);
    a.lfd(0, kLy, 2); a.fmadd(13, 11, 0, 13);
    a.lfd(0, kLz, 2); a.fmadd(13, 12, 0, 13);
    a.lfd(0, kZero, 2); a.fcmpu(0, 13, 0); a.bge("fc_dok"); a.fmr(13, 0);
    a.label("fc_dok");
    // shade = kAmb + kDiffW * diff
    a.lfd(0, kDiffW, 2); a.lfd(1, kAmb, 2); a.fmadd(13, 13, 0, 1);

    // Fresnel specular rim: t = 1 - fabs(nz); spec = kSpecW * t^4
    fabs_(12, 12);
    a.lfd(0, kOne, 2); a.fsub(12, 0, 12);
    a.fmul(12, 12, 12); a.fmul(12, 12, 12);
    a.lfd(0, kSpecW, 2); a.fmul(12, 12, 0);

    // Shade RGB channels and pack 0x00RRGGBB into r24
    auto shadeCh = [&](int16_t chOff, uint32_t shift) {
        a.lbz(6, chOff, 15);
        i2dP(1, 6, 7);
        a.lfd(0, k255, 2);
        a.fmul(1, 1, 13);   // base * shade
        a.fmadd(1, 12, 0, 1); // + spec * 255
        a.lfd(0, kZero, 2); a.fcmpu(0, 1, 0); a.bge("sc0_" + std::to_string(chOff)); a.fmr(1, 0);
        a.label("sc0_" + std::to_string(chOff));
        a.lfd(0, k255, 2); a.fcmpu(0, 1, 0); a.ble("sc1_" + std::to_string(chOff)); a.fmr(1, 0);
        a.label("sc1_" + std::to_string(chOff));
        d2i(6, 1);
        if (shift) a.slwi(6, 6, shift);
        if (shift == 16) a.mr(24, 6);
        else a.add(24, 24, 6);
    };
    shadeCh(8, 16);
    shadeCh(9, 8);
    shadeCh(10, 0);

    // avgZ = (za + zb + zc)
    a.lfd(1, 16, 3); a.lfd(2, 16, 4); a.lfd(3, 16, 5);
    a.fadd(1, 1, 2); a.fadd(1, 1, 3);
    a.stfd(1, 0, 21);
    a.stw(24, 8, 21);
    a.stw(23, 12, 21);
    a.addi(21, 21, 16);
    a.addi(20, 20, 1);

    a.label("fc_next");
    a.addi(15, 15, 12);
    a.addi(23, 23, 1);
    a.cmpw(23, 17); a.blt("fc_loop");
    a.stw(20, kVisCount, 2);

    // Painter's Algorithm insertion sort: descending avgZ (farthest back first!)
    a.addi(21, 2, kVisBase);
    a.li(3, 1);
    a.label("ps_outer");
    a.cmpw(3, 20); a.bge("ps_done");
    a.slwi(4, 3, 4); a.add(4, 21, 4);
    a.lfd(1, 0, 4); a.lwz(5, 8, 4); a.lwz(6, 12, 4);
    a.addi(7, 3, -1);
    a.label("ps_inner");
    a.cmpwi(7, 0); a.blt("ps_ins");
    a.slwi(8, 7, 4); a.add(8, 21, 8);
    a.lfd(2, 0, 8);
    a.fcmpu(0, 2, 1); a.bge("ps_ins");
    // shift slot[j] -> slot[j+1]
    a.stfd(2, 16, 8);
    a.lwz(9, 8, 8); a.stw(9, 24, 8);
    a.lwz(9, 12, 8); a.stw(9, 28, 8);
    a.addi(7, 7, -1);
    a.b("ps_inner");
    a.label("ps_ins");
    a.addi(7, 7, 1); a.slwi(8, 7, 4); a.add(8, 21, 8);
    a.stfd(1, 0, 8); a.stw(5, 8, 8); a.stw(6, 12, 8);
    a.addi(3, 3, 1);
    a.b("ps_outer");
    a.label("ps_done");

    // Rasterize sorted visible faces
    a.lwz(3, kCurMesh, 2); a.slwi(3, 3, 4); a.addi(4, 2, kMeshDesc); a.add(4, 4, 3);
    a.lwz(15, 4, 4); a.add(15, 2, 15); // tris base
    a.addi(21, 2, kVisBase);
    a.addi(22, 2, kXformBase);
    a.li(23, 0);
    a.label("rs_loop");
    a.cmpw(23, 20); a.bge("rs_done");
    a.lwz(24, 8, 21);  // shaded RGB
    a.lwz(3, 12, 21);  // triIdx
    a.mulli(3, 3, 12); a.add(3, 15, 3);
    a.lhz(4, 0, 3); a.lhz(5, 2, 3); a.lhz(6, 4, 3);
    a.mulli(4, 4, 40); a.add(4, 22, 4);
    a.mulli(5, 5, 40); a.add(5, 22, 5);
    a.mulli(6, 6, 40); a.add(6, 22, 6);
    // Use r25..r30 for (x0,y0,x1,y1,x2,y2)!
    a.lfd(1, 24, 4); d2i(25, 1); a.lfd(1, 32, 4); d2i(26, 1);
    a.lfd(1, 24, 5); d2i(27, 1); a.lfd(1, 32, 5); d2i(28, 1);
    a.lfd(1, 24, 6); d2i(29, 1); a.lfd(1, 32, 6); d2i(30, 1);
    a.lwz(3, kWireMode, 2);
    a.cmpwi(3, 0); a.bne("rs_wire");
    a.bl("fill_tri");
    a.b("rs_next");
    a.label("rs_wire");
    a.lis(24, 0x0038); a.ori(24, 24, 0xF0FF); // electric cyan wireframe
    a.mr(3, 25); a.mr(4, 26); a.mr(5, 27); a.mr(6, 28); a.bl("draw_line");
    a.mr(3, 27); a.mr(4, 28); a.mr(5, 29); a.mr(6, 30); a.bl("draw_line");
    a.mr(3, 29); a.mr(4, 30); a.mr(5, 25); a.mr(6, 26); a.bl("draw_line");
    a.label("rs_next");
    a.addi(21, 21, 16);
    a.addi(23, 23, 1);
    a.b("rs_loop");
    a.label("rs_done");

    // Blit 320x216 -> 576x384 at (8, 34)
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Measure MIPS & draw bottom HUD
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4);
    a.cmpwi(3, 1); a.bge("c3_us_ok"); a.li(3, 1);
    a.label("c3_us_ok");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1600, 0x1B00, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kCurMesh, 2); a.slwi(5, 5, 4); a.addi(6, 2, kMeshNameC); a.add(5, 6, 5);
    a.lwz(6, kVisCount, 2);
    a.lwz(7, kTotTris, 2);
    a.lwz(8, kWireMode, 2); a.cmpwi(8, 0); a.bne("c3_hw");
    a.addi(8, 2, kStrShadedC); a.b("c3_hf");
    a.label("c3_hw"); a.addi(8, 2, kStrWireC);
    a.label("c3_hf");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("c3_hl"); a.li(3, 76);
    a.label("c3_hl"); a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("c3_hc"); a.cmpw(4, 3); a.bge("c3_hd");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("c3_hc");
    a.label("c3_hd");
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x8800, 0xE800, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // fill_tri(): flat-shaded scanline rasterizer (r25..r30 = x0,y0,x1,y1,x2,y2; r24 = rgb)
    // Preserves r15, r20, r21, r22, r23
    // =========================================================================
    a.label("fill_tri");
    a.stwu(1, -64, 1);
    a.stw(15, 24, 1); a.stw(20, 28, 1); a.stw(21, 32, 1); a.stw(22, 36, 1); a.stw(23, 40, 1);
    // Sort by y ascending: (25,26), (27,28), (29,30)
    a.cmpw(26, 28); a.ble("ft_s1"); a.mr(3, 25); a.mr(25, 27); a.mr(27, 3); a.mr(3, 26); a.mr(26, 28); a.mr(28, 3);
    a.label("ft_s1");
    a.cmpw(28, 30); a.ble("ft_s2"); a.mr(3, 27); a.mr(27, 29); a.mr(29, 3); a.mr(3, 28); a.mr(28, 30); a.mr(30, 3);
    a.label("ft_s2");
    a.cmpw(26, 28); a.ble("ft_s3"); a.mr(3, 25); a.mr(25, 27); a.mr(27, 3); a.mr(3, 26); a.mr(26, 28); a.mr(28, 3);
    a.label("ft_s3");
    a.cmpw(26, 30); a.beq("ft_ret");
    a.cmpwi(30, 0); a.blt("ft_ret");
    a.cmpwi(26, kRtH); a.bge("ft_ret");

    a.lwz(15, kGwBase, 2);
    a.lwz(20, kGwRowBytes, 2);
    // Precompute long-edge slope dxL = (x2-x0)/(y2-y0) -> f10
    a.subf(3, 25, 29); i2dS(1, 3, 5);
    a.subf(3, 26, 30); i2dS(2, 3, 5);
    a.fdiv(10, 1, 2);
    i2dS(11, 25, 5); // f11 = x0

    // Scanline y from max(0,y0) to min(kRtH-1,y2)
    a.mr(21, 26); a.cmpwi(21, 0); a.bge("ft_y0"); a.li(21, 0);
    a.label("ft_y0");
    a.mr(22, 30); a.cmpwi(22, static_cast<int16_t>(kRtH - 1)); a.ble("ft_y1"); a.li(22, static_cast<int16_t>(kRtH - 1));
    a.label("ft_y1");
    // Short slopes: top f12 = (x1-x0)/(y1-y0), bot f13 = (x2-x1)/(y2-y1)
    a.lfd(12, kZero, 2); a.lfd(13, kZero, 2);
    a.cmpw(26, 28); a.beq("ft_no_top");
    a.subf(3, 25, 27); i2dS(1, 3, 5); a.subf(3, 26, 28); i2dS(2, 3, 5); a.fdiv(12, 1, 2);
    a.label("ft_no_top");
    a.cmpw(28, 30); a.beq("ft_no_bot");
    a.subf(3, 27, 29); i2dS(1, 3, 5); a.subf(3, 28, 30); i2dS(2, 3, 5); a.fdiv(13, 1, 2);
    a.label("ft_no_bot");

    a.mr(23, 15);
    a.li(3, 0); a.cmpwi(21, 0); a.beq("ft_rp_ok");
    a.label("ft_rp_m"); a.add(23, 23, 20); a.addi(3, 3, 1); a.cmpw(3, 21); a.blt("ft_rp_m");
    a.label("ft_rp_ok");

    a.label("ft_yloop");
    a.cmpw(21, 22); a.bgt("ft_ret");
    // xL = x0 + (y - y0) * f10
    a.subf(3, 26, 21); i2dS(1, 3, 5); a.fmadd(1, 1, 10, 11); d2i(4, 1);
    a.cmpw(21, 28); a.bge("ft_bot");
    a.subf(3, 26, 21); i2dS(1, 3, 5); a.fmadd(1, 1, 12, 11); d2i(6, 1); a.b("ft_span");
    a.label("ft_bot");
    a.subf(3, 28, 21); i2dS(1, 3, 5); i2dS(2, 27, 5); a.fmadd(1, 1, 13, 2); d2i(6, 1);
    a.label("ft_span");
    a.cmpw(4, 6); a.ble("ft_lr_ok"); a.mr(3, 4); a.mr(4, 6); a.mr(6, 3);
    a.label("ft_lr_ok");
    a.cmpwi(4, 0); a.bge("ft_cl"); a.li(4, 0);
    a.label("ft_cl");
    a.cmpwi(6, static_cast<int16_t>(kRtW - 1)); a.ble("ft_cr"); a.li(6, static_cast<int16_t>(kRtW - 1));
    a.label("ft_cr");
    a.label("ft_xloop");
    a.cmpw(4, 6); a.bgt("ft_xnext");
    a.slwi(7, 4, 2); stwx(24, 23, 7);
    a.addi(4, 4, 1); a.b("ft_xloop");
    a.label("ft_xnext");
    a.add(23, 23, 20);
    a.addi(21, 21, 1);
    a.b("ft_yloop");

    a.label("ft_ret");
    a.lwz(15, 24, 1); a.lwz(20, 28, 1); a.lwz(21, 32, 1); a.lwz(22, 36, 1); a.lwz(23, 40, 1);
    a.addi(1, 1, 64); a.blr();

    // =========================================================================
    // draw_line(r3=x0, r4=y0, r5=x1, r6=y1; r24=rgb)
    // =========================================================================
    a.label("draw_line");
    a.stwu(1, -64, 1);
    a.stw(15, 24, 1); a.stw(20, 28, 1);
    a.subf(7, 3, 5); a.cmpwi(7, 0); a.bge("dl_ax"); a.neg(7, 7); a.label("dl_ax");
    a.subf(8, 4, 6); a.cmpwi(8, 0); a.bge("dl_ay"); a.neg(8, 8); a.label("dl_ay");
    a.cmpw(7, 8); a.bge("dl_st"); a.mr(7, 8); a.label("dl_st");
    a.cmpwi(7, 0); a.beq("dl_ret");
    a.subf(8, 3, 5); i2dS(1, 8, 9); i2dP(2, 7, 9); a.fdiv(10, 1, 2); // dx
    a.subf(8, 4, 6); i2dS(1, 8, 9); a.fdiv(11, 1, 2);                // dy
    i2dS(12, 3, 9); i2dS(13, 4, 9);                                  // fx, fy
    a.lwz(15, kGwBase, 2);
    a.lwz(20, kGwRowBytes, 2);
    a.li(8, 0);
    a.label("dl_loop");
    a.cmpw(8, 7); a.bgt("dl_ret");
    d2i(3, 12); d2i(4, 13);
    a.cmpwi(3, 0); a.blt("dl_sk"); a.cmpwi(3, kRtW); a.bge("dl_sk");
    a.cmpwi(4, 0); a.blt("dl_sk"); a.cmpwi(4, kRtH); a.bge("dl_sk");
    a.mulli(4, 4, static_cast<int16_t>(kRtW * 4));
    // Wait: kRtW * 4 = 1280 fits in int16_t! Use exact gwRowBytes loop? No, 1280 == kGwRowBytes!
    a.add(4, 15, 4); a.slwi(3, 3, 2); stwx(24, 4, 3);
    a.label("dl_sk");
    a.fadd(12, 12, 10); a.fadd(13, 13, 11);
    a.addi(8, 8, 1); a.b("dl_loop");
    a.label("dl_ret");
    a.lwz(15, 24, 1); a.lwz(20, 28, 1);
    a.addi(1, 1, 64); a.blr();

    // =========================================================================
    // draw_ui(): Toolbar + frame + 3D render + HUD
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x1800, 0x1D00, 0x2A00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kCurMesh, 2);
    for (int i = 0; i < 8; ++i) {
        if (i < 4) {
            std::string offLbl = "c3_boff" + std::to_string(i);
            std::string txtLbl = "c3_btxt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x1800, 0xA800, 0xFF00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1000, 0x1C00);
            a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x2A00, 0x3200, 0x4600);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE800, 0xF000, 0xFF00);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x3200, 0x2C00, 0x4800);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xFF00, 0xDC00, 0x7000);
            a.li(3, static_cast<int16_t>(kBL[i] + 9)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 4) {
                a.lwz(3, kWireMode, 2); a.cmpwi(3, 0); a.bne("c3_bw");
                a.addi(3, 2, kStrBtnWire); a.b("c3_bd");
                a.label("c3_bw"); a.addi(3, 2, kStrBtnShade);
                a.label("c3_bd"); a.callTVector(impOff(23));
            } else if (i == 5) {
                a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.bne("c3_bs");
                a.addi(3, 2, kStrBtnSpin); a.b("c3_bs2");
                a.label("c3_bs"); a.addi(3, 2, kStrBtnHold);
                a.label("c3_bs2"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x5200, 0x6200, 0x8000);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    setRGB(0x3800, 0x4800, 0x6800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));

    a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("3D Solid Renderer (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Demoscene Plasma & Fire Lab (PPC):
// 1:Plasma, 2:Fire, 3:Vortex Tunnel, 4:Metaballs -> 160x106 32-bit GWorld
// =============================================================================
bool buildPlasmaPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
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

    constexpr int16_t kW     = 160;
    constexpr int16_t kH     = 106;
    constexpr int16_t kWinW  = 592;
    constexpr int16_t kWinH  = 436;
    constexpr int16_t kCanX  = 8;
    constexpr int16_t kCanY  = 34;
    constexpr int16_t kCanW  = 576;
    constexpr int16_t kCanH  = 384;

    // ---- RTOC Data Layout (all offsets < 24500, safe for int16_t displacement!) ----
    constexpr int16_t kBiasPos      = 168;
    constexpr int16_t kInsnPerFrame = 176;
    constexpr int16_t kLastMips     = 184;
    constexpr int16_t kUs0          = 192;
    constexpr int16_t kUs1          = 200;
    constexpr int16_t kTmpDbl       = 208;
    constexpr int16_t kCurEffect    = 216; // 0=Plasma, 1=Fire, 2=Tunnel, 3=Metaballs
    constexpr int16_t kCurPal       = 220; // 0=Sunset, 1=Cyberpunk, 2=Ocean, 3=Emerald
    constexpr int16_t kPaused       = 224;
    constexpr int16_t kFrame        = 228;
    constexpr int16_t kRng          = 232;
    constexpr int16_t kStirX        = 236;
    constexpr int16_t kStirY        = 240;
    constexpr int16_t kWinPtr       = 244;
    constexpr int16_t kGwPtr        = 248;
    constexpr int16_t kGwRowBytes   = 252;
    constexpr int16_t kGwBase       = 256;
    constexpr int16_t kOutWin       = 260;
    constexpr int16_t kEvt          = 264; // 16B
    constexpr int16_t kRect         = 280; // 8B
    constexpr int16_t kSrcRect      = 288; // 8B
    constexpr int16_t kRGB          = 296; // 6B
    constexpr int16_t kPt           = 304; // 4B
    constexpr int16_t kCStr         = 312; // 80B
    constexpr int16_t kPStr         = 392; // 84B

    constexpr int16_t kStrTitle     = 480; // 32B
    constexpr int16_t kStrApple     = 512;
    constexpr int16_t kStrAppleIt   = 520;
    constexpr int16_t kStrFile      = 552;
    constexpr int16_t kStrFileIt    = 560;
    constexpr int16_t kStrFx        = 576;
    constexpr int16_t kStrFxIt      = 584; // 64B
    constexpr int16_t kStrPal       = 648;
    constexpr int16_t kStrPalIt     = 656; // 64B
    constexpr int16_t kStrHudFmt    = 720; // 64B C
    constexpr int16_t kBtnStr       = 784; // 7 x 12B Pascal (84B)
    constexpr int16_t kFxNameC      = 872; // 4 x 12B C (48B)
    constexpr int16_t kPalNameC     = 920; // 4 x 12B C (48B)
    constexpr int16_t kStrBtnPause  = 968;
    constexpr int16_t kStrBtnRun    = 980;
    constexpr int16_t kSinLUT       = 1024; // 256 x 4B int32 (-127..+127) -> 2048
    constexpr int16_t kPalettes     = 2048; // 4 x 256 x 4B -> 6144
    constexpr int16_t kFirePal      = 6144; // 256 x 4B -> 7168
    constexpr int16_t kHeat         = 7168; // 160 * 106 = 16960B -> 24128
    constexpr int16_t kDataSize     = 24144;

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

    putF64(kBiasPos, 4503599627370496.0);
    putF64(kInsnPerFrame, 480000.0);
    putF64(kLastMips, 0.0);
    putBE32(kCurEffect, 0u); // Plasma
    putBE32(kCurPal, 0u);    // Sunset
    putBE32(kPaused, 0u);
    putBE32(kFrame, 0u);
    putBE32(kRng, 0xCAFEBABEu);
    putBE32(kStirX, static_cast<uint32_t>(kW / 2));
    putBE32(kStirY, static_cast<uint32_t>(kH / 2));

    putPStr(kStrTitle,   "Plasma & Fire Lab (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Plasma Lab (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrFx,      "Effect");
    putPStr(kStrFxIt,    "1: Plasma/1;2: Fire/2;3: Tunnel/3;4: Metaballs/4");
    putPStr(kStrPal,     "Palette");
    putPStr(kStrPalIt,   "Cycle Palette/P;Pause or Resume/ ");
    putCStr(kStrHudFmt,  "Effect: %s  Palette: %s  Frame: %u  %.0f MIPS");
    static const char* const kBtns[7]   = {"1:Plasma", "2:Fire", "3:Tunnel", "4:Balls", "Pal (P)", "Pause", "Spark"};
    static const char* const kFNames[4] = {"Plasma", "Fire", "Tunnel", "Metaballs"};
    static const char* const kPNames[4] = {"Sunset", "Cyberpunk", "Ocean", "Emerald"};
    for (int i = 0; i < 7; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    for (int i = 0; i < 4; ++i) {
        putCStr(static_cast<int16_t>(kFxNameC + i * 12), kFNames[i]);
        putCStr(static_cast<int16_t>(kPalNameC + i * 12), kPNames[i]);
    }
    putPStr(kStrBtnPause, "Pause");
    putPStr(kStrBtnRun,   "Run");

    // Precompute 256-entry signed sin LUT (-127..+127)
    for (int i = 0; i < 256; ++i) {
        int32_t s = static_cast<int32_t>(std::lround(std::sin(i * 6.28318530717958647692 / 256.0) * 127.0));
        putBE32(static_cast<int16_t>(kSinLUT + i * 4), static_cast<uint32_t>(s));
    }
    // 4 rich 256-entry demoscene palettes (smooth cyclic gradient!)
    auto packStops = [&](int palIdx, const std::vector<std::array<uint8_t, 3>>& stops) {
        int n = static_cast<int>(stops.size());
        for (int i = 0; i < 256; ++i) {
            double pos = (i / 256.0) * n;
            int aIdx = static_cast<int>(pos) % n;
            int bIdx = (aIdx + 1) % n;
            double t = pos - std::floor(pos);
            uint8_t r = static_cast<uint8_t>(stops[aIdx][0] + (stops[bIdx][0] - stops[aIdx][0]) * t);
            uint8_t g = static_cast<uint8_t>(stops[aIdx][1] + (stops[bIdx][1] - stops[aIdx][1]) * t);
            uint8_t b = static_cast<uint8_t>(stops[aIdx][2] + (stops[bIdx][2] - stops[aIdx][2]) * t);
            putBE32(static_cast<int16_t>(kPalettes + (palIdx * 256 + i) * 4),
                    (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b);
        }
    };
    packStops(0, {{20,8,64},{180,20,140},{255,90,30},{255,220,60},{80,20,120}});         // Sunset
    packStops(1, {{10,12,48},{160,16,220},{255,48,160},{0,240,255},{32,64,200}});       // Cyberpunk
    packStops(2, {{4,16,48},{16,64,160},{0,170,220},{120,245,230},{20,90,140}});        // Ocean
    packStops(3, {{8,24,18},{16,120,56},{48,230,110},{210,255,110},{24,96,64}});        // Emerald
    // Dedicated roaring fire ember palette
    for (int i = 0; i < 256; ++i) {
        uint8_t r, g, b;
        if (i < 64)      { r = static_cast<uint8_t>(i * 4); g = 0; b = static_cast<uint8_t>(i / 4); }
        else if (i < 140){ r = 255; g = static_cast<uint8_t>((i - 64) * 3); b = 0; }
        else if (i < 216){ r = 255; g = static_cast<uint8_t>(228 + (i - 140) * 27 / 76); b = static_cast<uint8_t>((i - 140) * 2); }
        else             { r = 255; g = 255; b = static_cast<uint8_t>(std::min(255, 152 + (i - 216) * 3)); }
        putBE32(static_cast<int16_t>(kFirePal + i * 4),
                (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b);
    }

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto xor_  = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (316u << 1)); };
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
    a.lwz(3, impOff(39), 2); a.addi(3, 3, 202);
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
    addMenu(3, kStrFx,    kStrFxIt);
    addMenu(4, kStrPal,   kStrPalIt);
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
    a.lwz(3, kFrame, 2); a.addi(3, 3, 1); a.stw(3, kFrame, 2);
    a.bl("render_fx_and_hud");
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
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect); a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); a.bl("handle_menu");
    a.b("ev_loop");

    static const int16_t kBL[7] = {8, 80, 138, 210, 274, 342, 404};
    static const int16_t kBR[7] = {76, 134, 206, 270, 336, 400, 462};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2); a.addi(3, 2, kPt); a.callTVector(impOff(28));
    a.lha(14, kPt, 2);
    a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    a.cmpwi(14, 5); a.blt("md_spark");
    a.cmpwi(14, 24); a.bgt("md_spark");
    for (int i = 0; i < 7; ++i) {
        std::string nxt = "pl_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 4) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurEffect, 2); a.bl("draw_ui"); }
        else if (i == 4) { a.bl("cycle_pal"); }
        else if (i == 5) { a.bl("toggle_pause"); }
        else             { a.li(3, static_cast<int16_t>(kW / 2)); a.li(4, static_cast<int16_t>(kH - 18)); a.bl("inject_spark"); a.bl("render_fx_and_hud"); }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("md_spark");
    a.cmpwi(14, kCanY); a.blt("ev_loop");
    a.cmpwi(14, static_cast<int16_t>(kCanY + kCanH)); a.bge("ev_loop");
    a.cmpwi(15, kCanX); a.blt("ev_loop");
    a.cmpwi(15, static_cast<int16_t>(kCanX + kCanW)); a.bge("ev_loop");
    a.addi(3, 15, static_cast<int16_t>(-kCanX)); a.mulli(3, 3, kW); a.li(5, kCanW); a.divw(3, 3, 5);
    a.addi(4, 14, static_cast<int16_t>(-kCanY)); a.mulli(4, 4, kH); a.li(5, kCanH); a.divw(4, 4, 5);
    a.stw(3, kStirX, 2); a.stw(4, kStirY, 2);
    a.bl("inject_spark");
    a.bl("render_fx_and_hud");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    a.cmpwi(14, 'p'); a.beq("kd_pal");
    a.cmpwi(14, 'P'); a.beq("kd_pal");
    a.cmpwi(14, ' '); a.beq("kd_pause");
    for (int i = 0; i < 4; ++i) {
        a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_fx" + std::to_string(i));
    }
    a.b("ev_loop");
    a.label("kd_pal");   a.bl("cycle_pal"); a.b("ev_loop");
    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    for (int i = 0; i < 4; ++i) {
        a.label("kd_fx" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurEffect, 2); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("cycle_pal");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurPal, 2); a.addi(3, 3, 1); a.andi_(3, 3, 3); a.stw(3, kCurPal, 2);
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps");
    a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_f"); a.cmpwi(15, 1); a.beq("do_quit"); a.b("hm_d");
    a.label("hm_f"); a.cmpwi(14, 3); a.bne("hm_p");
    a.cmpwi(15, 1); a.blt("hm_d"); a.cmpwi(15, 4); a.bgt("hm_d");
    a.addi(3, 15, -1); a.stw(3, kCurEffect, 2); a.bl("draw_ui"); a.b("hm_d");
    a.label("hm_p"); a.cmpwi(14, 4); a.bne("hm_d");
    a.cmpwi(15, 1); a.beq("hmp_c"); a.cmpwi(15, 2); a.beq("hmp_s"); a.b("hm_d");
    a.label("hmp_c"); a.bl("cycle_pal"); a.b("hm_d");
    a.label("hmp_s"); a.bl("toggle_pause");
    a.label("hm_d"); a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // inject_spark(r3=cx, r4=cy): white-hot fireball burst into kHeat + bump frame!
    a.label("inject_spark");
    a.addi(5, 2, kHeat);
    a.li(6, -7);
    a.label("is_y");
    a.add(7, 4, 6); a.cmpwi(7, 1); a.blt("is_yn"); a.cmpwi(7, static_cast<int16_t>(kH - 1)); a.bge("is_yn");
    a.mulli(7, 7, kW);
    a.li(8, -7);
    a.label("is_x");
    a.add(9, 3, 8); a.cmpwi(9, 1); a.blt("is_xn"); a.cmpwi(9, static_cast<int16_t>(kW - 1)); a.bge("is_xn");
    a.mulli(10, 6, 1); a.mulli(11, 8, 1);
    a.cmpwi(10, 0); a.bge("is_ay"); a.neg(10, 10); a.label("is_ay");
    a.cmpwi(11, 0); a.bge("is_ax"); a.neg(11, 11); a.label("is_ax");
    a.add(10, 10, 11); a.cmpwi(10, 9); a.bgt("is_xn");
    a.add(9, 7, 9); a.li(10, 255); a.stbx(10, 5, 9);
    a.label("is_xn"); a.addi(8, 8, 1); a.cmpwi(8, 7); a.ble("is_x");
    a.label("is_yn"); a.addi(6, 6, 1); a.cmpwi(6, 7); a.ble("is_y");
    a.lwz(9, kFrame, 2); a.addi(9, 9, 4); a.stw(9, kFrame, 2);
    a.blr();

    // =========================================================================
    // render_fx_and_hud()
    // =========================================================================
    a.label("render_fx_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    a.lwz(14, kGwBase, 2);
    a.lwz(15, kGwRowBytes, 2);
    a.addi(16, 2, kSinLUT);
    a.lwz(17, kCurPal, 2); a.slwi(17, 17, 10); a.addi(18, 2, kPalettes); a.add(17, 18, 17); // active palette
    a.lwz(18, kFrame, 2);
    a.lwz(3, kCurEffect, 2);
    a.cmpwi(3, 0); a.beq("fx_plasma");
    a.cmpwi(3, 1); a.beq("fx_fire");
    a.cmpwi(3, 2); a.beq("fx_tunnel");
    a.b("fx_meta");

    // ---- 1: PLASMA (4-wave multi-sine interference!) ----
    a.label("fx_plasma");
    a.lwz(25, kStirX, 2);
    a.lwz(26, kStirY, 2);
    a.li(19, 0); // y
    a.label("pl_y");
    a.slwi(3, 19, 2); a.subf(3, 18, 3); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
    a.lwzx(21, 16, 3); // sy = sin(y*4 - t)
    a.mr(22, 14);      // row ptr
    a.li(20, 0);       // x
    a.label("pl_x");
    a.slwi(3, 20, 1); a.add(3, 3, 20); a.slwi(4, 18, 1); a.add(3, 3, 4); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
    a.lwzx(23, 16, 3); // sx = sin(x*3 + 2t)
    a.add(3, 20, 19); a.slwi(3, 3, 1); a.add(3, 3, 18); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
    a.lwzx(24, 16, 3); // sd = sin((x+y)*2 + t)
    // Radial wave from stir point (cx, cy)
    a.subf(5, 25, 20); a.subf(6, 26, 19);
    a.cmpwi(5, 0); a.bge("pl_ax"); a.neg(5, 5); a.label("pl_ax");
    a.cmpwi(6, 0); a.bge("pl_ay"); a.neg(6, 6); a.label("pl_ay");
    a.add(5, 5, 6); a.slwi(5, 5, 2); a.subf(5, 18, 5); a.andi_(5, 5, 255); a.slwi(5, 5, 2);
    a.lwzx(5, 16, 5);
    a.add(3, 21, 23); a.add(3, 3, 24); a.add(3, 3, 5);
    a.addi(3, 3, 512); a.srwi(3, 3, 2);
    a.add(3, 3, 18); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
    a.lwzx(4, 17, 3);
    a.slwi(6, 20, 2); stwx(4, 22, 6);
    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("pl_x");
    a.add(14, 14, 15);
    a.addi(19, 19, 1); a.cmpwi(19, kH); a.blt("pl_y");
    a.b("fx_blit");

    // ---- 2: FIRE (cellular heat diffusion + xorshift embers!) ----
    a.label("fx_fire");
    a.addi(21, 2, kHeat);
    a.lwz(22, kRng, 2);
    // Seed bottom 2 rows with blazing random embers
    a.li(20, 0);
    a.label("fr_seed");
    a.slwi(9, 22, 13); xor_(22, 22, 9);
    a.srwi(9, 22, 17); xor_(22, 22, 9);
    a.slwi(9, 22, 5);  xor_(22, 22, 9);
    a.andi_(4, 22, 127); a.addi(4, 4, 128);
    a.addi(3, 20, static_cast<int16_t>((kH - 1) * kW)); a.stbx(4, 21, 3);
    a.addi(3, 20, static_cast<int16_t>((kH - 2) * kW)); a.stbx(4, 21, 3);
    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("fr_seed");
    a.stw(22, kRng, 2);
    // Propagate heat upward: avg(belowL, below, belowR, below2) - cooling
    a.li(19, 0);
    a.label("fr_y");
    a.mulli(23, 19, kW);
    a.addi(24, 23, kW);
    a.addi(25, 24, kW);
    a.cmpwi(19, static_cast<int16_t>(kH - 2)); a.blt("fr_b2"); a.mr(25, 24); a.label("fr_b2");
    a.li(20, 1);
    a.label("fr_x");
    a.add(3, 24, 20);
    lbzx(4, 21, 3);
    a.addi(5, 3, -1); lbzx(5, 21, 5); a.add(4, 4, 5);
    a.addi(5, 3, 1);  lbzx(5, 21, 5); a.add(4, 4, 5);
    a.add(5, 25, 20); lbzx(5, 21, 5); a.add(4, 4, 5);
    a.srwi(4, 4, 2);
    a.addi(4, 4, -1); // -1 cooling lets roaring flame tongues leap high across the screen!
    a.cmpwi(4, 0); a.bge("fr_ok"); a.li(4, 0); a.label("fr_ok");
    a.add(3, 23, 20); a.stbx(4, 21, 3);
    a.addi(20, 20, 1); a.cmpwi(20, static_cast<int16_t>(kW - 1)); a.blt("fr_x");
    a.addi(19, 19, 1); a.cmpwi(19, static_cast<int16_t>(kH - 1)); a.blt("fr_y");
    // Render kHeat via kFirePal (or active palette if cycled!)
    a.lwz(3, kCurPal, 2); a.cmpwi(3, 0); a.bne("fr_pal_ok");
    a.addi(17, 2, kFirePal);
    a.label("fr_pal_ok");
    a.li(19, 0);
    a.label("fr_ry");
    a.mulli(23, 19, kW);
    a.li(20, 0);
    a.label("fr_rx");
    a.add(3, 23, 20); lbzx(4, 21, 3); a.slwi(4, 4, 2); a.lwzx(4, 17, 4);
    a.slwi(6, 20, 2); stwx(4, 14, 6);
    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("fr_rx");
    a.add(14, 14, 15);
    a.addi(19, 19, 1); a.cmpwi(19, kH); a.blt("fr_ry");
    a.b("fx_blit");

    // ---- 3: VORTEX TUNNEL (PPC FPU fsqrt polar depth-shaded XOR texture!) ----
    a.label("fx_tunnel");
    a.lwz(25, kStirX, 2);
    a.lwz(26, kStirY, 2);
    a.li(19, 0);
    a.label("tn_y");
    a.subf(21, 26, 19); // dy
    a.mr(22, 14);
    a.li(20, 0);
    a.label("tn_x");
    a.subf(23, 25, 20); // dx
    a.mulli(3, 23, 1); a.mulli(4, 21, 1);
    a.mr(5, 23); a.mr(6, 21);
    // distSq = dx*dx + dy*dy (exact int!)
    a.emit((31u << 26) | (3u << 21) | (23u << 16) | (23u << 11) | (235u << 1)); // mullw r3, dx, dx
    a.emit((31u << 26) | (4u << 21) | (21u << 16) | (21u << 11) | (235u << 1)); // mullw r4, dy, dy
    a.add(3, 3, 4);
    i2dP(1, 3, 7); a.fsqrt(1, 1);
    a.fctiwz(0, 1); a.stfd(0, kTmpDbl, 2); a.lwz(3, static_cast<int16_t>(kTmpDbl + 4), 2); // dist
    // v = 1600 / (dist + 4) + t * 3
    a.addi(4, 3, 4); a.li(5, 1600); a.divw(4, 5, 4);
    a.slwi(5, 18, 1); a.add(5, 5, 18); a.add(4, 4, 5);
    // u = fast polar octant angle approx + t*2
    a.cmpwi(23, 0); a.bge("tn_ax"); a.neg(5, 23); a.b("tn_axd"); a.label("tn_ax"); a.mr(5, 23); a.label("tn_axd");
    a.cmpwi(21, 0); a.bge("tn_ay"); a.neg(6, 21); a.b("tn_ayd"); a.label("tn_ay"); a.mr(6, 21); a.label("tn_ayd");
    a.add(7, 5, 6); a.addi(7, 7, 1);
    a.slwi(8, 21, 6); a.divw(8, 8, 7); // -64..64
    a.cmpwi(23, 0); a.bge("tn_qok"); a.addi(8, 8, 128); a.label("tn_qok");
    a.slwi(9, 18, 1); a.add(8, 8, 9);
    xor_(9, 4, 8); a.andi_(9, 9, 255); a.slwi(9, 9, 2);
    a.lwzx(9, 17, 9); // base palette color
    // Depth fade (dist < 24 darkens tunnel center!)
    a.cmpwi(3, 24); a.bge("tn_put");
    a.srwi(10, 9, 1); a.lis(11, 0x007F); a.ori(11, 11, 0x7F7F);
    a.emit((31u << 26) | (10u << 21) | (9u << 16) | (11u << 11) | (28u << 1)); // and r9, r10, r11
    a.cmpwi(3, 10); a.bge("tn_put");
    a.srwi(10, 9, 1);
    a.emit((31u << 26) | (10u << 21) | (9u << 16) | (11u << 11) | (28u << 1));
    a.label("tn_put");
    a.slwi(6, 20, 2); stwx(9, 22, 6);
    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("tn_x");
    a.add(14, 14, 15);
    a.addi(19, 19, 1); a.cmpwi(19, kH); a.blt("tn_y");
    a.b("fx_blit");

    // ---- 4: METABALLS (4 animated orbiting glowing plasma blobs!) ----
    a.label("fx_meta");
    // Blob centers stored in r21..r28 (x0,y0, x1,y1, x2,y2, x3,y3)
    auto blobPos = [&](uint32_t rx, uint32_t ry, int mx, int my, int ox, int oy) {
        a.mulli(3, 18, static_cast<int16_t>(mx)); a.addi(3, 3, static_cast<int16_t>(ox)); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
        a.lwzx(rx, 16, 3); a.srwi(3, rx, 1); // Wait: signed! Use divw 3 or add bias before shift
        a.addi(rx, rx, 128); a.mulli(rx, rx, 100); a.srwi(rx, rx, 8); a.addi(rx, rx, 30);
        a.mulli(3, 18, static_cast<int16_t>(my)); a.addi(3, 3, static_cast<int16_t>(oy)); a.andi_(3, 3, 255); a.slwi(3, 3, 2);
        a.lwzx(ry, 16, 3); a.addi(ry, ry, 128); a.mulli(ry, ry, 62); a.srwi(ry, ry, 8); a.addi(ry, ry, 22);
    };
    blobPos(21, 22, 3, 2, 0,   40);
    blobPos(23, 24, 2, 4, 80,  110);
    blobPos(25, 26, 4, 3, 160, 200);
    blobPos(27, 28, 3, 5, 210, 15);
    a.li(19, 0);
    a.label("mb_y");
    a.mr(29, 14);
    a.li(20, 0);
    a.label("mb_x");
    a.li(10, 0); // energy sum
    auto addBlob = [&](uint32_t bx, uint32_t by) {
        a.subf(3, bx, 20); a.subf(4, by, 19);
        a.emit((31u << 26) | (3u << 21) | (3u << 16) | (3u << 11) | (235u << 1)); // mullw r3, dx, dx
        a.emit((31u << 26) | (4u << 21) | (4u << 16) | (4u << 11) | (235u << 1)); // mullw r4, dy, dy
        a.add(3, 3, 4); a.addi(3, 3, 18);
        a.li(4, 18000); a.divw(3, 4, 3);
        a.add(10, 10, 3);
    };
    addBlob(21, 22); addBlob(23, 24); addBlob(25, 26); addBlob(27, 28);
    a.cmpwi(10, 196); a.ble("mb_cl"); a.li(10, 196); a.label("mb_cl"); // peak at brightest cyan/gold stop, not cyclic wrap!
    a.slwi(10, 10, 2); a.lwzx(4, 17, 10);
    a.slwi(6, 20, 2); stwx(4, 29, 6);
    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("mb_x");
    a.add(14, 14, 15);
    a.addi(19, 19, 1); a.cmpwi(19, kH); a.blt("mb_y");

    // Blit 160x106 -> 576x384 + live HUD
    a.label("fx_blit");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("pl_us"); a.li(3, 1); a.label("pl_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1600, 0x1000, 0x2400);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kCurEffect, 2); a.mulli(5, 5, 12); a.addi(6, 2, kFxNameC); a.add(5, 6, 5);
    a.lwz(6, kCurPal, 2);    a.mulli(6, 6, 12); a.addi(7, 2, kPalNameC); a.add(6, 7, 6);
    a.lwz(7, kFrame, 2);
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("ph_ok"); a.li(3, 76); a.label("ph_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("ph_cp"); a.cmpw(4, 3); a.bge("ph_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("ph_cp");
    a.label("ph_dr");
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xFF00, 0xC800, 0xF000);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // draw_ui(): Toolbar + frame + effect render + HUD
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x1C00, 0x1600, 0x2C00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kCurEffect, 2);
    for (int i = 0; i < 7; ++i) {
        if (i < 4) {
            std::string offLbl = "pf_off" + std::to_string(i);
            std::string txtLbl = "pf_txt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0xFF00, 0x5800, 0xB800);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x1000, 0x0800, 0x1800);
            a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x2E00, 0x2400, 0x4400);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xF000, 0xE800, 0xFF00);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x3600, 0x2800, 0x4A00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x6000, 0xF000, 0xFF00);
            a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 5) {
                a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("pb_run");
                a.addi(3, 2, kStrBtnPause); a.b("pb_dr");
                a.label("pb_run"); a.addi(3, 2, kStrBtnRun);
                a.label("pb_dr"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x6800, 0x4800, 0x8800);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    // Mini live 4-swatch palette strip preview on right side of toolbar (x=476..584)
    a.lwz(17, kCurPal, 2); a.slwi(17, 17, 10); a.addi(18, 2, kPalettes); a.add(17, 18, 17);
    for (int sw = 0; sw < 16; ++sw) {
        a.lwz(4, static_cast<int16_t>(sw * 16 * 4), 17);
        a.srwi(5, 4, 16); a.andi_(5, 5, 0xFF); a.slwi(5, 5, 8); a.sth(5, kRGB, 2);
        a.srwi(5, 4, 8);  a.andi_(5, 5, 0xFF); a.slwi(5, 5, 8); a.sth(5, static_cast<int16_t>(kRGB + 2), 2);
        a.andi_(5, 4, 0xFF); a.slwi(5, 5, 8); a.sth(5, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
        int16_t sx = static_cast<int16_t>(478 + sw * 6);
        paintRect(sx, 7, static_cast<int16_t>(sx + 6), 22);
    }
    setRGB(0x7000, 0x5800, 0x9000);
    frameRect(477, 6, 575, 23);

    setRGB(0x4800, 0x3800, 0x6800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));

    a.bl("render_fx_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Plasma & Fire Lab (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Particle Physics Lab (PPC):
// 512 IEEE-754 single-precision FPU particles + phosphor motion trails in GWorld
// Modes: 1:Galaxy, 2:Fountain, 3:Attractor, 4:Fireworks
// =============================================================================
bool buildParticlesPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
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
        {"sin",             kPEFTVectorSymbol}, // 39
        {"cos",             kPEFTVectorSymbol}, // 40
        {"GetMouse",        kPEFTVectorSymbol}, // 41
        {"Button",          kPEFTVectorSymbol}, // 42
        {"qd",              kPEFDataSymbol},    // 43
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kW    = 288;
    constexpr int16_t kH    = 192;
    constexpr int16_t kN    = 512;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;

    // ---- RTOC Data Layout (all offsets < 13500, safe for int16_t!) ----
    constexpr int16_t kBiasPos      = 184;
    constexpr int16_t kInsnPerFrame = 192;
    constexpr int16_t kLastMips     = 200;
    constexpr int16_t kUs0          = 208;
    constexpr int16_t kUs1          = 216;
    constexpr int16_t kTmpDbl       = 224;

    constexpr int16_t kHalfW        = 232;
    constexpr int16_t kHalfH        = 236;
    constexpr int16_t kZeroF        = 240;
    constexpr int16_t kOneF         = 244;
    constexpr int16_t kGM           = 248;
    constexpr int16_t kSoft         = 252;
    constexpr int16_t kDt           = 256;
    constexpr int16_t kGrav         = 260;
    constexpr int16_t kDrag         = 264;
    constexpr int16_t kBounce       = 268;
    constexpr int16_t kMaxXF        = 272;
    constexpr int16_t kMaxYF        = 276;
    constexpr int16_t kMinF         = 280;
    constexpr int16_t kTwoPiF       = 284;
    constexpr int16_t kAttrX        = 288;
    constexpr int16_t kAttrY        = 292;
    constexpr int16_t kAttrStr      = 296;
    constexpr int16_t kMaxSpeed     = 300;
    constexpr int16_t kFireDrag     = 304;
    constexpr int16_t kFireGrav     = 308;
    constexpr int16_t kLifeDec      = 312;
    constexpr int16_t kInv256       = 316;
    constexpr int16_t kRadMin       = 320;
    constexpr int16_t kRadSpan      = 324;
    constexpr int16_t kTwist        = 328;
    constexpr int16_t kFountY       = 332;
    constexpr int16_t kSpdBase      = 336;
    constexpr int16_t kNegOneF      = 340;
    constexpr int16_t kGravAttr     = 344;
    constexpr int16_t kOrbitPhase   = 348;
    constexpr int16_t kOrbitRadX    = 352;
    constexpr int16_t kOrbitRadY    = 356;

    constexpr int16_t kMode         = 360; // 0=Galaxy, 1=Fountain, 2=Attractor, 3=Fireworks
    constexpr int16_t kTrails       = 364;
    constexpr int16_t kGravFlip     = 368; // 0=normal/attract, 1=flip/repel
    constexpr int16_t kPaused       = 372;
    constexpr int16_t kFrame        = 376;
    constexpr int16_t kRng          = 380;
    constexpr int16_t kWinPtr       = 384;
    constexpr int16_t kGwPtr        = 388;
    constexpr int16_t kGwRowBytes   = 392;
    constexpr int16_t kGwBase       = 396;
    constexpr int16_t kOutWin       = 400;
    constexpr int16_t kEvt          = 404; // 16B
    constexpr int16_t kRect         = 420; // 8B
    constexpr int16_t kSrcRect      = 428; // 8B
    constexpr int16_t kRGB          = 436; // 6B
    constexpr int16_t kPt           = 444; // 4B
    constexpr int16_t kCStr         = 448; // 80B
    constexpr int16_t kPStr         = 528; // 84B

    constexpr int16_t kStrTitle     = 616;
    constexpr int16_t kStrApple     = 648;
    constexpr int16_t kStrAppleIt   = 656;
    constexpr int16_t kStrFile      = 688;
    constexpr int16_t kStrFileIt    = 696;
    constexpr int16_t kStrMode      = 712;
    constexpr int16_t kStrModeIt    = 720; // 64B
    constexpr int16_t kStrOpt       = 784;
    constexpr int16_t kStrOptIt     = 792; // 64B
    constexpr int16_t kStrHudFmt    = 856; // 64B
    constexpr int16_t kBtnStr       = 920; // 7 x 12B = 84B
    constexpr int16_t kModeNameC    = 1008; // 4 x 12B = 48B
    constexpr int16_t kStrOnC       = 1056;
    constexpr int16_t kStrOffC      = 1064;
    constexpr int16_t kStrGPosC     = 1072;
    constexpr int16_t kStrGNegC     = 1080;
    constexpr int16_t kStrBtnPause  = 1088;
    constexpr int16_t kStrBtnRun    = 1100;
    constexpr int16_t kShellPal     = 1120; // 4 x 4B shell colors
    constexpr int16_t kParticles    = 1152; // 512 * 24B = 12288B -> 13440
    constexpr int16_t kDataSize     = 13456;

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF32 = [&](int16_t off, float f) {
        uint32_t u = 0; std::memcpy(&u, &f, 4); putBE32(off, u);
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
    putF64(kInsnPerFrame, 420000.0);
    putF64(kLastMips,     0.0);

    putF32(kHalfW,      144.0f);
    putF32(kHalfH,       96.0f);
    putF32(kZeroF,        0.0f);
    putF32(kOneF,         1.0f);
    putF32(kNegOneF,     -1.0f);
    putF32(kGM,         165.0f);
    putF32(kSoft,        36.0f);
    putF32(kDt,           0.65f);
    putF32(kGrav,         0.16f);
    putF32(kDrag,         0.992f);
    putF32(kBounce,      -0.72f);
    putF32(kMaxXF,      285.0f);
    putF32(kMaxYF,      189.0f);
    putF32(kMinF,         2.0f);
    putF32(kTwoPiF,       6.2831853f);
    putF32(kAttrX,      144.0f);
    putF32(kAttrY,       96.0f);
    putF32(kAttrStr,    140.0f);
    putF32(kMaxSpeed,     4.8f);
    putF32(kFireDrag,     0.976f);
    putF32(kFireGrav,     0.068f);
    putF32(kLifeDec,      0.016f);
    putF32(kInv256,       1.0f / 256.0f);
    putF32(kRadMin,      10.0f);
    putF32(kRadSpan,     76.0f);
    putF32(kTwist,        0.055f);
    putF32(kFountY,     180.0f);
    putF32(kSpdBase,      1.8f);
    putF32(kGravAttr,    95.0f);
    putF32(kOrbitPhase,   0.04f);
    putF32(kOrbitRadX,   68.0f);
    putF32(kOrbitRadY,   42.0f);

    putBE32(kMode, 0u);     // Galaxy!
    putBE32(kTrails, 1u);   // Luminous motion trails ON
    putBE32(kGravFlip, 0u);
    putBE32(kPaused, 0u);
    putBE32(kFrame, 0u);
    putBE32(kRng, 0x2468ACE1u);

    putPStr(kStrTitle,   "Particle Physics Lab (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Particles (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrMode,    "Mode");
    putPStr(kStrModeIt,  "1: Galaxy/1;2: Fountain/2;3: Attractor/3;4: Fireworks/4");
    putPStr(kStrOpt,     "Physics");
    putPStr(kStrOptIt,   "Toggle Trails/T;Flip Gravity/G;Pause or Resume/ ");
    putCStr(kStrHudFmt,  "Mode: %s  N:512  Trails:%s  %s  %.0f MIPS");
    static const char* const kBtns[7]   = {"1:Galaxy", "2:Fount", "3:Attr", "4:Firewk", "Trails", "Grav", "Pause"};
    static const char* const kMNames[4] = {"Galaxy", "Fountain", "Attractor", "Fireworks"};
    for (int i = 0; i < 7; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    for (int i = 0; i < 4; ++i) putCStr(static_cast<int16_t>(kModeNameC + i * 12), kMNames[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");
    putCStr(kStrGPosC, "+G"); putCStr(kStrGNegC, "-G");
    putPStr(kStrBtnPause, "Pause"); putPStr(kStrBtnRun, "Run");
    putBE32(kShellPal + 0,  0x00FFE040u); // Gold
    putBE32(kShellPal + 4,  0x00FF4878u); // Crimson-pink
    putBE32(kShellPal + 8,  0x0030F0FFu); // Electric cyan
    putBE32(kShellPal + 12, 0x0058FF90u); // Emerald

    PPCAsm a;
    auto lfs   = [&](uint32_t d, int16_t off, uint32_t ra) { a.emit((48u << 26) | (d << 21) | (ra << 16) | static_cast<uint16_t>(off)); };
    auto stfs  = [&](uint32_t s, int16_t off, uint32_t ra) { a.emit((52u << 26) | (s << 21) | (ra << 16) | static_cast<uint16_t>(off)); };
    auto fadds = [&](uint32_t d, uint32_t fa, uint32_t fb) { a.emit((59u << 26) | (d << 21) | (fa << 16) | (fb << 11) | (21u << 1)); };
    auto fsubs = [&](uint32_t d, uint32_t fa, uint32_t fb) { a.emit((59u << 26) | (d << 21) | (fa << 16) | (fb << 11) | (20u << 1)); };
    auto fmuls = [&](uint32_t d, uint32_t fa, uint32_t fc) { a.emit((59u << 26) | (d << 21) | (fa << 16) | (fc << 6) | (25u << 1)); };
    auto fdivs = [&](uint32_t d, uint32_t fa, uint32_t fb) { a.emit((59u << 26) | (d << 21) | (fa << 16) | (fb << 11) | (18u << 1)); };
    auto fmadds= [&](uint32_t d, uint32_t fa, uint32_t fc, uint32_t fb) { a.emit((59u << 26) | (d << 21) | (fa << 16) | (fb << 11) | (fc << 6) | (29u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto xor_  = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (316u << 1)); };
    auto and_  = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (28u << 1)); };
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
    // xorshift32 -> r9, returns float [0..1) in f1 (uses r8, r9, f0)
    auto rand01 = [&]() {
        a.lwz(9, kRng, 2);
        a.slwi(8, 9, 13); xor_(9, 9, 8);
        a.srwi(8, 9, 17); xor_(9, 9, 8);
        a.slwi(8, 9, 5);  xor_(9, 9, 8);
        a.stw(9, kRng, 2);
        a.andi_(9, 9, 255);
        i2dP(1, 9, 8);
        lfs(0, kInv256, 2);
        fmuls(1, 1, 0);
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(3, impOff(43), 2); a.addi(3, 3, 202);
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
    addMenu(3, kStrMode,  kStrModeIt);
    addMenu(4, kStrOpt,   kStrOptIt);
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

    a.bl("clear_fb");
    a.bl("init_particles");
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
    a.bl("step_and_render");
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
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect); a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); a.bl("handle_menu");
    a.b("ev_loop");

    static const int16_t kBL[7] = {8, 82, 146, 206, 272, 332, 386};
    static const int16_t kBR[7] = {78, 142, 202, 268, 328, 382, 446};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2); a.addi(3, 2, kPt); a.callTVector(impOff(28));
    a.lha(14, kPt, 2); a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    a.cmpwi(14, 5); a.blt("md_drag_attr");
    a.cmpwi(14, 24); a.bgt("md_drag_attr");
    for (int i = 0; i < 7; ++i) {
        std::string nxt = "pt_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 4) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kMode, 2); a.bl("clear_fb"); a.bl("init_particles"); a.bl("draw_ui"); }
        else if (i == 4) { a.bl("toggle_trails"); }
        else if (i == 5) { a.bl("toggle_grav"); }
        else             { a.bl("toggle_pause"); }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    // Interactive click-drag attractor / gravity well
    a.label("md_drag_attr");
    a.label("da_loop");
    a.addi(3, 2, kPt); a.callTVector(impOff(41));
    a.lha(14, kPt, 2); a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    a.addi(15, 15, static_cast<int16_t>(-kCanX)); a.srwi(15, 15, 1);
    a.addi(14, 14, static_cast<int16_t>(-kCanY)); a.srwi(14, 14, 1);
    a.cmpwi(15, 4); a.bge("da_x0"); a.li(15, 4); a.label("da_x0");
    a.cmpwi(15, static_cast<int16_t>(kW - 4)); a.ble("da_x1"); a.li(15, static_cast<int16_t>(kW - 4)); a.label("da_x1");
    a.cmpwi(14, 4); a.bge("da_y0"); a.li(14, 4); a.label("da_y0");
    a.cmpwi(14, static_cast<int16_t>(kH - 4)); a.ble("da_y1"); a.li(14, static_cast<int16_t>(kH - 4)); a.label("da_y1");
    i2dP(1, 15, 5); stfs(1, kAttrX, 2);
    i2dP(1, 14, 5); stfs(1, kAttrY, 2);
    a.bl("step_and_render");
    a.callTVector(impOff(42));
    a.cmpwi(3, 0); a.bne("da_loop");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit"); a.cmpwi(14, 'Q'); a.beq("do_quit"); a.cmpwi(14, 27); a.beq("do_quit");
    a.cmpwi(14, 't'); a.beq("kd_tr");   a.cmpwi(14, 'T'); a.beq("kd_tr");
    a.cmpwi(14, 'g'); a.beq("kd_gr");   a.cmpwi(14, 'G'); a.beq("kd_gr");
    a.cmpwi(14, ' '); a.beq("kd_pa");
    for (int i = 0; i < 4; ++i) { a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_m" + std::to_string(i)); }
    a.b("ev_loop");
    a.label("kd_tr"); a.bl("toggle_trails"); a.b("ev_loop");
    a.label("kd_gr"); a.bl("toggle_grav"); a.b("ev_loop");
    a.label("kd_pa"); a.bl("toggle_pause"); a.b("ev_loop");
    for (int i = 0; i < 4; ++i) {
        a.label("kd_m" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kMode, 2);
        a.bl("clear_fb"); a.bl("init_particles"); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("toggle_trails");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kTrails, 2); a.cmpwi(3, 0); a.bne("tt0"); a.li(3, 1); a.b("tts"); a.label("tt0"); a.li(3, 0);
    a.label("tts"); a.stw(3, kTrails, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_grav");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kGravFlip, 2); a.cmpwi(3, 0); a.bne("tg0"); a.li(3, 1); a.b("tgs"); a.label("tg0"); a.li(3, 0);
    a.label("tgs"); a.stw(3, kGravFlip, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("tp0"); a.li(3, 1); a.b("tps"); a.label("tp0"); a.li(3, 0);
    a.label("tps"); a.stw(3, kPaused, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_m"); a.cmpwi(15, 1); a.beq("do_quit"); a.b("hm_d");
    a.label("hm_m"); a.cmpwi(14, 3); a.bne("hm_o");
    a.cmpwi(15, 1); a.blt("hm_d"); a.cmpwi(15, 4); a.bgt("hm_d");
    a.addi(3, 15, -1); a.stw(3, kMode, 2); a.bl("clear_fb"); a.bl("init_particles"); a.bl("draw_ui"); a.b("hm_d");
    a.label("hm_o"); a.cmpwi(14, 4); a.bne("hm_d");
    a.cmpwi(15, 1); a.beq("hmo_t"); a.cmpwi(15, 2); a.beq("hmo_g"); a.cmpwi(15, 3); a.beq("hmo_p"); a.b("hm_d");
    a.label("hmo_t"); a.bl("toggle_trails"); a.b("hm_d");
    a.label("hmo_g"); a.bl("toggle_grav"); a.b("hm_d");
    a.label("hmo_p"); a.bl("toggle_pause");
    a.label("hm_d"); a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // clear_fb(): fill 288x192 GWorld with deep space 0x00050814
    a.label("clear_fb");
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);
    a.lis(5, 0x0005); a.ori(5, 5, 0x0814);
    a.li(6, 0);
    a.label("cf_y");
    a.li(7, 0);
    a.label("cf_x");
    a.slwi(8, 7, 2); stwx(5, 14, 8);
    a.addi(7, 7, 1); a.cmpwi(7, kW); a.blt("cf_x");
    a.add(14, 14, 15);
    a.addi(6, 6, 1); a.cmpwi(6, kH); a.blt("cf_y");
    a.blr();

    // init_particles(): seed all 512 particles for the active mode
    a.label("init_particles");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    lfs(1, kHalfW, 2); stfs(1, kAttrX, 2);
    lfs(1, kHalfH, 2); stfs(1, kAttrY, 2);
    a.addi(14, 2, kParticles);
    a.li(15, 0); // i = 0..511
    a.lwz(16, kMode, 2);
    a.label("ip_loop");
    a.cmpwi(16, 0); a.beq("ip_galaxy");
    a.cmpwi(16, 1); a.beq("ip_fountain");
    a.cmpwi(16, 2); a.beq("ip_attr");
    // Fireworks: 4 bursting shells
    a.andi_(17, 15, 3); // shell 0..3
    a.addi(3, 17, 0); a.mulli(3, 3, 56); a.addi(3, 3, 60); i2dP(14, 3, 5); // shell cx
    a.li(3, 56); a.andi_(4, 17, 1); a.mulli(4, 4, 28); a.add(3, 3, 4); i2dP(15, 3, 5); // shell cy
    stfs(14, 0, 14); stfs(15, 4, 14);
    rand01(); lfs(0, kTwoPiF, 2); fmuls(16, 1, 0); // angle
    a.fmr(1, 16); a.callTVector(impOff(40)); a.fmr(17, 1); // cos
    a.fmr(1, 16); a.callTVector(impOff(39)); a.fmr(18, 1); // sin
    rand01(); lfs(0, kSpdBase, 2); fmuls(1, 1, 0); lfs(0, kOneF, 2); fadds(1, 1, 0); // speed 1.0..2.8
    fmuls(17, 17, 1); fmuls(18, 18, 1);
    stfs(17, 8, 14); stfs(18, 12, 14);
    a.slwi(3, 17, 2); a.addi(4, 2, kShellPal); a.lwzx(3, 4, 3); a.stw(3, 16, 14);
    rand01(); lfs(0, kOneF, 2); fmadds(1, 1, 0, 0); stfs(1, 20, 14);
    a.b("ip_next");

    a.label("ip_galaxy");
    // Twin spiral arms + Keplerian orbital velocity + white-gold/cyan/magenta star palette
    rand01(); lfs(0, kRadSpan, 2); lfs(2, kRadMin, 2); fmadds(14, 1, 0, 2); // r = 10..86
    a.andi_(3, 15, 1); i2dP(15, 3, 5);
    a.li(3, 2); i2dP(2, 3, 5); lfs(0, kTwoPiF, 2); fdivs(0, 0, 2); fmuls(15, 15, 0); // arm * pi (load kTwoPiF AFTER i2dP!)
    lfs(0, kTwist, 2); fmadds(15, 14, 0, 15);
    rand01(); lfs(0, kOneF, 2); fsubs(1, 1, 0); lfs(0, kDt, 2); fmadds(15, 1, 0, 15); // jitter
    a.fmr(1, 15); a.callTVector(impOff(40)); a.fmr(16, 1); // cos
    a.fmr(1, 15); a.callTVector(impOff(39)); a.fmr(17, 1); // sin
    lfs(0, kHalfW, 2); fmadds(18, 14, 16, 0); // x = cx + r*cos
    lfs(0, kHalfH, 2); fmadds(19, 14, 17, 0); // y = cy + r*sin
    stfs(18, 0, 14); stfs(19, 4, 14);
    // v = sqrt(GM / (r + 12)) perpendicular (-sin, cos)
    lfs(0, kGM, 2); lfs(2, kRadMin, 2); fadds(3, 14, 2); fdivs(0, 0, 3); a.fsqrts(20, 0);
    a.fneg(18, 17); fmuls(18, 18, 20);
    fmuls(19, 16, 20);
    stfs(18, 8, 14); stfs(19, 12, 14);
    // Star color by radius: <30 white-gold, <58 electric cyan, >=58 neon magenta
    d2i(3, 14);
    a.cmpwi(3, 30); a.bge("ig_c1"); a.lis(4, 0x00FF); a.ori(4, 4, 0xF0A8); a.b("ig_cs");
    a.label("ig_c1"); a.cmpwi(3, 58); a.bge("ig_c2"); a.lis(4, 0x0030); a.ori(4, 4, 0xE8FF); a.b("ig_cs");
    a.label("ig_c2"); a.lis(4, 0x00F0); a.ori(4, 4, 0x58FF);
    a.label("ig_cs"); a.stw(4, 16, 14);
    lfs(0, kOneF, 2); stfs(0, 20, 14);
    a.b("ip_next");

    a.label("ip_fountain");
    lfs(0, kHalfW, 2); stfs(0, 0, 14);
    lfs(0, kFountY, 2); stfs(0, 4, 14);
    rand01(); lfs(0, kOneF, 2); fsubs(1, 1, 0); a.fmr(14, 1); // -1..0
    rand01(); fadds(1, 1, 14); lfs(0, kSpdBase, 2); fmuls(1, 1, 0); stfs(1, 8, 14);
    rand01(); lfs(0, kMaxSpeed, 2); fmuls(1, 1, 0); a.fneg(1, 1); lfs(0, kOneF, 2); fsubs(1, 1, 0); stfs(1, 12, 14);
    a.andi_(3, 15, 3); a.slwi(3, 3, 2); a.addi(4, 2, kShellPal); a.lwzx(3, 4, 3); a.stw(3, 16, 14);
    rand01(); stfs(1, 20, 14);
    a.b("ip_next");

    a.label("ip_attr");
    rand01(); lfs(0, kMaxXF, 2); fmuls(1, 1, 0); stfs(1, 0, 14);
    rand01(); lfs(0, kMaxYF, 2); fmuls(1, 1, 0); stfs(1, 4, 14);
    rand01(); lfs(0, kOneF, 2); fsubs(1, 1, 0); stfs(1, 8, 14);
    rand01(); lfs(0, kOneF, 2); fsubs(1, 1, 0); stfs(1, 12, 14);
    a.andi_(3, 15, 3); a.slwi(3, 3, 2); a.addi(4, 2, kShellPal); a.lwzx(3, 4, 3); a.stw(3, 16, 14);
    lfs(0, kOneF, 2); stfs(0, 20, 14);

    a.label("ip_next");
    a.addi(14, 14, 24); a.addi(15, 15, 1);
    a.cmpwi(15, kN); a.blt("ip_loop");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // step_and_render()
    // =========================================================================
    a.label("step_and_render");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    // Fade trails (87.5% decay) or clear to space
    a.lwz(3, kTrails, 2);
    a.cmpwi(3, 0); a.bne("sr_fade");
    a.bl("clear_fb"); a.b("sr_phys");
    a.label("sr_fade");
    a.lwz(14, kGwBase, 2); a.lwz(15, kGwRowBytes, 2);
    a.lis(11, 0x007F); a.ori(11, 11, 0x7F7F);
    a.lis(12, 0x003F); a.ori(12, 12, 0x3F3F);
    a.li(6, 0);
    a.label("fd_y");
    a.li(7, 0);
    a.label("fd_x");
    a.slwi(8, 7, 2); a.lwzx(9, 14, 8);
    a.srwi(10, 9, 1); and_(10, 10, 11);
    a.srwi(9, 9, 2);  and_(9, 9, 12);
    a.add(9, 9, 10); // exact 75% glowing phosphor fade!
    stwx(9, 14, 8);
    a.addi(7, 7, 1); a.cmpwi(7, kW); a.blt("fd_x");
    a.add(14, 14, 15);
    a.addi(6, 6, 1); a.cmpwi(6, kH); a.blt("fd_y");

    // Step all 512 particles in PPC IEEE-754 FPU & draw luminous 2x2 star heads
    a.label("sr_phys");
    a.lwz(3, kFrame, 2); a.addi(3, 3, 1); a.stw(3, kFrame, 2);
    a.lwz(16, kMode, 2);
    a.lwz(17, kGwBase, 2);
    a.lwz(18, kGwRowBytes, 2);
    a.lwz(19, kGravFlip, 2);
    lfs(20, kHalfW, 2); lfs(21, kHalfH, 2);
    lfs(22, kDt, 2);
    a.addi(14, 2, kParticles);
    a.li(15, 0);
    a.label("sp_loop");
    lfs(1, 0, 14); lfs(2, 4, 14); lfs(3, 8, 14); lfs(4, 12, 14); // x, y, vx, vy
    a.cmpwi(16, 0); a.beq("ph_gal");
    a.cmpwi(16, 1); a.beq("ph_fnt");
    a.cmpwi(16, 2); a.beq("ph_att");
    // Fireworks
    lfs(0, kFireGrav, 2); a.cmpwi(19, 0); a.beq("pf_gok"); a.fneg(0, 0); a.label("pf_gok");
    fadds(4, 4, 0);
    lfs(0, kFireDrag, 2); fmuls(3, 3, 0); fmuls(4, 4, 0);
    fadds(1, 1, 3); fadds(2, 2, 4);
    lfs(5, 20, 14); lfs(0, kLifeDec, 2); fsubs(5, 5, 0);
    lfs(0, kZeroF, 2); a.fcmpu(0, 5, 0); a.bgt("pf_lrok");
    // Respawn shell burst
    a.andi_(23, 15, 3); a.mulli(23, 23, 56); a.addi(23, 23, 60); i2dP(1, 23, 5);
    a.li(23, 56); a.andi_(24, 15, 1); a.mulli(24, 24, 28); a.add(23, 23, 24); i2dP(2, 23, 5);
    rand01(); lfs(0, kTwoPiF, 2); fmuls(10, 1, 0);
    a.fmr(1, 10); a.callTVector(impOff(40)); a.fmr(3, 1);
    a.fmr(1, 10); a.callTVector(impOff(39)); a.fmr(4, 1);
    rand01(); lfs(0, kSpdBase, 2); fmuls(1, 1, 0); lfs(0, kOneF, 2); fadds(1, 1, 0);
    fmuls(3, 3, 1); fmuls(4, 4, 1);
    a.fmr(1, 1); lfs(1, 0, 14); // restore shell pos
    a.andi_(23, 15, 3); a.mulli(23, 23, 56); a.addi(23, 23, 60); i2dP(1, 23, 5);
    a.li(23, 56); a.andi_(24, 15, 1); a.mulli(24, 24, 28); a.add(23, 23, 24); i2dP(2, 23, 5);
    lfs(5, kOneF, 2);
    a.label("pf_lrok"); stfs(5, 20, 14); a.b("sp_store");

    // Galaxy: real inverse-square softened Newtonian gravity!
    a.label("ph_gal");
    lfs(5, kAttrX, 2); lfs(6, kAttrY, 2);
    fsubs(7, 5, 1); fsubs(8, 6, 2);
    fmuls(9, 7, 7); fmadds(9, 8, 8, 9); lfs(0, kSoft, 2); fadds(9, 9, 0); // r^2 + soft
    a.fsqrts(10, 9); fmuls(9, 9, 10); // (r^2+soft)^(3/2)
    lfs(0, kGM, 2); a.cmpwi(19, 0); a.beq("pg_ok"); a.fneg(0, 0); a.label("pg_ok");
    fdivs(9, 0, 9);
    fmuls(9, 9, 22);
    fmadds(3, 7, 9, 3); fmadds(4, 8, 9, 4);
    fmadds(1, 3, 22, 1); fmadds(2, 4, 22, 2);
    a.b("sp_store");

    // Fountain: gravity + floor bounce + drag + respawn
    a.label("ph_fnt");
    lfs(0, kGrav, 2); a.cmpwi(19, 0); a.beq("pn_g"); a.fneg(0, 0); a.label("pn_g");
    fadds(4, 4, 0);
    lfs(0, kDrag, 2); fmuls(3, 3, 0); fmuls(4, 4, 0);
    fadds(1, 1, 3); fadds(2, 2, 4);
    lfs(0, kMaxYF, 2); a.fcmpu(0, 2, 0); a.ble("pn_b");
    a.fmr(2, 0); lfs(0, kBounce, 2); fmuls(4, 4, 0);
    a.label("pn_b");
    lfs(5, 20, 14); lfs(0, kLifeDec, 2); fsubs(5, 5, 0);
    lfs(0, kZeroF, 2); a.fcmpu(0, 5, 0); a.bgt("pn_lok");
    lfs(1, kHalfW, 2); lfs(2, kFountY, 2);
    rand01(); lfs(0, kOneF, 2); fsubs(1, 1, 0); a.fmr(11, 1);
    rand01(); fadds(3, 1, 11); lfs(0, kSpdBase, 2); fmuls(3, 3, 0);
    rand01(); lfs(0, kMaxSpeed, 2); fmuls(4, 1, 0); a.fneg(4, 4); lfs(0, kOneF, 2); fsubs(4, 4, 0);
    lfs(1, kHalfW, 2); lfs(2, kFountY, 2); lfs(5, kOneF, 2);
    a.label("pn_lok"); stfs(5, 20, 14); a.b("sp_store");

    // Attractor: swirling well at (kAttrX, kAttrY) with drag
    a.label("ph_att");
    lfs(5, kAttrX, 2); lfs(6, kAttrY, 2);
    fsubs(7, 5, 1); fsubs(8, 6, 2);
    fmuls(9, 7, 7); fmadds(9, 8, 8, 9); lfs(0, kSoft, 2); fadds(9, 9, 0);
    lfs(0, kGravAttr, 2); a.cmpwi(19, 0); a.beq("pa_ok"); a.fneg(0, 0); a.label("pa_ok");
    fdivs(9, 0, 9);
    fmadds(3, 7, 9, 3); fmadds(4, 8, 9, 4);
    lfs(0, kDrag, 2); fmuls(3, 3, 0); fmuls(4, 4, 0);
    fadds(1, 1, 3); fadds(2, 2, 4);

    a.label("sp_store");
    stfs(1, 0, 14); stfs(2, 4, 14); stfs(3, 8, 14); stfs(4, 12, 14);
    d2i(3, 1); d2i(4, 2);
    a.cmpwi(3, 1); a.blt("sp_next"); a.cmpwi(3, static_cast<int16_t>(kW - 2)); a.bge("sp_next");
    a.cmpwi(4, 1); a.blt("sp_next"); a.cmpwi(4, static_cast<int16_t>(kH - 2)); a.bge("sp_next");
    a.mulli(4, 4, static_cast<int16_t>(kW * 4));
    a.add(4, 17, 4); a.slwi(3, 3, 2);
    a.lwz(5, 16, 14);
    stwx(5, 4, 3);
    a.addi(6, 3, 4); stwx(5, 4, 6);
    a.add(7, 4, 18); stwx(5, 7, 3);

    a.label("sp_next");
    a.addi(14, 14, 24); a.addi(15, 15, 1);
    a.cmpwi(15, kN); a.blt("sp_loop");

    // Draw bright central core star in Galaxy mode
    a.cmpwi(16, 0); a.bne("sr_blit");
    a.li(3, static_cast<int16_t>(kW / 2 - 2)); a.li(4, static_cast<int16_t>(kH / 2 - 2));
    a.lis(5, 0x00FF); a.ori(5, 5, 0xFFF0);
    a.li(6, 0);
    a.label("gc_y"); a.li(7, 0); a.label("gc_x");
    a.add(8, 4, 6); a.mulli(8, 8, static_cast<int16_t>(kW * 4)); a.add(8, 17, 8);
    a.add(9, 3, 7); a.slwi(9, 9, 2); stwx(5, 8, 9);
    a.addi(7, 7, 1); a.cmpwi(7, 4); a.blt("gc_x");
    a.addi(6, 6, 1); a.cmpwi(6, 4); a.blt("gc_y");

    // Blit 288x192 -> 576x384 + live HUD
    a.label("sr_blit");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("pt_us"); a.li(3, 1); a.label("pt_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x0E00, 0x1000, 0x2000);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kMode, 2); a.mulli(5, 5, 12); a.addi(6, 2, kModeNameC); a.add(5, 6, 5);
    a.lwz(6, kTrails, 2); a.cmpwi(6, 0); a.bne("pt_tr1"); a.addi(6, 2, kStrOffC); a.b("pt_tr2");
    a.label("pt_tr1"); a.addi(6, 2, kStrOnC);
    a.label("pt_tr2");
    a.lwz(7, kGravFlip, 2); a.cmpwi(7, 0); a.bne("pt_gr1"); a.addi(7, 2, kStrGPosC); a.b("pt_gr2");
    a.label("pt_gr1"); a.addi(7, 2, kStrGNegC);
    a.label("pt_gr2");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("pth_ok"); a.li(3, 76); a.label("pth_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("pth_cp"); a.cmpw(4, 3); a.bge("pth_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("pth_cp");
    a.label("pth_dr");
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x8800, 0xE800, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x1200, 0x1600, 0x2800);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kMode, 2);
    for (int i = 0; i < 7; ++i) {
        if (i < 4) {
            std::string offLbl = "ptb_off" + std::to_string(i), txtLbl = "ptb_txt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x2800, 0xD800, 0xFF00); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1000, 0x1C00); a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x2200, 0x2800, 0x4200); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE000, 0xF000, 0xFF00);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x2C00, 0x2400, 0x4400); paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xFF00, 0xD800, 0x6000);
            a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 6) {
                a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("ptp_r");
                a.addi(3, 2, kStrBtnPause); a.b("ptp_d");
                a.label("ptp_r"); a.addi(3, 2, kStrBtnRun);
                a.label("ptp_d"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x4800, 0x5800, 0x8000);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    setRGB(0x3800, 0x4800, 0x7000);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("step_and_render");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Particle Physics Lab (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC 3D Textured Maze Raycaster (PPC):
// Wolf3D-style DDA raycaster + 4 procedural 16x16 textures + N/S vs E/W shade +
// depth fog + corner 2D minimap + Auto-Pilot explorer + 3 maze maps
// =============================================================================
bool buildMaze3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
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
        {"sin",             kPEFTVectorSymbol}, // 39
        {"cos",             kPEFTVectorSymbol}, // 40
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

    // ---- RTOC Data Layout (all offsets < 6000!) ----
    constexpr int16_t kBiasPos      = 176;
    constexpr int16_t kInsnPerFrame = 184;
    constexpr int16_t kLastMips     = 192;
    constexpr int16_t kUs0          = 200;
    constexpr int16_t kUs1          = 208;
    constexpr int16_t kTmpDbl       = 216;
    constexpr int16_t kPosX         = 224;
    constexpr int16_t kPosY         = 232;
    constexpr int16_t kYaw          = 240;
    constexpr int16_t kDirX         = 248;
    constexpr int16_t kDirY         = 256;
    constexpr int16_t kPlaneX       = 264;
    constexpr int16_t kPlaneY       = 272;
    constexpr int16_t kFovPlane     = 280; // 0.66
    constexpr int16_t kZero         = 288;
    constexpr int16_t kOne          = 296;
    constexpr int16_t kTwo          = 304;
    constexpr int16_t kInvW         = 312; // 2.0 / 288.0
    constexpr int16_t kHeightF      = 320; // 192.0
    constexpr int16_t kHalfH        = 328; // 96.0
    constexpr int16_t kBigDist      = 336; // 1e9
    constexpr int16_t kTex16        = 344; // 16.0
    constexpr int16_t kMoveStep     = 352; // 0.14
    constexpr int16_t kTurnStep     = 360; // 0.08
    constexpr int16_t kAutoTurn     = 368; // 0.045
    constexpr int16_t kRadToDeg     = 376; // 57.2957795
    constexpr int16_t kAutoDist     = 384; // 0.72
    constexpr int16_t kFog1         = 392; // 2.8
    constexpr int16_t kFog2         = 400; // 5.5
    constexpr int16_t kFog3         = 408; // 8.2

    constexpr int16_t kCurMap       = 416; // 0..2
    constexpr int16_t kAutoPilot    = 420; // 1=ON
    constexpr int16_t kShowMap      = 424; // 1=ON
    constexpr int16_t kWinPtr       = 428;
    constexpr int16_t kGwPtr        = 432;
    constexpr int16_t kGwRowBytes   = 436;
    constexpr int16_t kGwBase       = 440;
    constexpr int16_t kOutWin       = 444;
    constexpr int16_t kEvt          = 448; // 16B
    constexpr int16_t kRect         = 464; // 8B
    constexpr int16_t kSrcRect      = 472; // 8B
    constexpr int16_t kRGB          = 480; // 6B
    constexpr int16_t kCStr         = 488; // 80B
    constexpr int16_t kPStr         = 568; // 84B

    constexpr int16_t kStrTitle     = 656;
    constexpr int16_t kStrApple     = 688;
    constexpr int16_t kStrAppleIt   = 696;
    constexpr int16_t kStrFile      = 728;
    constexpr int16_t kStrFileIt    = 736;
    constexpr int16_t kStrMaze      = 752;
    constexpr int16_t kStrMazeIt    = 760; // 56B
    constexpr int16_t kStrView      = 816;
    constexpr int16_t kStrViewIt    = 824; // 56B
    constexpr int16_t kStrHudFmt    = 880; // 64B
    constexpr int16_t kBtnStr       = 944; // 6 x 12B = 72B
    constexpr int16_t kMapNameC     = 1016; // 3 x 12B = 36B
    constexpr int16_t kStrOnC       = 1056;
    constexpr int16_t kStrOffC      = 1064;
    constexpr int16_t kMaps         = 1088; // 3 x 256 = 768B -> 1856
    constexpr int16_t kTextures     = 1856; // 4 x 256 x 4 = 4096B -> 5952
    constexpr int16_t kMiniCol      = 5952; // 5 x 4 = 20B
    constexpr int16_t kDataSize     = 5984;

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
    putF64(kInsnPerFrame, 420000.0);
    putF64(kLastMips,     0.0);
    putF64(kPosX,         2.5);
    putF64(kPosY,         2.5);
    putF64(kYaw,          0.32); // Looking right down a rich Red Brick + Stone + Blue Tech corridor!
    putF64(kFovPlane,     0.66);
    putF64(kZero,         0.0);
    putF64(kOne,          1.0);
    putF64(kTwo,          2.0);
    putF64(kInvW,         2.0 / 288.0);
    putF64(kHeightF,      192.0);
    putF64(kHalfH,        96.0);
    putF64(kBigDist,      1e9);
    putF64(kTex16,        16.0);
    putF64(kMoveStep,     0.14);
    putF64(kTurnStep,     0.09);
    putF64(kAutoTurn,     0.055);
    putF64(kRadToDeg,     57.295779513);
    putF64(kAutoDist,     0.78);
    putF64(kFog1,         2.8);
    putF64(kFog2,         5.5);
    putF64(kFog3,         8.2);

    putBE32(kCurMap,    0u);
    putBE32(kAutoPilot, 1u); // ON by default!
    putBE32(kShowMap,   1u); // Corner minimap ON

    putPStr(kStrTitle,   "3D Maze Explorer (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About 3D Maze (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrMaze,    "Maze");
    putPStr(kStrMazeIt,  "1: Catacombs/1;2: Tech Base/2;3: Vault/3");
    putPStr(kStrView,    "View");
    putPStr(kStrViewIt,  "Auto-Pilot/A;Minimap/M;Reset");
    putCStr(kStrHudFmt,  "Maze:%s Pos:(%.1f,%.1f) Auto:%s %.0f MIPS");
    static const char* const kBtns[6]   = {"1:Catac", "2:Tech", "3:Vault", "Auto", "Map", "Reset"};
    static const char* const kMNames[3] = {"Catacombs", "Tech Base", "Vault"};
    for (int i = 0; i < 6; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    for (int i = 0; i < 3; ++i) putCStr(static_cast<int16_t>(kMapNameC + i * 12), kMNames[i]);
    putCStr(kStrOnC, "ON"); putCStr(kStrOffC, "OFF");

    // 3 rich 16x16 maze maps (1=Brick, 2=Stone, 3=Blue Tech, 4=Gold Exit)
    static const uint8_t kMapSrc[3][16][16] = {
        // 0: Catacombs
        {{1,1,1,1,1,1,1,1,2,2,2,2,3,3,3,3},
         {1,0,0,0,0,0,0,0,0,0,0,2,0,0,0,3},
         {1,0,0,0,0,0,3,0,0,2,0,2,0,4,0,3},
         {1,0,0,2,2,0,3,0,0,2,0,0,0,0,0,3},
         {1,0,0,0,0,0,0,0,0,0,0,3,3,0,3,3},
         {1,0,1,0,0,0,0,2,2,0,0,0,0,0,0,2},
         {1,0,1,0,3,3,0,0,0,0,1,0,0,2,0,2},
         {1,0,0,0,3,0,0,0,4,0,1,0,0,2,0,2},
         {2,0,0,0,0,0,1,0,0,0,0,0,0,0,0,2},
         {2,0,2,2,0,0,1,1,0,0,3,3,0,1,0,1},
         {2,0,0,0,0,0,0,0,0,0,3,0,0,1,0,1},
         {2,0,1,0,0,2,0,0,0,0,0,0,0,0,0,1},
         {3,0,1,0,0,2,0,3,3,0,0,2,2,0,0,1},
         {3,0,0,0,0,0,0,3,0,0,0,0,0,0,4,1},
         {3,0,0,3,0,0,0,0,0,1,0,0,0,0,0,1},
         {3,3,3,3,2,2,2,2,1,1,1,1,1,1,1,1}},
        // 1: Tech Base
        {{3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3},
         {3,0,0,0,0,0,3,0,0,0,0,0,0,0,4,3},
         {3,0,2,0,2,0,3,0,3,3,3,0,2,2,0,3},
         {3,0,0,0,0,0,0,0,0,0,3,0,0,0,0,3},
         {3,0,3,3,0,3,3,3,0,0,3,0,1,1,0,3},
         {3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3},
         {3,3,0,2,2,0,4,0,2,2,0,3,3,0,3,3},
         {3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3},
         {3,0,1,0,3,0,0,0,0,0,3,0,2,0,0,3},
         {3,0,1,0,3,0,2,2,2,0,3,0,2,0,1,3},
         {3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3},
         {3,0,3,3,3,0,1,0,1,0,3,3,0,2,0,3},
         {3,0,0,0,0,0,1,0,1,0,0,0,0,2,0,3},
         {3,0,2,0,4,0,0,0,0,0,2,0,0,0,0,3},
         {3,0,0,0,0,0,0,3,0,0,0,0,4,0,0,3},
         {3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3}},
        // 2: Vault
        {{4,4,2,2,2,2,2,2,2,2,2,2,2,2,4,4},
         {4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4},
         {2,0,1,1,0,0,3,3,3,3,0,0,1,1,0,2},
         {2,0,1,0,0,0,0,0,0,0,0,0,0,1,0,2},
         {2,0,0,0,4,0,0,2,2,0,0,4,0,0,0,2},
         {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
         {2,0,3,0,0,1,0,0,0,0,1,0,0,3,0,2},
         {2,0,3,0,2,0,0,4,4,0,0,2,0,3,0,2},
         {2,0,3,0,2,0,0,4,4,0,0,2,0,3,0,2},
         {2,0,3,0,0,1,0,0,0,0,1,0,0,3,0,2},
         {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
         {2,0,0,0,4,0,0,2,2,0,0,4,0,0,0,2},
         {2,0,1,0,0,0,0,0,0,0,0,0,0,1,0,2},
         {2,0,1,1,0,0,3,3,3,3,0,0,1,1,0,2},
         {4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4},
         {4,4,2,2,2,2,2,2,2,2,2,2,2,2,4,4}},
    };
    for (int m = 0; m < 3; ++m)
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                data[kMaps + m * 256 + y * 16 + x] = kMapSrc[m][y][x];

    // 4 crisp procedural 16x16 wall textures (xRGB8888)
    auto setTex = [&](int ti, int x, int y, uint32_t col) {
        putBE32(static_cast<int16_t>(kTextures + (ti * 256 + y * 16 + x) * 4), col);
    };
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            // 0: Red Brick with crisp mortar seams
            bool mortar = (y % 4 == 0) || (((y / 4) & 1) ? ((x + 4) % 8 == 0) : (x % 8 == 0));
            uint32_t brickShade = ((x * 7 + y * 13) & 15) * 0x020101u;
            setTex(0, x, y, mortar ? 0x00B8B0A4u : (0x00A83428u + brickShade));
            // 1: Carved Stone Ashlar
            bool bevel = (x == 0 || y == 0 || x == 15 || y == 15 || (x == 8 && y < 8) || (y == 8));
            uint32_t stNoise = ((x * 11 ^ y * 5) & 7) * 0x040405u;
            setTex(1, x, y, bevel ? 0x00485060u : (0x00808898u + stNoise));
            // 2: Blue Sci-Fi Tech Panel with glowing cyan circuits
            bool edge = (x == 0 || y == 0 || x == 15 || y == 15);
            bool neon = ((y == 7 || y == 8) && x >= 2 && x <= 13) || (x == 7 && y >= 2 && y <= 13);
            bool rivet = (x == 2 || x == 13) && (y == 2 || y == 13);
            setTex(2, x, y, edge ? 0x00142848u : (neon ? 0x0028E8FFu : (rivet ? 0x0090B8E8u : 0x00285CA8u)));
            // 3: Gold Exit Portal with ornate inner glow
            bool frame = (x == 0 || y == 0 || x == 15 || y == 15);
            bool inner = (x >= 4 && x <= 11 && y >= 4 && y <= 11);
            bool core  = (x >= 6 && x <= 9 && y >= 6 && y <= 9);
            setTex(3, x, y, frame ? 0x00785008u : (core ? 0x00FFF8B0u : (inner ? 0x00FFC820u : 0x00D08C14u)));
        }
    }
    putBE32(kMiniCol + 0,  0x00181C28u);
    putBE32(kMiniCol + 4,  0x00C84030u);
    putBE32(kMiniCol + 8,  0x008894A8u);
    putBE32(kMiniCol + 12, 0x002898F0u);
    putBE32(kMiniCol + 16, 0x00FFD040u);

    PPCAsm a;
    auto lbzx  = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto fabs_ = [&](uint32_t d, uint32_t b) { a.emit((63u << 26) | (d << 21) | (b << 11) | (264u << 1)); };
    auto and_  = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (28u << 1)); };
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
    addMenu(3, kStrMaze,  kStrMazeIt);
    addMenu(4, kStrView,  kStrViewIt);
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
    a.bl("update_camera");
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
    a.lwz(3, kAutoPilot, 2); a.cmpwi(3, 0); a.beq("ev_loop");
    a.bl("step_autopilot");
    a.bl("render_maze_and_hud");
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
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect); a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); a.bl("handle_menu");
    a.b("ev_loop");

    static const int16_t kBL[6] = {8, 80, 146, 212, 274, 336};
    static const int16_t kBR[6] = {76, 142, 208, 268, 330, 398};
    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kSrcRect, 2); a.addi(3, 2, kSrcRect); a.callTVector(impOff(28));
    a.lha(14, kSrcRect, 2); a.lha(15, static_cast<int16_t>(kSrcRect + 2), 2);
    a.cmpwi(14, 5); a.blt("ev_loop"); a.cmpwi(14, 24); a.bgt("ev_loop");
    for (int i = 0; i < 6; ++i) {
        std::string nxt = "mz_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt); a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 3) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMap, 2); a.bl("reset_pos"); a.bl("draw_ui"); }
        else if (i == 3) { a.bl("toggle_auto"); }
        else if (i == 4) { a.bl("toggle_map"); }
        else             { a.bl("reset_pos"); a.bl("render_maze_and_hud"); }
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
    a.cmpwi(14, 'm'); a.beq("kd_map");  a.cmpwi(14, 'M'); a.beq("kd_map");
    a.cmpwi(14, 'w'); a.beq("kd_fwd");  a.cmpwi(14, 'W'); a.beq("kd_fwd"); a.cmpwi(14, 0x1E); a.beq("kd_fwd");
    a.cmpwi(14, 's'); a.beq("kd_back"); a.cmpwi(14, 'S'); a.beq("kd_back"); a.cmpwi(14, 0x1F); a.beq("kd_back");
    a.cmpwi(14, 'j'); a.beq("kd_tl");   a.cmpwi(14, 'J'); a.beq("kd_tl");  a.cmpwi(14, 0x1C); a.beq("kd_tl");
    a.cmpwi(14, 'l'); a.beq("kd_tr");   a.cmpwi(14, 'L'); a.beq("kd_tr");  a.cmpwi(14, 0x1D); a.beq("kd_tr");
    a.cmpwi(14, 'd'); a.beq("kd_tr");   a.cmpwi(14, 'D'); a.beq("kd_tr");
    for (int i = 0; i < 3; ++i) { a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_mp" + std::to_string(i)); }
    a.b("ev_loop");

    a.label("kd_auto"); a.bl("toggle_auto"); a.b("ev_loop");
    a.label("kd_map");  a.bl("toggle_map");  a.b("ev_loop");
    a.label("kd_fwd");  a.lfd(1, kMoveStep, 2); a.bl("try_move"); a.bl("render_maze_and_hud"); a.b("ev_loop");
    a.label("kd_back"); a.lfd(1, kMoveStep, 2); a.fneg(1, 1); a.bl("try_move"); a.bl("render_maze_and_hud"); a.b("ev_loop");
    a.label("kd_tl");   a.lfd(1, kYaw, 2); a.lfd(0, kTurnStep, 2); a.fsub(1, 1, 0); a.stfd(1, kYaw, 2); a.bl("update_camera"); a.bl("render_maze_and_hud"); a.b("ev_loop");
    a.label("kd_tr");   a.lfd(1, kYaw, 2); a.lfd(0, kTurnStep, 2); a.fadd(1, 1, 0); a.stfd(1, kYaw, 2); a.bl("update_camera"); a.bl("render_maze_and_hud"); a.b("ev_loop");
    for (int i = 0; i < 3; ++i) {
        a.label("kd_mp" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMap, 2); a.bl("reset_pos"); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("toggle_auto");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoPilot, 2); a.cmpwi(3, 0); a.bne("ta0"); a.li(3, 1); a.b("tas"); a.label("ta0"); a.li(3, 0);
    a.label("tas"); a.stw(3, kAutoPilot, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_map");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kShowMap, 2); a.cmpwi(3, 0); a.bne("tm0"); a.li(3, 1); a.b("tms"); a.label("tm0"); a.li(3, 0);
    a.label("tms"); a.stw(3, kShowMap, 2); a.bl("render_maze_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("reset_pos");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.li(3, 2); i2dP(1, 3, 4); a.lfd(0, kOne, 2); a.lfd(2, kTwo, 2); a.fdiv(0, 0, 2); a.fadd(1, 1, 0);
    a.stfd(1, kPosX, 2); a.stfd(1, kPosY, 2);
    a.lfd(1, kMoveStep, 2); a.fadd(1, 1, 1); a.stfd(1, kYaw, 2);
    a.bl("update_camera");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("update_camera");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kYaw, 2); a.callTVector(impOff(40)); a.stfd(1, kDirX, 2);
    a.lfd(1, kYaw, 2); a.callTVector(impOff(39)); a.stfd(1, kDirY, 2);
    a.lfd(0, kFovPlane, 2);
    a.lfd(1, kDirY, 2); a.fneg(1, 1); a.fmul(1, 1, 0); a.stfd(1, kPlaneX, 2);
    a.lfd(1, kDirX, 2); a.fmul(1, 1, 0); a.stfd(1, kPlaneY, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // try_move(f1 = stepDist): wall-sliding collision check against active 16x16 map
    a.label("try_move");
    a.lwz(3, kCurMap, 2); a.slwi(3, 3, 8); a.addi(4, 2, kMaps); a.add(4, 4, 3);
    a.lfd(2, kPosX, 2); a.lfd(3, kDirX, 2); a.fmadd(5, 3, 1, 2); // nx
    a.lfd(4, kPosY, 2); a.lfd(6, kDirY, 2); a.fmadd(7, 6, 1, 4); // ny
    d2i(5, 5); d2i(6, 4);
    a.cmpwi(5, 1); a.blt("mv_y"); a.cmpwi(5, 14); a.bgt("mv_y");
    a.slwi(7, 6, 4); a.add(7, 7, 5); lbzx(8, 4, 7);
    a.cmpwi(8, 0); a.bne("mv_y");
    a.stfd(5, kPosX, 2);
    a.label("mv_y");
    d2i(5, 2); d2i(6, 7);
    a.cmpwi(6, 1); a.blt("mv_ret"); a.cmpwi(6, 14); a.bgt("mv_ret");
    a.slwi(7, 6, 4); a.add(7, 7, 5); lbzx(8, 4, 7);
    a.cmpwi(8, 0); a.bne("mv_ret");
    a.stfd(7, kPosY, 2);
    a.label("mv_ret"); a.blr();

    // step_autopilot(): look ahead; walk forward if clear, otherwise smoothly turn!
    a.label("step_autopilot");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurMap, 2); a.slwi(3, 3, 8); a.addi(4, 2, kMaps); a.add(4, 4, 3);
    a.lfd(2, kPosX, 2); a.lfd(3, kDirX, 2); a.lfd(0, kAutoDist, 2); a.fmadd(5, 3, 0, 2);
    a.lfd(2, kPosY, 2); a.lfd(3, kDirY, 2); a.fmadd(6, 3, 0, 2);
    d2i(5, 5); d2i(6, 6);
    a.slwi(7, 6, 4); a.add(7, 7, 5); lbzx(8, 4, 7);
    a.cmpwi(8, 0); a.bne("ap_turn");
    a.lfd(1, kMoveStep, 2); a.bl("try_move");
    a.lfd(1, kYaw, 2); a.lfd(0, kAutoTurn, 2); a.lfd(2, kMoveStep, 2); a.fmadd(1, 0, 2, 1); a.stfd(1, kYaw, 2);
    a.bl("update_camera"); a.b("ap_done");
    a.label("ap_turn");
    a.lfd(1, kYaw, 2); a.lfd(0, kAutoTurn, 2); a.fadd(1, 1, 0); a.stfd(1, kYaw, 2);
    a.bl("update_camera");
    a.label("ap_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_m"); a.cmpwi(15, 1); a.beq("do_quit"); a.b("hm_d");
    a.label("hm_m"); a.cmpwi(14, 3); a.bne("hm_v");
    a.cmpwi(15, 1); a.blt("hm_d"); a.cmpwi(15, 3); a.bgt("hm_d");
    a.addi(3, 15, -1); a.stw(3, kCurMap, 2); a.bl("reset_pos"); a.bl("draw_ui"); a.b("hm_d");
    a.label("hm_v"); a.cmpwi(14, 4); a.bne("hm_d");
    a.cmpwi(15, 1); a.beq("hmv_a"); a.cmpwi(15, 2); a.beq("hmv_m"); a.cmpwi(15, 3); a.beq("hmv_r"); a.b("hm_d");
    a.label("hmv_a"); a.bl("toggle_auto"); a.b("hm_d");
    a.label("hmv_m"); a.bl("toggle_map"); a.b("hm_d");
    a.label("hmv_r"); a.bl("reset_pos"); a.bl("render_maze_and_hud");
    a.label("hm_d"); a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // render_maze_and_hud(): Wolf3D DDA Raycaster + Minimap + HUD
    // =========================================================================
    a.label("render_maze_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    a.lwz(14, kGwBase, 2);
    a.lwz(15, kGwRowBytes, 2);
    a.lwz(3, kCurMap, 2); a.slwi(3, 3, 8); a.addi(16, 2, kMaps); a.add(16, 16, 3);
    a.addi(17, 2, kTextures);
    a.lfd(14, kPosX, 2); a.lfd(15, kPosY, 2);
    a.lfd(16, kDirX, 2); a.lfd(17, kDirY, 2);
    a.lfd(18, kPlaneX, 2); a.lfd(19, kPlaneY, 2);
    d2i(18, 14); d2i(19, 15); // player mapX, mapY

    a.li(20, 0); // screen column x = 0..287
    a.label("rc_col");
    i2dP(1, 20, 5); a.lfd(0, kInvW, 2); a.lfd(2, kOne, 2); a.fmsub(1, 1, 0, 2); // camX in [-1, 1]
    a.fmadd(20, 18, 1, 16); // rayDirX
    a.fmadd(21, 19, 1, 17); // rayDirY

    // deltaDistX = fabs(1 / rayDirX), deltaDistY = fabs(1 / rayDirY)
    a.lfd(0, kZero, 2); a.fcmpu(0, 20, 0); a.bne("dx_nz");
    a.lfd(22, kBigDist, 2); a.b("dx_ok");
    a.label("dx_nz"); a.lfd(0, kOne, 2); a.fdiv(22, 0, 20); fabs_(22, 22);
    a.label("dx_ok");
    a.lfd(0, kZero, 2); a.fcmpu(0, 21, 0); a.bne("dy_nz");
    a.lfd(23, kBigDist, 2); a.b("dy_ok");
    a.label("dy_nz"); a.lfd(0, kOne, 2); a.fdiv(23, 0, 21); fabs_(23, 23);
    a.label("dy_ok");

    // stepX, sideDistX
    a.mr(21, 18); a.mr(22, 19); // mapX, mapY
    a.lfd(0, kZero, 2); a.fcmpu(0, 20, 0); a.bge("sx_pos");
    a.li(23, -1); i2dP(1, 21, 5); a.fsub(1, 14, 1); a.fmul(24, 1, 22); a.b("sx_ok");
    a.label("sx_pos");
    a.li(23, 1); i2dP(1, 21, 5); a.lfd(0, kOne, 2); a.fadd(1, 1, 0); a.fsub(1, 1, 14); a.fmul(24, 1, 22);
    a.label("sx_ok");

    // stepY, sideDistY
    a.lfd(0, kZero, 2); a.fcmpu(0, 21, 0); a.bge("sy_pos");
    a.li(24, -1); i2dP(1, 22, 5); a.fsub(1, 15, 1); a.fmul(25, 1, 23); a.b("sy_ok");
    a.label("sy_pos");
    a.li(24, 1); i2dP(1, 22, 5); a.lfd(0, kOne, 2); a.fadd(1, 1, 0); a.fsub(1, 1, 15); a.fmul(25, 1, 23);
    a.label("sy_ok");

    // DDA loop (max 24 steps)
    a.li(25, 0); // side (0=X, 1=Y)
    a.li(26, 0); // tile hit
    a.li(27, 0); // steps
    a.label("dda_loop");
    a.fcmpu(0, 24, 25); a.bge("dda_y");
    a.fadd(24, 24, 22); a.add(21, 21, 23); a.li(25, 0); a.b("dda_chk");
    a.label("dda_y");
    a.fadd(25, 25, 23); a.add(22, 22, 24); a.li(25, 1);
    a.label("dda_chk");
    a.cmpwi(21, 0); a.blt("dda_done"); a.cmpwi(21, 15); a.bgt("dda_done");
    a.cmpwi(22, 0); a.blt("dda_done"); a.cmpwi(22, 15); a.bgt("dda_done");
    a.slwi(3, 22, 4); a.add(3, 3, 21); lbzx(26, 16, 3);
    a.cmpwi(26, 0); a.bne("dda_done");
    a.addi(27, 27, 1); a.cmpwi(27, 24); a.blt("dda_loop");
    a.label("dda_done");
    a.cmpwi(26, 0); a.bne("hit_ok"); a.li(26, 1); a.label("hit_ok");

    // perpDist & wallX
    a.cmpwi(25, 0); a.bne("pd_y");
    a.fsub(26, 24, 22); a.fmadd(27, 26, 21, 15); a.b("pd_ok");
    a.label("pd_y");
    a.fsub(26, 25, 23); a.fmadd(27, 26, 20, 14);
    a.label("pd_ok");
    a.lfd(0, kAutoDist, 2); a.lfd(1, kMoveStep, 2); // clamp perpDist >= 0.14
    a.fcmpu(0, 26, 1); a.bge("pdc_ok"); a.fmr(26, 1); a.label("pdc_ok");
    // wallX -= floor(wallX)
    d2i(3, 27); i2dP(1, 3, 5); a.fsub(27, 27, 1);
    a.lfd(0, kTex16, 2); a.fmul(27, 27, 0); d2i(28, 27); a.andi_(28, 28, 15); // texX

    // Wall slice [drawStart..drawEnd]
    a.lfd(0, kHeightF, 2); a.fdiv(28, 0, 26); d2i(29, 28); // lineH
    a.cmpwi(29, 1); a.bge("lh_ok"); a.li(29, 1); a.label("lh_ok");
    a.srwi(3, 29, 1); a.li(4, static_cast<int16_t>(kH / 2));
    a.subf(30, 3, 4); // drawStart
    a.add(31, 4, 3);  // drawEnd

    // Depth fog level (0=none, 1=dim1, 2=dim2)
    a.li(27, 0);
    a.lfd(0, kFog1, 2); a.fcmpu(0, 26, 0); a.blt("fg_ok"); a.li(27, 1);
    a.lfd(0, kFog2, 2); a.fcmpu(0, 26, 0); a.blt("fg_ok"); a.li(27, 2);
    a.label("fg_ok");

    // Texture base = kTextures + (tile - 1) * 1024 + texX * 4
    a.addi(3, 26, -1); a.slwi(3, 3, 10); a.add(3, 17, 3); a.slwi(4, 28, 2); a.add(28, 3, 4);

    // Draw column y = 0..191
    a.mr(4, 14); // rowPtr
    a.slwi(5, 20, 2); // x * 4
    a.lis(11, 0x007F); a.ori(11, 11, 0x7F7F);
    a.li(6, 0); // y = 0
    a.label("col_y");
    a.cmpw(6, 30); a.bge("col_wall_chk");
    // Twilight ceiling
    a.lis(7, 0x0014); a.ori(7, 7, 0x1834);
    a.cmpwi(6, 48); a.blt("col_put");
    a.lis(7, 0x0022); a.ori(7, 7, 0x2644);
    a.b("col_put");
    a.label("col_wall_chk");
    a.cmpw(6, 31); a.bgt("col_floor");
    // Wall texel: texY = ((y - drawStart) * 16) / lineH & 15
    a.subf(7, 30, 6); a.slwi(7, 7, 4); a.divw(7, 7, 29); a.andi_(7, 7, 15);
    a.slwi(7, 7, 6); // texY * 16 * 4
    a.lwzx(7, 28, 7);
    // E/W side lighting: darken by 25% (x0.75)
    a.cmpwi(25, 1); a.bne("col_fog");
    a.srwi(8, 7, 1); and_(7, 8, 11);
    a.label("col_fog");
    a.cmpwi(27, 0); a.beq("col_put");
    a.srwi(8, 7, 1); and_(7, 8, 11);
    a.cmpwi(27, 1); a.beq("col_put");
    a.srwi(8, 7, 1); and_(7, 8, 11);
    a.b("col_put");
    a.label("col_floor");
    a.lis(7, 0x001E); a.ori(7, 7, 0x202E);
    a.cmpwi(6, 144); a.blt("col_put");
    a.lis(7, 0x0034); a.ori(7, 7, 0x3648);
    a.label("col_put");
    stwx(7, 4, 5);
    a.add(4, 4, 15);
    a.addi(6, 6, 1); a.cmpwi(6, kH); a.blt("col_y");

    a.addi(20, 20, 1); a.cmpwi(20, kW); a.blt("rc_col");

    // ---- Corner 2D Minimap (80x80 at x=202..282, y=6..86) ----
    a.lwz(3, kShowMap, 2); a.cmpwi(3, 0); a.beq("mz_blit");
    a.addi(21, 2, kMiniCol);
    a.li(22, 0); // my = 0..15
    a.label("mm_y");
    a.li(23, 0); // mx = 0..15
    a.label("mm_x");
    a.slwi(3, 22, 4); a.add(3, 3, 23); lbzx(4, 16, 3);
    a.slwi(4, 4, 2); a.lwzx(5, 21, 4);
    a.mulli(6, 22, 5); a.addi(6, 6, 6);   // py0
    a.mulli(7, 23, 5); a.addi(7, 7, 202); // px0
    a.li(8, 0);
    a.label("mm_sy");
    a.add(9, 6, 8); a.mulli(9, 9, static_cast<int16_t>(kW * 4)); a.add(9, 14, 9);
    a.li(10, 0);
    a.label("mm_sx");
    a.add(11, 7, 10); a.slwi(11, 11, 2); stwx(5, 9, 11);
    a.addi(10, 10, 1); a.cmpwi(10, 4); a.blt("mm_sx");
    a.addi(8, 8, 1); a.cmpwi(8, 4); a.blt("mm_sy");
    a.addi(23, 23, 1); a.cmpwi(23, 16); a.blt("mm_x");
    a.addi(22, 22, 1); a.cmpwi(22, 16); a.blt("mm_y");

    // Player dot (bright mint-white 3x3) + heading arrow pixel
    a.li(3, 5); i2dP(1, 3, 5);
    a.fmul(2, 14, 1); d2i(6, 2); a.addi(6, 6, 202);
    a.fmul(2, 15, 1); d2i(7, 2); a.addi(7, 7, 6);
    a.lis(5, 0x0040); a.ori(5, 5, 0xFF88);
    a.li(8, -1);
    a.label("mp_y");
    a.add(9, 7, 8); a.mulli(9, 9, static_cast<int16_t>(kW * 4)); a.add(9, 14, 9);
    a.li(10, -1);
    a.label("mp_x");
    a.add(11, 6, 10); a.slwi(11, 11, 2); stwx(5, 9, 11);
    a.addi(10, 10, 1); a.cmpwi(10, 1); a.ble("mp_x");
    a.addi(8, 8, 1); a.cmpwi(8, 1); a.ble("mp_y");

    // Blit 288x192 -> 576x384 + live HUD
    a.label("mz_blit");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2); a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4); a.cmpwi(3, 1); a.bge("mz_us"); a.li(3, 1); a.label("mz_us");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    // sprintf(kCStr, "Maze:%s Pos:(%.1f,%.1f) Auto:%s %.0f MIPS", name(r5), posX(f1), posY(f2), auto(r10->slot7!), mips(f3))
    setRGB(0x1400, 0x1800, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr); a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kCurMap, 2); a.mulli(5, 5, 12); a.addi(6, 2, kMapNameC); a.add(5, 6, 5); // slot 2
    a.lfd(1, kPosX, 2); // fp0 -> consumes slots 3..4
    a.lfd(2, kPosY, 2); // fp1 -> consumes slots 5..6
    a.lwz(10, kAutoPilot, 2); a.cmpwi(10, 0); a.bne("mz_aon");
    a.addi(10, 2, kStrOffC); a.b("mz_ago");
    a.label("mz_aon"); a.addi(10, 2, kStrOnC);
    a.label("mz_ago");
    a.stw(10, 52, 1); // slot 7 (stack arg at sp + 24 + 7*4 = sp + 52!)
    a.lfd(3, kLastMips, 2); // fp2 -> consumes slots 8..9
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("mzh_ok"); a.li(3, 76); a.label("mzh_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("mzh_cp"); a.cmpw(4, 3); a.bge("mzh_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("mzh_cp");
    a.label("mzh_dr");
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xF000, 0xD800, 0x8000);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // draw_ui()
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x1800, 0x1C00, 0x2C00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21)); a.li(3, 10); a.callTVector(impOff(22));
    a.lwz(18, kCurMap, 2);
    for (int i = 0; i < 6; ++i) {
        if (i < 3) {
            std::string offLbl = "mzb_off" + std::to_string(i), txtLbl = "mzb_txt" + std::to_string(i);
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
    setRGB(0x3800, 0x5800, 0x8800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));
    a.bl("render_maze_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("3D Maze Explorer (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

} // namespace mac
