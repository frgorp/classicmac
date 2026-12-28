#include "memory.h"
#include "fonts.h"
#include "quickdraw.h"
#include "color_qd.h"
#include "pict_decoder.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mac {
namespace {

constexpr uint32_t kLMMainDevice = 0x08A4;
constexpr uint32_t kLMDeviceList = 0x08A8;
constexpr uint32_t kLMTheGDevice = 0x0CC8;

constexpr uint32_t makeFourCC(char a, char b, char c, char d) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8)  |
            static_cast<uint32_t>(static_cast<uint8_t>(d));
}

void expectRectEq(const MacRect& a, const MacRect& b) {
    EXPECT_EQ(a.top, b.top);
    EXPECT_EQ(a.left, b.left);
    EXPECT_EQ(a.bottom, b.bottom);
    EXPECT_EQ(a.right, b.right);
}

// Helper to append big-endian values into a byte buffer (for synthetic PICT / 'cicn' / 'pltt' / 'clut')
struct BigEndianWriter {
    std::vector<uint8_t> buf;

    void u8(uint8_t v) { buf.push_back(v); }
    void u16(uint16_t v) {
        buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        buf.push_back(static_cast<uint8_t>(v & 0xFF));
    }
    void i16(int16_t v) { u16(static_cast<uint16_t>(v)); }
    void u32(uint32_t v) {
        buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        buf.push_back(static_cast<uint8_t>(v & 0xFF));
    }
    void rect(const MacRect& r) {
        i16(r.top);
        i16(r.left);
        i16(r.bottom);
        i16(r.right);
    }
    void bytes(const uint8_t* p, size_t n) { buf.insert(buf.end(), p, p + n); }
    void padEven() {
        if (buf.size() & 1u) buf.push_back(0);
    }
};

// Build a valid Classic Mac non-rectangular hollow-frame Region handle in emulated RAM:
// Outer box [10..30) x [10..30) minus inner hole [16..24) x [16..24)
uint32_t createHollowSquareRegion(Memory& mem) {
    BigEndianWriter w;
    // Header: rgnSize (patched below), rgnBBox {10, 10, 30, 30}
    w.u16(0);
    w.rect({10, 10, 30, 30});
    // Row 10: toggle 10, 30
    w.i16(10); w.i16(10); w.i16(30); w.i16(0x7FFF);
    // Row 16: toggle 16, 24 (opens hole)
    w.i16(16); w.i16(16); w.i16(24); w.i16(0x7FFF);
    // Row 24: toggle 16, 24 (closes hole)
    w.i16(24); w.i16(16); w.i16(24); w.i16(0x7FFF);
    // Row 30: toggle 10, 30 (closes outer)
    w.i16(30); w.i16(10); w.i16(30); w.i16(0x7FFF);
    // End of region
    w.i16(0x7FFF);

    uint16_t sz = static_cast<uint16_t>(w.buf.size());
    w.buf[0] = static_cast<uint8_t>(sz >> 8);
    w.buf[1] = static_cast<uint8_t>(sz & 0xFF);

    uint32_t h = mem.newHandle(sz, true);
    uint32_t ptr = mem.derefHandle(h);
    for (size_t i = 0; i < w.buf.size(); ++i) {
        mem.write8(ptr + static_cast<uint32_t>(i), w.buf[i]);
    }
    return h;
}

class ColorQDFixture : public ::testing::Test {
protected:
    Memory mem;
    QuickDraw qd{mem};
    ColorQD cqd{mem, qd};

    void SetUp() override {
        cqd.initMainDevice(640, 480, 8);
        qd.clearScreen(false);
    }
};

// =========================================================================
// 1. Standard Macintosh CLUTs & 4-4-4 Inverse Color Table
// =========================================================================

TEST_F(ColorQDFixture, StandardMacCLUTsAndInverseTable) {
    MacRGB16 clut8[256];
    int cnt = 0;
    ColorQD::fillStandardMacCLUT(8, clut8, cnt);
    EXPECT_EQ(cnt, 256);
    EXPECT_EQ(clut8[0].r, 0xFFFFu);
    EXPECT_EQ(clut8[0].g, 0xFFFFu);
    EXPECT_EQ(clut8[0].b, 0xFFFFu);
    EXPECT_EQ(clut8[255].r, 0x0000u);
    EXPECT_EQ(clut8[255].g, 0x0000u);
    EXPECT_EQ(clut8[255].b, 0x0000u);
    // Pure red in 6x6x6 cube = (5,0,0) -> index 0*36 + 5*6 + 5 = 35
    EXPECT_EQ(clut8[35].r, 0xFFFFu);
    EXPECT_EQ(clut8[35].g, 0x0000u);
    EXPECT_EQ(clut8[35].b, 0x0000u);
    // 10-step red ramp starts at 215, gray ramp at 245
    EXPECT_EQ(clut8[215].r, 0xEEEEu);
    EXPECT_EQ(clut8[245].r, 0xEEEEu);
    EXPECT_EQ(clut8[245].g, 0xEEEEu);
    EXPECT_EQ(clut8[245].b, 0xEEEEu);

    MacRGB16 clut4[256];
    int cnt4 = 0;
    ColorQD::fillStandardMacCLUT(4, clut4, cnt4);
    EXPECT_EQ(cnt4, 16);
    EXPECT_EQ(clut4[0].r, 0xFFFFu);
    EXPECT_EQ(clut4[15].r, 0x0000u);

    MacRGB16 gray8[256];
    int gcnt = 0;
    ColorQD::fillGrayscaleCLUT(8, gray8, gcnt);
    EXPECT_EQ(gcnt, 256);
    EXPECT_EQ(gray8[0].r, 0xFFFFu);
    EXPECT_EQ(gray8[255].r, 0x0000u);

    uint8_t inv444[4096];
    ColorQD::buildInvTable444(clut8, 256, inv444);
    EXPECT_EQ(ColorQD::lookupInvTable444(inv444, {0xFFFF, 0xFFFF, 0xFFFF}), 0u);
    EXPECT_EQ(ColorQD::lookupInvTable444(inv444, {0x0000, 0x0000, 0x0000}), 255u);
    EXPECT_EQ(ColorQD::lookupInvTable444(inv444, {0xFFFF, 0x0000, 0x0000}), 35u);
}

// =========================================================================
// 2. Main GDevice Exact Inside-Mac Offsets, Depth Switching & Color Manager
// =========================================================================

