#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "resource_mgr.h"
#include "disk_loader.h"
#include "toolbox.h"
#include "m68k_asm.h"
#include "mac_desktop.h"
#include "mem_inspector.h"
#include "shader_pipeline.h"
#include "mac_audio.h"
#include "mac_toolbox_ui.h"
#include "ui_widget_adapter.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mac {
namespace {

int countBlackPixels(const Memory& mem) {
    int count = 0;
    const uint8_t* fb = mem.framebuffer();
    for (uint32_t i = 0; i < SCREEN_SIZE; ++i) {
        uint8_t b = fb[i];
        while (b) {
            count += (b & 1);
            b >>= 1;
        }
    }
    return count;
}

TEST(MemoryManagerTest, BigEndianAnd24BitAddressing) {
    Memory mem;
    uint32_t p1 = mem.newPtr(256, true);
    ASSERT_NE(p1, 0u);
    EXPECT_GE(mem.getPtrSize(p1), 256u);

    mem.write32(p1, 0xDEADBEEFu);
    EXPECT_EQ(mem.read32(p1), 0xDEADBEEFu);
    EXPECT_EQ(mem.read8(p1), 0xDEu);
    EXPECT_EQ(mem.read8(p1 + 3), 0xEFu);

    // Classic Mac 24-bit addressing ignores high-byte handle flags on dereference
    EXPECT_EQ(mem.read32(p1 | 0x80000000u), 0xDEADBEEFu);

    mem.disposePtr(p1);
}

TEST(MemoryManagerTest, HandleLifecycleAndResizing) {
    Memory mem;
    uint32_t h = mem.newHandle(64, true);
    ASSERT_NE(h, 0u);

    uint32_t data = mem.derefHandle(h);
    ASSERT_NE(data, 0u);
    mem.writePString(data, "Macintosh");
    EXPECT_EQ(mem.readPString(data), "Macintosh");

    mem.hLock(h);
    EXPECT_NE(mem.hGetState(h) & 0x80, 0);

    EXPECT_TRUE(mem.setHandleSize(h, 512));
    EXPECT_GE(mem.getHandleSize(h), 512u);
    EXPECT_EQ(mem.readPString(mem.derefHandle(h)), "Macintosh");

    mem.hUnlock(h);
    EXPECT_EQ(mem.hGetState(h) & 0x80, 0);
    mem.disposeHandle(h);
}

TEST(M68kCPUTest, LoopArithmeticAndMultiply) {
    Memory mem;
    M68kCPU cpu(mem);

    // Compute (sum 1..10) * 2 = 110 using MOVEQ, ADD, DBRA, MULS, STOP
    uint32_t base = 0x040000;
    uint32_t pc = base;
    auto emit16 = [&](uint16_t w) {
        mem.write16(pc, w);
        pc += 2;
    };

    emit16(0x7000);                 // MOVEQ #0, D0
    emit16(0x720A);                 // MOVEQ #10, D1
    uint32_t loop = pc;
    emit16(0xD041);                 // ADD.W D1, D0
    emit16(0x51C9);                 // DBRA D1, loop
    emit16(static_cast<uint16_t>(static_cast<int16_t>(loop - pc)));
    emit16(0xC1FC); emit16(0x0002); // MULS #2, D0
    emit16(0x4E72); emit16(0x2000); // STOP #$2000

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(200);

    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 110u);
}

TEST(ResourceForkTest, SerializeAndParseRoundTrip) {
    ResourceFork rf;
    std::vector<uint8_t> d1 = {1, 2, 3, 4, 5, 6};
    std::vector<uint8_t> d2 = {0xAA, 0xBB, 0xCC, 0xDD};
    rf.addResource(fourCC("CODE"), 0, d1, "JumpTable");
    rf.addResource(fourCC("WIND"), 128, d2, "MainWindow");

    auto raw = rf.serialize();
    ASSERT_GE(raw.size(), 256u);

    ResourceFork rf2;
    ASSERT_TRUE(rf2.parse(raw));

    const ResourceEntry* e1 = rf2.find(fourCC("CODE"), 0);
    const ResourceEntry* e2 = rf2.find(fourCC("WIND"), 128);
    ASSERT_NE(e1, nullptr);
    ASSERT_NE(e2, nullptr);
    EXPECT_EQ(e1->data, d1);
    EXPECT_EQ(e1->name, "JumpTable");
    EXPECT_EQ(e2->data, d2);
    EXPECT_EQ(e2->name, "MainWindow");
}

TEST(DiskLoaderTest, ParsesValidMacBinary) {
    std::vector<uint8_t> raw(128 + 128 + 128, 0);
    raw[0] = 0;
    const std::string name = "TestApp";
    raw[1] = static_cast<uint8_t>(name.size());
    std::copy(name.begin(), name.end(), raw.begin() + 2);
    raw[65] = 'A'; raw[66] = 'P'; raw[67] = 'P'; raw[68] = 'L';
    raw[69] = 'T'; raw[70] = 'E'; raw[71] = 'S'; raw[72] = 'T';
    raw[86] = 4; // dataFork length
    raw[90] = 6; // resourceFork length
    raw[128] = 'H'; raw[129] = 'i'; raw[130] = '!'; raw[131] = '\n';
    raw[256] = 0x11; raw[257] = 0x22; raw[258] = 0x33;
    raw[259] = 0x44; raw[260] = 0x55; raw[261] = 0x66;

    MacFileRecord f;
    ASSERT_TRUE(DiskLoader::parseMacBinary(raw, f));
    EXPECT_EQ(f.name, "TestApp");
    EXPECT_EQ(f.fileType, fourCC("APPL"));
    EXPECT_EQ(f.creator, fourCC("TEST"));
    ASSERT_EQ(f.dataFork.size(), 4u);
    EXPECT_EQ(f.dataFork[0], 'H');
    ASSERT_EQ(f.resourceFork.size(), 6u);
    EXPECT_EQ(f.resourceFork[5], 0x66u);
}

