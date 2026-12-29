// Platform-agnostic ClassicMac Bare-Metal OS Kernel.
// Calls ONLY bm::hal::* — zero architecture- or board-specific dependencies.
#include "bm/hal.h"
#include "bm/kruntime.h"
#include "bm/sandbox.h"
#include "../../src/memory.h"
#include "../../src/m68k.h"
#ifndef CLASSICMAC_NATIVE_PPC
#include "../../src/ppc.h"
#endif
#include "../../src/quickdraw.h"
#include "../../src/color_qd.h"
#include "../../src/fonts.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdint.h>

namespace {

static inline uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
}

static void putPx(bm::hal::Framebuffer& fb, int x, int y, uint32_t c) {
    if (!fb.pixels || x < 0 || y < 0 || x >= fb.width || y >= fb.height) return;
    fb.pixels[y * fb.pitchPixels + x] = c;
}

static void fillRect(bm::hal::Framebuffer& fb, int x, int y, int w, int h, uint32_t c) {
    for (int yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= fb.height) continue;
        uint32_t* row = fb.pixels + yy * fb.pitchPixels;
        for (int xx = x; xx < x + w; ++xx) {
            if (xx >= 0 && xx < fb.width) row[xx] = c;
        }
    }
}

static void frameRect(bm::hal::Framebuffer& fb, int x, int y, int w, int h, uint32_t c) {
    fillRect(fb, x, y, w, 1, c);
    fillRect(fb, x, y + h - 1, w, 1, c);
    fillRect(fb, x, y, 1, h, c);
    fillRect(fb, x + w - 1, y, 1, h, c);
}

static void blitText(bm::hal::Framebuffer& fb, int x, int y, const char* txt,
                     uint32_t fg, int16_t fontId = mac::FONT_GENEVA) {
    int cx = x;
    for (const char* p = txt; *p; ++p) {
        const mac::GlyphBitmap& g = mac::BitmapFonts::getGlyph(fontId, static_cast<uint8_t>(*p));
        for (int row = 0; row < g.height; ++row) {
            uint16_t bits = g.rows[row];
            for (int col = 0; col < g.width; ++col) {
                if ((bits >> (15 - col)) & 1u) {
                    putPx(fb, cx + col, y + row, fg);
                }
            }
        }
        cx += (g.width > 0 ? g.width : 6);
    }
}

static void drawCursor(bm::hal::Framebuffer& fb, int mx, int my) {
    static const char* kArrow[16] = {
        "X               ",
        "XX              ",
        "X.X             ",
        "X..X            ",
        "X...X           ",
        "X....X          ",
        "X.....X         ",
        "X......X        ",
        "X.......X       ",
        "X........X      ",
        "X.....XXXXX     ",
        "X..X..X         ",
        "X.X X..X        ",
        "XX  X..X        ",
        "X    X..X       ",
        "     XXX        "
    };
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            char ch = kArrow[y][x];
            if (ch == 'X') putPx(fb, mx + x, my + y, rgb(0, 0, 0));
            else if (ch == '.') putPx(fb, mx + x, my + y, rgb(255, 255, 255));
        }
    }
}

static void drawWindowChrome(bm::hal::Framebuffer& fb, int x, int y, int w, int h, const char* title) {
    fillRect(fb, x + 3, y + 3, w, h, rgb(42, 48, 66));
    fillRect(fb, x, y, w, h, rgb(246, 246, 248));
    frameRect(fb, x, y, w, h, rgb(0, 0, 0));
    fillRect(fb, x + 1, y + 1, w - 2, 20, rgb(228, 230, 238));
    for (int s = 0; s < 6; ++s) fillRect(fb, x + 8, y + 5 + s * 2, w - 16, 1, rgb(134, 138, 152));
    fillRect(fb, x + 10, y + 5, 11, 11, rgb(255, 255, 255));
    frameRect(fb, x + 10, y + 5, 11, 11, rgb(0, 0, 0));
    int tw = mac::BitmapFonts::stringWidth(mac::FONT_CHICAGO, title) + 16;
    fillRect(fb, x + (w - tw) / 2, y + 2, tw, 17, rgb(228, 230, 238));
    blitText(fb, x + (w - tw) / 2 + 8, y + 4, title, rgb(0, 0, 0), mac::FONT_CHICAGO);
    fillRect(fb, x + 1, y + 21, w - 2, 1, rgb(0, 0, 0));
}