TEST_F(ColorQDFixture, MainGDeviceExactOffsetsAndDepthSwitching) {
    EXPECT_EQ(mem.screenWidth(), 640u);
    EXPECT_EQ(mem.screenHeight(), 480u);
    EXPECT_TRUE(mem.indexedColorMode());
    EXPECT_EQ(mem.activeScreenBase(), COLOR_VRAM_BASE);
    EXPECT_EQ(mem.activeScreenRowBytes(), 640);

    // Low-memory globals
    EXPECT_EQ(mem.read32(kLMMainDevice), cqd.mainGDevice());
    EXPECT_EQ(mem.read32(kLMDeviceList), cqd.mainGDevice());
    EXPECT_EQ(mem.read32(kLMTheGDevice), cqd.mainGDevice());
    EXPECT_EQ(mem.read32(lm::ScrnBase), COLOR_VRAM_BASE);

    // Exact Inside Mac GDevice offsets (62 bytes)
    uint32_t gd = mem.derefHandle(cqd.mainGDevice());
    ASSERT_NE(gd, 0u);
    EXPECT_EQ(mem.read16(gd + 20), 0xB801u); // gdFlags at +20
    EXPECT_EQ(mem.read32(gd + 22), cqd.mainPixMap()); // gdPMap at +22
    expectRectEq(mem.readRect(gd + 34), {0, 0, 480, 640}); // gdRect at +34
    EXPECT_EQ(mem.read32(gd + 42), 0x83u); // gdMode 8-bit at +42

    // Exact Inside Mac PixMap offsets (50 bytes)
    uint32_t pm = mem.derefHandle(cqd.mainPixMap());
    ASSERT_NE(pm, 0u);
    EXPECT_EQ(mem.read32(pm + 0), COLOR_VRAM_BASE);
    EXPECT_EQ(mem.read16(pm + 4), static_cast<uint16_t>(0x8000u | 640u));
    expectRectEq(mem.readRect(pm + 6), {0, 0, 480, 640});
    EXPECT_EQ(mem.read16(pm + 30), 0u);  // pixelType chunky at +30
    EXPECT_EQ(mem.read16(pm + 32), 8u);  // pixelSize at +32
    EXPECT_EQ(mem.read16(pm + 34), 1u);  // cmpCount at +34
    EXPECT_EQ(mem.read16(pm + 36), 8u);  // cmpSize at +36
    EXPECT_EQ(mem.read32(pm + 42), cqd.mainClut()); // pmTable at +42

    // Device attributes & depth switching
    EXPECT_TRUE(cqd.testDeviceAttribute(cqd.mainGDevice(), 0));   // gdDevType (color)
    EXPECT_TRUE(cqd.testDeviceAttribute(cqd.mainGDevice(), 11));  // mainScreen
    EXPECT_TRUE(cqd.testDeviceAttribute(cqd.mainGDevice(), 13));  // screenDevice
    EXPECT_TRUE(cqd.testDeviceAttribute(cqd.mainGDevice(), 15));  // screenActive

    EXPECT_EQ(cqd.hasDepth(cqd.mainGDevice(), 8, 1, 1), 0x83);
    EXPECT_EQ(cqd.hasDepth(cqd.mainGDevice(), 4, 1, 1), 0x82);
    EXPECT_EQ(cqd.hasDepth(cqd.mainGDevice(), 1, 1, 0), 0x80);
    EXPECT_EQ(cqd.hasDepth(cqd.mainGDevice(), 16, 1, 1), 0);

    // Switch 8-bit -> 1-bit -> 8-bit
    EXPECT_EQ(cqd.setDepth(cqd.mainGDevice(), 1, 1, 0), 0);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.read16(mem.derefHandle(cqd.mainPixMap()) + 32), 1u);

    EXPECT_EQ(cqd.setDepth(cqd.mainGDevice(), 8, 1, 1), 0);
    EXPECT_TRUE(mem.indexedColorMode());
    EXPECT_EQ(mem.read16(mem.derefHandle(cqd.mainPixMap()) + 32), 8u);

    // Color2Index / Index2Color / RealColor / InvertColor
    EXPECT_EQ(cqd.color2Index({0xFFFF, 0xFFFF, 0xFFFF}), 0u);
    EXPECT_EQ(cqd.color2Index({0x0000, 0x0000, 0x0000}), 255u);
    EXPECT_EQ(cqd.color2Index({0xFFFF, 0x0000, 0x0000}), 35u);
    MacRGB16 back = cqd.index2Color(35);
    EXPECT_EQ(back.r, 0xFFFFu);
    EXPECT_EQ(back.g, 0u);
    EXPECT_EQ(back.b, 0u);
    EXPECT_TRUE(cqd.realColor({0xFFFF, 0x0000, 0x0000}));

    MacRGB16 inv = {0x1234, 0x5678, 0x9ABC};
    cqd.invertColor(inv);
    EXPECT_EQ(inv.r, static_cast<uint16_t>(~0x1234u));
    EXPECT_EQ(inv.g, static_cast<uint16_t>(~0x5678u));
    EXPECT_EQ(inv.b, static_cast<uint16_t>(~0x9ABCu));

    // SetEntries / SaveEntries / RestoreEntries / RestoreDeviceClut
    uint32_t specPtr = mem.newPtr(16, true);
    mem.write16(specPtr + 0, 10);
    mem.write16(specPtr + 2, 0x1200);
    mem.write16(specPtr + 4, 0x3400);
    mem.write16(specPtr + 6, 0x5600);
    cqd.setEntries(10, 0, specPtr);
    MacRGB16 got10 = cqd.index2Color(10);
    EXPECT_EQ(got10.r, 0x1200u);
    EXPECT_EQ(got10.g, 0x3400u);
    EXPECT_EQ(got10.b, 0x5600u);
    EXPECT_EQ(mem.clutRGBA()[10], detail::packRGBA(0x12, 0x34, 0x56));

    // Custom 'clut' resource via ResourceLoader
    cqd.setResourceLoader([](uint32_t type, int16_t id, std::vector<uint8_t>& out) -> bool {
        if (type != makeFourCC('c', 'l', 'u', 't') || id != 500) return false;
        BigEndianWriter w;
        w.u32(0);      // ctSeed
        w.u16(0);      // ctFlags
        w.u16(1);      // ctSize (2 entries)
        w.u16(0); w.u16(0xAAAA); w.u16(0xBBBB); w.u16(0xCCCC);
        w.u16(1); w.u16(0x1111); w.u16(0x2222); w.u16(0x3333);
        out = std::move(w.buf);
        return true;
    });
    uint32_t ctH = cqd.getCTable(500);
    ASSERT_NE(ctH, 0u);
    MacRGB16 loaded[256];
    int loadedCnt = 0;
    ASSERT_TRUE(cqd.readColorTable(ctH, loaded, loadedCnt));
    EXPECT_EQ(loadedCnt, 2);
    EXPECT_EQ(loaded[0].r, 0xAAAAu);
    EXPECT_EQ(loaded[1].b, 0x3333u);
    cqd.disposeCTable(ctH);

    mem.disposePtr(specPtr);
    cqd.restoreDeviceClut(cqd.mainGDevice());
}

// =========================================================================
// 3. CGrafPort Offscreen Isolation, PixPat Safety & RGB Renderers
// =========================================================================