TEST(QuickDrawTest, DrawsRectanglesAndText) {
    Memory mem;
    QuickDraw qd(mem);
    qd.clearScreen(false);
    EXPECT_EQ(countBlackPixels(mem), 0);

    qd.paintRect({10, 10, 30, 50}); // 40 x 20 = 800 black pixels
    EXPECT_EQ(countBlackPixels(mem), 800);

    qd.drawStringAt(60, 40, "Hello Macintosh");
    EXPECT_GT(countBlackPixels(mem), 850);
}

class EmulatorFixture : public ::testing::Test {
protected:
    Memory mem;
    M68kCPU cpu{mem};
    QuickDraw qd{mem};
    Toolbox tb{mem, cpu, qd};
    MacDesktop desktop{mem, cpu, qd, tb};

    void SetUp() override {
        desktop.reset(true);
    }
};

TEST_F(EmulatorFixture, RunsAllBuiltin68kAppsAndExitsCleanly) {
    for (const char* demo : {"bounce", "qd", "moire", "hello"}) {
        SCOPED_TRACE(demo);
        ASSERT_TRUE(desktop.launchBuiltin68kApp(demo));
        EXPECT_TRUE(tb.isAppRunning());

        for (int f = 0; f < 15; ++f) {
            desktop.tick();
        }
        EXPECT_GT(cpu.totalInstructions, 1000u);
        EXPECT_FALSE(tb.trapLog().empty());

        int black = countBlackPixels(mem);
        EXPECT_GT(black, 2000);
        EXPECT_LT(black, static_cast<int>(SCREEN_WIDTH * SCREEN_HEIGHT - 2000));

        // Pressing 'q' triggers 68k app keyDown -> _ExitToShell
        desktop.onKeyDown('q', 12, false, false);
        for (int f = 0; f < 5 && tb.isAppRunning(); ++f) {
            desktop.tick();
        }
        EXPECT_FALSE(tb.isAppRunning());
    }
}

TEST_F(EmulatorFixture, DesktopAndCalculatorInteraction) {
    desktop.tick();
    EXPECT_GT(countBlackPixels(mem), 10000);

    // Open Apple Menu -> Calculator
    desktop.onMouseDown(16, 10, false, false, false);
    desktop.onMouseDown(24, 21 + 16 + 9 + 8, false, false, false);
    desktop.onKeyDown('6', 0, false, false);
    desktop.onKeyDown('*', 0, false, false);
    desktop.onKeyDown('7', 0, false, false);
    desktop.onKeyDown('=', 0, false, false);
    desktop.tick();

    EXPECT_GT(countBlackPixels(mem), 10000);
}

TEST_F(EmulatorFixture, ColorMacintoshModeRendersColorPixels) {
    desktop.setColorMode(true);
    EXPECT_TRUE(desktop.colorMode());
    desktop.tick();

    // Verify Color QuickDraw framebuffer contains non-grayscale chromatic pixels (blue desktop, rainbow Apple, color icons!)
    const uint8_t* cfb = qd.colorFramebuffer();
    int chromaticPixels = 0;
    for (uint32_t i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; ++i) {
        uint8_t r = cfb[i * 3 + 0];
        uint8_t g = cfb[i * 3 + 1];
        uint8_t b = cfb[i * 3 + 2];
        if (r != g || g != b) chromaticPixels++;
    }
    EXPECT_GT(chromaticPixels, 20000);

    // Also verify 68000 app using _ForeColor renders color pixels
    ASSERT_TRUE(desktop.launchBuiltin68kApp("qd"));
    for (int f = 0; f < 5; ++f) desktop.tick();
    int appChromatic = 0;
    for (uint32_t i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; ++i) {
        uint8_t r = cfb[i * 3 + 0];
        uint8_t g = cfb[i * 3 + 1];
        uint8_t b = cfb[i * 3 + 2];
        if (r != g || g != b) appChromatic++;
    }
    EXPECT_GT(appChromatic, 10000);
}

TEST(MemInspectorTest, HexDumpWriteAndSearch) {
    Memory mem;
    uint32_t addr = 0;
    ASSERT_TRUE(MemInspector::parseHexAddress("$3FA700", addr));
    EXPECT_EQ(addr, SCREEN_BASE);
    ASSERT_TRUE(MemInspector::parseHexAddress("0x000910", addr));
    EXPECT_EQ(addr, 0x000910u);

    uint32_t regVal = 0;
    ASSERT_TRUE(MemInspector::parseHexU32("DEADBEEF", regVal));
    EXPECT_EQ(regVal, 0xDEADBEEFu);
    ASSERT_TRUE(MemInspector::parseHexU32("$CAFEBABE", regVal));
    EXPECT_EQ(regVal, 0xCAFEBABEu);

    std::string msg;
    EXPECT_EQ(MemInspector::writeMemory(mem, 0x030000, MemWriteKind::HexBytes, "DE AD BE EF", msg), 4u);
    EXPECT_EQ(mem.read32(0x030000), 0xDEADBEEFu);

    EXPECT_EQ(MemInspector::writeMemory(mem, 0x030010, MemWriteKind::Word16BE, "4E75", msg), 2u);
    EXPECT_EQ(mem.read16(0x030010), 0x4E75u);

    EXPECT_EQ(MemInspector::writeMemory(mem, 0x030020, MemWriteKind::Long32BE, "CAFEBABE", msg), 4u);
    EXPECT_EQ(mem.read32(0x030020), 0xCAFEBABEu);

    EXPECT_EQ(MemInspector::writeMemory(mem, 0x030030, MemWriteKind::AsciiText, "ClassicMac", msg), 10u);

    // Search for ASCII bytes in RAM
    uint32_t found = 0;
    std::vector<uint8_t> pat{'C','l','a','s','s','i','c','M','a','c'};
    ASSERT_TRUE(MemInspector::findBytes(mem, 0x020000, pat, found));
    EXPECT_EQ(found, 0x030030u);

    // Verify hex dump contains expected address & ASCII
    std::string dump = MemInspector::formatHexDump(mem, 0x030030, 2, 16);
    EXPECT_NE(dump.find("$030030:"), std::string::npos);
    EXPECT_NE(dump.find("ClassicMac"), std::string::npos);

    // Reject writes to read-only synthetic ROM region
    EXPECT_EQ(MemInspector::writeMemory(mem, ROM_BASE, MemWriteKind::Byte8, "FF", msg), 0u);
}