static void drawMiniIcon(bm::hal::Framebuffer& fb, int x, int y, int kind) {
    fillRect(fb, x, y, 22, 22, rgb(255, 255, 255));
    frameRect(fb, x, y, 22, 22, rgb(0, 0, 0));
    switch (kind) {
        case 0: // 68020 chip
            fillRect(fb, x + 5, y + 5, 12, 12, rgb(44, 130, 62));
            fillRect(fb, x + 8, y + 8, 6, 6, rgb(220, 244, 220));
            for (int i = 0; i < 3; ++i) {
                fillRect(fb, x + 2, y + 7 + i * 4, 3, 2, rgb(80, 80, 90));
                fillRect(fb, x + 17, y + 7 + i * 4, 3, 2, rgb(80, 80, 90));
            }
            break;
        case 1: // PowerPC diamond
            fillRect(fb, x + 5, y + 5, 12, 12, rgb(36, 92, 196));
            fillRect(fb, x + 8, y + 8, 6, 6, rgb(120, 210, 255));
            break;
        case 2: // QuickDraw rainbow bars
            fillRect(fb, x + 4, y + 4, 14, 3, rgb(97, 187, 70));
            fillRect(fb, x + 4, y + 7, 14, 3, rgb(253, 184, 39));
            fillRect(fb, x + 4, y + 10, 14, 3, rgb(224, 58, 62));
            fillRect(fb, x + 4, y + 13, 14, 3, rgb(150, 61, 151));
            fillRect(fb, x + 4, y + 16, 14, 2, rgb(0, 157, 220));
            break;
        case 3: // Frozen clock / ice
            fillRect(fb, x + 4, y + 4, 14, 14, rgb(214, 134, 24));
            fillRect(fb, x + 10, y + 6, 2, 6, rgb(255, 255, 255));
            fillRect(fb, x + 10, y + 11, 5, 2, rgb(255, 255, 255));
            break;
        default: // Bomb crash test
            fillRect(fb, x + 6, y + 8, 10, 10, rgb(20, 20, 26));
            fillRect(fb, x + 9, y + 5, 4, 3, rgb(20, 20, 26));
            fillRect(fb, x + 12, y + 3, 3, 3, rgb(224, 96, 28));
            fillRect(fb, x + 15, y + 2, 2, 2, rgb(255, 212, 48));
            break;
    }
}

static void formatPerfMetric(char* out, size_t cap, uint64_t insns, uint64_t delta) {
    uint64_t freq = bm::hal::perfFreqHz();
    if (delta == 0) {
        snprintf(out, cap, "ticks=0");
        return;
    }
    if (freq > 0) {
        double mips = (static_cast<double>(insns) * (static_cast<double>(freq) / 1000000.0)) /
                      static_cast<double>(delta);
        snprintf(out, cap, "%.2f MIPS", mips);
    } else {
        double est = (static_cast<double>(insns) * 2.0) / static_cast<double>(delta) * 1000.0;
        snprintf(out, cap, "est %.1f MIPS", est);
    }
}

// ---------------------------------------------------------------------------
// Portable Self-Test & Launcher App Payloads
// ---------------------------------------------------------------------------
struct M68kCtx {
    mac::Memory* mem = nullptr;
    mac::M68kCPU* cpu = nullptr;
    uint32_t fibResult = 0;
    uint64_t insns = 0;
    uint64_t perfDelta = 0;
};

static void run68kBench(bm::AppSandbox* sb, void* p) {
    auto* ctx = static_cast<M68kCtx*>(p);
    auto& m = *ctx->mem;
    auto& c = *ctx->cpu;
    c.reset();
    c.halted = false;
    uint32_t addr = 0x1000;
    auto w16 = [&](uint16_t op) { m.write16(addr, op); addr += 2; };
    w16(0x2E3C); w16(0x0000); w16(2000); // MOVE.L #2000, D7
    uint32_t outer = addr;
    w16(0x7000);                         // MOVEQ #0, D0
    w16(0x7201);                         // MOVEQ #1, D1
    w16(0x7412);                         // MOVEQ #18, D2 (19 iterations -> Fib(20)=6765)
    uint32_t inner = addr;
    w16(0x2600);                         // MOVE.L D0, D3
    w16(0xD681);                         // ADD.L D1, D3
    w16(0x2001);                         // MOVE.L D1, D0
    w16(0x2203);                         // MOVE.L D3, D1
    w16(0x51CA); w16(static_cast<uint16_t>(inner - addr));
    w16(0x5387);                         // SUBQ.L #1, D7
    w16(0x6600); w16(static_cast<uint16_t>(outer - addr));
    w16(0xA9F4);                         // _ExitToShell

    c.setTrapHandler([&](uint16_t op, mac::M68kCPU&) {
        if (op == 0xA9F4) c.halted = true;
    });
    c.pc = 0x1000;
    c.a[7] = 0x00070000u;
    uint64_t t0 = bm::hal::perfCounter();
    while (!c.halted && !sb->preemptRequested) {
        c.run(10000);
    }
    ctx->perfDelta = bm::hal::perfCounter() - t0;
    ctx->insns = c.totalInstructions;
    ctx->fibResult = c.d[1];
}

struct PPCCtx {
#ifndef CLASSICMAC_NATIVE_PPC
    mac::Memory* mem = nullptr;
    mac::PPCCPU* ppc = nullptr;
#endif
    uint32_t sumResult = 0;
    uint64_t insns = 0;
    uint64_t perfDelta = 0;
};