TEST_F(ColorQDFixture, CGrafPortOffscreenIsolationAndPixPatSafety) {
    uint32_t winPort = mem.newPtr(156, true);
    MacRect winBounds = {-80, -64, 400, 576};
    MacRect winLocal  = {0, 0, 320, 512};
    cqd.initCGrafPort(winPort, winBounds, winLocal);
    ASSERT_TRUE(cqd.isColorPort(winPort));

    // Per-port PixMapHandle must be cloned so mainPixMap bounds remain {0,0,480,640}
    EXPECT_NE(mem.read32(winPort + 2), cqd.mainPixMap());
    expectRectEq(mem.readRect(mem.derefHandle(cqd.mainPixMap()) + 6), {0, 0, 480, 640});
    expectRectEq(cqd.getPortBounds(winPort), winBounds);

    // Setting PenPat/BackPat on CGrafPort must NOT overwrite rgbFgColor or pnPixPat handle
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000});
    cqd.setPortPenPat(winPort, QuickDraw::PAT_GRAY);
    cqd.setPortBackPat(winPort, QuickDraw::PAT_LTGRAY);
    MacRGB16 fg = cqd.getRGBForeColor(winPort);
    EXPECT_EQ(fg.r, 0xFFFFu);
    EXPECT_EQ(fg.g, 0u);
    EXPECT_EQ(fg.b, 0u);
    EXPECT_NE(mem.read32(winPort + 58), 0u); // pnPixPat still valid handle
    EXPECT_NE(mem.read32(winPort + 32), 0u); // bkPixPat still valid handle

    // SaveFore/RestoreFore & SaveBack/RestoreBack
    uint32_t csPtr = mem.newPtr(8, true);
    cqd.saveFore(winPort, csPtr);
    cqd.setRGBForeColor(winPort, {0x0000, 0xFFFF, 0x0000});
    EXPECT_EQ(cqd.getRGBForeColor(winPort).g, 0xFFFFu);
    cqd.restoreFore(winPort, csPtr);
    EXPECT_EQ(cqd.getRGBForeColor(winPort).r, 0xFFFFu);
    EXPECT_EQ(cqd.getRGBForeColor(winPort).g, 0u);

    cqd.setRGBBackColor(winPort, {0x0000, 0x0000, 0xFFFF});
    cqd.saveBack(winPort, csPtr);
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF});
    cqd.restoreBack(winPort, csPtr);
    EXPECT_EQ(cqd.getRGBBackColor(winPort).b, 0xFFFFu);
    mem.disposePtr(csPtr);

    // Offscreen CGrafPort drawing must isolate screen VRAM
    uint32_t offPort = mem.newPtr(108, true);
    cqd.initCGrafPort(offPort, {0, 0, 64, 64}, {0, 0, 64, 64});
    uint32_t offBuf = mem.newPtr(64 * 64, true);
    uint32_t offPM = mem.derefHandle(mem.read32(offPort + 2));
    mem.write32(offPM + 0, offBuf);
    mem.write16(offPM + 4, static_cast<uint16_t>(0x8000u | 64u));
    mem.writeRect(offPM + 6, {0, 0, 64, 64});
    mem.write16(offPM + 32, 8);

    qd.clearScreen(false);
    mem.clearVramDirty();
    cqd.syncQuickDrawFromPort(offPort);
    cqd.setRGBForeColor(offPort, {0xFFFF, 0x0000, 0x0000});
    qd.paintRect({10, 10, 30, 30});
    EXPECT_EQ(mem.read8(offBuf + 15 * 64 + 15), 35u);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 15 * 640 + 15), 0u);
    EXPECT_FALSE(mem.vramDirty());

    // Direct setCPixelLocal / getCPixelLocal & renderIndexedToRGB/RGBA
    cqd.syncQuickDrawFromPort(winPort);
    qd.setCPixelLocal(5, 5, {255, 0, 0}, 35);
    RGBColor gotPx = qd.getCPixelLocal(5, 5);
    EXPECT_EQ(gotPx.r, 255u);
    EXPECT_EQ(gotPx.g, 0u);
    EXPECT_EQ(gotPx.b, 0u);

    std::vector<uint8_t> rgb(640 * 480 * 3);
    qd.renderIndexedToRGB(rgb.data());
    size_t idx = (static_cast<size_t>(80 + 5) * 640 + (64 + 5)) * 3;
    EXPECT_EQ(rgb[idx + 0], 255u);
    EXPECT_EQ(rgb[idx + 1], 0u);
    EXPECT_EQ(rgb[idx + 2], 0u);

    std::vector<uint32_t> rgba(640 * 480);
    qd.renderIndexedToRGBA(rgba.data());
    uint32_t px32 = rgba[static_cast<size_t>(80 + 5) * 640 + (64 + 5)];
    EXPECT_EQ(px32, detail::packRGBA(255, 0, 0));

    cqd.closeCGrafPort(offPort);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(offBuf);
    mem.disposePtr(offPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 4. Palette Manager Lifecycle, Activation & Animation
// =========================================================================

TEST_F(ColorQDFixture, PaletteManagerLifecycleAndAnimation) {
    cqd.initPalettes();

    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});

    uint32_t pal = cqd.newPalette(16, 0, 4 /*pmAnimated*/, 0);
    ASSERT_NE(pal, 0u);
    cqd.setEntryColor(pal, 5, {0xAA00, 0xBB00, 0xCC00});
    MacRGB16 e5 = cqd.getEntryColor(pal, 5);
    EXPECT_EQ(e5.r, 0xAA00u);
    EXPECT_EQ(e5.g, 0xBB00u);
    EXPECT_EQ(e5.b, 0xCC00u);

    cqd.setEntryUsage(pal, 5, 4 /*pmAnimated*/, 16);
    int16_t usage = 0, tol = 0;
    cqd.getEntryUsage(pal, 5, usage, tol);
    EXPECT_EQ(usage, 4);
    EXPECT_EQ(tol, 16);

    cqd.setPalette(winPort, pal, true);
    EXPECT_EQ(cqd.getPalette(winPort), pal);
    cqd.activatePalette(winPort);
    EXPECT_EQ(mem.clutRGBA()[5], detail::packRGBA(0xAA, 0xBB, 0xCC));

    // PmForeColor / PmBackColor
    cqd.pmForeColor(winPort, 5);
    EXPECT_EQ(qd.foreIndex(), 5u);
    cqd.pmBackColor(winPort, 0);
    EXPECT_EQ(qd.backIndex(), 0u);

    // AnimateEntry updates live hardware CLUT immediately
    cqd.animateEntry(winPort, 5, {0x2200, 0x4400, 0x8800});
    EXPECT_EQ(mem.clutRGBA()[5], detail::packRGBA(0x22, 0x44, 0x88));

    // Palette2CTab & CopyPalette round-trip
    uint32_t ct = cqd.createColorTableFromRGB(nullptr, 0);
    cqd.palette2CTab(pal, ct);
    MacRGB16 exported[256];
    int expCnt = 0;
    ASSERT_TRUE(cqd.readColorTable(ct, exported, expCnt));
    EXPECT_EQ(expCnt, 16);
    EXPECT_EQ(exported[5].r, 0x2200u);

    uint32_t pal2 = cqd.newPalette(16, 0, 2 /*pmTolerant*/, 0);
    cqd.copyPalette(pal, pal2, 5, 7, 1);
    EXPECT_EQ(cqd.getEntryColor(pal2, 7).r, 0x2200u);

    // GetNewPalette via ResourceLoader ('pltt')
    cqd.setResourceLoader([](uint32_t type, int16_t id, std::vector<uint8_t>& out) -> bool {
        if (type != makeFourCC('p', 'l', 't', 't') || id != 128) return false;
        BigEndianWriter w;
        w.u16(2); // pmEntries
        for (int i = 0; i < 7; ++i) w.u16(0); // 14-byte header remainder
        // Entry 0 (16 bytes)
        w.u16(0xFFFF); w.u16(0xFFFF); w.u16(0xFFFF); w.u16(2); w.u16(0); w.u16(0); w.u32(0);
        // Entry 1 (16 bytes)
        w.u16(0x0000); w.u16(0xEE00); w.u16(0x1100); w.u16(2); w.u16(0); w.u16(0); w.u32(0);
        out = std::move(w.buf);
        return true;
    });
    uint32_t resPal = cqd.getNewPalette(128);
    ASSERT_NE(resPal, 0u);
    EXPECT_EQ(cqd.getEntryColor(resPal, 1).g, 0xEE00u);

    cqd.disposePalette(resPal);
    cqd.disposePalette(pal2);
    cqd.disposeCTable(ct);
    cqd.disposePalette(pal);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 5. Multi-Depth CopyBits: Modes, CLUT Remap, Scaling, Clipping & Overlap