TEST(ShaderPipelineTest, BuiltinCustomModifierAndGLSLGeneration) {
    ShaderPipeline sp;
    EXPECT_GE(sp.modifiers().size(), 7u);
    ASSERT_NE(sp.findModifier("crt_curve"), nullptr);
    ASSERT_NE(sp.findModifier("scanlines"), nullptr);
    ASSERT_NE(sp.findModifier("bloom"), nullptr);

    // Classic CRT preset enables curvature, scanlines, bloom, vignette
    sp.applyClassicCRTPreset();
    EXPECT_TRUE(sp.findModifier("crt_curve")->enabled);
    EXPECT_TRUE(sp.findModifier("scanlines")->enabled);
    EXPECT_TRUE(sp.findModifier("bloom")->enabled);
    EXPECT_TRUE(sp.findModifier("vignette")->enabled);

    // Register a brand-new user ShaderModifier dynamically
    uint64_t vBefore = sp.sourceVersion();
    EXPECT_TRUE(sp.addModifier({
        "invert_fx",
        "Invert Colors",
        "Test custom modifier",
        true,
        1.0f,
        "",
        "    return mix(col, 1.0 - col, intensity);\n"
    }));
    EXPECT_GT(sp.sourceVersion(), vBefore);

    std::string vs = sp.generateVertexShader();
    std::string fs = sp.generateFragmentShader();
    EXPECT_NE(vs.find("#version 120"), std::string::npos);
    EXPECT_NE(fs.find("mod_uv_crt_curve"), std::string::npos);
    EXPECT_NE(fs.find("mod_col_scanlines"), std::string::npos);
    EXPECT_NE(fs.find("mod_col_invert_fx"), std::string::npos);
    EXPECT_NE(fs.find("uSharpScale"), std::string::npos);

    // Custom fragment shader override and clear
    sp.setCustomFragmentSource("#version 120\nvoid main(){ gl_FragColor=vec4(1.0); }\n", "test.frag");
    EXPECT_TRUE(sp.hasCustomFragment());
    EXPECT_NE(sp.generateFragmentShader().find("vec4(1.0)"), std::string::npos);
    sp.clearCustomFragment();
    EXPECT_FALSE(sp.hasCustomFragment());
    EXPECT_NE(sp.generateFragmentShader().find("mod_col_invert_fx"), std::string::npos);
}

TEST_F(EmulatorFixture, MacOS755GestaltWindowShadeAndControlStrip) {
    // Verify _Gestalt('sysv') reports Mac OS 7.5.5 ($0755)
    cpu.d[0] = fourCC("sysv");
    tb.handleTrap(0xA1AD); // _Gestalt
    EXPECT_EQ(cpu.d[0], 0u);
    EXPECT_EQ(cpu.a[0], 0x0755u);

    // Toggle Color mode via Control Strip first module (bottom-left x=20, y=SCREEN_HEIGHT-12)
    desktop.setColorMode(true);
    desktop.onMouseDown(20, SCREEN_HEIGHT - 12, false, false, false);
    EXPECT_FALSE(desktop.colorMode());
    desktop.onMouseDown(20, SCREEN_HEIGHT - 12, false, false, false);
    EXPECT_TRUE(desktop.colorMode());

    // Open Stickies via Control Strip module 2 (x=115, y=SCREEN_HEIGHT-12)
    desktop.onMouseDown(115, SCREEN_HEIGHT - 12, false, false, false);
    desktop.onKeyDown('!', 0, false, false);
    desktop.tick();

    // Double-click Stickies title bar to trigger WindowShade collapse
    desktop.onMouseDown(340, 86, false, false, true);
    desktop.tick();
    EXPECT_NE(desktop.statusText().find("WindowShade"), std::string::npos);
}

TEST(WebEngineTest, UrlResolutionAndDownloads) {
    EXPECT_EQ(HttpClient::resolveUrl("https://www.macintoshrepository.org/", "/software"),
              "https://www.macintoshrepository.org/software");
    EXPECT_EQ(HttpClient::resolveUrl("https://www.macintoshrepository.org/dir/index.html", "app.bin"),
              "https://www.macintoshrepository.org/dir/app.bin");
    EXPECT_TRUE(HttpClient::isMacDownload("https://www.macintoshrepository.org/dl/game.bin", "text/html"));
    EXPECT_TRUE(HttpClient::isMacDownload("https://example.com/disk.dsk?v=1", ""));
    EXPECT_FALSE(HttpClient::isMacDownload("https://www.macintoshrepository.org/", "text/html"));
}

TEST_F(EmulatorFixture, WebEngineLiteHtmlAndQuickJS) {
    auto& web = tb.webEngine();
    // Direct QuickJS eval check
    std::string jsErr;
    EXPECT_EQ(web.evalJsSnippet("6 * 7", &jsErr), "42");
    EXPECT_TRUE(jsErr.empty());

    // Load HTML with inline QuickJS document.write + console.log
    web.loadHtml("about:test",
                 "<html><head><title>JS Test</title></head><body>"
                 "<script>console.log('hi-qjs'); document.write('<h1>Generated by JS</h1>');</script>"
                 "</body></html>", true);
    EXPECT_EQ(web.pageTitle(), "JS Test");
    ASSERT_FALSE(web.consoleLog().empty());
    EXPECT_EQ(web.consoleLog()[0], "hi-qjs");

    qd.clearScreen(false);
    web.render({0, 0, 200, 400});
    EXPECT_GT(countBlackPixels(mem), 200);
}