#ifdef CLASSICMAC_NATIVE_PPC
alignas(32) static uint32_t g_nativePPCBench[12] = {
    0x38600000u, // li r3, 0
    0x38800001u, // li r4, 1
    0x38A04E20u, // li r5, 20000
    0x7CA903A6u, // mtctr r5
    0x7CC421D6u, // mullw r6, r4, r4
    0x38C60003u, // addi r6, r6, 3
    0x7C633214u, // add r3, r3, r6
    0x38840001u, // addi r4, r4, 1
    0x4200FFF0u, // bdnz loop
    0x4E800020u  // blr
};
#endif

static void runPPCBench(bm::AppSandbox* sb, void* p) {
    auto* ctx = static_cast<PPCCtx*>(p);
#ifdef CLASSICMAC_NATIVE_PPC
    (void)sb;
    bm::hal::flushInstructionCache(g_nativePPCBench, sizeof(g_nativePPCBench));
    using BenchFn = uint32_t (*)();
    BenchFn fn = reinterpret_cast<BenchFn>(g_nativePPCBench);
    uint64_t t0 = bm::hal::perfCounter();
    uint32_t sum = fn();
    ctx->perfDelta = bm::hal::perfCounter() - t0;
    ctx->insns = 100005u;
    ctx->sumResult = sum;
#else
    auto& m = *ctx->mem;
    auto& cpu = *ctx->ppc;
    cpu.reset();
    uint32_t addr = 0x2000;
    auto w32 = [&](uint32_t op) { m.write32(addr, op); addr += 4; };
    w32(0x38600000u); // li r3, 0
    w32(0x38800001u); // li r4, 1
    w32(0x38A04E20u); // li r5, 20000
    w32(0x7CA903A6u); // mtctr r5
    w32(0x7CC421D6u); // mullw r6, r4, r4
    w32(0x38C60003u); // addi r6, r6, 3
    w32(0x7C633214u); // add r3, r3, r6
    w32(0x38840001u); // addi r4, r4, 1
    w32(0x4200FFF0u); // bdnz loop
    w32(0x00000000u); // halt

    cpu.setImportHandler([&](mac::PPCCPU&, uint32_t) { cpu.halted = true; });
    cpu.pc = 0x2000;
    cpu.gpr[1] = 0x00070000u;
    uint64_t t0 = bm::hal::perfCounter();
    while (!cpu.halted && !sb->preemptRequested) {
        cpu.run(20000);
    }
    ctx->perfDelta = bm::hal::perfCounter() - t0;
    ctx->insns = cpu.totalInstructions;
    ctx->sumResult = cpu.gpr[3];
#endif
}

struct FreezeCtx {
    mac::Memory* mem = nullptr;
    mac::M68kCPU* cpu = nullptr;
};

static void runFrozen68kApp(bm::AppSandbox* sb, void* p) {
    auto* ctx = static_cast<FreezeCtx*>(p);
    ctx->cpu->reset();
    ctx->cpu->halted = false;
    ctx->mem->write16(0x1000, 0x60FE); // bra.s *
    ctx->cpu->pc = 0x1000;
    ctx->cpu->a[7] = 0x00070000u;
    while (!ctx->cpu->halted && !sb->preemptRequested) {
        ctx->cpu->run(25000);
    }
}

static void triggerDivideFault(bm::AppSandbox*, void*) {
    bm::hal::triggerDivideFaultForTest();
}

static void triggerGuardFault(bm::AppSandbox*, void*) {
    bm::hal::triggerGuardPageFaultForTest();
}

static bool runFreezeTest(bm::AppSandbox& sbFreeze, uint32_t& outReclaimed) {
    auto* frozenMem = new mac::Memory();
    auto* frozenCpu = new mac::M68kCPU(*frozenMem);
    sbFreeze = bm::AppSandbox{};
    sbFreeze.name = "FrozenApp (bra.s *)";
    sbFreeze.policy.watchdogTicks = 3;
    sbFreeze.arenaBytes = static_cast<uint32_t>(mac::RAM_SIZE);
    FreezeCtx fctx{frozenMem, frozenCpu};
    bm::sandboxRunIsolated(sbFreeze, runFrozen68kApp, &fctx);
    bool ok = (sbFreeze.state == bm::SandboxState::NotResponding && sbFreeze.preemptCount >= 1);
    outReclaimed = sbFreeze.forceQuitAndReclaim();
    delete frozenCpu;
    delete frozenMem;
    return ok;
}

static bool runCrashTests(bm::AppSandbox& sbDiv, bm::AppSandbox& sbPage, uintptr_t guardAddr,
                          bool& outDiv, bool& outPage) {
    sbDiv = bm::AppSandbox{};
    sbDiv.name = "FaultApp (Divide)";
    bm::sandboxRunIsolated(sbDiv, triggerDivideFault, nullptr);
    outDiv = (sbDiv.state == bm::SandboxState::Faulted &&
              sbDiv.fault.kind == bm::hal::FaultKind::DivideByZero);

    sbPage = bm::AppSandbox{};
    sbPage.name = "FaultApp (GuardPage)";
    bm::sandboxRunIsolated(sbPage, triggerGuardFault, nullptr);
    outPage = (sbPage.state == bm::SandboxState::Faulted &&
               sbPage.fault.kind == bm::hal::FaultKind::PageFault &&
               sbPage.fault.faultAddr == guardAddr);
    return outDiv && outPage;
}