// =========================================================================

TEST_F(ColorQDFixture, CopyBitsMultiDepthModesScalingClippingAndOverlap) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);

    // 8bpp offscreen source (32x32) with red square [8..24) x [8..24) on white background (0)
    uint32_t offBuf = mem.newPtr(32 * 32, true);
    uint32_t offPM = mem.newPtr(50, true);
    mem.write32(offPM + 0, offBuf);
    mem.write16(offPM + 4, static_cast<uint16_t>(0x8000u | 32u));
    mem.writeRect(offPM + 6, {0, 0, 32, 32});
    mem.write16(offPM + 30, 0);
    mem.write16(offPM + 32, 8);
    mem.write16(offPM + 34, 1);
    mem.write16(offPM + 36, 8);
    mem.write32(offPM + 42, cqd.mainClut());

    for (int y = 8; y < 24; ++y) {
        for (int x = 8; x < 24; ++x) {
            mem.write8(offBuf + static_cast<uint32_t>(y * 32 + x), 35u); // red
        }
    }

    // 5a. srcCopy
    cqd.copyBits(winPort, offPM, winPort + 2, {0, 0, 32, 32}, {10, 10, 42, 42}, srcCopy);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 10 * 640 + 10), 0u);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 20), 35u);

    // 5b. transparent (mode 36) skips pixels matching destination port rgbBkColor (white = 0)
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF});
    mem.write8(COLOR_VRAM_BASE + 52 * 640 + 52, 99u);
    mem.write8(COLOR_VRAM_BASE + 60 * 640 + 60, 99u);
    cqd.copyBits(winPort, offPM, winPort + 2, {0, 0, 32, 32}, {50, 50, 82, 82}, transparent);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 52 * 640 + 52), 99u); // background preserved
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 60 * 640 + 60), 35u); // foreground copied

    // 5c. 2x scaling
    cqd.copyBits(winPort, offPM, winPort + 2, {0, 0, 32, 32}, {100, 100, 164, 164}, srcCopy);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 115 * 640 + 115), 0u);  // src (7,7) -> white
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 116 * 640 + 116), 35u); // src (8,8) -> red
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 147 * 640 + 147), 35u); // src (23,23) -> red
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 148 * 640 + 148), 0u);  // src (24,24) -> white

    // 5d. Non-rectangular maskRgn clipping (hollow square [10..30) minus [16..24))
    uint32_t holeRgn = createHollowSquareRegion(mem);
    qd.clearScreen(false);
    // Fill source completely with index 35
    for (int i = 0; i < 32 * 32; ++i) mem.write8(offBuf + static_cast<uint32_t>(i), 35u);
    cqd.copyBits(winPort, offPM, winPort + 2, {0, 0, 32, 32}, {0, 0, 32, 32}, srcCopy, holeRgn);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 5 * 640 + 5), 0u);   // outside region
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 12 * 640 + 12), 35u); // inside frame border
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 20), 0u);  // inside inner hole!
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 28 * 640 + 28), 35u); // bottom-right frame border
    mem.disposeHandle(holeRgn);

    // 5e. 1-bit -> 8-bit colorization using port rgbFgColor / rgbBkColor
    uint32_t bmBits = mem.newPtr(16, true); // 16x8 1-bit (rowBytes=2)
    for (int y = 0; y < 8; ++y) {
        mem.write8(bmBits + static_cast<uint32_t>(y * 2), 0xF0u); // left 4 bits set, right 4 clear
    }
    uint32_t bm = mem.newPtr(14, true);
    mem.write32(bm + 0, bmBits);
    mem.write16(bm + 4, 2);
    mem.writeRect(bm + 6, {0, 0, 8, 16});
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000}); // red = 35
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF}); // white = 0
    cqd.copyBits(winPort, bm, winPort + 2, {0, 0, 8, 8}, {200, 200, 208, 208}, srcCopy);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 202 * 640 + 201), 35u); // 1-bit -> fgColor
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 202 * 640 + 206), 0u);  // 0-bit -> bgColor

    // 5f. Self-overlapping CopyBits (shifting down-right inside screen VRAM)
    qd.clearScreen(false);
    for (int x = 0; x < 16; ++x) {
        mem.write8(COLOR_VRAM_BASE + 10 * 640 + 10 + x, static_cast<uint8_t>(20 + x));
    }
    cqd.copyBits(winPort, winPort + 2, winPort + 2, {10, 10, 20, 26}, {14, 14, 24, 30}, srcCopy);
    for (int x = 0; x < 16; ++x) {
        EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 14 * 640 + 14 + x), static_cast<uint8_t>(20 + x));
    }

    mem.disposePtr(bm);
    mem.disposePtr(bmBits);
    mem.disposePtr(offPM);
    mem.disposePtr(offBuf);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 6. CopyMask & PlotCIcon
// =========================================================================