TEST_F(EmulatorFixture, BothEmbeddedAndNative68kBrowserModesWork) {
    // Mode 1: Embedded OS MacWeb 7.5 via Control Strip 'Web' button (x=160, y=SCREEN_HEIGHT-12)
    desktop.setColorMode(true);
    desktop.onMouseDown(160, SCREEN_HEIGHT - 12, false, false, false);
    desktop.tick();
    EXPECT_GT(countBlackPixels(mem), 10000);

    // Mode 2: Native Motorola 68000 MacWeb app executing on M68kCPU via A-line Web traps!
    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    EXPECT_TRUE(tb.isAppRunning());
    // Step in small chunks until both startup Web traps (_WebNavigate, _WebRender) are observed
    bool sawWebNav = false, sawWebRender = false;
    for (int step = 0; step < 30 && !(sawWebNav && sawWebRender); ++step) {
        cpu.run(50);
        for (const auto& entry : tb.trapLog()) {
            if (entry.trap == 0xA8F0) sawWebNav = true;
            if (entry.trap == 0xA8F1) sawWebRender = true;
        }
    }
    EXPECT_GT(cpu.totalInstructions, 50u);
    EXPECT_TRUE(sawWebNav);
    EXPECT_TRUE(sawWebRender);

    for (int f = 0; f < 5; ++f) desktop.tick();
    EXPECT_GT(countBlackPixels(mem), 5000);

    // Pressing 'q' exits the 68000 browser app cleanly via _ExitToShell
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 5 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST_F(EmulatorFixture, ScrollbarsAndArrowKeysWorkAcrossApps) {
    // 1. OS-embedded MacWeb 7.5: tall HTML page -> scrollbar arrow click, thumb drag, arrow keys & wheel
    std::string tallHtml = "<html><body><h1>Tall Page</h1>";
    for (int i = 0; i < 40; ++i) tallHtml += "<p>Line " + std::to_string(i) + " of scrollable web content.</p>";
    tallHtml += "</body></html>";
    tb.webEngine().loadHtml("about:tall", tallHtml, false);

    // Open embedded MacWeb via Control Strip 'Web' button (window rect {42, 18, 316, 486})
    desktop.onMouseDown(160, SCREEN_HEIGHT - 12, false, false, false);
    desktop.tick();
    EXPECT_EQ(tb.webEngine().scrollY(), 0);
    EXPECT_GT(tb.webEngine().contentHeight(), 300);

    // Click scrollbar down arrow near bottom-right of MacWeb window (x=478, y=294)
    desktop.onMouseDown(478, 294, false, false, false);
    desktop.onMouseUp(478, 294);
    int afterArrow = tb.webEngine().scrollY();
    EXPECT_GT(afterArrow, 0);

    // Press Down arrow key (31) and Page Down (12) -> scrolls further down
    desktop.onKeyDown(31, 0, false, false);
    EXPECT_GT(tb.webEngine().scrollY(), afterArrow);
    int afterDownKey = tb.webEngine().scrollY();
    desktop.onKeyDown(12, 0, false, false);
    EXPECT_GT(tb.webEngine().scrollY(), afterDownKey);

    // Press Up arrow key (30) and Home (1) -> scrolls back up to 0
    int beforeUp = tb.webEngine().scrollY();
    desktop.onKeyDown(30, 0, false, false);
    EXPECT_LT(tb.webEngine().scrollY(), beforeUp);
    desktop.onKeyDown(1, 0, false, false);
    EXPECT_EQ(tb.webEngine().scrollY(), 0);

    // Drag scrollbar thumb down smoothly
    desktop.onMouseDown(478, 64, false, false, false);
    desktop.onMouseMove(478, 160, true);
    desktop.onMouseUp(478, 160);
    EXPECT_GT(tb.webEngine().scrollY(), 50);

    // 2. SimpleText: open via Apple Menu -> click scrollbar down arrow, wheel, and Up/Down/Left/Right arrows
    desktop.onMouseDown(10, 8, false, false, false);     // Open Apple Menu
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false); // SimpleText (item 7)
    desktop.tick();
    // Scroll down via mouse wheel & arrow keys without crashing and verify typing after Up arrow edits earlier line
    desktop.onKeyDown(30, 0, false, false); // Up arrow
    desktop.onKeyDown(28, 0, false, false); // Left arrow
    desktop.onKeyDown('X', 0, false, false);
    desktop.onMouseWheel(3);
    desktop.tick();

    // 3. Native 68k MacWeb: tall page -> scrollbar click + Down/Up arrow keys via 68000 traps
    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    for (int f = 0; f < 5; ++f) desktop.tick();
    tb.webEngine().loadHtml("about:tall68k", tallHtml, false);
    for (int f = 0; f < 5; ++f) desktop.tick();
    EXPECT_EQ(tb.webEngine().scrollY(), 0);

    // Down arrow key delivered to 68000 CPU -> _WebScroll(+36)
    desktop.onKeyDown(31, 0, false, false);
    for (int f = 0; f < 6; ++f) desktop.tick();
    int after68kDown = tb.webEngine().scrollY();
    EXPECT_GT(after68kDown, 0);

    // Click 68k scrollbar down arrow (window left=20, top=44; vp right=471, bottom=266 -> global x=483, y=302)
    desktop.onMouseDown(483, 302, false, false, false);
    desktop.onMouseUp(483, 302);
    for (int f = 0; f < 6; ++f) desktop.tick();
    EXPECT_GT(tb.webEngine().scrollY(), after68kDown);

    // Home key (1) -> scrolls back to top (0)
    desktop.onKeyDown(1, 0, false, false);
    for (int f = 0; f < 6; ++f) desktop.tick();
    EXPECT_EQ(tb.webEngine().scrollY(), 0);

    // Clean exit
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(MacAudioTest, SynthesizesStartupChimeAndSysBeep) {
    MacAudio audio;
    audio.setVolume(0.8f);
    audio.setMuted(false);
    audio.playStartupChime();

    float buf[1024] = {};
    audio.mixSamples(buf, 1024);
    float peak = 0.0f;
    for (float s : buf) peak = std::max(peak, std::fabs(s));
    EXPECT_GT(peak, 0.05f);
    EXPECT_LE(peak, 1.0f);

    // Muted audio outputs silence
    audio.setMuted(true);
    audio.playBeep();
    audio.mixSamples(buf, 1024);
    float mutedPeak = 0.0f;
    for (float s : buf) mutedPeak = std::max(mutedPeak, std::fabs(s));
    EXPECT_FLOAT_EQ(mutedPeak, 0.0f);
}

TEST_F(EmulatorFixture, WebEngineDecodesAndRendersImages) {
    // Valid 16x16 crimson PNG encoded as an inline data:image/png;base64 URI
    const char* kRedPngB64 =
        "iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAIAAACQkWg2AAAAFklEQVR42mO4o6BAEmIY1TCqYfhqAAC4jRwQHqwlqwAAAABJRU5ErkJggg==";
    std::string html = std::string("<html><body><img src=\"data:image/png;base64,") + kRedPngB64 + "\"></body></html>";

    auto& web = tb.webEngine();
    qd.setColorMode(true);
    web.loadHtml("about:imgtest", html, false);
    EXPECT_GE(web.loadedImageCount(), 1);

    qd.clearScreen(false);
    web.render({0, 0, 120, 200});

    // Verify crimson RGB pixels were actually blitted into Color QuickDraw framebuffer!
    const uint8_t* cfb = qd.colorFramebuffer();
    int redPixels = 0;
    for (int y = 0; y < 80; ++y) {
        for (int x = 0; x < 80; ++x) {
            const uint8_t* p = cfb + (y * SCREEN_WIDTH + x) * 3;
            if (p[0] > 180 && p[1] < 60 && p[2] < 60) redPixels++;
        }
    }
    EXPECT_GT(redPixels, 150);

    // Verify 1-bit Monochrome Bayer ordered dithering also draws pixels!
    qd.setColorMode(false);
    qd.clearScreen(false);
    web.render({0, 0, 120, 200});
    EXPECT_GT(countBlackPixels(mem), 100);
}

TEST(HiResHeaderTest, SerializeParseAndDetectInResourceOrCode) {
    HiResHeader src;
    src.version = 1;
    src.flags = HiResHeader::FLAG_SUPPORTS_HIRES | HiResHeader::FLAG_SCALABLE;
    src.preferredWidth = 1024;
    src.preferredHeight = 684;
    src.minWidth = 512;
    src.minHeight = 342;

    auto bytes = src.serialize();
    ASSERT_EQ(bytes.size(), 16u);

    HiResHeader parsed{};
    ASSERT_TRUE(HiResHeader::parse(bytes.data(), bytes.size(), parsed));
    EXPECT_EQ(parsed.version, 1);
    EXPECT_EQ(parsed.preferredWidth, 1024);
    EXPECT_EQ(parsed.preferredHeight, 684);

    // 1. Detection via 'HRES' Macintosh Resource Fork entry
    ResourceFork rfRes;
    rfRes.addResource(fourCC("HRES"), 0, bytes, "HiResCap");
    HiResHeader det1{};
    EXPECT_TRUE(HiResHeader::detectInResourceFork(rfRes, det1));
    EXPECT_EQ(det1.preferredWidth, 1024);

    // 2. Detection via hidden 16-byte magic block embedded directly inside CODE 1
    std::vector<uint8_t> fakeCode = {0x00, 0x00, 0x00, 0x01, 0x4E, 0x71, 0x4E, 0x71};
    fakeCode.insert(fakeCode.end(), bytes.begin(), bytes.end());
    fakeCode.push_back(0x4E); fakeCode.push_back(0x75);
    ResourceFork rfCode;
    rfCode.addResource(fourCC("CODE"), 1, fakeCode, "Main");
    HiResHeader det2{};
    EXPECT_TRUE(HiResHeader::detectInResourceFork(rfCode, det2));
    EXPECT_EQ(det2.preferredHeight, 684);

    // 3. Absence when neither 'HRES' resource nor magic block exists
    ResourceFork rfPlain;
    rfPlain.addResource(fourCC("CODE"), 1, {0x00, 0x00, 0x00, 0x01, 0x4E, 0x75}, "Main");
    HiResHeader det3{};
    EXPECT_FALSE(HiResHeader::detectInResourceFork(rfPlain, det3));
}

TEST_F(EmulatorFixture, HiResModeAndAutomaticClassicFallback) {
    // Enable Daily-Driver 1024x684 Hi-Res Desktop Mode
    desktop.setHiResMode(true);
    EXPECT_TRUE(desktop.hiResMode());
    EXPECT_EQ(mem.screenWidth(), HIRES_SCREEN_WIDTH);
    EXPECT_EQ(mem.screenHeight(), HIRES_SCREEN_HEIGHT);
    EXPECT_EQ(mem.screenBase(), HIRES_SCREEN_BASE);

    // 1. Launching MacWeb (68k) — HAS hidden 'HRES' header -> stays in 1024x684 Hi-Res!
    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    EXPECT_TRUE(tb.currentAppSupportsHiRes());
    EXPECT_FALSE(tb.isResolutionFallbackActive());
    EXPECT_EQ(mem.screenWidth(), HIRES_SCREEN_WIDTH);
    EXPECT_EQ(mem.screenHeight(), HIRES_SCREEN_HEIGHT);
    for (int f = 0; f < 5; ++f) desktop.tick();
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(mem.screenWidth(), HIRES_SCREEN_WIDTH);

    // 2. Launching Bounce (68k) — NO 'HRES' header -> auto-falls back to Classic 512x342!
    ASSERT_TRUE(desktop.launchBuiltin68kApp("bounce"));
    EXPECT_FALSE(tb.currentAppSupportsHiRes());
    EXPECT_TRUE(tb.isResolutionFallbackActive());
    EXPECT_EQ(mem.screenWidth(), SCREEN_WIDTH);
    EXPECT_EQ(mem.screenHeight(), SCREEN_HEIGHT);
    EXPECT_EQ(mem.screenBase(), SCREEN_BASE);
    for (int f = 0; f < 5; ++f) desktop.tick();

    // 3. Exiting Bounce (68k) -> automatically restores 1024x684 Hi-Res Desktop!
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isResolutionFallbackActive());
    EXPECT_TRUE(desktop.hiResMode());
    EXPECT_EQ(mem.screenWidth(), HIRES_SCREEN_WIDTH);
    EXPECT_EQ(mem.screenHeight(), HIRES_SCREEN_HEIGHT);

    // 4. Speed unlock check: a compute-heavy 68000 loop runs uncapped (>50k insns in 1 frame) in HRES mode,
    //    while the exact same binary without 'HRES' is capped at the 50k classic throttle!
    auto buildBusyLoopApp = [](bool withHiRes) {
        M68kAsm a;
        // Nested 68000 busy loop: outer D1 = 10, inner D0 = 30000 (~600k instructions) then _ExitToShell
        a.moveW_imm_d(10, 1);
        a.label("outer");
        a.moveW_imm_d(30000, 0);
        a.label("inner");
        a.dbra(0, "inner");
        a.dbra(1, "outer");
        a.trap(0xA9F4); // _ExitToShell
        return a.buildMacApp(1024, withHiRes);
    };

    // Without 'HRES' -> falls back to Classic 512x342 + throttled at 50k instructions per frame
    std::string err;
    ASSERT_TRUE(tb.launchApplication("BusyClassic", buildBusyLoopApp(false), err));
    EXPECT_FALSE(tb.isSpeedUnlocked());
    tb.tickFrame(50000);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_LE(cpu.totalInstructions, 50000u);
    tb.stopApplication();
    EXPECT_TRUE(qd.hiResMode());

    // With 'HRES' -> stays in 1024x684 Hi-Res + unlocked full host speed (>100k insns in a single frame!)
    ASSERT_TRUE(tb.launchApplication("BusyHiRes", buildBusyLoopApp(true), err));
    EXPECT_TRUE(tb.isSpeedUnlocked());
    tb.tickFrame(50000);
    EXPECT_GT(cpu.totalInstructions, 100000u);
    tb.stopApplication();
}