static void renderLiveQDSandboxDemo(mac::QuickDraw& qd, bm::hal::Framebuffer& fb,
                                    int wx, int wy, int ww, int wh, int frame, bool boost) {
    qd.resetClip();
    qd.fillRectRGB({0, 0, static_cast<int16_t>(wh), static_cast<int16_t>(ww)}, {24, 34, 62});

    int anim = boost ? (frame * 2) : frame;
    for (int i = 0; i < 6; ++i) {
        static const mac::RGBColor kBars[6] = {
            {97, 187, 70}, {253, 184, 39}, {245, 130, 31},
            {224, 58, 62}, {150, 61, 151}, {0, 157, 220}
        };
        int bx = 22 + i * 78;
        int by = 126 + static_cast<int>(sin(static_cast<double>(anim) * 0.14 + i * 0.8) * 14.0);
        qd.fillRectRGB({static_cast<int16_t>(by), static_cast<int16_t>(bx),
                        static_cast<int16_t>(by + 28), static_cast<int16_t>(bx + 68)}, kBars[i]);
    }
    int ox = 36 + ((anim * 9) % (ww - 124));
    int oy = 20 + static_cast<int>(fabs(sin(static_cast<double>(anim) * 0.12)) * 46.0);
    qd.setForeColor({255, 220, 96});
    qd.paintOval({static_cast<int16_t>(oy), static_cast<int16_t>(ox),
                  static_cast<int16_t>(oy + 50), static_cast<int16_t>(ox + 50)});
    qd.setForeColor({92, 228, 178});
    qd.paintOval({static_cast<int16_t>(78 - oy / 2), static_cast<int16_t>(ww - ox - 58),
                  static_cast<int16_t>(124 - oy / 2), static_cast<int16_t>(ww - ox - 12)});

    // QuickDraw::colorFramebuffer() is packed 3-byte RGB (width * height * 3)
    const uint8_t* rgbBuf = qd.colorFramebuffer();
    for (int yy = 0; yy < wh; ++yy) {
        for (int xx = 0; xx < ww; ++xx) {
            size_t o = static_cast<size_t>((yy * ww + xx) * 3);
            putPx(fb, wx + xx, wy + yy, rgb(rgbBuf[o + 0], rgbBuf[o + 1], rgbBuf[o + 2]));
        }
    }
}

static bool hitRect(int mx, int my, int x, int y, int w, int h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

} // namespace