TEST_F(ColorQDFixture, CopyMaskAndPlotCIcon) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);

    // Source 16x16 8bpp solid red (35)
    uint32_t srcBuf = mem.newPtr(16 * 16, true);
    for (int i = 0; i < 256; ++i) mem.write8(srcBuf + static_cast<uint32_t>(i), 35u);
    uint32_t srcPM = mem.newPtr(50, true);
    mem.write32(srcPM + 0, srcBuf);
    mem.write16(srcPM + 4, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(srcPM + 6, {0, 0, 16, 16});
    mem.write16(srcPM + 32, 8);
    mem.write32(srcPM + 42, cqd.mainClut());

    // 1-bit checkerboard mask (0xAA = 10101010)
    uint32_t maskBuf = mem.newPtr(2 * 16, true);
    for (int i = 0; i < 32; ++i) mem.write8(maskBuf + static_cast<uint32_t>(i), 0xAAu);
    uint32_t maskBM = mem.newPtr(14, true);
    mem.write32(maskBM + 0, maskBuf);
    mem.write16(maskBM + 4, 2);
    mem.writeRect(maskBM + 6, {0, 0, 16, 16});

    mem.write8(COLOR_VRAM_BASE + 25 * 640 + 24, 77u);
    mem.write8(COLOR_VRAM_BASE + 25 * 640 + 25, 77u);
    cqd.copyMask(winPort, srcPM, maskBM, winPort + 2, {0, 0, 16, 16}, {0, 0, 16, 16}, {20, 20, 36, 36});
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 25 * 640 + 24), 35u); // bit 0x80>>(4&7) = 1 -> copied
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 25 * 640 + 25), 77u); // bit 0x80>>(5&7) = 0 -> preserved

    // Synthetic 8x8 8-bit 'cicn' handle (82-byte header + mask + 1bit + clut + pixelData)
    BigEndianWriter w;
    // PixMap (50 bytes)
    w.u32(0);                       // baseAddr
    w.u16(0x8000u | 8u);            // rowBytes = 8, PixMap flag set
    w.rect({0, 0, 8, 8});           // bounds
    w.u16(0); w.u16(0); w.u32(0);   // pmVersion, packType, packSize
    w.u32(0x00480000); w.u32(0x00480000); // hRes, vRes
    w.u16(0); w.u16(8); w.u16(1); w.u16(8); // pixelType, pixelSize=8, cmpCount=1, cmpSize=8
    w.u32(0); w.u32(0); w.u32(0);   // planeBytes, pmTable, pmReserved
    // iconMask BitMap (14 bytes): rowBytes = 2, bounds = 8x8
    w.u32(0); w.u16(2); w.rect({0, 0, 8, 8});
    // iconBMap BitMap (14 bytes): rowBytes = 2, bounds = 8x8
    w.u32(0); w.u16(2); w.rect({0, 0, 8, 8});
    // iconData handle placeholder (4 bytes)
    w.u32(0);
    ASSERT_EQ(w.buf.size(), 82u);
    // Mask bits (2 * 8 = 16 bytes): left half visible (0xF0), right half transparent (0x00)
    for (int y = 0; y < 8; ++y) { w.u8(0xF0); w.u8(0x00); }
    // 1-bit icon bits (16 bytes)
    for (int y = 0; y < 16; ++y) w.u8(0x00);
    // ColorTable (8 + 2*8 = 24 bytes): index 0 = white, index 1 = pure red
    w.u32(0); w.u16(0); w.u16(1);
    w.u16(0); w.u16(0xFFFF); w.u16(0xFFFF); w.u16(0xFFFF);
    w.u16(1); w.u16(0xFFFF); w.u16(0x0000); w.u16(0x0000);
    // Pixel data (8 * 8 = 64 bytes): all index 1 (red)
    for (int i = 0; i < 64; ++i) w.u8(1);

    uint32_t cicnH = mem.newHandle(static_cast<uint32_t>(w.buf.size()), true);
    uint32_t cicnPtr = mem.derefHandle(cicnH);
    for (size_t i = 0; i < w.buf.size(); ++i) mem.write8(cicnPtr + static_cast<uint32_t>(i), w.buf[i]);

    mem.write8(COLOR_VRAM_BASE + 102 * 640 + 101, 88u);
    mem.write8(COLOR_VRAM_BASE + 102 * 640 + 106, 88u);
    cqd.plotCIcon(winPort, {100, 100, 108, 108}, cicnH);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 102 * 640 + 101), 35u); // masked in -> red
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 102 * 640 + 106), 88u); // masked out -> untouched

    mem.disposeHandle(cicnH);
    mem.disposePtr(maskBM);
    mem.disposePtr(maskBuf);
    mem.disposePtr(srcPM);
    mem.disposePtr(srcBuf);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 7. PICT v1 Decoder (Vector Shapes + BitsRect + Scaling)
// =========================================================================

TEST_F(ColorQDFixture, PictV1VectorAndBitsRect) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});

    BigEndianWriter p;
    p.u16(0);                    // picSize (v1)
    p.rect({0, 0, 40, 40});      // picFrame
    p.u8(0x11); p.u8(0x01);      // PICT v1 version op
    p.u8(0x01); p.u16(10); p.rect({0, 0, 40, 40}); // ClipRgn
    // PaintRect {4, 4, 16, 16} with black (default foreColor)
    p.u8(0x31); p.rect({4, 4, 16, 16});
    // BitsRect (0x90): 8x8 1-bit bitmap at {20, 20, 28, 28}
    p.u8(0x90);
    p.u16(2);                    // rowBytes = 2 (< 8 so uncompressed!)
    p.rect({0, 0, 8, 8});        // bounds
    p.rect({0, 0, 8, 8});        // srcRect
    p.rect({20, 20, 28, 28});    // dstRect
    p.u16(srcCopy);              // mode
    for (int y = 0; y < 8; ++y) { p.u8(0xFF); p.u8(0x00); }
    p.u8(0xFF);                  // EndOfPicture

    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                              p.buf.data(), p.buf.size(), {10, 10, 50, 50}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + (10 + 8) * 640 + (10 + 8)), 255u);   // PaintRect
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + (10 + 24) * 640 + (10 + 24)), 255u); // BitsRect
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + (10 + 2) * 640 + (10 + 2)), 0u);     // Untouched white

    // Also test via PicHandle in RAM with 2x scaling
    uint32_t picH = mem.newHandle(static_cast<uint32_t>(p.buf.size()), true);
    uint32_t ptr = mem.derefHandle(picH);
    for (size_t i = 0; i < p.buf.size(); ++i) mem.write8(ptr + static_cast<uint32_t>(i), p.buf[i]);
    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {0, 0, 80, 80}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 16 * 640 + 16), 255u); // Scaled PaintRect [8..32)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 48 * 640 + 48), 255u); // Scaled BitsRect [40..56)

    mem.disposeHandle(picH);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 8. PICT v2 PackBitsRect + DinoPark PICT #201 Quirks Regression
// =========================================================================