TEST_F(EmulatorFixture, WebEngineFormInputsAndButtonsWork) {
    auto& web = tb.webEngine();
    qd.setColorMode(true);
    const std::string formHtml =
        "<html><head><style>"
        ".lst { height: 25px; width: 220px; }"
        ".lsb { height: 30px; }"
        "</style></head><body>"
        "<form action=\"about:search\">"
        "<input type=\"hidden\" name=\"hl\" value=\"en\">"
        "<input class=\"lst\" name=\"q\" size=\"30\" title=\"Google Search\">"
        "<input class=\"lsb\" type=\"submit\" name=\"btnG\" value=\"Google Search\">"
        "<button type=\"submit\" name=\"go\" value=\"1\">Go</button>"
        "<input type=\"checkbox\" name=\"safe\" value=\"on\">"
        "</form>"
        "</body></html>";

    web.loadHtml("https://www.google.ca/", formHtml, false);
    MacRect vp = {0, 0, 200, 480};
    qd.clearScreen(false);
    web.render(vp, false);
    EXPECT_FALSE(web.hasFocusedInput());

    // Click inside the text input box (margins html+body+form+input put top at y~17, height ~25 -> center y=28)
    ASSERT_TRUE(web.handleClick(60, 28, vp, false));
    EXPECT_TRUE(web.hasFocusedInput());

    // Type "mac 7.5" with backspace editing
    for (char ch : std::string("mac 7x")) {
        EXPECT_TRUE(web.handleKeyDown(static_cast<uint8_t>(ch)));
    }
    EXPECT_TRUE(web.handleKeyDown(8)); // Backspace removes 'x'
    EXPECT_TRUE(web.handleKeyDown('.'));
    EXPECT_TRUE(web.handleKeyDown('5'));

    // Re-render with typed text and press Enter to submit the <form>
    web.render(vp, false);
    EXPECT_TRUE(web.handleKeyDown('\r'));
    EXPECT_FALSE(web.hasFocusedInput());
    EXPECT_EQ(web.currentUrl(), "about:search?hl=en&q=mac+7.5");

    // Reload and test clicking the "Google Search" <input type="submit"> button directly!
    web.loadHtml("https://www.google.ca/", formHtml, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 28, vp, false));
    for (char ch : std::string("classic")) web.handleKeyDown(static_cast<uint8_t>(ch));
    web.render(vp, false);
    // Input box is 220px wide (x ~ 15..235), "Google Search" button starts right around x ~ 241..345
    ASSERT_TRUE(web.handleClick(285, 28, vp, false));
    EXPECT_EQ(web.currentUrl(), "about:search?hl=en&q=classic&btnG=Google+Search");

    // Reload and test clicking the <button type="submit">Go</button> element!
    web.loadHtml("https://www.google.ca/", formHtml, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 28, vp, false));
    for (char ch : std::string("mac")) web.handleKeyDown(static_cast<uint8_t>(ch));
    web.render(vp, false);
    // <button>Go</button> follows the "Google Search" button around x ~ 360..410
    ASSERT_TRUE(web.handleClick(380, 28, vp, false));
    EXPECT_EQ(web.currentUrl(), "about:search?hl=en&q=mac&go=1");
}