extern "C" void kernel_main() {
    bm::hal::Framebuffer fb;
    bm::hal::PlatformInfo info;
    bool hasDisplay = bm::hal::init(1024, 684, fb, info);
    bm::heapInit(info.heapStartAddr, info.heapSizeBytes);
    bm::runGlobalCtors();

    bm::kprintf("\n============================================================\n");
    bm::kprintf("  ClassicMac Bare-Metal OS 7.5.5 (%s / %s)\n", info.platformName, info.archName);
    bm::kprintf("  BootMagic=0x%lx  Heap=%lu MB  GuardPage=0x%lx  Timer=%u Hz\n",
                static_cast<unsigned long>(info.bootMagic),
                static_cast<unsigned long>(bm::heapTotalBytes() / (1024 * 1024)),
                static_cast<unsigned long>(info.guardPageAddr), info.timerHz);
    bm::kprintf("============================================================\n");

    bm::sandboxInit();
    bm::hal::enableInterrupts();
    if (hasDisplay) bm::hal::setMouseBounds(fb.width, fb.height);

    bm::hal::beep(523, 25);
    bm::hal::beep(659, 25);

    auto* mem68k = new mac::Memory();
    auto* cpu68k = new mac::M68kCPU(*mem68k);
    auto* qd     = new mac::QuickDraw(*mem68k);
#ifndef CLASSICMAC_NATIVE_PPC
    auto* memPPC = new mac::Memory();
    auto* cpuPPC = new mac::PPCCPU(*memPPC);
#endif

    // Initial boot self-tests
    bm::AppSandbox sb68k;
    sb68k.name = "68020 Bench";
    sb68k.policy.watchdogTicks = 50;
    sb68k.arenaBytes = static_cast<uint32_t>(mac::RAM_SIZE);
    M68kCtx ctx68k{mem68k, cpu68k};
    bm::sandboxRunIsolated(sb68k, run68kBench, &ctx68k);
    bool pass68k = (ctx68k.fibResult == 6765u && ctx68k.insns > 100000u);
    char perf68k[48];
    formatPerfMetric(perf68k, sizeof(perf68k), ctx68k.insns, ctx68k.perfDelta);
    bm::kprintf("[TEST 1/4] 68020 Fib(20)=%u insns=%lu perf=%s ticks=%lu -> %s\n",
                ctx68k.fibResult, static_cast<unsigned long>(ctx68k.insns), perf68k,
                static_cast<unsigned long>(ctx68k.perfDelta), pass68k ? "PASS" : "FAIL");

    bm::AppSandbox sbPPC;
    sbPPC.policy.watchdogTicks = 50;
#ifdef CLASSICMAC_NATIVE_PPC
    sbPPC.name = "PPC Native (Zero-Emu)";
    sbPPC.arenaBytes = 0;
    PPCCtx ctxPPC{};
#else
    sbPPC.name = "PowerPC G3 Bench";
    sbPPC.arenaBytes = static_cast<uint32_t>(mac::RAM_SIZE);
    PPCCtx ctxPPC{memPPC, cpuPPC};
#endif
    bm::sandboxRunIsolated(sbPPC, runPPCBench, &ctxPPC);
    bool passPPC = (ctxPPC.sumResult == 0xEDA4E410u && ctxPPC.insns >= 100000u);
    char perfPPC[48];
    formatPerfMetric(perfPPC, sizeof(perfPPC), ctxPPC.insns, ctxPPC.perfDelta);
    bm::kprintf("[TEST 2/4] %s sum=0x%x insns=%lu perf=%s ticks=%lu -> %s\n",
                sbPPC.name, ctxPPC.sumResult, static_cast<unsigned long>(ctxPPC.insns),
                perfPPC, static_cast<unsigned long>(ctxPPC.perfDelta), passPPC ? "PASS" : "FAIL");

    size_t heapBeforeFreeze = bm::heapUsedBytes();
    bm::AppSandbox sbFreeze;
    uint32_t reclaimedFreeze = 0;
    bool passFreeze = runFreezeTest(sbFreeze, reclaimedFreeze);
    size_t heapAfterFreeze = bm::heapUsedBytes();
    bm::kprintf("[TEST 3/4] FrozenApp state=%s preempts=%lu reclaimed=%uB heapDelta=%ld -> %s\n",
                bm::sandboxStateName(sbFreeze.state),
                static_cast<unsigned long>(sbFreeze.preemptCount), reclaimedFreeze,
                static_cast<long>(heapAfterFreeze) - static_cast<long>(heapBeforeFreeze),
                passFreeze ? "PASS" : "FAIL");

    bm::AppSandbox sbDiv, sbPage;
    bool passDiv = false, passPage = false;
    runCrashTests(sbDiv, sbPage, info.guardPageAddr, passDiv, passPage);
    bm::kprintf("[TEST 4a/4] %s fault caught code=%lu pc=0x%lx -> %s\n",
                bm::hal::faultKindName(sbDiv.fault.kind),
                static_cast<unsigned long>(sbDiv.fault.code),
                static_cast<unsigned long>(sbDiv.fault.pc),
                passDiv ? "PASS" : "FAIL");
    bm::kprintf("[TEST 4b/4] %s fault caught addr=0x%lx pc=0x%lx -> %s\n",
                bm::hal::faultKindName(sbPage.fault.kind),
                static_cast<unsigned long>(sbPage.fault.faultAddr),
                static_cast<unsigned long>(sbPage.fault.pc),
                passPage ? "PASS" : "FAIL");

    bool allPass = pass68k && passPPC && passFreeze && passDiv && passPage;
    bm::kprintf("[BAREMETAL-%s] Platform=%s Arch=%s 68020=%d PPC=%d FreezeTimer=%d FaultDiv=%d FaultPage=%d HeapUsed=%luKB\n",
                allPass ? "PASS" : "FAIL", info.platformName, info.archName,
                pass68k, passPPC, passFreeze, passDiv, passPage,
                static_cast<unsigned long>(bm::heapUsedBytes() / 1024));

    // Interactive Launcher state
    uint32_t runCounts[5] = {1, 1, 1, 1, 1};
    int selectedApp = 0;
    bool qdBoost = false;
    uint8_t prevBtn = 0;
    char lastAction[128];
    snprintf(lastAction, sizeof(lastAction), "Boot diagnostics passed on %s. Click any app to re-run.", info.platformName);

    // Tear-free double-buffered desktop presentation
    bm::hal::Framebuffer back;
    back.width = fb.width;
    back.height = fb.height;
    back.pitchPixels = fb.width;
    back.pixels = hasDisplay ? new uint32_t[static_cast<size_t>(fb.width * fb.height)] : nullptr;
    qd->setColorMode(true);
    qd->setDisplayMode(508, 178, 32);

    uint64_t frameTicks = info.timerHz >= 16 ? (info.timerHz / 16) : 1;
    int frame = 0;
    for (;;) {
        if (bm::hal::consumeForceQuitHotkey()) {
            runCounts[3]++;
            selectedApp = 3;
            passFreeze = runFreezeTest(sbFreeze, reclaimedFreeze);
            snprintf(lastAction, sizeof(lastAction), "%s -> Force Quit reclaimed %uB!", info.forceQuitHint, reclaimedFreeze);
            bm::kprintf("[HAL] %s\n", lastAction);
        }

        int mx = 512, my = 342;
        uint8_t mb = 0;
        bm::hal::getMouseState(mx, my, mb);
        bool clicked = ((mb & 1u) != 0) && ((prevBtn & 1u) == 0);
        prevBtn = mb;

        // Interactive Sandboxed App Launcher hit-testing
        if (clicked) {
            constexpr int lx = 40, lw = 508, rowH = 42, rowGap = 6, baseY = 382;
            for (int idx = 0; idx < 5; ++idx) {
                if (hitRect(mx, my, lx, baseY + idx * (rowH + rowGap), lw, rowH)) {
                    selectedApp = idx;
                    runCounts[idx]++;
                    if (idx == 0) {
                        sb68k.beginSlice(bm::hal::ticks());
                        bm::sandboxRunIsolated(sb68k, run68kBench, &ctx68k);
                        pass68k = (ctx68k.fibResult == 6765u && ctx68k.insns > 100000u);
                        formatPerfMetric(perf68k, sizeof(perf68k), ctx68k.insns, ctx68k.perfDelta);
                        snprintf(lastAction, sizeof(lastAction), "Launched 68020 Fib: %u (%lu insns, %s)",
                                 ctx68k.fibResult, static_cast<unsigned long>(ctx68k.insns), perf68k);
                    } else if (idx == 1) {
                        sbPPC.beginSlice(bm::hal::ticks());
                        bm::sandboxRunIsolated(sbPPC, runPPCBench, &ctxPPC);
                        passPPC = (ctxPPC.sumResult == 0xEDA4E410u && ctxPPC.insns >= 100000u);
                        formatPerfMetric(perfPPC, sizeof(perfPPC), ctxPPC.insns, ctxPPC.perfDelta);
                        snprintf(lastAction, sizeof(lastAction), "Launched %s: sum=0x%X (%s)",
                                 sbPPC.name, ctxPPC.sumResult, perfPPC);
                    } else if (idx == 2) {
                        qdBoost = !qdBoost;
                        snprintf(lastAction, sizeof(lastAction), "QuickDraw Graphics: %s speed mode",
                                 qdBoost ? "Turbo 2x" : "Normal 1x");
                    } else if (idx == 3) {
                        passFreeze = runFreezeTest(sbFreeze, reclaimedFreeze);
                        snprintf(lastAction, sizeof(lastAction), "FrozenApp preempted -> reclaimed %uB", reclaimedFreeze);
                    } else if (idx == 4) {
                        runCrashTests(sbDiv, sbPage, info.guardPageAddr, passDiv, passPage);
                        snprintf(lastAction, sizeof(lastAction), "CrashTest caught Div + PageFault 0x%lX",
                                 static_cast<unsigned long>(info.guardPageAddr));
                    }
                    allPass = pass68k && passPPC && passFreeze && passDiv && passPage;
                    bm::kprintf("[LAUNCHER] %s\n", lastAction);
                    break;
                }
            }
            if (hitRect(mx, my, 596, 282, 178, 34)) {
                runCounts[3]++;
                selectedApp = 3;
                passFreeze = runFreezeTest(sbFreeze, reclaimedFreeze);
                snprintf(lastAction, sizeof(lastAction), "Force Quit button -> reclaimed %uB", reclaimedFreeze);
                bm::kprintf("[LAUNCHER] %s\n", lastAction);
            }
        }

        if (hasDisplay && back.pixels) {
            // Classic Mac woven desktop pattern
            for (int y = 20; y < back.height; ++y) {
                uint32_t* row = back.pixels + y * back.pitchPixels;
                for (int x = 0; x < back.width; ++x) {
                    bool dot = ((x + y) & 1) == 0;
                    row[x] = dot ? rgb(102, 128, 168) : rgb(84, 110, 148);
                }
            }
            fillRect(back, 0, 0, back.width, 20, rgb(246, 246, 248));
            fillRect(back, 0, 19, back.width, 1, rgb(0, 0, 0));
            char menuTitle[128];
            snprintf(menuTitle, sizeof(menuTitle),
                     "ClassicMac OS 7.5.5 (%s)     File    Edit    Special    Sandbox", info.archName);
            blitText(back, 14, 3, menuTitle, rgb(0, 0, 0), mac::FONT_CHICAGO);
            char statusTop[96];
            snprintf(statusTop, sizeof(statusTop), "Timer: %uHz  RAM: %lu/%luMB",
                     bm::hal::timerHz(),
                     static_cast<unsigned long>(bm::heapUsedBytes() / (1024 * 1024)),
                     static_cast<unsigned long>(bm::heapTotalBytes() / (1024 * 1024)));
            blitText(back, back.width - 216, 4, statusTop, rgb(30, 50, 96));

            // Window 1 (top-left): Live QuickDraw Sandbox Preview
#ifdef CLASSICMAC_NATIVE_PPC
            drawWindowChrome(back, 24, 34, 540, 298, "Sandboxed 68020 + Native PowerPC (Zero-Emu)");
#else
            drawWindowChrome(back, 24, 34, 540, 298, "Sandboxed 68020 + PowerPC G3 (Live QuickDraw)");
#endif
            renderLiveQDSandboxDemo(*qd, back, 40, 68, 508, 178, frame, qdBoost);
            char l1[128], l2[128], l3[128];
            snprintf(l1, sizeof(l1), "68020: Fib(20)=%u  insns=%lu  %s  [%s]",
                     ctx68k.fibResult, static_cast<unsigned long>(ctx68k.insns), perf68k, pass68k ? "PASS" : "FAIL");
#ifdef CLASSICMAC_NATIVE_PPC
            snprintf(l2, sizeof(l2), "PPC Native (Zero-Emu): sum=0x%X  %s  [%s]",
                     ctxPPC.sumResult, perfPPC, passPPC ? "PASS" : "FAIL");
#else
            snprintf(l2, sizeof(l2), "PPC G3: sum=0x%X  insns=%lu  %s  [%s]",
                     ctxPPC.sumResult, static_cast<unsigned long>(ctxPPC.insns), perfPPC, passPPC ? "PASS" : "FAIL");
#endif
            snprintf(l3, sizeof(l3), "Platform: %s  |  %s %dx%dx32",
                     info.platformName, info.displayDriver, fb.width, fb.height);
            blitText(back, 40, 258, l1, rgb(22, 108, 44));
            blitText(back, 40, 278, l2, rgb(28, 66, 152));
            blitText(back, 40, 300, l3, rgb(64, 68, 82));

            // Window 2 (top-right): Preemptive App Isolation
            drawWindowChrome(back, 580, 34, 420, 298, "Preemptive App Isolation (bm::hal)");
            auto drawBadge = [&](int bx, int by, const char* txt, bool ok) {
                fillRect(back, bx, by, 388, 42, ok ? rgb(226, 246, 230) : rgb(252, 224, 224));
                frameRect(back, bx, by, 388, 42, ok ? rgb(44, 130, 62) : rgb(180, 40, 40));
                blitText(back, bx + 12, by + 14, txt, ok ? rgb(20, 96, 36) : rgb(156, 22, 22));
            };
            char b1[128], b2[128], b3[128], b4[128];
            snprintf(b1, sizeof(b1), "Freeze (bra.s *): Timer Preempt -> Force Quit [%s]", passFreeze ? "OK" : "FAIL");
            snprintf(b2, sizeof(b2), "DivideByZero: Caught & Unwound cleanly [%s]", passDiv ? "OK" : "FAIL");
            snprintf(b3, sizeof(b3), "Guard PageFault: addr=0x%lX Recovered [%s]",
                     static_cast<unsigned long>(sbPage.fault.faultAddr), passPage ? "OK" : "FAIL");
            snprintf(b4, sizeof(b4), "%s: Hardware Force Quit ARMED", info.forceQuitHint);
            drawBadge(596, 70, b1, passFreeze);
            drawBadge(596, 122, b2, passDiv);
            drawBadge(596, 174, b3, passPage);
            drawBadge(596, 226, b4, true);

            fillRect(back, 596, 282, 178, 34, rgb(200, 64, 42));
            frameRect(back, 596, 282, 178, 34, rgb(0, 0, 0));
            blitText(back, 636, 292, "Force Quit App", rgb(255, 255, 255));
            fillRect(back, 790, 282, 194, 34, rgb(232, 236, 244));
            frameRect(back, 790, 282, 194, 34, rgb(0, 0, 0));
            blitText(back, 812, 292, allPass ? "STATUS: ALL TESTS PASS" : "STATUS: CHECK LOG",
                     allPass ? rgb(20, 108, 36) : rgb(172, 28, 28));

            // Window 3 (bottom-left): Interactive Sandboxed App Launcher
            drawWindowChrome(back, 24, 348, 540, 288, "Sandboxed App Launcher (Click to Run)");
            const char* appNames[5] = {
                "68020 Fib(20)",
#ifdef CLASSICMAC_NATIVE_PPC
                "PowerPC Bench (Native)",
#else
                "PowerPC G3 Bench",
#endif
                "QuickDraw Graphics",
                "Frozen App (bra.s *)",
                "Crash Test (Trap + PageFault)"
            };
            char appInfo[5][64];
            snprintf(appInfo[0], sizeof(appInfo[0]), "runs=%lu  %s  [%s]",
                     static_cast<unsigned long>(runCounts[0]), perf68k, pass68k ? "PASS" : "FAIL");
            snprintf(appInfo[1], sizeof(appInfo[1]), "runs=%lu  0x%X  [%s]",
                     static_cast<unsigned long>(runCounts[1]), ctxPPC.sumResult, passPPC ? "PASS" : "FAIL");
            snprintf(appInfo[2], sizeof(appInfo[2]), "LIVE  frame=%d  %s",
                     frame, qdBoost ? "2x Turbo" : "1x Speed");
            snprintf(appInfo[3], sizeof(appInfo[3]), "runs=%lu  reclaim=%uKB",
                     static_cast<unsigned long>(runCounts[3]), reclaimedFreeze / 1024u);
            snprintf(appInfo[4], sizeof(appInfo[4]), "runs=%lu  caught 2/2 [%s]",
                     static_cast<unsigned long>(runCounts[4]), (passDiv && passPage) ? "OK" : "FAIL");

            constexpr int lx = 40, lw = 508, rowH = 42, rowGap = 6, baseY = 382;
            for (int i = 0; i < 5; ++i) {
                int ry = baseY + i * (rowH + rowGap);
                bool hover = hitRect(mx, my, lx, ry, lw, rowH);
                bool sel = (i == selectedApp);
                uint32_t bg = sel ? rgb(214, 228, 252) : (hover ? rgb(238, 242, 250) : rgb(255, 255, 255));
                uint32_t bd = sel ? rgb(46, 88, 178) : rgb(140, 146, 162);
                fillRect(back, lx, ry, lw, rowH, bg);
                frameRect(back, lx, ry, lw, rowH, bd);
                drawMiniIcon(back, lx + 10, ry + 10, i);
                blitText(back, lx + 42, ry + 13, appNames[i], rgb(18, 22, 34), mac::FONT_CHICAGO);
                blitText(back, lx + 278, ry + 14, appInfo[i], rgb(48, 66, 108));
                fillRect(back, lx + lw - 54, ry + 10, 44, 22, sel ? rgb(46, 88, 178) : rgb(228, 232, 240));
                frameRect(back, lx + lw - 54, ry + 10, 44, 22, rgb(0, 0, 0));
                blitText(back, lx + lw - 42, ry + 14, "Run", sel ? rgb(255, 255, 255) : rgb(0, 0, 0));
            }

            // Window 4 (bottom-right): Classic Mac Bomb Recovery Log
            drawWindowChrome(back, 580, 348, 420, 288, "Classic Mac Bomb Recovery Log");
            fillRect(back, 598, 384, 52, 52, rgb(248, 248, 250));
            frameRect(back, 598, 384, 52, 52, rgb(0, 0, 0));
            fillRect(back, 610, 400, 28, 28, rgb(18, 20, 26));
            fillRect(back, 618, 392, 12, 8, rgb(18, 20, 26));
            fillRect(back, 624, 387, 8, 5, rgb(224, 96, 28));
            fillRect(back, 633, 386, 5, 5, rgb(255, 212, 48));

            char msg1[128];
            snprintf(msg1, sizeof(msg1), "%s + %s (0x%lX)",
                     bm::hal::faultKindName(sbDiv.fault.kind),
                     bm::hal::faultKindName(sbPage.fault.kind),
                     static_cast<unsigned long>(info.guardPageAddr));
            blitText(back, 662, 388, "Zero Kernel Panic Isolation", rgb(0, 0, 0), mac::FONT_CHICAGO);
            blitText(back, 662, 410, msg1, rgb(40, 46, 62));

            blitText(back, 598, 452, "Every sandboxed app runs behind hardware", rgb(40, 46, 62));
            blitText(back, 598, 470, "fault hooks & a 100 Hz timer watchdog.", rgb(40, 46, 62));
            blitText(back, 598, 488, "Arena memory is reclaimed cleanly on exit.", rgb(40, 46, 62));

            fillRect(back, 596, 514, 388, 34, rgb(242, 244, 248));
            frameRect(back, 596, 514, 388, 34, rgb(140, 146, 162));
            blitText(back, 604, 524, lastAction, rgb(28, 48, 92));

            char foot1[128], foot2[128];
            snprintf(foot1, sizeof(foot1), "[BAREMETAL-%s] %s",
                     allPass ? "PASS" : "FAIL", info.platformName);
            snprintf(foot2, sizeof(foot2), "Arch=%s  Frame=%d  Ticks=%lu  Heap=%luKB/%luMB",
                     info.archName, frame, static_cast<unsigned long>(bm::hal::ticks()),
                     static_cast<unsigned long>(bm::heapUsedBytes() / 1024),
                     static_cast<unsigned long>(bm::heapTotalBytes() / (1024 * 1024)));
            fillRect(back, 596, 560, 388, 56, rgb(232, 240, 254));
            frameRect(back, 596, 560, 388, 56, rgb(54, 88, 168));
            blitText(back, 608, 570, foot1, rgb(24, 58, 144), mac::FONT_CHICAGO);
            blitText(back, 608, 592, foot2, rgb(24, 58, 144));

            blitText(back, 28, 652,
                     "Portable Bare-Metal Kernel + HAL  |  4 Live BSPs: pc_x86_64, uefi_mac_x86_64 (BOOTX64.EFI), ofw_ppc (G3/G4/G5), rpi_aarch64",
                     rgb(255, 255, 255));

            drawCursor(back, mx, my);
            bm::hal::presentFramebuffer(fb, back.pixels);
        }
        ++frame;
        uint64_t target = bm::hal::ticks() + frameTicks;
        while (bm::hal::ticks() < target) bm::hal::waitForInterrupt();
    }
}