TEST_F(ColorQDFixture, PictV2PackBitsRectAndDinoParkPICT201Quirks) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});

    // Build a PICT v2 containing BOTH real 1993 DinoPark PICT #201 quirks:
    //  1) Duplicate 16-byte prefix inside 0x0C00 HeaderOp (40 bytes instead of 24 bytes)
    //  2) Sparse 3-entry ColorTable (value = 0, 1, 255) with ctFlags = 0x8000 set!
    BigEndianWriter p;
    p.u16(0);
    p.rect({0, 0, 8, 16});
    p.u16(0x0011); p.u16(0x02FF); // PICT v2 version op
    p.u16(0x0C00);                // HeaderOp
    const uint8_t dup16[16] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0xD1, 0x00, 0x00
    };
    p.bytes(dup16, 16); // Duplicated prefix
    p.bytes(dup16, 16); // Actual header start
    // Remaining 8 bytes of 24-byte HeaderOp
    p.u32(0x00340000); p.u32(0x00000000);

    // 0x0098 PackBitsRect (16x8 8bpp)
    p.u16(0x0098);
    p.u16(0x8000u | 16u);         // rowBytes = 16, PixMap flag
    p.rect({0, 0, 8, 16});        // bounds
    p.u16(0); p.u16(0); p.u32(0); // pmVersion, packType, packSize
    p.u32(0x00480000); p.u32(0x00480000); // hRes, vRes
    p.u16(0); p.u16(8); p.u16(1); p.u16(8); // chunky, 8bpp
    p.u32(0); p.u32(0); p.u32(0);
    // Sparse ColorTable with ctFlags=0x8000: value 0 = white, value 1 = green, value 255 = black
    p.u32(0); p.u16(0x8000); p.u16(2); // ctSize = 2 (3 entries)
    p.u16(0);   p.u16(0xFFFF); p.u16(0xFFFF); p.u16(0xFFFF);
    p.u16(1);   p.u16(0x0000); p.u16(0xFFFF); p.u16(0x0000);
    p.u16(255); p.u16(0x0000); p.u16(0x0000); p.u16(0x0000);
    // srcRect, dstRect, mode
    p.rect({0, 0, 8, 16});
    p.rect({0, 0, 8, 16});
    p.u16(srcCopy);
    // 8 scanlines of PackBits-compressed 16-byte rows:
    // Left 8 pixels = index 1 (green), right 8 pixels = index 255 (black)
    // PackBits encoding: [0xF9 (-7 -> repeat 8x), 0x01, 0xF9 (-7 -> repeat 8x), 0xFF] = 4 bytes
    for (int y = 0; y < 8; ++y) {
        p.u8(4); // byteCount (rowBytes < 250 => 1-byte count)
        p.u8(0xF9); p.u8(0x01);
        p.u8(0xF9); p.u8(0xFF);
    }
    p.padEven();
    p.u16(0x00FF); // EndOfPicture

    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                              p.buf.data(), p.buf.size(), {0, 0, 8, 16}));

    uint8_t greenIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0xFFFF, 0x0000}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 3 * 640 + 3), greenIdx); // left half = pure green
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 3 * 640 + 12), 255u);    // right half = pure black!

    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 9. PICT v2 DirectBitsRect (16-bit RGB555)
// =========================================================================

TEST_F(ColorQDFixture, PictV2DirectBitsRect16Bit) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});

    BigEndianWriter p;
    p.u16(0);
    p.rect({0, 0, 4, 4});
    p.u16(0x0011); p.u16(0x02FF);
    p.u16(0x0C00);
    for (int i = 0; i < 6; ++i) p.u32(0); // 24-byte header

    // 0x009A DirectBitsRect (4x4 16bpp, rowBytes = 8, packType = 0 uncompressed)
    p.u16(0x009A);
    p.u32(0x000000FF);            // dummy baseAddr
    p.u16(0x8000u | 8u);          // rowBytes = 8
    p.rect({0, 0, 4, 4});         // bounds
    p.u16(0); p.u16(0); p.u32(0); // pmVersion, packType=0 (unpacked), packSize
    p.u32(0x00480000); p.u32(0x00480000);
    p.u16(16); p.u16(16); p.u16(3); p.u16(5); // RGBDirect, 16bpp, 3x5
    p.u32(0); p.u32(0); p.u32(0);
    p.rect({0, 0, 4, 4});         // srcRect
    p.rect({0, 0, 4, 4});         // dstRect
    p.u16(srcCopy);
    // 4x4 pure red pixels in RGB555: (31<<10) = 0x7C00
    for (int i = 0; i < 16; ++i) p.u16(0x7C00);
    p.padEven();
    p.u16(0x00FF);

    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                              p.buf.data(), p.buf.size(), {20, 20, 24, 24}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 22 * 640 + 22), 35u); // red

    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 10. QuickDraw Shapes: Inversion-Point Region, Polygon, Arc & WindowFrame
// =========================================================================

TEST_F(ColorQDFixture, RegionsPolygonsArcsAndWindowFrameProcIDs) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    cqd.setRGBForeColor(winPort, {0x0000, 0x0000, 0x0000});

    // 10a. Hollow square Region
    uint32_t holeRgn = createHollowSquareRegion(mem);
    qd.clearScreen(false);
    qd.paintRgn(holeRgn);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 12 * 640 + 12), 255u); // inside frame
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 20), 0u);   // inside hole
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 5 * 640 + 5), 0u);     // outside bbox
    mem.disposeHandle(holeRgn);

    // 10b. Polygon (filled right triangle (100,100)-(140,100)-(100,140))
    uint32_t polyH = mem.newHandle(10 + 4 * 4, true);
    uint32_t pp = mem.derefHandle(polyH);
    mem.write16(pp + 0, 26); // polySize
    mem.writeRect(pp + 2, {100, 100, 140, 140});
    mem.write16(pp + 10, 100); mem.write16(pp + 12, 100);
    mem.write16(pp + 14, 100); mem.write16(pp + 16, 140);
    mem.write16(pp + 18, 140); mem.write16(pp + 20, 100);
    mem.write16(pp + 22, 100); mem.write16(pp + 24, 100);
    qd.clearScreen(false);
    qd.paintPoly(polyH);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 108 * 640 + 108), 255u); // inside triangle
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 135 * 640 + 135), 0u);   // outside hypotenuse
    mem.disposeHandle(polyH);

    // 10c. Arc (top-right quadrant: startAngle=0, arcAngle=90 in {200,200,260,260})
    qd.clearScreen(false);
    qd.paintArc({200, 200, 260, 260}, 0, 90);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 220 * 640 + 240), 255u); // top-right quadrant
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 240 * 640 + 220), 0u);   // bottom-left untouched

    // 10d. drawWindowFrame with procID=4 (noGrowDocProc) and clearContent=false
    qd.clearScreen(false);
    mem.write8(COLOR_VRAM_BASE + 150 * 640 + 150, 35u); // existing game artwork inside content
    qd.drawWindowFrame({100, 100, 220, 300}, "DinoPark", true, true, false, false, false, 4, false);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 150 * 640 + 150), 35u); // content NOT wiped!

    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 11. Scrollbar Geometry, Hit-Test & Rounding Consistency (Regression)
// =========================================================================