TEST(MacToolboxUITest, ControlManagerAndTextEditEmulation) {
    Memory mem;
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.clearScreen(false);

    using namespace toolbox_ui;
    // Control Manager: push button, checkbox, radio, popup
    auto btn = NewControl({10, 10, 32, 110}, "Search", true, 0, 0, 1, pushButProc);
    btn->isDefault = true;
    EXPECT_EQ(TestControl(btn, 50, 20), kControlButtonPart);
    EXPECT_EQ(TestControl(btn, 200, 20), kControlNoPart);
    HiliteControl(btn, 255); // Disabled
    EXPECT_EQ(TestControl(btn, 50, 20), kControlNoPart);
    HiliteControl(btn, 0);
    Draw1Control(qd, btn);

    auto chk = NewControl({40, 10, 56, 120}, "Color", true, 0, 0, 1, checkBoxProc);
    EXPECT_EQ(GetControlValue(chk), 0);
    SetControlValue(chk, 1);
    EXPECT_EQ(GetControlValue(chk), 1);
    EXPECT_EQ(TestControl(chk, 16, 46), kControlCheckBoxPart);
    Draw1Control(qd, chk);

    auto rad = NewControl({64, 10, 80, 120}, "PPC", true, 1, 0, 1, radioButProc);
    Draw1Control(qd, rad);

    auto pop = NewControl({88, 10, 110, 140}, "Mode 3", true, 0, 0, 3, popupMenuProc);
    EXPECT_EQ(TestControl(pop, 40, 96), kControlPopupPart);
    Draw1Control(qd, pop);
    EXPECT_GT(countBlackPixels(mem), 60);

    // TextEdit: insert, backspace, left arrow, mid-string insert, TEClick, TEUpdate
    auto te = TENew({120, 10, 142, 220}, {120, 10, 142, 220}, false, false);
    TEActivate(te);
    for (char c : std::string("MacOS")) EXPECT_TRUE(TEKey(te, static_cast<uint8_t>(c)));
    EXPECT_EQ(TEGetText(te), "MacOS");
    EXPECT_TRUE(TEKey(te, 28)); // Left
    EXPECT_TRUE(TEKey(te, 28)); // Left -> before "OS"
    EXPECT_TRUE(TEKey(te, ' '));
    EXPECT_EQ(TEGetText(te), "Mac OS");
    EXPECT_TRUE(TEKey(te, 4));  // End
    EXPECT_TRUE(TEKey(te, '7'));
    EXPECT_TRUE(TEKey(te, 8));  // Backspace
    EXPECT_EQ(TEGetText(te), "Mac OS");
    size_t pos = TEClick(te, 12, 130);
    EXPECT_LE(pos, 1u);
    TEUpdate(qd, te, "Placeholder");
    TEDeactivate(te);
    TEDispose(te);
    DisposeControl(btn);
    EXPECT_EQ(btn, nullptr);
}