TEST_F(ColorQDFixture, ScrollBarGeometryHitTestAndRounding) {
    MacRect bar = {20, 400, 320, 416}; // 16px wide, 300px tall
    auto gTop = QuickDraw::computeVScrollBar(bar, 0, 1000, 300);
    EXPECT_EQ(gTop.upBtn.top, 20);
    EXPECT_EQ(gTop.upBtn.bottom, 36);
    EXPECT_EQ(gTop.downBtn.top, 304);
    EXPECT_EQ(gTop.downBtn.bottom, 320);
    EXPECT_EQ(gTop.track.top, 36);
    EXPECT_EQ(gTop.track.bottom, 304);
    EXPECT_EQ(gTop.thumb.top, gTop.track.top);

    // Full-width hit box: clicking 1px left or right border must hit the thumb
    EXPECT_TRUE(gTop.thumb.contains(bar.left, gTop.thumb.top + 2));
    EXPECT_TRUE(gTop.thumb.contains(bar.right - 1, gTop.thumb.top + 2));
    EXPECT_FALSE(gTop.thumb.contains(bar.left - 1, gTop.thumb.top + 2));
    EXPECT_FALSE(gTop.thumb.contains(bar.right, gTop.thumb.top + 2));

    // Bottom of scroll range aligns flush with track bottom
    auto gBot = QuickDraw::computeVScrollBar(bar, 1000, 1000, 300);
    EXPECT_EQ(gBot.thumb.bottom, gBot.track.bottom);
    EXPECT_EQ(gBot.thumb.top, gBot.track.top + gBot.thumbRange);

    // Drag-to-draw rounding consistency across every pixel of thumbRange
    ASSERT_GT(gTop.thumbRange, 0);
    for (int dy = 0; dy <= gTop.thumbRange; ++dy) {
        int pos = static_cast<int>(
            (static_cast<int64_t>(dy) * gTop.maxScroll + gTop.thumbRange / 2) / gTop.thumbRange);
        auto gMid = QuickDraw::computeVScrollBar(bar, pos, 1000, 300);
        int renderedDy = gMid.thumb.top - gMid.track.top;
        EXPECT_LE(std::abs(renderedDy - dy), 1);
        EXPECT_GE(gMid.thumb.top, gMid.track.top);
        EXPECT_LE(gMid.thumb.bottom, gMid.track.bottom);
    }

    // Edge cases: non-scrollable, minimum track height (16px), and huge document (> 2^31 intermediate)
    auto gNone = QuickDraw::computeVScrollBar(bar, 0, 0, 300);
    EXPECT_TRUE(gNone.thumb.empty());

    auto gTiny = QuickDraw::computeVScrollBar({0, 0, 48, 16}, 50, 100, 20);
    EXPECT_FALSE(gTiny.thumb.empty());
    EXPECT_GE(gTiny.thumb.top, gTiny.track.top);
    EXPECT_LE(gTiny.thumb.bottom, gTiny.track.bottom);

    auto gHuge = QuickDraw::computeVScrollBar(bar, 50000000, 100000000, 500000);
    EXPECT_FALSE(gHuge.thumb.empty());
    EXPECT_GE(gHuge.thumb.top, gHuge.track.top);
    EXPECT_LE(gHuge.thumb.bottom, gHuge.track.bottom);

    // Smoke-test rendering both V and H scrollbars in 8-bit indexed and legacy Platinum modes
    qd.drawVScrollBar(bar, 500, 1000, 300, true);
    qd.drawHScrollBar({320, 20, 336, 400}, 500, 1000, 300, true);
    qd.setDisplayMode(512, 342, 1);
    qd.setColorMode(true);
    qd.drawVScrollBar({20, 480, 320, 496}, 500, 1000, 300, true);
    qd.drawHScrollBar({320, 20, 336, 480}, 500, 1000, 300, true);
}

// =========================================================================
// 12. Offscreen Custom-CLUT CopyMask Caching & Seed-0 Mutation Safety
// =========================================================================

TEST_F(ColorQDFixture, OffscreenCustomClutCopyMaskCachingAndSeedZeroMutation) {
    // Offscreen destination with a custom CLUT (seed != activeClutSeed_)
    MacRGB16 dstColors[4] = {
        {0xFFFF, 0xFFFF, 0xFFFF}, // 0: white
        {0xFFFF, 0x0000, 0x0000}, // 1: red
        {0x0000, 0xFFFF, 0x0000}, // 2: green
        {0x0000, 0x0000, 0xFFFF}, // 3: blue
    };
    uint32_t dstClutH = cqd.createColorTableFromRGB(dstColors, 4, 0);
    // Force seed == 0 to also verify byte-hash invalidation on in-place mutation
    mem.write32(mem.derefHandle(dstClutH) + 0, 0u);

    MacRGB16 srcColors[4] = {
        {0xFFFF, 0xFFFF, 0xFFFF}, // 0: white
        {0x0000, 0x0000, 0xFFFF}, // 1: blue  (maps to dst index 3!)
        {0xFFFF, 0x0000, 0x0000}, // 2: red   (maps to dst index 1!)
        {0x0000, 0xFFFF, 0x0000}, // 3: green (maps to dst index 2!)
    };
    uint32_t srcClutH = cqd.createColorTableFromRGB(srcColors, 4, 0);

    uint32_t offPort = mem.newPtr(108, true);
    cqd.initCGrafPort(offPort, {0, 0, 32, 32}, {0, 0, 32, 32});
    uint32_t dstBuf = mem.newPtr(32 * 32, true);
    uint32_t dstPM = mem.derefHandle(mem.read32(offPort + 2));
    mem.write32(dstPM + 0, dstBuf);
    mem.write16(dstPM + 4, static_cast<uint16_t>(0x8000u | 32u));
    mem.writeRect(dstPM + 6, {0, 0, 32, 32});
    mem.write16(dstPM + 32, 8);
    mem.write32(dstPM + 42, dstClutH);

    uint32_t srcBuf = mem.newPtr(32 * 32, true);
    for (int i = 0; i < 32 * 32; ++i) mem.write8(srcBuf + static_cast<uint32_t>(i), 1u); // src index 1 = blue
    uint32_t srcPM = mem.newPtr(50, true);
    mem.write32(srcPM + 0, srcBuf);
    mem.write16(srcPM + 4, static_cast<uint16_t>(0x8000u | 32u));
    mem.writeRect(srcPM + 6, {0, 0, 32, 32});
    mem.write16(srcPM + 32, 8);
    mem.write32(srcPM + 42, srcClutH);

    uint32_t maskBuf = mem.newPtr(4 * 32, true);
    for (int i = 0; i < 128; ++i) mem.write8(maskBuf + static_cast<uint32_t>(i), 0xFFu);
    uint32_t maskBM = mem.newPtr(14, true);
    mem.write32(maskBM + 0, maskBuf);
    mem.write16(maskBM + 4, 4);
    mem.writeRect(maskBM + 6, {0, 0, 32, 32});

    // Repeated CopyMask calls hit cache and map src blue (1) -> dst blue (3)
    for (int iter = 0; iter < 50; ++iter) {
        cqd.copyMask(offPort, srcPM, maskBM, offPort + 2, {0, 0, 32, 32}, {0, 0, 32, 32}, {0, 0, 32, 32});
    }
    EXPECT_EQ(mem.read8(dstBuf + 10 * 32 + 10), 3u);

    // Now mutate dstClutH (which has seed == 0!) swapping green(2) and blue(3)
    uint32_t dp = mem.derefHandle(dstClutH);
    mem.write16(dp + 8 + 2 * 8 + 2, 0x0000);
    mem.write16(dp + 8 + 2 * 8 + 4, 0x0000);
    mem.write16(dp + 8 + 2 * 8 + 6, 0xFFFF); // slot 2 is now blue!
    mem.write16(dp + 8 + 3 * 8 + 2, 0x0000);
    mem.write16(dp + 8 + 3 * 8 + 4, 0xFFFF);
    mem.write16(dp + 8 + 3 * 8 + 6, 0x0000); // slot 3 is now green!

    cqd.copyMask(offPort, srcPM, maskBM, offPort + 2, {0, 0, 32, 32}, {0, 0, 32, 32}, {0, 0, 32, 32});
    EXPECT_EQ(mem.read8(dstBuf + 10 * 32 + 10), 2u); // cache detected seed==0 hash change!

    cqd.closeCGrafPort(offPort);
    cqd.disposeCTable(srcClutH);
    cqd.disposeCTable(dstClutH);
    mem.disposePtr(maskBM);
    mem.disposePtr(maskBuf);
    mem.disposePtr(srcPM);
    mem.disposePtr(srcBuf);
    mem.disposePtr(dstBuf);
    mem.disposePtr(offPort);
}