TEST_F(EmulatorFixture, WidgetFrameworkAdapterSwitchingAndModeConfig) {
    struct CountingMockAdapter : public IWidgetFramework {
        mutable int measureCalls = 0;
        mutable int drawCalls = 0;
        const char* backendName() const override { return "CustomMockFramework"; }
        MacWebWidgetBackend backendKind() const override { return MacWebWidgetBackend::QuickDrawFlat; }
        void measureControl(WidgetControlKind, const std::string&, int, int, int, int& w, int& h) const override {
            measureCalls++;
            w = 120; h = 24;
        }
        void drawControl(QuickDraw& qdRef, const WidgetPaintState& st) const override {
            drawCalls++;
            qdRef.frameRect(st.bounds);
        }
        size_t hitTestTextCursor(const WidgetPaintState& st, int) const override { return st.text.size(); }
        bool handleTextKey(std::string& v, size_t& c, uint8_t a, bool) const override {
            if (a >= 32 && a < 127) { v.insert(c++, 1, static_cast<char>(a)); return true; }
            return false;
        }
    };

    auto& web = tb.webEngine();
    MacRect vp = {0, 0, 200, 440};

    // 1. Default backend is MacToolbox emulation
    EXPECT_EQ(web.widgetFramework().backendKind(), MacWebWidgetBackend::MacToolboxEmu);

    // 2. Switch to QuickDraw Flat adapter at runtime
    web.setWidgetBackend(MacWebWidgetBackend::QuickDrawFlat);
    EXPECT_EQ(web.widgetFramework().backendKind(), MacWebWidgetBackend::QuickDrawFlat);
    EXPECT_STREQ(web.widgetFramework().backendName(), "QuickDraw Flat");

    // 3. Plug in a custom IWidgetFramework adapter and confirm WebEngine routes form controls through it
    auto mock = std::make_unique<CountingMockAdapter>();
    const CountingMockAdapter* rawMock = mock.get();
    web.setWidgetFramework(std::move(mock));
    web.loadHtml("about:test", "<html><body><form><input name=\"q\"><button>Go</button></form></body></html>", false);
    web.render(vp, false);
    EXPECT_GE(rawMock->measureCalls, 2);
    EXPECT_GE(rawMock->drawCalls, 2);
    EXPECT_NE(web.buildInfo().bannerLine().find("CustomMockFramework"), std::string::npos);

    // 4. Verify build-time network mode metadata & about:version identification page
    web.setWidgetBackend(MacWebWidgetBackend::MacToolboxEmu);
    auto info = web.buildInfo();
    EXPECT_EQ(HttpClient::networkMode(), MacWebBuildInfo::kNetworkMode);
    EXPECT_NE(info.bannerLine().find(MACWEB_MODE_SHORT_NAME), std::string::npos);
    web.navigate("about:version", true);
    EXPECT_EQ(web.currentUrl(), "about:version");
    EXPECT_EQ(web.pageTitle(), "About MacWeb");
    EXPECT_NE(web.statusText().find(HttpClient::networkMode() == MacWebNetMode::Proxy ? "[Mode 1]" : "[Mode 3]"),
              std::string::npos);
}

TEST_F(EmulatorFixture, HostClipboardCopyPasteAcrossDesktopBrowserAnd68kScrap) {
    std::string hostClipboard = "Hello from Host!\nLine 2";
    tb.onGetClipboard = [&]() -> std::string { return hostClipboard; };
    tb.onSetClipboard = [&](const std::string& s) { hostClipboard = s; };

    // 1. Desktop SimpleText: Ctrl+V pastes from host clipboard, Ctrl+X cuts back to host clipboard
    MacDesktop desk(mem, cpu, qd, tb);
    desk.reset(true);
    // Open SimpleText via File -> New (menu 1, item 0) by clicking menu bar File -> New? Or open TeachText directly via key/click!
    // Click File menu (x=42, y=10) then New (x=45, y=28)
    desk.onMouseDown(42, 10, false, false, false);
    desk.onMouseDown(45, 28, false, false, false);
    desk.onKeyDown('v', 0, false, true); // Cmd/Ctrl+V paste
    hostClipboard.clear();
    desk.onKeyDown('c', 0, false, true); // Cmd/Ctrl+C copy back to host
    EXPECT_EQ(hostClipboard, "Hello from Host!\nLine 2");

    // 2. WebEngine HTML <input>: paste from host (newlines stripped) & copy back
    auto& web = tb.webEngine();
    web.loadHtml("https://example.com/", "<html><body><form><input name=\"q\" size=\"24\"></form></body></html>", false);
    MacRect vp = {0, 0, 120, 320};
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(40, 24, vp, false));
    ASSERT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.pasteIntoFocusedInput("classic\r\nmac"));
    EXPECT_EQ(web.copyFocusedInput(), "classicmac");
    EXPECT_EQ(web.cutFocusedInput(), "classicmac");
    EXPECT_EQ(web.copyFocusedInput(), "");

    // 3. 68000 Scrap Manager HLE traps: _ZeroScrap, _PutScrap ('TEXT' CR -> host LF), _GetScrap (host LF -> CR)
    uint32_t srcBuf = mem.newPtr(32, true);
    const char macMsg[] = "68k\rScrap";
    mem.writeBytes(srcBuf, reinterpret_cast<const uint8_t*>(macMsg), 9);

    // Call _ZeroScrap() -> returns long on stack
    cpu.a[7] = 0x050000;
    cpu.push32(0); // return slot
    tb.handleTrap(0xA9FC);
    EXPECT_EQ(cpu.pop32(), 0u);

    // Call _PutScrap(length=9, type='TEXT', source=srcBuf)
    cpu.push32(0); // return slot
    cpu.push32(9);
    cpu.push32(fourCC("TEXT"));
    cpu.push32(srcBuf);
    tb.handleTrap(0xA9FE);
    EXPECT_EQ(cpu.pop32(), 0u);
    EXPECT_EQ(hostClipboard, "68k\nScrap"); // CR converted to host LF!

    // Update host clipboard with CRLF and pull via _GetScrap(hDest, 'TEXT', &offset)
    hostClipboard = "Host\r\nPaste";
    uint32_t hDest = mem.newHandle(4, true);
    uint32_t offPtr = mem.newPtr(4, true);
    cpu.push32(0); // return slot
    cpu.push32(hDest);
    cpu.push32(fourCC("TEXT"));
    cpu.push32(offPtr);
    tb.handleTrap(0xA9FD);
    uint32_t gotLen = cpu.pop32();
    ASSERT_EQ(gotLen, 10u); // "Host\rPaste"
    uint32_t dataPtr = mem.derefHandle(hDest);
    std::string macOut(10, '\0');
    for (uint32_t i = 0; i < 10; ++i) macOut[i] = static_cast<char>(mem.read8(dataPtr + i));
    EXPECT_EQ(macOut, "Host\rPaste");
}

TEST_F(EmulatorFixture, WebEngineSelectDropdownAndOnChangeWork) {
    auto& web = tb.webEngine();
    qd.setColorMode(true);
    // Real Macintosh Repository style <select onchange="window.location = ... + this.value;">
    const std::string html =
        "<html><body>"
        "<select id=\"arch\" name=\"a\" onchange=\"window.location = 'about:filter?a=' + this.value;\">"
        "<option value=\"\" selected=\"selected\">Any architecture</option>"
        "<option value=\"2\">Motorola 68K</option>"
        "<option value=\"6\">IBM PowerPC</option>"
        "</select>"
        "<button onclick=\"window.location = 'about:register'\">Register</button>"
        "</body></html>";

    web.loadHtml("http://www.macintoshrepository.org/games/", html, false);
    MacRect vp = {0, 0, 240, 460};
    qd.clearScreen(false);
    web.render(vp, false);
    EXPECT_FALSE(web.hasFocusedInput());

    // 1. Click the <select> box to open the popup menu
    ASSERT_TRUE(web.handleClick(60, 22, vp, false));
    EXPECT_TRUE(web.hasFocusedInput());
    web.render(vp, false); // Renders the open popup menu right below the <select>

    // 2. Click the 2nd option ("Motorola 68K", value="2") in the open popup menu
    // Select box is y~14..36, menu starts at y~37, row 0 = y~39..55, row 1 = y~55..71
    ASSERT_TRUE(web.handleClick(60, 62, vp, false));
    EXPECT_FALSE(web.hasFocusedInput());
    EXPECT_EQ(web.currentUrl(), "about:filter?a=2");

    // 3. Reload and test keyboard selection (Down -> Down -> Enter -> value="6")
    web.loadHtml("http://www.macintoshrepository.org/games/", html, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 22, vp, false));
    web.render(vp, false);
    EXPECT_TRUE(web.handleKeyDown(31)); // Down -> Motorola 68K
    EXPECT_TRUE(web.handleKeyDown(31)); // Down -> IBM PowerPC
    EXPECT_TRUE(web.handleKeyDown('\r')); // Confirm -> fires onchange
    EXPECT_EQ(web.currentUrl(), "about:filter?a=6");

    // 4. Reload and test standalone <button onclick="window.location = 'about:register'">
    web.loadHtml("http://www.macintoshrepository.org/games/", html, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(180, 22, vp, false));
    EXPECT_EQ(web.currentUrl(), "about:register");
}

TEST_F(EmulatorFixture, WebEnginePostFormPreservesActionQueryAndContentDisposition) {
    // 1. Verify Content-Disposition filename parsing & StuffIt download recognition
    EXPECT_EQ(HttpClient::parseContentDispositionFilename("attachment; filename=\"dinopark-tycoon-01.sit\""),
              "dinopark-tycoon-01.sit");
    EXPECT_TRUE(HttpClient::isMacDownload("http://www.macintoshrepository.org/download.php?u=0&id=6710&go=1",
                                          "application/octet-stream", "dinopark-tycoon-01.sit"));
    EXPECT_TRUE(HttpClient::isMacDownload("http://example.com/archive.sit", "text/plain"));

    // 2. Reproduce exact Macintosh Repository download.php POST form (query params MUST survive!)
    auto& web = tb.webEngine();
    const std::string dlHtml =
        "<html><body>"
        "<form id=\"d_form1\" action=\"about:download?u=0&id=6710&go=1\" method=\"POST\">"
        "<input type=\"hidden\" name=\"d\" value=\"abc/def+123\" />"
        "<input type=\"hidden\" name=\"via_http\" value=\"1\" />"
        "<button type=\"submit\">Download via HTTP dinopark-tycoon-01.sit</button>"
        "</form>"
        "</body></html>";

    web.loadHtml("http://www.macintoshrepository.org/download.php?id=6710&form=1", dlHtml, false);
    MacRect vp = {0, 0, 200, 460};
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 26, vp, false));
    // Action URL's ?u=0&id=6710&go=1 MUST be preserved (not stripped to id=0!), and hidden inputs sent in POST body!
    EXPECT_EQ(web.currentUrl(), "about:download?u=0&id=6710&go=1");
    EXPECT_EQ(web.lastPostBody(), "d=abc%2Fdef%2B123&via_http=1");
}

} // namespace
} // namespace mac