// =========================================================================
// 13. 1bpp->8bpp & 1bpp->1bpp Fast CopyBits / CopyMask & Empty-Title Frame
// =========================================================================

TEST_F(ColorQDFixture, OneBitToEightBitAndOneBitToOneBitFastPaths) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000}); // red = 35
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF}); // white = 0

    // 40x8 1-bit source (rowBytes=6): bit pattern 0xA5 repeated (10100101)
    uint32_t srcBits = mem.newPtr(6 * 8, true);
    for (int i = 0; i < 6 * 8; ++i) mem.write8(srcBits + static_cast<uint32_t>(i), 0xA5u);
    uint32_t srcBM = mem.newPtr(14, true);
    mem.write32(srcBM + 0, srcBits);
    mem.write16(srcBM + 4, 6);
    mem.writeRect(srcBM + 6, {0, 0, 8, 48});

    // Test unaligned srcRect.left = 3, width = 29 (covers lead + middle bytes + tail!) across all 8 modes + transparent
    const int modes[] = {srcCopy, srcOr, srcXor, srcBic, notSrcCopy, notSrcOr, notSrcXor, notSrcBic, transparent};
    for (int m : modes) {
        // Pre-fill dst region with index 77
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 29; ++x) {
                mem.write8(COLOR_VRAM_BASE + (20 + y) * 640 + (20 + x), 77u);
            }
        }
        cqd.copyBits(winPort, srcBM, winPort + 2, {0, 3, 8, 32}, {20, 20, 28, 49}, static_cast<int16_t>(m));
        for (int rx = 0; rx < 29; ++rx) {
            int sx = 3 + rx;
            bool srcBit = ((0xA5u & (0x80u >> (sx & 7))) != 0);
            if (m >= 4 && m <= 7) srcBit = !srcBit;
            int op = (m == transparent) ? 1 : (m & 3);
            uint8_t expect = 77u;
            if (op == 0) expect = srcBit ? 35u : 0u;
            else if (op == 1 && srcBit) expect = 35u;
            else if (op == 2 && srcBit) expect = static_cast<uint8_t>(77u ^ 0xFFu);
            else if (op == 3 && srcBit) expect = 0u;
            EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 23 * 640 + 20 + rx), expect) << "mode=" << m << " rx=" << rx;
        }
    }

    // 1bpp -> 8bpp CopyMask (1-bit mask 0xF0 = left 4 bits on, right 4 bits off)
    uint32_t maskBits = mem.newPtr(6 * 8, true);
    for (int i = 0; i < 6 * 8; ++i) mem.write8(maskBits + static_cast<uint32_t>(i), 0xF0u);
    uint32_t maskBM = mem.newPtr(14, true);
    mem.write32(maskBM + 0, maskBits);
    mem.write16(maskBM + 4, 6);
    mem.writeRect(maskBM + 6, {0, 0, 8, 48});
    for (int x = 0; x < 16; ++x) mem.write8(COLOR_VRAM_BASE + 40 * 640 + 10 + x, 88u);
    cqd.copyMask(winPort, srcBM, maskBM, winPort + 2, {0, 0, 8, 16}, {0, 0, 8, 16}, {40, 10, 48, 26}, srcCopy);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 40 * 640 + 10), 35u); // bit 0=1, mask=1 -> fg
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 40 * 640 + 11), 0u);  // bit 1=0, mask=1 -> bg
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 40 * 640 + 14), 88u); // mask=0 -> preserved!

    // 1bpp -> 1bpp offscreen RAM CopyBits (aligned + shifted bitDelta + self-overlap)
    uint32_t dst1Bits = mem.newPtr(6 * 8, true);
    uint32_t dst1BM = mem.newPtr(14, true);
    mem.write32(dst1BM + 0, dst1Bits);
    mem.write16(dst1BM + 4, 6);
    mem.writeRect(dst1BM + 6, {0, 0, 8, 48});
    // Shifted blit: src x=[3..28) -> dst x=[5..30) (bitDelta = -2)
    cqd.copyBits(0, srcBM, dst1BM, {0, 3, 8, 28}, {0, 5, 8, 30}, srcCopy);
    for (int rx = 0; rx < 25; ++rx) {
        int sx = 3 + rx;
        int dx = 5 + rx;
        bool sBit = ((0xA5u & (0x80u >> (sx & 7))) != 0);
        bool dBit = ((mem.read8(dst1Bits + 2 * 6 + static_cast<uint32_t>(dx >> 3)) & (0x80u >> (dx & 7))) != 0);
        EXPECT_EQ(dBit, sBit) << "1->1 shifted rx=" << rx;
    }

    // Empty-title drawWindowFrame in 8-bit indexed mode: unbroken pure-black pinstripes (no center white notch)
    qd.clearScreen(false);
    qd.drawWindowFrame({60, 60, 200, 300}, "", true, false, false, false, false, 4, false);
    // Title bar top = 60 - 19 = 41, first pinstripe sy = 45; center x = 180 must be pure black (255)!
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 45 * 640 + 180), 255u);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 46 * 640 + 180), 0u);

    mem.disposePtr(dst1BM);
    mem.disposePtr(dst1Bits);
    mem.disposePtr(maskBM);
    mem.disposePtr(maskBits);
    mem.disposePtr(srcBM);
    mem.disposePtr(srcBits);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

} // namespace
} // namespace mac
