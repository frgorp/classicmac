#include "memory.h"
#include "fonts.h"
#include "quickdraw.h"
#include "color_qd.h"
#include "pict_decoder.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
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

// =========================================================================
// 13. Complex Mac Regions: OpenRgn/CloseRgn & Scanline-Inversion Algebra
// =========================================================================

TEST_F(ColorQDFixture, ComplexRegionsOpenCloseAndBooleanAlgebra) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    // 13a. OpenRgn / CloseRgn with nested FrameRect -> hollow square (must NOT draw to VRAM while recording!)
    uint32_t recRgn = mem.newHandle(10, true);
    cqd.openRgn();
    qd.frameRect({10, 10, 30, 30});
    qd.frameRect({16, 16, 24, 24});
    cqd.closeRgn(recRgn);

    // Nothing should have been painted onto screen VRAM during OpenRgn..CloseRgn
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 10 * 640 + 10), 0u);
    EXPECT_FALSE(cqd.emptyRgn(recRgn));
    EXPECT_GT(mem.read16(mem.derefHandle(recRgn)), 10u); // Non-rectangular complex region

    // Compare against hand-crafted canonical hollow square region
    uint32_t handHollow = createHollowSquareRegion(mem);
    EXPECT_TRUE(cqd.equalRgn(recRgn, handHollow));

    // PtInRgn & RectInRgn discriminate hollow interior from rim!
    EXPECT_TRUE(cqd.ptInRgn({12, 12}, recRgn));  // rim
    EXPECT_FALSE(cqd.ptInRgn({20, 20}, recRgn)); // inner hole
    EXPECT_FALSE(cqd.ptInRgn({5, 5}, recRgn));   // outside
    EXPECT_FALSE(cqd.rectInRgn({17, 17, 23, 23}, recRgn)); // entirely inside hole!
    EXPECT_TRUE(cqd.rectInRgn({14, 14, 20, 20}, recRgn));  // overlaps rim

    // 13b. Boolean Algebra: UnionRgn, SectRgn, DiffRgn, XorRgn
    uint32_t rOuter = mem.newHandle(10, true);
    uint32_t rInner = mem.newHandle(10, true);
    uint32_t rDst   = mem.newHandle(10, true);
    cqd.setRectRgn(rOuter, 10, 10, 30, 30);
    cqd.setRectRgn(rInner, 16, 16, 24, 24);

    // DiffRgn(outer, inner) == hollow square
    cqd.diffRgn(rOuter, rInner, rDst);
    EXPECT_TRUE(cqd.equalRgn(rDst, handHollow));

    // UnionRgn(hollow, inner) simplifies back to a 10-byte rect equal to rOuter!
    cqd.unionRgn(rDst, rInner, rDst); // In-place dst == srcA safety!
    EXPECT_TRUE(cqd.equalRgn(rDst, rOuter));
    EXPECT_EQ(mem.read16(mem.derefHandle(rDst)), 10u);

    // XorRgn(outer, inner) == hollow square
    cqd.xorRgn(rOuter, rInner, rDst);
    EXPECT_TRUE(cqd.equalRgn(rDst, handHollow));

    // SectRgn(hollow, shifted rect [20..40)x[20..40)) -> only bottom-right L-corner!
    uint32_t rShift = mem.newHandle(10, true);
    cqd.setRectRgn(rShift, 20, 20, 40, 40);
    cqd.sectRgn(handHollow, rShift, rDst);
    EXPECT_FALSE(cqd.ptInRgn({22, 22}, rDst)); // in hole
    EXPECT_TRUE(cqd.ptInRgn({26, 26}, rDst));  // in bottom-right rim
    EXPECT_FALSE(cqd.ptInRgn({12, 12}, rDst)); // outside rShift

    // 13c. OffsetRgn & InsetRgn (positive shrink & negative expand on complex hollow region!)
    cqd.copyRgn(handHollow, rDst);
    cqd.offsetRgn(rDst, 100, 50);
    EXPECT_FALSE(cqd.ptInRgn({12, 12}, rDst));
    EXPECT_TRUE(cqd.ptInRgn({62, 112}, rDst));
    EXPECT_FALSE(cqd.ptInRgn({70, 120}, rDst));

    cqd.copyRgn(handHollow, rDst);
    cqd.insetRgn(rDst, 2, 2); // Outer [10..30)->[12..28), inner hole [16..24)->[14..26) (2px rim!)
    EXPECT_FALSE(cqd.ptInRgn({11, 15}, rDst)); // eroded outer edge
    EXPECT_TRUE(cqd.ptInRgn({13, 15}, rDst));  // inside remaining 2px rim
    EXPECT_FALSE(cqd.ptInRgn({15, 15}, rDst)); // expanded inner hole!

    cqd.copyRgn(handHollow, rDst);
    cqd.insetRgn(rDst, -2, -2); // Outer [8..32), inner hole shrinks to [18..22)!
    EXPECT_TRUE(cqd.ptInRgn({9, 15}, rDst));
    EXPECT_TRUE(cqd.ptInRgn({17, 17}, rDst));
    EXPECT_FALSE(cqd.ptInRgn({20, 20}, rDst));

    // 13d. OpenRgn with FrameOval AND LineTo triangle!
    uint32_t ovalRgn = mem.newHandle(10, true);
    cqd.openRgn();
    qd.frameOval({100, 100, 140, 140});
    cqd.closeRgn(ovalRgn);
    EXPECT_TRUE(cqd.ptInRgn({120, 120}, ovalRgn));  // center inside oval
    EXPECT_FALSE(cqd.ptInRgn({101, 101}, ovalRgn)); // top-left corner outside oval!

    uint32_t triRgn = mem.newHandle(10, true);
    cqd.openRgn();
    qd.moveTo(200, 100);
    qd.lineTo(240, 140);
    qd.lineTo(160, 140);
    qd.lineTo(200, 100);
    cqd.closeRgn(triRgn);
    EXPECT_TRUE(cqd.ptInRgn({130, 200}, triRgn));  // inside triangle
    EXPECT_FALSE(cqd.ptInRgn({105, 165}, triRgn)); // upper-left outside triangle!

    mem.disposeHandle(triRgn);
    mem.disposeHandle(ovalRgn);
    mem.disposeHandle(rShift);
    mem.disposeHandle(rDst);
    mem.disposeHandle(rInner);
    mem.disposeHandle(rOuter);
    mem.disposeHandle(handHollow);
    mem.disposeHandle(recRgn);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 14. ScrollRect with Exact L-Shaped Complex UpdateRgn
// =========================================================================

TEST_F(ColorQDFixture, ScrollRectComputesExactLShapedUpdateRgn) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    // Paint a red marker at (30, 30) inside [0..100)x[0..100)
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000});
    qd.paintRect({28, 28, 34, 34});
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 30 * 640 + 30), 35u);

    uint32_t updRgn = mem.newHandle(10, true);
    cqd.scrollRect(winPort, {0, 0, 100, 100}, 16, 20, updRgn);

    // Marker moved to (46, 50) and old spot (30, 30) erased to white (0)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 50 * 640 + 46), 35u);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 30 * 640 + 30), 0u);

    // updateRgn must be the exact L-shaped exposed region: top [0..20)x[0..100) U left [20..100)x[0..16)
    EXPECT_GT(mem.read16(mem.derefHandle(updRgn)), 10u);
    EXPECT_TRUE(cqd.ptInRgn({10, 50}, updRgn));  // top exposed strip
    EXPECT_TRUE(cqd.ptInRgn({50, 8}, updRgn));   // left exposed strip
    EXPECT_FALSE(cqd.ptInRgn({50, 50}, updRgn)); // shifted content interior NOT in updateRgn!

    // 1D scroll (0, -15) -> simplifies cleanly to a 10-byte bottom strip {85, 0, 100, 100}
    cqd.scrollRect(winPort, {0, 0, 100, 100}, 0, -15, updRgn);
    EXPECT_EQ(mem.read16(mem.derefHandle(updRgn)), 10u);
    expectRectEq(mem.readRect(mem.derefHandle(updRgn) + 2), {85, 0, 100, 100});

    mem.disposeHandle(updRgn);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 15. CopyDeepMask Multi-Depth Per-Channel Blending
// =========================================================================

TEST_F(ColorQDFixture, CopyDeepMaskMultiDepthPerChannelBlend) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);

    // Fill destination with pure blue (0, 0, 0xFFFF)
    uint8_t blueIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0x0000, 0xFFFF}));
    cqd.setRGBForeColor(winPort, {0x0000, 0x0000, 0xFFFF});
    qd.paintRect({0, 0, 16, 16});

    // Source 16x16 8bpp pure red (35)
    uint32_t srcBuf = mem.newPtr(16 * 16, true);
    for (int i = 0; i < 256; ++i) mem.write8(srcBuf + static_cast<uint32_t>(i), 35u);
    uint32_t srcPM = mem.newPtr(50, true);
    mem.write32(srcPM + 0, srcBuf);
    mem.write16(srcPM + 4, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(srcPM + 6, {0, 0, 16, 16});
    mem.write16(srcPM + 32, 8);
    mem.write32(srcPM + 42, cqd.mainClut());

    // 8-bit grayscale deep mask (pmTable == 0 -> standard 8-bit grayscale 0=white..255=black):
    //   x in [0..5):   0   (white -> 0% src, stays pure blue)
    //   x in [5..11):  128 (50% gray -> ~50/50 purple blend of red & blue!)
    //   x in [11..16): 255 (black -> 100% src, pure red)
    uint32_t maskBuf = mem.newPtr(16 * 16, true);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t mv = (x < 5) ? 0u : ((x < 11) ? 128u : 255u);
            mem.write8(maskBuf + static_cast<uint32_t>(y * 16 + x), mv);
        }
    }
    uint32_t maskPM = mem.newPtr(50, true);
    mem.write32(maskPM + 0, maskBuf);
    mem.write16(maskPM + 4, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(maskPM + 6, {0, 0, 16, 16});
    mem.write16(maskPM + 32, 8);
    mem.write32(maskPM + 42, 0u);

    cqd.copyMask(winPort, srcPM, maskPM, winPort + 2, {0, 0, 16, 16}, {0, 0, 16, 16}, {0, 0, 16, 16}, srcCopy, 0);

    // White mask region -> untouched blue
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 8 * 640 + 2), blueIdx);
    // Black mask region -> pure red (35)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 8 * 640 + 13), 35u);
    // Mid-gray mask region -> blended purple (both R and B ~mid-range, G near 0!)
    MacRGB16 mid = cqd.index2Color(mem.read8(COLOR_VRAM_BASE + 8 * 640 + 8));
    EXPECT_GT(mid.r, 0x4000u);
    EXPECT_LT(mid.r, 0xD000u);
    EXPECT_LT(mid.g, 0x2000u);
    EXPECT_GT(mid.b, 0x4000u);
    EXPECT_LT(mid.b, 0xD000u);

    mem.disposePtr(maskPM);
    mem.disposePtr(maskBuf);
    mem.disposePtr(srcPM);
    mem.disposePtr(srcBuf);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 16. SeedCFill & CalcCMask (MacPaint 2.0 Paint Bucket & Lasso) + 1-Bit
// =========================================================================

TEST_F(ColorQDFixture, SeedCFillAndCalcCMaskBucketAndLasso) {
    // Build a 32x32 8-bit source PixMap:
    // White (0) background, closed red (35) ring on [6..26)x[6..26) border (2px thick),
    // white interior [8..24)x[8..24) with a small green island at [14..18)x[14..18).
    uint32_t srcBuf = mem.newPtr(32 * 32, true);
    uint8_t greenIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0xFFFF, 0x0000}));
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            uint8_t v = 0u;
            bool inOuter = (x >= 6 && x < 26 && y >= 6 && y < 26);
            bool inInner = (x >= 8 && x < 24 && y >= 8 && y < 24);
            if (inOuter && !inInner) v = 35u; // closed red ring
            if (x >= 14 && x < 18 && y >= 14 && y < 18) v = greenIdx; // green island inside ring
            mem.write8(srcBuf + static_cast<uint32_t>(y * 32 + x), v);
        }
    }
    uint32_t srcPM = mem.newPtr(50, true);
    mem.write32(srcPM + 0, srcBuf);
    mem.write16(srcPM + 4, static_cast<uint16_t>(0x8000u | 32u));
    mem.writeRect(srcPM + 6, {0, 0, 32, 32});
    mem.write16(srcPM + 32, 8);
    mem.write32(srcPM + 42, cqd.mainClut());

    // 32x32 1-bit destination mask BitMap (rowBytes = 4)
    uint32_t dstBuf = mem.newPtr(4 * 32, true);
    uint32_t dstBM  = mem.newPtr(14, true);
    mem.write32(dstBM + 0, dstBuf);
    mem.write16(dstBM + 4, 4);
    mem.writeRect(dstBM + 6, {0, 0, 32, 32});

    auto dstBit = [&](int x, int y) -> bool {
        uint8_t b = mem.read8(dstBuf + static_cast<uint32_t>(y * 4 + (x >> 3)));
        return (b & (0x80u >> (x & 7))) != 0u;
    };

    // 16a. SeedCFill (paint bucket) seeded at (10, 10) inside white ring chamber
    cqd.seedCFill(srcPM, dstBM, {0, 0, 32, 32}, {0, 0, 32, 32}, 10, 10);
    EXPECT_TRUE(dstBit(10, 10));  // seeded white chamber -> filled!
    EXPECT_TRUE(dstBit(22, 22));  // opposite corner of white chamber -> filled!
    EXPECT_FALSE(dstBit(15, 15)); // green island -> NOT filled!
    EXPECT_FALSE(dstBit(7, 7));   // red wall -> NOT filled!
    EXPECT_FALSE(dstBit(2, 2));   // exterior white -> NOT leaked!

    // 16b. CalcCMask (lasso with seedRGB = pure red wall) -> captures ring + ENTIRE interior (including green island!)
    MacRGB16 redWall{0xFFFF, 0x0000, 0x0000};
    cqd.calcCMask(srcPM, dstBM, {0, 0, 32, 32}, {0, 0, 32, 32}, &redWall);
    EXPECT_FALSE(dstBit(2, 2));  // exterior white leaked -> 0
    EXPECT_TRUE(dstBit(7, 7));   // red ring wall -> 1
    EXPECT_TRUE(dstBit(10, 10)); // enclosed white interior -> 1
    EXPECT_TRUE(dstBit(15, 15)); // enclosed green island -> 1!

    // 16c. 1-bit SeedFill & CalcMask
    uint32_t s1 = mem.newPtr(2 * 16, true);
    uint32_t d1 = mem.newPtr(2 * 16, true);
    // Draw a closed 1-bit box [3..13)x[3..13)
    for (int y = 3; y < 13; ++y) {
        for (int x = 3; x < 13; ++x) {
            if (x == 3 || x == 12 || y == 3 || y == 12) {
                uint32_t a = s1 + static_cast<uint32_t>(y * 2 + (x >> 3));
                mem.write8(a, static_cast<uint8_t>(mem.read8(a) | (0x80u >> (x & 7))));
            }
        }
    }
    auto d1Bit = [&](int x, int y) -> bool {
        return (mem.read8(d1 + static_cast<uint32_t>(y * 2 + (x >> 3))) & (0x80u >> (x & 7))) != 0u;
    };
    cqd.seedFill(s1, d1, 2, 2, 16, 1, 8, 8);
    EXPECT_TRUE(d1Bit(8, 8));
    EXPECT_FALSE(d1Bit(3, 3));
    EXPECT_FALSE(d1Bit(1, 1));

    cqd.calcMask(s1, d1, 2, 2, 16, 1);
    EXPECT_TRUE(d1Bit(8, 8));
    EXPECT_TRUE(d1Bit(3, 3));
    EXPECT_FALSE(d1Bit(1, 1));

    mem.disposePtr(d1);
    mem.disposePtr(s1);
    mem.disposePtr(dstBM);
    mem.disposePtr(dstBuf);
    mem.disposePtr(srcPM);
    mem.disposePtr(srcBuf);
}

// =========================================================================
// 17. Full PixPat Color Tiling & PICT v2 Extended Opcodes
//     (BkPixPat, PnPixPat, FillPixPat, DirectBitsRgn, ShortLineFrom)
// =========================================================================

TEST_F(ColorQDFixture, PixPatColorTilingAndPictV2ExtendedOpcodes) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    // 17a. Full patType == 1 2x2 red/blue checkerboard PixPatHandle in RAM
    uint8_t redIdx   = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0x0000, 0x0000}));
    uint8_t blueIdx  = static_cast<uint8_t>(cqd.color2Index({0x0000, 0x0000, 0xFFFF}));
    uint8_t greenIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0xFFFF, 0x0000}));

    uint32_t ppH = cqd.newPixPat();
    uint32_t pmH = cqd.newPixMap();
    uint32_t dataH = mem.newHandle(4, true); // 2x2 8bpp (rowBytes=2)
    {
        uint32_t dp = mem.derefHandle(dataH);
        mem.write8(dp + 0, redIdx);  mem.write8(dp + 1, blueIdx);
        mem.write8(dp + 2, blueIdx); mem.write8(dp + 3, redIdx);
        uint32_t pm = mem.derefHandle(pmH);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | 2u));
        mem.writeRect(pm + 6, {0, 0, 2, 2});
        mem.write16(pm + 32, 8);
        mem.write32(pm + 42, cqd.mainClut());
        uint32_t pp = mem.derefHandle(ppH);
        mem.write16(pp + 0, 1); // patType = 1 (full color PixPat)
        mem.write32(pp + 2, pmH);
        mem.write32(pp + 6, dataH);
    }

    cqd.fillCRect(winPort, {10, 10, 30, 30}, ppH);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 10 * 640 + 10), redIdx);  // (even, even) -> red
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 10 * 640 + 11), blueIdx); // (odd,  even) -> blue
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 11 * 640 + 10), blueIdx); // (even, odd)  -> blue
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 11 * 640 + 11), redIdx);  // (odd,  odd)  -> red

    cqd.fillCOval(winPort, {40, 40, 80, 80}, ppH);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 60 * 640 + 60), redIdx);  // center of oval
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 60 * 640 + 61), blueIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 41 * 640 + 41), 0u);      // corner outside oval untouched

    uint32_t holeRgn = createHollowSquareRegion(mem);
    cqd.offsetRgn(holeRgn, 100, 0); // [10..30) x [110..130) with hole [16..24) x [116..124)
    cqd.fillCRgn(winPort, holeRgn, ppH);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 12 * 640 + 112), redIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 120), 0u); // hole untouched!
    mem.disposeHandle(holeRgn);

    // 17b. PICT v2 with BkPixPat(0x0012), PnPixPat(0x0013), FillPixPat(0x0014),
    //      ShortLineFrom(0x0023), and DirectBitsRgn(0x009B) with hollow mask region!
    BigEndianWriter p;
    p.u16(0);
    p.rect({0, 0, 100, 100});
    p.u16(0x0011); p.u16(0x02FF); // PICT v2
    p.u16(0x0C00); for (int i = 0; i < 6; ++i) p.u32(0); // HeaderOp

    auto writeFull2x2PixPat = [&](uint16_t op, MacRGB16 c0, MacRGB16 c1) {
        p.u16(op);
        p.u16(1); // patType = 1
        for (int i = 0; i < 8; ++i) p.u8(0xAA); // pat1Data
        // 46-byte PixMap (no baseAddr): rowBytes=2 (<8 so uncompressed!), bounds={0,0,2,2}, 8bpp
        p.u16(0x8000u | 2u);
        p.rect({0, 0, 2, 2});
        p.u16(0); p.u16(0); p.u32(0);
        p.u32(0x00480000); p.u32(0x00480000);
        p.u16(0); p.u16(8); p.u16(1); p.u16(8);
        p.u32(0); p.u32(0); p.u32(0);
        // 2-entry ColorTable
        p.u32(0); p.u16(0); p.u16(1);
        p.u16(0); p.u16(c0.r); p.u16(c0.g); p.u16(c0.b);
        p.u16(1); p.u16(c1.r); p.u16(c1.g); p.u16(c1.b);
        // 2x2 pixel data (checkerboard)
        p.u8(0); p.u8(1);
        p.u8(1); p.u8(0);
    };

    // BkPixPat (0x0012): green/blue 2x2 tile -> EraseRect {0, 0, 20, 20}
    writeFull2x2PixPat(0x0012, {0x0000, 0xFFFF, 0x0000}, {0x0000, 0x0000, 0xFFFF});
    p.u16(0x0032); p.rect({0, 0, 20, 20}); // EraseRect uses BkPixPat!

    // PnPixPat (0x0013): red/green 2x2 tile -> PaintRect {0, 30, 20, 50}
    writeFull2x2PixPat(0x0013, {0xFFFF, 0x0000, 0x0000}, {0x0000, 0xFFFF, 0x0000});
    p.u16(0x0031); p.rect({0, 30, 20, 50}); // PaintRect uses PnPixPat!

    // FillPixPat (0x0014): patType == 2 solid blue RGB dither -> FillRect {0, 60, 20, 80}
    p.u16(0x0014);
    p.u16(2); // patType = 2
    for (int i = 0; i < 8; ++i) p.u8(0xFF);
    p.u16(0x0000); p.u16(0x0000); p.u16(0xFFFF); // RGB blue
    p.u16(0x0034); p.rect({0, 60, 20, 80}); // FillRect uses FillPixPat!

    // ShortLine (0x0022) + ShortLineFrom (0x0023) in solid black
    p.u16(0x0009); for (int i = 0; i < 8; ++i) p.u8(0xFF); // PnPat black (clears PnPixPat)
    p.u16(0x001A); p.u16(0); p.u16(0); p.u16(0);           // RGBFgCol black
    p.u16(0x0022); p.i16(30); p.i16(10); p.u8(10); p.u8(0); // (10,30)->(20,30)
    p.u16(0x0023); p.u8(0); p.u8(10);                       // ShortLineFrom: (20,30)->(20,40)

    // DirectBitsRgn (0x009B): 16x16 16-bit pure red at {50, 50, 66, 66} masked by hollow region!
    // Hollow region: outer [50..66)x[50..66) minus inner hole [54..62)x[54..62)
    p.u16(0x009B);
    p.u32(0x000000FF);            // dummy baseAddr
    p.u16(0x8000u | 32u);         // rowBytes = 32 (16 px * 2 bytes)
    p.rect({0, 0, 16, 16});       // bounds
    p.u16(0); p.u16(0); p.u32(0); // pmVersion, packType=0, packSize
    p.u32(0x00480000); p.u32(0x00480000);
    p.u16(16); p.u16(16); p.u16(3); p.u16(5);
    p.u32(0); p.u32(0); p.u32(0);
    p.rect({0, 0, 16, 16});       // srcRect
    p.rect({50, 50, 66, 66});     // dstRect
    p.u16(srcCopy);
    // Inline hollow maskRgn (44 bytes)
    {
        uint32_t mOuter = mem.newHandle(10, true);
        uint32_t mInner = mem.newHandle(10, true);
        uint32_t mHole  = mem.newHandle(10, true);
        cqd.setRectRgn(mOuter, 50, 50, 66, 66);
        cqd.setRectRgn(mInner, 54, 54, 62, 62);
        cqd.diffRgn(mOuter, mInner, mHole);
        uint32_t mp = mem.derefHandle(mHole);
        uint16_t msz = mem.read16(mp);
        std::vector<uint8_t> rgnBytes(msz);
        mem.readBytes(mp, rgnBytes.data(), msz);
        p.bytes(rgnBytes.data(), rgnBytes.size());
        mem.disposeHandle(mHole);
        mem.disposeHandle(mInner);
        mem.disposeHandle(mOuter);
    }
    // 16x16 pure red RGB555 pixels (0x7C00)
    for (int i = 0; i < 16 * 16; ++i) p.u16(0x7C00);
    p.padEven();
    p.u16(0x00FF);

    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                              p.buf.data(), p.buf.size(), {0, 0, 100, 100}));

    // Verify BkPixPat EraseRect
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 4), greenIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 5), blueIdx);
    // Verify PnPixPat PaintRect
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 34), redIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 35), greenIdx);
    // Verify FillPixPat FillRect
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 64), blueIdx);
    // Verify ShortLineFrom vertical stroke (20, 35)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 35 * 640 + 20), 255u);
    // Verify DirectBitsRgn hollow mask (rim = red, center hole = untouched white!)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 52 * 640 + 52), redIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 58 * 640 + 58), 0u);

    mem.disposeHandle(dataH);
    cqd.disposePixMap(pmH);
    cqd.disposePixPat(ppH);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 18. Authentic Styled QuickDraw Text Faces & Exact Metrics
// =========================================================================

TEST_F(ColorQDFixture, StyledQuickDrawTextFacesAndMetrics) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    cqd.setRGBForeColor(winPort, {0x0000, 0x0000, 0x0000});
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF});

    // 18a. Verify width ordering for Chicago & Geneva
    const std::string sample = "Macintosh 7.5.5";
    int wPlain    = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_PLAIN);
    int wBold     = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_BOLD);
    int wItalic   = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_ITALIC);
    int wOutline  = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_OUTLINE);
    int wShadow   = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_SHADOW);
    int wCondense = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_CONDENSE);
    int wExtend   = QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_EXTEND);

    EXPECT_GT(wPlain, 40);
    EXPECT_GT(wBold, wPlain);
    EXPECT_GE(wItalic, wPlain);
    EXPECT_GT(wOutline, wPlain);
    EXPECT_GE(wShadow, wOutline);
    EXPECT_LT(wCondense, wPlain);
    EXPECT_GT(wExtend, wPlain);

    // Instance stringWidth matches static styledStringWidth for active port face
    qd.state().txFont = FONT_CHICAGO;
    qd.state().txFace = STYLE_SHADOW | STYLE_BOLD;
    EXPECT_EQ(qd.stringWidth(sample), QuickDraw::styledStringWidth(FONT_CHICAGO, sample, STYLE_SHADOW | STYLE_BOLD));

    // Helper to count black foreground pixels (index 255) in a rectangle
    auto countFg = [&](int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u) ++n;
        return n;
    };

    // 18b. Plain vs Bold vs Italic vs Outline vs Shadow vs Underline pixel fidelity
    qd.clearScreen(false);
    qd.state().txFont = FONT_CHICAGO;
    qd.state().txMode = srcOr;

    qd.state().txFace = STYLE_PLAIN;
    qd.drawStringAt(20, 30, "H");
    int plainPx = countFg(15, 14, 45, 38);

    qd.state().txFace = STYLE_BOLD;
    qd.drawStringAt(60, 30, "H");
    int boldPx = countFg(55, 14, 85, 38);
    EXPECT_GT(boldPx, plainPx);

    // Italic: top rows slant rightward compared to plain (maxX of top half > maxX of bottom half)
    qd.state().txFace = STYLE_ITALIC;
    qd.drawStringAt(100, 30, "I");
    int topMaxX = -1, botMaxX = -1;
    for (int y = 18; y < 23; ++y)
        for (int x = 95; x < 125; ++x)
            if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u)
                topMaxX = std::max(topMaxX, x);
    for (int y = 26; y <= 30; ++y)
        for (int x = 95; x < 125; ++x)
            if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u)
                botMaxX = std::max(botMaxX, x);
    EXPECT_GT(topMaxX, botMaxX);

    // Outline: hollow interior of thick stem has white pixels inside, more perimeter pixels than plain!
    qd.state().txFace = STYLE_OUTLINE;
    qd.drawStringAt(140, 30, "M");
    int outlinePx = countFg(135, 14, 175, 38);
    EXPECT_GT(outlinePx, 10);

    // Shadow: adds bottom-right drop shadow pixels beyond Outline!
    qd.state().txFace = STYLE_SHADOW;
    qd.drawStringAt(190, 30, "M");
    int shadowPx = countFg(185, 14, 225, 38);
    EXPECT_GT(shadowPx, outlinePx);

    // Underline: paints a solid horizontal line below the baseline (y = 31)
    qd.state().txFace = STYLE_UNDERLINE;
    qd.drawStringAt(240, 30, "Mac");
    int ulPx = countFg(240, 31, 275, 32);
    EXPECT_GE(ulPx, 15);

    // Condense vs Extend horizontal span
    qd.state().txFace = STYLE_CONDENSE;
    qd.drawStringAt(20, 60, "ABCD");
    int condMaxX = 0;
    for (int y = 46; y <= 62; ++y)
        for (int x = 20; x < 120; ++x)
            if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u)
                condMaxX = std::max(condMaxX, x);

    qd.state().txFace = STYLE_EXTEND;
    qd.drawStringAt(20, 90, "ABCD");
    int extMaxX = 0;
    for (int y = 76; y <= 92; ++y)
        for (int x = 20; x < 120; ++x)
            if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u)
                extMaxX = std::max(extMaxX, x);
    EXPECT_GT(extMaxX, condMaxX + 4);

    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 19. QuickDraw Bottleneck QDProcs / CQDProcs & Standard Std* Procedures
// =========================================================================

TEST_F(ColorQDFixture, QuickDrawBottleneckQDProcsAndCQDProcs) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000}); // red (35)

    // 19a. SetStdProcs fills 13 slots (52 bytes); SetStdCProcs fills 14 slots (56 bytes)
    uint32_t qdProcs  = mem.newPtr(52, true);
    uint32_t cqdProcs = mem.newPtr(56, true);
    cqd.setStdProcs(qdProcs);
    cqd.setStdCProcs(cqdProcs);
    const auto& tbl = cqd.stdProcTable();
    for (int i = 0; i < 13; ++i) {
        EXPECT_EQ(mem.read32(qdProcs + static_cast<uint32_t>(i * 4)), tbl[static_cast<size_t>(i)]);
    }
    for (int i = 0; i < 14; ++i) {
        EXPECT_EQ(mem.read32(cqdProcs + static_cast<uint32_t>(i * 4)), tbl[static_cast<size_t>(i)]);
    }

    // Install CQDProcs onto port (offset +104 = grafProcs) and override rectProc (slot 2)
    mem.write32(winPort + 104u, cqdProcs);
    EXPECT_EQ(cqd.customPortProc(winPort, ColorQD::QDProcSlot::Rect), 0u); // Still standard!

    const uint32_t kCustomRectProc = 0x00512340u;
    mem.write32(cqdProcs + 8u, kCustomRectProc);
    EXPECT_EQ(cqd.customPortProc(winPort, ColorQD::QDProcSlot::Rect), kCustomRectProc);
    EXPECT_EQ(cqd.customPortProc(winPort, ColorQD::QDProcSlot::Oval), 0u);

    // Register BottleneckCallback and verify dispatchBottleneck intercepts custom Rect proc
    int intercepted = 0;
    uint32_t seenProc = 0, seenVerb = 0, seenRectPtr = 0;
    cqd.setBottleneckCallback([&](ColorQD::QDProcSlot slot, uint32_t procPtr,
                                  const uint32_t* args, int nargs, uint32_t& outRet) -> bool {
        EXPECT_EQ(slot, ColorQD::QDProcSlot::Rect);
        EXPECT_EQ(nargs, 2);
        ++intercepted;
        seenProc    = procPtr;
        seenVerb    = args[0];
        seenRectPtr = args[1];
        outRet      = 42u;
        return true;
    });

    uint32_t rectMem = mem.newPtr(8, true);
    mem.writeRect(rectMem, {10, 10, 40, 50});
    uint32_t args[2] = {ColorQD::kQDGrafPaint, rectMem};
    uint32_t ret = 0;
    EXPECT_TRUE(cqd.dispatchBottleneck(winPort, ColorQD::QDProcSlot::Rect, args, 2, ret));
    EXPECT_EQ(intercepted, 1);
    EXPECT_EQ(seenProc, kCustomRectProc);
    EXPECT_EQ(seenVerb, ColorQD::kQDGrafPaint);
    EXPECT_EQ(seenRectPtr, rectMem);
    EXPECT_EQ(ret, 42u);

    // Non-overridden slot (Oval) returns false so caller runs standard drawing
    EXPECT_FALSE(cqd.dispatchBottleneck(winPort, ColorQD::QDProcSlot::Oval, args, 2, ret));

    // 19b. Direct StdRect / StdOval / StdLine / StdText / StdTxMeas execution
    qd.clearScreen(false);
    cqd.stdRect(ColorQD::kQDGrafPaint, {20, 20, 40, 50});
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 30 * 640 + 30), 35u);

    cqd.stdOval(ColorQD::kQDGrafPaint, {60, 20, 90, 60});
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 75 * 640 + 40), 35u);

    qd.moveTo(100, 30);
    cqd.stdLine({30, 130});
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 30 * 640 + 115), 35u);

    uint32_t txtAddr = mem.newPtr(32, true);
    const char* msg = "StdText!";
    mem.writeBytes(txtAddr, msg, 8);
    uint32_t fiAddr = mem.newPtr(8, true);
    int16_t tw = cqd.stdTxMeas(8, txtAddr, fiAddr);
    EXPECT_EQ(tw, qd.stringWidth("StdText!"));
    EXPECT_GT(mem.read16(fiAddr + 0u), 0u); // ascent populated
    qd.moveTo(100, 60);
    cqd.stdText(8, txtAddr);
    EXPECT_GT(qd.state().penLoc.h, 100);

    mem.disposePtr(fiAddr);
    mem.disposePtr(txtAddr);
    mem.disposePtr(rectMem);
    mem.disposePtr(cqdProcs);
    mem.disposePtr(qdProcs);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 20. QuickDraw PICT v2 Recording (OpenPicture / OpenCPicture / ClosePicture)
// =========================================================================

TEST_F(ColorQDFixture, PictV2RecordingAndReplayRoundTrip) {
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    uint8_t redIdx    = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0x0000, 0x0000}));
    uint8_t blueIdx   = static_cast<uint8_t>(cqd.color2Index({0x0000, 0x0000, 0xFFFF}));
    uint8_t greenIdx  = static_cast<uint8_t>(cqd.color2Index({0x0000, 0xCC00, 0x0000}));
    uint8_t yellowIdx = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0xFFFF, 0x0000}));

    // Build an 8-bit 16x16 red/yellow checkerboard source PixMap for CopyBits recording
    uint32_t cbBuf = mem.newPtr(16 * 16, true);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            mem.write8(cbBuf + static_cast<uint32_t>(y * 16 + x), ((x ^ y) & 1) ? yellowIdx : redIdx);
    uint32_t cbPM = mem.newPtr(50, true);
    mem.write32(cbPM + 0u, cbBuf);
    mem.write16(cbPM + 4u, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(cbPM + 6u, {0, 0, 16, 16});
    mem.write16(cbPM + 32u, 8u);
    mem.write32(cbPM + 42u, cqd.mainClut());

    int16_t origPnVis = qd.state().pnVis;
    uint32_t picH = cqd.openPicture({0, 0, 160, 240});
    ASSERT_NE(picH, 0u);
    EXPECT_TRUE(cqd.isRecordingPicture());
    EXPECT_EQ(qd.state().pnVis, origPnVis - 1);

    // Record blue rect, red oval, green diagonal line, styled bold text, and 8-bit CopyBits!
    cqd.picRecordRGBForeColor({0x0000, 0x0000, 0xFFFF});
    cqd.picRecordRect(ColorQD::kQDGrafPaint, {10, 10, 50, 90});

    cqd.picRecordRGBForeColor({0xFFFF, 0x0000, 0x0000});
    cqd.picRecordOval(ColorQD::kQDGrafPaint, {10, 110, 60, 190});

    cqd.picRecordRGBForeColor({0x0000, 0xCC00, 0x0000});
    cqd.picRecordPenSize(2, 2);
    cqd.picRecordLine({80, 10}, {80, 200});

    cqd.picRecordRGBForeColor({0x0000, 0x0000, 0x0000});
    cqd.picRecordText(FONT_CHICAGO, 12, STYLE_BOLD, srcOr, {115, 16}, "PICT v2 Recorded");

    cqd.picRecordCopyBits(winPort, cbPM, {0, 0, 16, 16}, {120, 180, 136, 196}, srcCopy);
    const uint8_t cmt[4] = {'T', 'E', 'S', 'T'};
    cqd.picRecordComment(150, 4, cmt);

    cqd.closePicture();
    EXPECT_FALSE(cqd.isRecordingPicture());
    EXPECT_EQ(qd.state().pnVis, origPnVis);

    // Verify valid PICT v2 binary header + OpEndPic trailer
    uint32_t pSz = mem.getHandleSize(picH);
    ASSERT_GT(pSz, 100u);
    uint32_t pp = mem.derefHandle(picH);
    EXPECT_EQ(mem.read16(pp + 10u), 0x0011u);
    EXPECT_EQ(mem.read16(pp + 12u), 0x02FFu);
    EXPECT_EQ(mem.read16(pp + 14u), 0x0C00u);
    EXPECT_EQ(mem.read16(pp + pSz - 2u), 0x00FFu);

    // Replay translated to {40, 60, 200, 300}
    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {40, 60, 200, 300}));

    // Blue painted rect at local {50..90, 70..150}
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 70 * 640 + 100), blueIdx);
    // Red painted oval center at (210, 75)
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 75 * 640 + 210), redIdx);
    // Green horizontal line at y = 120, x = 140
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 120 * 640 + 140), greenIdx);
    // Recorded 8-bit CopyBits checkerboard at {160..176, 240..256}
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 160 * 640 + 240), redIdx);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 160 * 640 + 241), yellowIdx);
    // Recorded text painted black foreground pixels around y=145..156, x=76..180
    int textPx = 0;
    for (int y = 142; y <= 158; ++y)
        for (int x = 76; x < 180; ++x)
            if (mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)) == 255u) ++textPx;
    EXPECT_GT(textPx, 40);

    // Also verify 0.5x scaled replay at {240, 60, 320, 180}
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {240, 60, 320, 180}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 255 * 640 + 80), blueIdx);

    mem.disposeHandle(picH);
    mem.disposePtr(cbPM);
    mem.disposePtr(cbBuf);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 22. Arbitrary Dynamic Resolution up to 4K (3840x2160) + Zero HEAP2 Corruption
// =========================================================================

TEST_F(ColorQDFixture, Arbitrary4KDynamicResolutionsAndZeroHeap2Corruption) {
    // Plant sentinel pattern at HEAP2_BASE (0x420000..0x4200FF) to prove high resolutions
    // NEVER overflow in-RAM framebuffer into Pool 2!
    for (uint32_t off = 0; off < 256u; off += 4u) {
        mem.write32(HEAP2_BASE + off, 0xA55A0000u | off);
    }
    auto verifyHeap2Intact = [&]() {
        for (uint32_t off = 0; off < 256u; off += 4u) {
            ASSERT_EQ(mem.read32(HEAP2_BASE + off), 0xA55A0000u | off) << "HEAP2 corrupted at +" << off;
        }
    };

    struct ModeCase { int w; int h; bool expectExtMono; };
    const ModeCase cases[] = {
        {1280, 800,  false}, // 128,000 B < 180,224 B -> fits in RAM window
        {1440, 900,  false}, // 162,000 B < 180,224 B -> fits in RAM window
        {1920, 1080, true},  // 259,200 B > 180,224 B -> spills safely to extMonoFB_
        {2560, 1440, true},  // 460,800 B -> extMonoFB_
        {3840, 2160, true},  // 1,036,800 B (4K UHD!) -> extMonoFB_
    };

    for (const auto& mc : cases) {
        // Test 24-bit Color + 1-bit Mono dual framebuffer
        qd.setColorMode(true);
        qd.setDisplayMode(mc.w, mc.h, 1);
        EXPECT_EQ(mem.screenWidth(),  static_cast<uint32_t>(mc.w));
        EXPECT_EQ(mem.screenHeight(), static_cast<uint32_t>(mc.h));
        EXPECT_EQ(mem.isExtMonoFramebuffer(), mc.expectExtMono);

        qd.clearScreen(true);  // Full black fill across entire resolution!
        verifyHeap2Intact();
        qd.clearScreen(false); // Full white clear
        verifyHeap2Intact();

        // Paint a vibrant magenta rect right in the bottom-right corner
        qd.setForeColor({220, 40, 180});
        MacRect corner = {static_cast<int16_t>(mc.h - 20), static_cast<int16_t>(mc.w - 24),
                          static_cast<int16_t>(mc.h - 4),  static_cast<int16_t>(mc.w - 4)};
        qd.paintRect(corner);
        verifyHeap2Intact();

        // Verify both 1-bit framebuffer AND 24-bit colorFB_ recorded the bottom-right pixel!
        int px = mc.w - 10;
        int py = mc.h - 10;
        EXPECT_TRUE(qd.getPixelGlobal(px, py));
        const uint8_t* cfb = qd.colorFramebuffer();
        ASSERT_NE(cfb, nullptr);
        size_t ci = (static_cast<size_t>(py) * static_cast<size_t>(mc.w) + static_cast<size_t>(px)) * 3u;
        EXPECT_EQ(cfb[ci + 0], 220u);
        EXPECT_EQ(cfb[ci + 1], 40u);
        EXPECT_EQ(cfb[ci + 2], 180u);
    }

    // Also test 8-bit Indexed Color Mode at widescreen 1280x800, 1920x1080, and 2560x1440!
    const int idxCases[][2] = {{1280, 800}, {1920, 1080}, {2560, 1440}};
    for (const auto& ic : idxCases) {
        qd.setDisplayMode(ic[0], ic[1], 8);
        EXPECT_TRUE(mem.indexedColorMode());
        EXPECT_GE(mem.vramSize(), static_cast<size_t>(ic[0]) * static_cast<size_t>(ic[1]));
        qd.clearScreen(false);
        verifyHeap2Intact();
        uint32_t addr = COLOR_VRAM_BASE + static_cast<uint32_t>((ic[1] - 5) * mem.activeScreenRowBytes() + (ic[0] - 5));
        mem.write8(addr, 35u);
        EXPECT_EQ(mem.read8(addr), 35u);
        verifyHeap2Intact();
    }

    // Switching back to Classic 512x342 restores authentic SCREEN_BASE and disables extMonoFB_
    qd.setDisplayMode(512, 342, 1);
    EXPECT_EQ(mem.screenBase(), SCREEN_BASE);
    EXPECT_FALSE(mem.isExtMonoFramebuffer());
    verifyHeap2Intact();
}

// =========================================================================
// 22. 16-bit (RGB555) & 32-bit (xRGB8888) Direct Color QuickDraw CopyBits,
//     Ordered Dithering, Transfer Modes, Offscreen Drawing & PICT v2 DirectBits
// =========================================================================

TEST_F(ColorQDFixture, DirectColor16And32BitCopyBitsModesDitherAndPictV2) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    auto makeDirectPM = [&](int w, int h, int depth, uint32_t& outPixels) -> uint32_t {
        int bpp = depth / 8;
        int rb = w * bpp;
        outPixels = mem.newPtr(static_cast<uint32_t>(rb * h), true);
        uint32_t pm = mem.newPtr(50, true);
        mem.write32(pm + 0, outPixels);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
        mem.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        mem.write32(pm + 22, 0x00480000u);
        mem.write32(pm + 26, 0x00480000u);
        mem.write16(pm + 30, 16u); // RGBDirect
        mem.write16(pm + 32, static_cast<uint16_t>(depth));
        mem.write16(pm + 34, 3u);
        mem.write16(pm + 36, static_cast<uint16_t>(depth == 32 ? 8 : 5));
        mem.write32(pm + 42, 0u);
        return pm;
    };

    uint32_t px16A = 0, px16B = 0, px32A = 0, px32B = 0;
    uint32_t pm16A = makeDirectPM(16, 16, 16, px16A);
    uint32_t pm16B = makeDirectPM(16, 16, 16, px16B);
    uint32_t pm32A = makeDirectPM(16, 16, 32, px32A);
    uint32_t pm32B = makeDirectPM(16, 16, 32, px32B);

    // Fill 32-bit pm32A: left half = intermediate mid-gray (128,128,128), right half = pure red (255,0,0)
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint32_t v = (x < 8) ? 0x00808080u : 0x00FF0000u;
            mem.write32(px32A + static_cast<uint32_t>((y * 16 + x) * 4), v);
        }
    }

    // 1) 32->8 srcCopy (nearest) vs 32->8 (srcCopy | ditherCopy) Bayer 4x4 ordered dither!
    cqd.copyBits(winPort, pm32A, winPort + 2, {0, 0, 16, 16}, {10, 10, 26, 26}, srcCopy);
    cqd.copyBits(winPort, pm32A, winPort + 2, {0, 0, 16, 16}, {10, 40, 26, 56}, static_cast<int16_t>(srcCopy | ditherCopy));
    uint8_t redIdx = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0x0000, 0x0000}));
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 15 * 640 + 22), redIdx); // Pure red exact
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 15 * 640 + 52), redIdx); // Pure red stays noise-free under ditherCopy!
    // Mid-gray (128,128,128) under Bayer 4x4 dither should emit >= 2 distinct neighboring gray CLUT indices!
    std::set<uint8_t> ditherSet;
    for (int y = 10; y < 18; ++y) {
        for (int x = 40; x < 48; ++x) ditherSet.insert(mem.read8(COLOR_VRAM_BASE + y * 640 + x));
    }
    EXPECT_GE(ditherSet.size(), 2u);

    // 2) 32->32 srcCopy, 32->16, 16->16, 16->32, 8->16, 8->32!
    cqd.copyBits(winPort, pm32A, pm32B, {0, 0, 16, 16}, {0, 0, 16, 16}, srcCopy);
    EXPECT_EQ(mem.read32(px32B + (5 * 16 + 12) * 4), 0x00FF0000u);

    cqd.copyBits(winPort, pm32A, pm16A, {0, 0, 16, 16}, {0, 0, 16, 16}, srcCopy);
    EXPECT_EQ(mem.read16(px16A + (5 * 16 + 12) * 2), 0x7C00u); // RGB555 pure red

    cqd.copyBits(winPort, pm16A, pm16B, {0, 0, 16, 16}, {0, 0, 16, 16}, srcCopy);
    EXPECT_EQ(mem.read16(px16B + (5 * 16 + 12) * 2), 0x7C00u);

    cqd.copyBits(winPort, pm16B, pm32B, {0, 0, 16, 16}, {0, 0, 16, 16}, srcCopy);
    EXPECT_EQ(mem.read32(px32B + (5 * 16 + 12) * 4), 0x00FF0000u);

    // 8->32 and 8->16 from 8-bit screen red block (10..26, 20..26)
    cqd.copyBits(winPort, winPort + 2, pm32B, {10, 18, 26, 26}, {0, 0, 16, 8}, srcCopy);
    EXPECT_EQ(mem.read32(px32B + (2 * 16 + 2) * 4), 0x00FF0000u);
    cqd.copyBits(winPort, winPort + 2, pm16B, {10, 18, 26, 26}, {0, 0, 16, 8}, srcCopy);
    EXPECT_EQ(mem.read16(px16B + (2 * 16 + 2) * 2), 0x7C00u);

    // 3) Direct 32->32 blend (50/50 red + blue -> purple), addPin, subPin, transparent!
    for (int i = 0; i < 16 * 16; ++i) {
        mem.write32(px32A + static_cast<uint32_t>(i * 4), 0x00FF0000u); // pure red
        mem.write32(px32B + static_cast<uint32_t>(i * 4), 0x000000FFu); // pure blue
    }
    cqd.setOpColor(winPort, {0x8000, 0x8000, 0x8000});
    cqd.copyBits(winPort, pm32A, pm32B, {0, 0, 4, 4}, {0, 0, 4, 4}, blend);
    uint32_t blended = mem.read32(px32B + 0);
    EXPECT_NEAR((blended >> 16) & 0xFFu, 128u, 2u);
    EXPECT_EQ((blended >> 8) & 0xFFu, 0u);
    EXPECT_NEAR(blended & 0xFFu, 127u, 2u);

    // addPin: red (255,0,0) + blue (0,0,255) pinned to opColor (200,200,200) -> (200, 0, 200)
    cqd.setOpColor(winPort, {static_cast<uint16_t>(200 * 257), static_cast<uint16_t>(200 * 257), static_cast<uint16_t>(200 * 257)});
    cqd.copyBits(winPort, pm32A, pm32B, {0, 0, 4, 4}, {0, 4, 4, 8}, addPin);
    uint32_t added = mem.read32(px32B + 4 * 4);
    EXPECT_EQ((added >> 16) & 0xFFu, 200u);
    EXPECT_EQ((added >> 8) & 0xFFu, 0u);
    EXPECT_EQ(added & 0xFFu, 200u);

    // subPin: dst (0,0,255) - src (0,0,100) pinned at floor (0,0,180) -> (0,0,180)
    mem.write32(px32A + 0, 0x00000064u); // 100 blue
    mem.write32(px32B + 8 * 4, 0x000000FFu);
    cqd.setOpColor(winPort, {0, 0, static_cast<uint16_t>(180 * 257)});
    cqd.copyBits(winPort, pm32A, pm32B, {0, 0, 1, 1}, {0, 8, 1, 9}, subPin);
    EXPECT_EQ(mem.read32(px32B + 8 * 4) & 0xFFu, 180u);

    // transparent: skip white pixels (portBkColor = white), draw green pixel onto 8-bit screen
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF});
    mem.write16(px16A + 0, 0x7FFFu); // white -> skipped
    mem.write16(px16A + 2, 0x03E0u); // pure green -> drawn
    uint8_t greenIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0xFFFF, 0x0000}));
    mem.write8(COLOR_VRAM_BASE + 50 * 640 + 50, redIdx);
    mem.write8(COLOR_VRAM_BASE + 50 * 640 + 51, redIdx);
    cqd.copyBits(winPort, pm16A, winPort + 2, {0, 0, 1, 2}, {50, 50, 51, 52}, transparent);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 50 * 640 + 50), redIdx);   // preserved!
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 50 * 640 + 51), greenIdx); // drawn!

    // 4) QuickDraw direct PaintRect + InvertRect onto 32-bit offscreen CGrafPort!
    uint32_t off32Port = mem.newPtr(156, true);
    uint32_t off32PMH = cqd.newPixMap();
    mem.blockMove(pm32B, mem.derefHandle(off32PMH), 50);
    cqd.initCGrafPort(off32Port, {0, 0, 16, 16}, {0, 0, 16, 16}, off32PMH);
    cqd.syncQuickDrawFromPort(off32Port);
    cqd.setRGBForeColor(off32Port, {0x0000, 0xFFFF, 0x0000}); // green
    qd.paintRect({0, 0, 8, 8});
    EXPECT_EQ(mem.read32(px32B + (2 * 16 + 2) * 4), 0x0000FF00u);
    qd.invertRect({0, 0, 4, 4});
    EXPECT_EQ(mem.read32(px32B + (2 * 16 + 2) * 4), 0x00FF00FFu); // inverted green -> magenta!
    cqd.syncQuickDrawFromPort(winPort);

    // 5) PICT v2 DirectBitsRect (0x009A) 32-bit planar PackBits (packType=4) AND 16-bit word PackBits (packType=3)!
    {
        BigEndianWriter p;
        p.u16(0); p.rect({0, 0, 4, 4});
        p.u16(0x0011); p.u16(0x02FF);
        p.u16(0x0C00); for (int i = 0; i < 6; ++i) p.u32(0);
        // 32-bit DirectBitsRect (4x4, rowBytes=16, packType=4, 3 planes R/G/B of blue {0,0,255})
        p.u16(0x009A);
        p.u32(0x000000FFu);
        p.u16(0x8000u | 16u);
        p.rect({0, 0, 4, 4});
        p.u16(0); p.u16(4); p.u32(0); // packType = 4 (32-bit planar PackBits)
        p.u32(0x00480000); p.u32(0x00480000);
        p.u16(16); p.u16(32); p.u16(3); p.u16(8);
        p.u32(0); p.u32(0); p.u32(0);
        p.rect({0, 0, 4, 4}); p.rect({0, 0, 4, 4});
        p.u16(srcCopy);
        for (int y = 0; y < 4; ++y) {
            // Each packed row: 6 bytes = R run(4x0x00), G run(4x0x00), B run(4x0xFF)
            p.u8(6);
            p.u8(0xFD); p.u8(0x00); // 4x R=0
            p.u8(0xFD); p.u8(0x00); // 4x G=0
            p.u8(0xFD); p.u8(0xFF); // 4x B=255
        }
        p.padEven();
        p.u16(0x00FF);

        uint8_t blueIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0x0000, 0xFFFF}));
        ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                                  p.buf.data(), p.buf.size(), {80, 80, 84, 84}));
        EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 82 * 640 + 82), blueIdx);
    }
    {
        BigEndianWriter p;
        p.u16(0); p.rect({0, 0, 4, 4});
        p.u16(0x0011); p.u16(0x02FF);
        p.u16(0x0C00); for (int i = 0; i < 6; ++i) p.u32(0);
        // 16-bit DirectBitsRect (4x4, rowBytes=8, packType=3 word PackBits, RGB555 pure green 0x03E0)
        p.u16(0x009A);
        p.u32(0x000000FFu);
        p.u16(0x8000u | 8u);
        p.rect({0, 0, 4, 4});
        p.u16(0); p.u16(3); p.u32(0); // packType = 3 (16-bit word PackBits)
        p.u32(0x00480000); p.u32(0x00480000);
        p.u16(16); p.u16(16); p.u16(3); p.u16(5);
        p.u32(0); p.u32(0); p.u32(0);
        p.rect({0, 0, 4, 4}); p.rect({0, 0, 4, 4});
        p.u16(srcCopy);
        for (int y = 0; y < 4; ++y) {
            p.u8(3); // byteCount = 3: flag -3 (repeat 4 words) + 0x03, 0xE0
            p.u8(0xFD); p.u8(0x03); p.u8(0xE0);
        }
        p.padEven();
        p.u16(0x00FF);

        ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort,
                                                  p.buf.data(), p.buf.size(), {90, 90, 94, 94}));
        EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 92 * 640 + 92), greenIdx);
    }

    cqd.closeCGrafPort(off32Port);
    cqd.disposePixMap(off32PMH);
    mem.disposePtr(off32Port);
    mem.disposePtr(pm16A); mem.disposePtr(px16A);
    mem.disposePtr(pm16B); mem.disposePtr(px16B);
    mem.disposePtr(pm32A); mem.disposePtr(px32A);
    mem.disposePtr(pm32B); mem.disposePtr(px32B);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 23. 16/32-bit Direct Color CopyMask / CopyDeepMask (1/4/8-bit masks) &
//     Bilinear Filtered Direct-Color Scaling in CopyBits
// =========================================================================

TEST_F(ColorQDFixture, DirectColor16And32BitCopyMaskDeepMaskAndBilinearScaling) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    auto makePM = [&](int w, int h, int depth, uint32_t& outPix) -> uint32_t {
        int rb = (depth < 8) ? std::max(2, ((w * depth + 15) / 16) * 2) : (w * (depth / 8));
        outPix = mem.newPtr(static_cast<uint32_t>(rb * h), true);
        uint32_t pm = mem.newPtr(50, true);
        mem.write32(pm + 0, outPix);
        mem.write16(pm + 4, static_cast<uint16_t>((depth == 1 ? 0u : 0x8000u) | (rb & 0x3FFFu)));
        mem.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        if (depth > 1) {
            mem.write32(pm + 22, 0x00480000u);
            mem.write32(pm + 26, 0x00480000u);
            mem.write16(pm + 30, static_cast<uint16_t>(depth >= 16 ? 16 : 0));
            mem.write16(pm + 32, static_cast<uint16_t>(depth));
            mem.write16(pm + 34, static_cast<uint16_t>(depth >= 16 ? 3 : 1));
            mem.write16(pm + 36, static_cast<uint16_t>(depth == 32 ? 8 : (depth == 16 ? 5 : depth)));
            mem.write32(pm + 42, 0u);
        }
        return pm;
    };

    uint32_t pxSrc32 = 0, pxSrc16 = 0, pxDst32 = 0, pxMask1 = 0, pxMask4 = 0, pxMask8 = 0;
    uint32_t pmSrc32 = makePM(8, 8, 32, pxSrc32);
    uint32_t pmSrc16 = makePM(8, 8, 16, pxSrc16);
    uint32_t pmDst32 = makePM(8, 8, 32, pxDst32);
    uint32_t pmMask1 = makePM(8, 8, 1,  pxMask1);
    uint32_t pmMask4 = makePM(8, 8, 4,  pxMask4);
    uint32_t pmMask8 = makePM(8, 8, 8,  pxMask8);

    // Fill src32 = pure red (255,0,0), src16 = pure green (0,255,0), dst32 = pure blue (0,0,255)
    for (int i = 0; i < 64; ++i) {
        mem.write32(pxSrc32 + static_cast<uint32_t>(i * 4), 0x00FF0000u);
        mem.write16(pxSrc16 + static_cast<uint32_t>(i * 2), 0x03E0u);
        mem.write32(pxDst32 + static_cast<uint32_t>(i * 4), 0x000000FFu);
    }

    // 1. 32->32 CopyMask with 1-bit mask (left 4 cols = 1, right 4 cols = 0)
    for (int y = 0; y < 8; ++y) mem.write8(pxMask1 + static_cast<uint32_t>(y * 2), 0xF0u);
    cqd.copyMask(winPort, pmSrc32, pmMask1, pmDst32, {0, 0, 8, 8}, {0, 0, 8, 8}, {0, 0, 8, 8}, srcCopy);
    EXPECT_EQ(mem.read32(pxDst32 + (2 * 8 + 1) * 4), 0x00FF0000u); // masked in -> red
    EXPECT_EQ(mem.read32(pxDst32 + (2 * 8 + 6) * 4), 0x000000FFu); // masked out -> blue preserved!

    // 2. 16->32 CopyDeepMask with 4-bit grayscale mask (row 0: nibble 0=white/transparent, 8=50% blend, 15=black/opaque)
    for (int i = 0; i < 64; ++i) mem.write32(pxDst32 + static_cast<uint32_t>(i * 4), 0x000000FFu);
    mem.write8(pxMask4 + 0, 0x08u); // x=0 -> 0 (transparent), x=1 -> 8 (~53% src green + 47% dst blue)
    mem.write8(pxMask4 + 1, 0xF0u); // x=2 -> 15 (100% opaque green)
    cqd.copyDeepMask(winPort, pmSrc16, pmMask4, pmDst32, {0, 0, 1, 3}, {0, 0, 1, 3}, {0, 0, 1, 3}, srcCopy);
    EXPECT_EQ(mem.read32(pxDst32 + 0 * 4), 0x000000FFu); // transparent -> pure blue
    uint32_t mid4 = mem.read32(pxDst32 + 1 * 4);
    EXPECT_GT((mid4 >> 8) & 0xFFu, 100u);
    EXPECT_LT((mid4 >> 8) & 0xFFu, 165u);
    EXPECT_GT(mid4 & 0xFFu, 90u);
    EXPECT_LT(mid4 & 0xFFu, 155u);
    EXPECT_EQ(mem.read32(pxDst32 + 2 * 4), 0x0000FF00u); // opaque -> pure green!

    // 3. 32->32 CopyDeepMask with 8-bit grayscale mask (0=white/transparent, 128=~50% blend, 255=black/opaque)
    for (int i = 0; i < 64; ++i) mem.write32(pxDst32 + static_cast<uint32_t>(i * 4), 0x000000FFu);
    mem.write8(pxMask8 + 0, 0u);
    mem.write8(pxMask8 + 1, 128u);
    mem.write8(pxMask8 + 2, 255u);
    cqd.copyDeepMask(winPort, pmSrc32, pmMask8, pmDst32, {0, 0, 1, 3}, {0, 0, 1, 3}, {0, 0, 1, 3}, srcCopy);
    EXPECT_EQ(mem.read32(pxDst32 + 0 * 4), 0x000000FFu);
    uint32_t mid8 = mem.read32(pxDst32 + 1 * 4);
    EXPECT_NEAR((mid8 >> 16) & 0xFFu, 128u, 3u);
    EXPECT_NEAR(mid8 & 0xFFu, 127u, 3u);
    EXPECT_EQ(mem.read32(pxDst32 + 2 * 4), 0x00FF0000u);

    // 4. Bilinear Filtered Direct-Color Scaling (2x1 [red, blue] scaled 4x -> 8x1 with ditherCopy!)
    uint32_t pxTiny32 = 0;
    uint32_t pmTiny32 = makePM(2, 1, 32, pxTiny32);
    mem.write32(pxTiny32 + 0, 0x00FF0000u); // x=0: pure red
    mem.write32(pxTiny32 + 4, 0x000000FFu); // x=1: pure blue
    cqd.copyBits(winPort, pmTiny32, pmDst32, {0, 0, 1, 2}, {0, 0, 1, 8}, static_cast<int16_t>(srcCopy | ditherCopy));
    uint32_t edgeL = mem.read32(pxDst32 + 0 * 4);
    uint32_t midL  = mem.read32(pxDst32 + 3 * 4); // Smoothly interpolated purple-red!
    uint32_t midR  = mem.read32(pxDst32 + 4 * 4); // Smoothly interpolated purple-blue!
    uint32_t edgeR = mem.read32(pxDst32 + 7 * 4);
    EXPECT_EQ(edgeL, 0x00FF0000u);
    EXPECT_EQ(edgeR, 0x000000FFu);
    EXPECT_GT((midL >> 16) & 0xFFu, 130u);
    EXPECT_GT(midL & 0xFFu, 60u);
    EXPECT_GT(midR & 0xFFu, 130u);
    EXPECT_GT((midR >> 16) & 0xFFu, 60u);

    mem.disposePtr(pmTiny32); mem.disposePtr(pxTiny32);
    mem.disposePtr(pmSrc32);  mem.disposePtr(pxSrc32);
    mem.disposePtr(pmSrc16);  mem.disposePtr(pxSrc16);
    mem.disposePtr(pmDst32);  mem.disposePtr(pxDst32);
    mem.disposePtr(pmMask1);  mem.disposePtr(pxMask1);
    mem.disposePtr(pmMask4);  mem.disposePtr(pxMask4);
    mem.disposePtr(pmMask8);  mem.disposePtr(pxMask8);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// 24. Sprint 13: Exact Even-Odd Scanline Polygon Rasterizer (concave / star / self-intersecting)
//     across 1-bit QuickDraw, 8-bit ColorQD screen, 16/32-bit direct PixMaps + PICT v2 polygon opcodes
// =========================================================================

std::vector<MacPoint> makeStarPoints(int cx, int cy, int r, int n, int step) {
    std::vector<MacPoint> pts;
    for (int i = 0; i < n; ++i) {
        double a = -1.5707963267948966 + 6.283185307179586 * static_cast<double>((i * step) % n) / n;
        pts.push_back({static_cast<int16_t>(std::lround(cy + r * std::sin(a))),
                       static_cast<int16_t>(std::lround(cx + r * std::cos(a)))});
    }
    return pts;
}

uint32_t makePolyHandle(Memory& mem, const std::vector<MacPoint>& pts) {
    int16_t t = INT16_MAX, l = INT16_MAX, b = INT16_MIN, r = INT16_MIN;
    for (const auto& p : pts) {
        t = std::min(t, p.v); l = std::min(l, p.h); b = std::max(b, p.v); r = std::max(r, p.h);
    }
    uint16_t sz = static_cast<uint16_t>(10 + 4 * pts.size());
    uint32_t h = mem.newHandle(sz, true);
    uint32_t p = mem.derefHandle(h);
    mem.write16(p, sz);
    mem.writeRect(p + 2, {t, l, b, r});
    for (size_t i = 0; i < pts.size(); ++i) mem.writePoint(p + 10u + static_cast<uint32_t>(i * 4), pts[i]);
    return h;
}

// Reference even-odd point-in-polygon at pixel centers (half-open edges, crossings strictly right),
// evaluated with exact integer arithmetic so boundary ties are decided identically every time.
bool bruteForceInside(const std::vector<MacPoint>& pts, int px, int py) {
    bool inside = false;
    for (size_t i = 0; i < pts.size(); ++i) {
        MacPoint a = pts[i], b = pts[(i + 1) % pts.size()];
        if (a.v == b.v) continue;
        if (a.v > b.v) std::swap(a, b);
        if (py < a.v || py >= b.v) continue;
        // center (px+0.5) < crossing  <=>  (2px+1)*2dy < 2*(ax*2dy + (2py+1-2ay)*dx)
        int64_t dy = b.v - a.v, dx = b.h - a.h;
        int64_t lhs = (2 * int64_t(px) + 1) * 2 * dy;
        int64_t rhs = 2 * (int64_t(a.h) * 2 * dy + (2 * int64_t(py) + 1 - 2 * int64_t(a.v)) * dx);
        if (lhs < rhs) inside = !inside;
    }
    return inside;
}

TEST(PolygonRasterizerTest, EvenOddSpansMatchBruteForceForConcaveStarAndSelfIntersecting) {
    std::vector<std::vector<MacPoint>> polys = {
        {{10, 10}, {10, 20}, {20, 20}, {20, 10}},                                      // axis-aligned square
        {{5, 40}, {60, 10}, {60, 70}},                                                  // triangle
        {{0, 0}, {0, 30}, {30, 30}, {30, 20}, {10, 20}, {10, 10}, {30, 10}, {30, 0}},  // concave "C"
        {{10, 10}, {40, 40}, {10, 40}, {40, 10}},                                      // self-intersecting bow-tie
        makeStarPoints(50, 50, 40, 5, 2),                                              // pentagram (hollow center)
        makeStarPoints(60, 60, 50, 7, 3),                                              // {7/3} heptagram
        {{3, 7}, {41, 2}, {17, 33}, {58, 51}, {9, 47}, {44, 19}, {28, 60}, {1, 29}},   // random self-crossing
    };
    for (size_t pi = 0; pi < polys.size(); ++pi) {
        const auto& pts = polys[pi];
        std::set<std::pair<int, int>> covered;
        int lastY = INT_MIN, lastX1 = INT_MIN;
        QuickDraw::rasterizePolygonSpans(pts.data(), pts.size(), -1000, 1000, [&](int y, int x0, int x1) {
            EXPECT_LT(x0, x1);
            if (y == lastY) {
                EXPECT_LE(lastX1, x0) << "spans must be sorted & non-overlapping"; // half-open [x0,x1)
            }
            lastY = y; lastX1 = x1;
            for (int x = x0; x < x1; ++x) covered.insert({x, y});
        });
        size_t expectedCount = 0;
        for (int y = -5; y < 130; ++y) {
            for (int x = -5; x < 130; ++x) {
                bool in = bruteForceInside(pts, x, y);
                if (in) ++expectedCount;
                ASSERT_EQ(in, covered.count({x, y}) != 0u) << "poly " << pi << " pixel (" << x << "," << y << ")";
            }
        }
        EXPECT_EQ(covered.size(), expectedCount);
        EXPECT_GT(expectedCount, 0u);
    }
    // Axis-aligned square covers exactly its 10x10 interior (Mac rectangle semantics)
    std::set<std::pair<int, int>> sq;
    std::vector<MacPoint> square = {{10, 10}, {10, 20}, {20, 20}, {20, 10}};
    QuickDraw::rasterizePolygonSpans(square.data(), square.size(), -1000, 1000,
                                     [&](int y, int x0, int x1) { for (int x = x0; x < x1; ++x) sq.insert({x, y}); });
    EXPECT_EQ(sq.size(), 100u);
    EXPECT_TRUE(sq.count({10, 10}) && sq.count({19, 19}) && !sq.count({20, 19}) && !sq.count({19, 20}));
    // Pentagram: center is OUTSIDE under even-odd, star tips are inside
    auto star = makeStarPoints(50, 50, 40, 5, 2);
    EXPECT_FALSE(bruteForceInside(star, 50, 50));
    // yMin/yMax clipping emits only rows inside the band
    int minRow = INT_MAX, maxRow = INT_MIN;
    QuickDraw::rasterizePolygonSpans(star.data(), star.size(), 30, 40, [&](int y, int, int) {
        minRow = std::min(minRow, y); maxRow = std::max(maxRow, y);
    });
    EXPECT_EQ(minRow, 30);
    EXPECT_EQ(maxRow, 39);
}

TEST(PolygonRasterizerTest, OneBitQuickDrawPaintFillInvertErasePoly) {
    Memory mem;
    QuickDraw qd(mem);
    qd.clearScreen(false);
    qd.resetClip();
    auto star = makeStarPoints(100, 100, 60, 5, 2);
    uint32_t h = makePolyHandle(mem, star);
    qd.paintPoly(h);
    EXPECT_TRUE(qd.getPixelGlobal(100, 50));    // top tip region (inside)
    EXPECT_FALSE(qd.getPixelGlobal(100, 101));  // hollow even-odd center
    EXPECT_FALSE(qd.getPixelGlobal(20, 20));    // outside
    int black = 0;
    for (int y = 30; y < 170; ++y) for (int x = 30; x < 170; ++x) black += qd.getPixelGlobal(x, y) ? 1 : 0;
    // InvertPoly toggles exactly the covered pixels: star -> cleared, center -> still white
    qd.invertPoly(h);
    int afterInvert = 0;
    for (int y = 30; y < 170; ++y) for (int x = 30; x < 170; ++x) afterInvert += qd.getPixelGlobal(x, y) ? 1 : 0;
    EXPECT_GT(black, 2000);
    EXPECT_EQ(afterInvert, 0);
    // FillPoly with 50% gray pattern: alternating pixels inside a concave "C"
    std::vector<MacPoint> cShape = {{200, 200}, {200, 260}, {260, 260}, {260, 240}, {220, 240}, {220, 220}, {260, 220}, {260, 200}};
    uint32_t hc = makePolyHandle(mem, cShape);
    qd.fillPoly(hc, QuickDraw::PAT_GRAY);
    EXPECT_NE(qd.getPixelGlobal(205, 205), qd.getPixelGlobal(206, 205));
    EXPECT_FALSE(qd.getPixelGlobal(230, 245)); // the C's open mouth stays empty (concave)
    EXPECT_TRUE(qd.getPixelGlobal(250, 245) || qd.getPixelGlobal(251, 245)); // right leg is filled
    // ErasePoly restores white everywhere it covers
    qd.erasePoly(hc);
    int remaining = 0;
    for (int y = 195; y < 265; ++y) for (int x = 195; x < 265; ++x) remaining += qd.getPixelGlobal(x, y) ? 1 : 0;
    EXPECT_EQ(remaining, 0);
    mem.disposeHandle(h);
    mem.disposeHandle(hc);
}

TEST_F(ColorQDFixture, EvenOddPolygonsAcross8And16And32BitAndPictV2PolygonOpcodes) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);
    const uint8_t redIdx = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0x0000, 0x0000}));
    const uint8_t whiteIdx = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0xFFFF, 0xFFFF}));
    auto vram = [&](int x, int y) { return mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)); };

    // 1) 8-bit indexed screen: RGBForeColor red + PaintPoly pentagram -> hollow center
    auto star = makeStarPoints(100, 100, 60, 5, 2);
    uint32_t hStar = makePolyHandle(mem, star);
    cqd.setRGBForeColor(winPort, {0xFFFF, 0x0000, 0x0000});
    qd.paintPoly(hStar);
    EXPECT_EQ(vram(100, 50), redIdx);
    EXPECT_EQ(vram(100, 101), whiteIdx);
    EXPECT_EQ(vram(10, 10), whiteIdx);
    // {7/3} heptagram self-intersection: exact pixel agreement with the reference rule on screen
    auto hept = makeStarPoints(300, 120, 80, 7, 3);
    uint32_t hHept = makePolyHandle(mem, hept);
    cqd.setRGBForeColor(winPort, {0x0000, 0x0000, 0xFFFF});
    qd.paintPoly(hHept);
    const uint8_t blueIdx = static_cast<uint8_t>(cqd.color2Index({0x0000, 0x0000, 0xFFFF}));
    int mismatches = 0;
    for (int y = 30; y < 210; ++y)
        for (int x = 210; x < 390; ++x)
            mismatches += ((vram(x, y) == blueIdx) != bruteForceInside(hept, x, y)) ? 1 : 0;
    EXPECT_EQ(mismatches, 0);

    // 2) 16-bit and 32-bit direct PixMap offscreen ports
    auto makeDirectPort = [&](int depth, uint32_t& outPixels, uint32_t& outPMH) -> uint32_t {
        int w = 120, h = 120, bpp = depth / 8, rb = w * bpp;
        outPixels = mem.newPtr(static_cast<uint32_t>(rb * h), true);
        outPMH = cqd.newPixMap();
        uint32_t pm = mem.derefHandle(outPMH);
        mem.write32(pm + 0, outPixels);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
        mem.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        mem.write16(pm + 30, 16u);
        mem.write16(pm + 32, static_cast<uint16_t>(depth));
        mem.write16(pm + 34, 3u);
        mem.write16(pm + 36, static_cast<uint16_t>(depth == 32 ? 8 : 5));
        mem.write32(pm + 42, 0u);
        uint32_t port = mem.newPtr(156, true);
        cqd.initCGrafPort(port, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)},
                          {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)}, outPMH);
        return port;
    };
    auto star2 = makeStarPoints(60, 60, 50, 5, 2);
    uint32_t hStar2 = makePolyHandle(mem, star2);
    for (int depth : {16, 32}) {
        uint32_t px = 0, pmh = 0;
        uint32_t port = makeDirectPort(depth, px, pmh);
        cqd.syncQuickDrawFromPort(port);
        cqd.setRGBBackColor(port, {0xFFFF, 0xFFFF, 0xFFFF});
        qd.eraseRect({0, 0, 120, 120});
        cqd.setRGBForeColor(port, {0x0000, 0xFFFF, 0x0000});
        qd.paintPoly(hStar2);
        auto pix = [&](int x, int y) {
            return depth == 32 ? mem.read32(px + static_cast<uint32_t>((y * 120 + x) * 4)) & 0x00FFFFFFu
                               : static_cast<uint32_t>(mem.read16(px + static_cast<uint32_t>((y * 120 + x) * 2)));
        };
        const uint32_t green = depth == 32 ? 0x0000FF00u : 0x03E0u;
        const uint32_t white = depth == 32 ? 0x00FFFFFFu : 0x7FFFu;
        EXPECT_EQ(pix(60, 15), green) << depth;
        EXPECT_EQ(pix(60, 61), white) << depth;  // even-odd hollow center
        int bad = 0;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 120; ++x)
                bad += ((pix(x, y) == green) != bruteForceInside(star2, x, y)) ? 1 : 0;
        EXPECT_EQ(bad, 0) << depth;
        // InvertPoly twice restores the original PixMap bit-for-bit
        std::vector<uint8_t> before(static_cast<size_t>(120 * 120 * depth / 8));
        mem.readBytes(px, before.data(), static_cast<uint32_t>(before.size()));
        qd.invertPoly(hStar2);
        EXPECT_NE(pix(60, 15), green) << depth;
        qd.invertPoly(hStar2);
        std::vector<uint8_t> after(before.size());
        mem.readBytes(px, after.data(), static_cast<uint32_t>(after.size()));
        EXPECT_EQ(before, after) << depth;
        cqd.closeCGrafPort(port);
        cqd.disposePixMap(pmh);
        mem.disposePtr(port);
        mem.disposePtr(px);
    }
    cqd.syncQuickDrawFromPort(winPort);

    // 3) PICT v2 polygon opcodes: RGBFgCol + PaintPoly (0x0071), FillPat + FillPoly (0x0074),
    //    FrameSamePoly (0x0078), InvertSamePoly (0x007B) on a concave shape, EraseSamePoly (0x007A)
    auto writePoly = [](BigEndianWriter& w, const std::vector<MacPoint>& pts) {
        int16_t t = INT16_MAX, l = INT16_MAX, b = INT16_MIN, r = INT16_MIN;
        for (const auto& p : pts) { t = std::min(t, p.v); l = std::min(l, p.h); b = std::max(b, p.v); r = std::max(r, p.h); }
        w.u16(static_cast<uint16_t>(10 + 4 * pts.size()));
        w.rect({t, l, b, r});
        for (const auto& p : pts) { w.i16(p.v); w.i16(p.h); }
    };
    BigEndianWriter p;
    p.u16(0); p.rect({0, 0, 100, 200});
    p.u16(0x0011); p.u16(0x02FF);
    p.u16(0x0C00); for (int i = 0; i < 6; ++i) p.u32(0);
    p.u16(0x001A); p.u16(0xFFFF); p.u16(0x0000); p.u16(0x0000);      // RGBFgCol red
    p.u16(0x0071); writePoly(p, makeStarPoints(50, 50, 45, 5, 2));     // paintPoly pentagram
    p.u16(0x000A); for (int i = 0; i < 4; ++i) { p.u8(0xAA); p.u8(0x55); } // FillPat 50% checker
    std::vector<MacPoint> cPoly = {{10, 110}, {10, 190}, {90, 190}, {90, 170}, {30, 170}, {30, 130}, {90, 130}, {90, 110}};
    p.u16(0x0074); writePoly(p, cPoly);                                 // fillPoly concave "C"
    p.u16(0x0078);                                                      // frameSamePoly
    p.u16(0x00FF);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort, p.buf.data(), p.buf.size(), {300, 100, 400, 300}));
    EXPECT_EQ(vram(150, 310), redIdx);      // pentagram top tip
    EXPECT_EQ(vram(150, 351), whiteIdx);    // hollow center
    EXPECT_NE(vram(225, 330), vram(226, 330)); // checker fill inside the C
    EXPECT_EQ(vram(250, 350), whiteIdx);    // concave mouth untouched by fill
    EXPECT_EQ(vram(210, 310), redIdx);      // framed outline (pen = red fore color) on the C's top edge
    // Same-poly invert + erase replays on the last polygon (the C)
    BigEndianWriter q;
    q.u16(0); q.rect({0, 0, 100, 200});
    q.u16(0x0011); q.u16(0x02FF);
    q.u16(0x0C00); for (int i = 0; i < 6; ++i) q.u32(0);
    q.u16(0x0074); writePoly(q, cPoly);
    q.u16(0x007A);                                                      // eraseSamePoly -> white
    q.u16(0x00FF);
    ASSERT_TRUE(PictDecoder::drawPictureBytes(mem, qd, cqd, winPort, q.buf.data(), q.buf.size(), {300, 100, 400, 300}));
    EXPECT_EQ(vram(225, 330), whiteIdx);
    EXPECT_EQ(vram(226, 330), whiteIdx);
    EXPECT_EQ(vram(150, 310), redIdx);      // pentagram from the first picture untouched

    mem.disposeHandle(hStar); mem.disposeHandle(hHept); mem.disposeHandle(hStar2);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// Complex (non-rectangular) maskRgn CopyBits across 1/4/8/16/32-bit destinations
// + 16/32-bit PixPat fills (FillCRect/COval/CRoundRect/CRgn/CPoly) into direct ports
// =========================================================================
TEST_F(ColorQDFixture, CopyBitsComplexNonRectangularMaskRgnAnd16And32BitPixPat) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    auto makePM = [&](int w, int h, int depth, uint32_t& outPixels, uint32_t cTab) -> uint32_t {
        int rb = (w * depth + 15) / 16 * 2;
        outPixels = mem.newPtr(static_cast<uint32_t>(rb * h), true);
        uint32_t pm = mem.newPtr(50, true);
        mem.write32(pm + 0, outPixels);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
        mem.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        mem.write32(pm + 22, 0x00480000u);
        mem.write32(pm + 26, 0x00480000u);
        bool direct = depth >= 16;
        mem.write16(pm + 30, direct ? 16u : 0u);
        mem.write16(pm + 32, static_cast<uint16_t>(depth));
        mem.write16(pm + 34, direct ? 3u : 1u);
        mem.write16(pm + 36, static_cast<uint16_t>(depth == 32 ? 8 : depth == 16 ? 5 : depth));
        mem.write32(pm + 42, cTab);
        return pm;
    };

    // 32-bit source: solid pure blue (16x16 and 32x32)
    uint32_t srcPx = 0, srcSmallPx = 0;
    uint32_t srcPM = makePM(32, 32, 32, srcPx, 0u);
    uint32_t srcSmall = makePM(16, 16, 32, srcSmallPx, 0u);
    for (int i = 0; i < 32 * 32; ++i) mem.write32(srcPx + static_cast<uint32_t>(i * 4), 0x000000FFu);
    for (int i = 0; i < 16 * 16; ++i) mem.write32(srcSmallPx + static_cast<uint32_t>(i * 4), 0x000000FFu);

    const uint32_t clut4 = cqd.getCTable(4);
    const uint32_t clut8 = cqd.mainClut();
    const uint32_t blue8 = cqd.color2Index({0x0000, 0x0000, 0xFFFF});

    // Hollow square mask [10..30) minus hole [16..24); check frame, hole, outside, bbox edges
    struct Probe { int x, y; bool inside; };
    const Probe probes[] = {
        {5, 5, false}, {12, 12, true}, {20, 20, false}, {28, 28, true}, {10, 10, true},
        {29, 29, true}, {30, 20, false}, {20, 30, false}, {15, 20, true}, {16, 20, false},
        {23, 23, false}, {24, 23, true}, {20, 15, true}, {20, 16, false}, {9, 20, false},
    };

    for (int depth : {1, 4, 8, 16, 32}) {
        for (int scaled = 0; scaled < 2; ++scaled) {
            SCOPED_TRACE(::testing::Message() << "depth=" << depth << " scaled=" << scaled);
            uint32_t dstPx = 0, dstPM = 0;
            int rb = 0;
            if (depth == 1) {
                rb = 4;
                dstPx = mem.newPtr(static_cast<uint32_t>(rb * 32), true);
                dstPM = mem.newPtr(14, true); // plain BitMap
                mem.write32(dstPM + 0, dstPx);
                mem.write16(dstPM + 4, static_cast<uint16_t>(rb));
                mem.writeRect(dstPM + 6, {0, 0, 32, 32});
            } else {
                dstPM = makePM(32, 32, depth, dstPx, depth == 4 ? clut4 : depth == 8 ? clut8 : 0u);
                rb = mem.read16(dstPM + 4) & 0x3FFF;
            }
            // Prefill destination with white
            for (int y = 0; y < 32; ++y) {
                for (int x = 0; x < 32; ++x) {
                    uint32_t a = dstPx + static_cast<uint32_t>(y * rb);
                    if (depth == 16) mem.write16(a + static_cast<uint32_t>(x * 2), 0x7FFFu);
                    else if (depth == 32) mem.write32(a + static_cast<uint32_t>(x * 4), 0x00FFFFFFu);
                }
            }
            uint32_t holeRgn = createHollowSquareRegion(mem);
            if (scaled) {
                cqd.copyBits(winPort, srcSmall, dstPM, {0, 0, 16, 16}, {0, 0, 32, 32}, srcCopy, holeRgn);
            } else {
                cqd.copyBits(winPort, srcPM, dstPM, {0, 0, 32, 32}, {0, 0, 32, 32}, srcCopy, holeRgn);
            }
            mem.disposeHandle(holeRgn);

            auto px = [&](int x, int y) -> uint32_t {
                uint32_t a = dstPx + static_cast<uint32_t>(y * rb);
                switch (depth) {
                    case 1:  return (mem.read8(a + static_cast<uint32_t>(x / 8)) >> (7 - (x & 7))) & 1u;
                    case 4:  return (mem.read8(a + static_cast<uint32_t>(x / 2)) >> ((x & 1) ? 0 : 4)) & 0xFu;
                    case 8:  return mem.read8(a + static_cast<uint32_t>(x));
                    case 16: return mem.read16(a + static_cast<uint32_t>(x * 2));
                    default: return mem.read32(a + static_cast<uint32_t>(x * 4)) & 0x00FFFFFFu;
                }
            };
            const uint32_t white = depth == 16 ? 0x7FFFu : depth == 32 ? 0x00FFFFFFu : 0u;
            uint32_t blue = 0;
            switch (depth) {
                case 1:  blue = 1u; break;
                case 4:  blue = px(12, 12); EXPECT_NE(blue, 0u); break;
                case 8:  blue = blue8; break;
                case 16: blue = 0x001Fu; break;
                default: blue = 0x000000FFu; break;
            }
            for (const auto& p : probes) {
                EXPECT_EQ(px(p.x, p.y), p.inside ? blue : white) << "probe (" << p.x << "," << p.y << ")";
            }
            // Exhaustive scan: every pixel matches the region's even-odd membership
            int mismatches = 0;
            for (int y = 0; y < 32; ++y) {
                for (int x = 0; x < 32; ++x) {
                    bool in = (x >= 10 && x < 30 && y >= 10 && y < 30) && !(x >= 16 && x < 24 && y >= 16 && y < 24);
                    if (px(x, y) != (in ? blue : white)) ++mismatches;
                }
            }
            EXPECT_EQ(mismatches, 0);
            mem.disposePtr(dstPM);
            mem.disposePtr(dstPx);
        }
    }

    // ---- 16/32-bit PixPat fills into 16-bit and 32-bit offscreen CGrafPorts ----
    auto makePixPat = [&](int patDepth) -> uint32_t {
        uint32_t ppH = cqd.newPixPat();
        uint32_t pmH = cqd.newPixMap();
        int bpp = patDepth / 8;
        uint32_t dataH = mem.newHandle(static_cast<uint32_t>(2 * 2 * bpp), true);
        uint32_t dp = mem.derefHandle(dataH);
        auto put = [&](int i, bool red) {
            if (patDepth == 32) mem.write32(dp + static_cast<uint32_t>(i * 4), red ? 0x00FF0000u : 0x000000FFu);
            else                mem.write16(dp + static_cast<uint32_t>(i * 2), red ? 0x7C00u : 0x001Fu);
        };
        put(0, true); put(1, false); put(2, false); put(3, true);
        uint32_t pm = mem.derefHandle(pmH);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | static_cast<uint16_t>(2 * bpp)));
        mem.writeRect(pm + 6, {0, 0, 2, 2});
        mem.write16(pm + 30, 16u);
        mem.write16(pm + 32, static_cast<uint16_t>(patDepth));
        mem.write16(pm + 34, 3u);
        mem.write16(pm + 36, static_cast<uint16_t>(patDepth == 32 ? 8 : 5));
        mem.write32(pm + 42, 0u);
        uint32_t pp = mem.derefHandle(ppH);
        mem.write16(pp + 0, 1);
        mem.write32(pp + 2, pmH);
        mem.write32(pp + 6, dataH);
        return ppH;
    };

    uint32_t polyH = mem.newHandle(10 + 4 * 4, true);
    {
        uint32_t pp = mem.derefHandle(polyH);
        mem.write16(pp, 26);
        mem.writeRect(pp + 2, {40, 40, 60, 60});
        const int16_t pts[4][2] = {{40, 40}, {40, 60}, {60, 50}, {40, 40}}; // (v, h)
        for (int i = 0; i < 4; ++i) {
            mem.write16(pp + 10u + static_cast<uint32_t>(i * 4), static_cast<uint16_t>(pts[i][0]));
            mem.write16(pp + 12u + static_cast<uint32_t>(i * 4), static_cast<uint16_t>(pts[i][1]));
        }
    }

    for (int dstDepth : {16, 32}) {
        for (int patDepth : {16, 32}) {
            SCOPED_TRACE(::testing::Message() << "dst=" << dstDepth << " pat=" << patDepth);
            uint32_t offPort = mem.newPtr(108, true);
            cqd.initCGrafPort(offPort, {0, 0, 64, 64}, {0, 0, 64, 64});
            int rb = 64 * dstDepth / 8;
            uint32_t buf = mem.newPtr(static_cast<uint32_t>(rb * 64), true);
            uint32_t pm = mem.derefHandle(mem.read32(offPort + 2));
            mem.write32(pm + 0, buf);
            mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | static_cast<uint16_t>(rb)));
            mem.writeRect(pm + 6, {0, 0, 64, 64});
            mem.write16(pm + 30, 16u);
            mem.write16(pm + 32, static_cast<uint16_t>(dstDepth));
            mem.write16(pm + 34, 3u);
            mem.write16(pm + 36, static_cast<uint16_t>(dstDepth == 32 ? 8 : 5));
            const uint32_t white = dstDepth == 32 ? 0x00FFFFFFu : 0x7FFFu;
            const uint32_t red   = dstDepth == 32 ? 0x00FF0000u : 0x7C00u;
            const uint32_t blue  = dstDepth == 32 ? 0x000000FFu : 0x001Fu;
            for (int y = 0; y < 64; ++y) {
                for (int x = 0; x < 64; ++x) {
                    uint32_t a = buf + static_cast<uint32_t>(y * rb);
                    if (dstDepth == 32) mem.write32(a + static_cast<uint32_t>(x * 4), white);
                    else                mem.write16(a + static_cast<uint32_t>(x * 2), static_cast<uint16_t>(white));
                }
            }
            auto px = [&](int x, int y) -> uint32_t {
                uint32_t a = buf + static_cast<uint32_t>(y * rb);
                return dstDepth == 32 ? (mem.read32(a + static_cast<uint32_t>(x * 4)) & 0x00FFFFFFu)
                                      : mem.read16(a + static_cast<uint32_t>(x * 2));
            };
            auto tile = [&](int x, int y) { return ((x + y) & 1) == 0 ? red : blue; };

            uint32_t ppH = makePixPat(patDepth);
            qd.clearScreen(false);
            mem.clearVramDirty();
            cqd.fillCRect(offPort, {0, 0, 8, 8}, ppH);
            cqd.fillCOval(offPort, {0, 16, 16, 32}, ppH);
            cqd.fillCRoundRect(offPort, {0, 40, 16, 64}, 8, 8, ppH);
            uint32_t holeRgn = createHollowSquareRegion(mem);
            cqd.offsetRgn(holeRgn, 0, 20); // rows [30..50) x cols [10..30), hole rows [36..44) x cols [16..24)
            cqd.fillCRgn(offPort, holeRgn, ppH);
            mem.disposeHandle(holeRgn);
            cqd.fillCPoly(offPort, polyH, ppH);

            // FillCRect: exact 2x2 tiling over the full rect, nothing outside
            for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) EXPECT_EQ(px(x, y), tile(x, y));
            EXPECT_EQ(px(8, 3), white);
            EXPECT_EQ(px(3, 8), white);
            // FillCOval: center filled, bounding corner untouched
            EXPECT_EQ(px(24, 8), tile(24, 8));
            EXPECT_EQ(px(25, 8), tile(25, 8));
            EXPECT_EQ(px(16, 0), white);
            // FillCRoundRect: center + straight edge filled, rounded corner untouched
            EXPECT_EQ(px(52, 8), tile(52, 8));
            EXPECT_EQ(px(40, 8), tile(40, 8));
            EXPECT_EQ(px(40, 0), white);
            EXPECT_EQ(px(63, 15), white);
            // FillCRgn (complex hollow region): frame filled, hole + outside untouched
            EXPECT_EQ(px(12, 32), tile(12, 32));
            EXPECT_EQ(px(13, 32), tile(13, 32));
            EXPECT_EQ(px(28, 48), tile(28, 48));
            EXPECT_EQ(px(20, 40), white);
            EXPECT_EQ(px(8, 40), white);
            int rgnMismatch = 0;
            for (int y = 28; y < 52; ++y) {
                for (int x = 8; x < 32; ++x) {
                    bool in = (x >= 10 && x < 30 && y >= 30 && y < 50) && !(x >= 16 && x < 24 && y >= 36 && y < 44);
                    if (px(x, y) != (in ? tile(x, y) : white)) ++rgnMismatch;
                }
            }
            EXPECT_EQ(rgnMismatch, 0);
            // FillCPoly: interior tiled, outside the triangle untouched
            EXPECT_EQ(px(50, 45), tile(50, 45));
            EXPECT_EQ(px(51, 45), tile(51, 45));
            EXPECT_EQ(px(41, 58), white);
            // Offscreen fills never touch screen VRAM
            EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 4 * 640 + 4), 0u);

            cqd.closeCGrafPort(offPort);
            mem.disposePtr(buf);
            mem.disposePtr(offPort);
        }
    }

    mem.disposeHandle(polyH);
    mem.disposePtr(srcPM);
    mem.disposePtr(srcPx);
    mem.disposePtr(srcSmall);
    mem.disposePtr(srcSmallPx);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// OpenCPicture -> ClosePicture -> DrawPicture round trip: 16/32-bit DirectBitsRect + polygons,
// replayed 1:1 and 2x into the 8-bit screen port, an 8-bit offscreen port and a 32-bit offscreen port
// =========================================================================

TEST_F(ColorQDFixture, OpenCPictureDirectBitsAndPolygonsRoundTripReplay) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    auto makeDirectPM = [&](int w, int h, int depth, uint32_t& outPx) -> uint32_t {
        int rb = w * depth / 8;
        outPx = mem.newPtr(static_cast<uint32_t>(rb * h), true);
        uint32_t pm = mem.newPtr(50, true);
        mem.write32(pm + 0, outPx);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
        mem.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        mem.write32(pm + 22, 0x00480000u);
        mem.write32(pm + 26, 0x00480000u);
        mem.write16(pm + 30, 16u);
        mem.write16(pm + 32, static_cast<uint16_t>(depth));
        mem.write16(pm + 34, 3u);
        mem.write16(pm + 36, static_cast<uint16_t>(depth == 32 ? 8 : 5));
        return pm;
    };
    // 32-bit source: a solid red run in rows 0..1 (exercises PackBits repeat packets), then a varied
    // pattern whose components lie on the 0x33 color cube (exact in the 8-bit standard CLUT).
    auto src32 = [](int x, int y) -> uint32_t {
        if (y < 2) return 0x00FF0000u;
        uint32_t r = 0x33u * static_cast<uint32_t>(x % 6);
        uint32_t g = 0x33u * static_cast<uint32_t>((y + 2) % 6);
        uint32_t b = 0x33u * static_cast<uint32_t>((x + y) % 6);
        return (r << 16) | (g << 8) | b;
    };
    // 16-bit 5-5-5 source: solid green rows 0..1, then 0/31 component combinations.
    auto src16 = [](int x, int y) -> uint16_t {
        if (y < 2) return 0x03E0u;
        uint16_t r = ((x >> 1) & 1) ? 31u : 0u, g = (x & 1) ? 31u : 0u, b = (y & 1) ? 31u : 0u;
        return static_cast<uint16_t>((r << 10) | (g << 5) | b);
    };
    auto expand16 = [](uint16_t v) -> uint32_t {
        auto e = [](uint32_t c) { return (c << 3) | (c >> 2); };
        return (e((v >> 10) & 31u) << 16) | (e((v >> 5) & 31u) << 8) | e(v & 31u);
    };
    uint32_t px32 = 0, px16 = 0;
    uint32_t pm32 = makeDirectPM(8, 8, 32, px32);
    uint32_t pm16 = makeDirectPM(8, 8, 16, px16);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            mem.write32(px32 + static_cast<uint32_t>((y * 8 + x) * 4), src32(x, y));
            mem.write16(px16 + static_cast<uint32_t>((y * 8 + x) * 2), src16(x, y));
        }
    }

    auto makePoly = [&](const std::vector<MacPoint>& pts) -> uint32_t {
        uint32_t h = mem.newHandle(static_cast<uint32_t>(10 + pts.size() * 4), true);
        uint32_t p = mem.derefHandle(h);
        mem.write16(p, static_cast<uint16_t>(10 + pts.size() * 4));
        MacRect bb{pts[0].v, pts[0].h, pts[0].v, pts[0].h};
        for (size_t i = 0; i < pts.size(); ++i) {
            bb.top = std::min(bb.top, pts[i].v); bb.left = std::min(bb.left, pts[i].h);
            bb.bottom = std::max(bb.bottom, pts[i].v); bb.right = std::max(bb.right, pts[i].h);
            mem.write16(p + 10u + static_cast<uint32_t>(i * 4), static_cast<uint16_t>(pts[i].v));
            mem.write16(p + 12u + static_cast<uint32_t>(i * 4), static_cast<uint16_t>(pts[i].h));
        }
        mem.writeRect(p + 2, bb);
        return h;
    };
    // Concave L-shape (painted red) and a rectangle outline (framed blue), points are (v, h)
    uint32_t lPolyH = makePoly({{20, 4}, {20, 24}, {30, 24}, {30, 14}, {40, 14}, {40, 4}, {20, 4}});
    uint32_t boxPolyH = makePoly({{20, 40}, {20, 60}, {30, 60}, {30, 40}, {20, 40}});

    // ---- Record ----
    const MacRect picFrame{0, 0, 48, 64};
    uint32_t params = mem.newPtr(24, true); // OpenCPicParams
    mem.writeRect(params + 0, picFrame);
    mem.write32(params + 8, 0x00480000u);
    mem.write32(params + 12, 0x00480000u);
    mem.write16(params + 16, static_cast<uint16_t>(-2));
    int16_t origPnVis = qd.state().pnVis;
    uint32_t picH = cqd.openCPicture(params);
    ASSERT_NE(picH, 0u);
    ASSERT_TRUE(cqd.isRecordingPicture());
    cqd.picRecordCopyBits(winPort, pm32, {0, 0, 8, 8}, {4, 4, 12, 12}, srcCopy);   // packType 4
    cqd.picRecordCopyBits(winPort, pm16, {0, 0, 8, 8}, {4, 20, 12, 28}, srcCopy);  // packType 3
    cqd.picRecordCopyBits(winPort, pm32, {2, 2, 4, 3}, {4, 36, 6, 37}, srcCopy);   // 1 px wide: unpacked
    cqd.picRecordRGBForeColor({0xFFFF, 0x0000, 0x0000});
    cqd.picRecordPoly(ColorQD::kQDGrafPaint, lPolyH);
    cqd.picRecordRGBForeColor({0x0000, 0x0000, 0xFFFF});
    cqd.stdPoly(ColorQD::kQDGrafFrame, boxPolyH); // StdPoly bottleneck spools into the open picture
    cqd.picRecordRGBForeColor({0x0000, 0x0000, 0x0000});
    cqd.closePicture();
    EXPECT_FALSE(cqd.isRecordingPicture());
    EXPECT_EQ(qd.state().pnVis, origPnVis);
    // Recording never drew: screen is still white
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x)
            ASSERT_EQ(mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x)), 0u);

    // ---- Picture bytes ----
    uint32_t pSz = mem.getHandleSize(picH);
    uint32_t pp = mem.derefHandle(picH);
    ASSERT_GT(pSz, 40u);
    std::vector<uint8_t> pic(pSz);
    mem.readBytes(pp, pic.data(), pSz);
    auto be16 = [&](size_t o) { return static_cast<uint16_t>((pic[o] << 8) | pic[o + 1]); };
    EXPECT_EQ(be16(0), static_cast<uint16_t>(pSz & 0xFFFFu));
    EXPECT_EQ(be16(10), 0x0011u);
    EXPECT_EQ(be16(12), 0x02FFu);
    EXPECT_EQ(be16(pSz - 2), 0x00FFu);
    std::vector<int> directPackTypes;
    bool sawPaintPoly = false, sawFramePoly = false;
    for (size_t o = 10; o + 20 < pSz; o += 2) {
        uint16_t op = be16(o);
        if (op == 0x009A && be16(o + 2) == 0x0000u && be16(o + 4) == 0x00FFu) {
            directPackTypes.push_back(be16(o + 18));
            EXPECT_EQ(be16(o + 32), 16u) << "pixelType RGBDirect";
        } else if (op == 0x0071 && be16(o + 2) == 38u) {
            sawPaintPoly = true;
            EXPECT_EQ(be16(o + 4), 20u); EXPECT_EQ(be16(o + 6), 4u);   // polyBBox top/left
            EXPECT_EQ(be16(o + 8), 40u); EXPECT_EQ(be16(o + 10), 24u); // polyBBox bottom/right
        } else if (op == 0x0070 && be16(o + 2) == 30u) {
            sawFramePoly = true;
        }
    }
    EXPECT_EQ(directPackTypes, (std::vector<int>{4, 3, 1}));
    EXPECT_TRUE(sawPaintPoly);
    EXPECT_TRUE(sawFramePoly);
    PictStats stats;
    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {300, 300, 348, 364}, &stats));
    EXPECT_EQ(stats.pixMapCount, 3u);
    EXPECT_EQ(stats.polyCount, 2u);
    EXPECT_EQ(stats.maxDepth, 32);

    // ---- Expected image (24-bit RGB) at dst-relative pixel (dx, dy) for integer scale s ----
    auto expected = [&](int dx, int dy, int s) -> uint32_t {
        bool onFrame = ((dy == 20 * s || dy == 30 * s) && dx >= 40 * s && dx <= 60 * s) ||
                       ((dx == 40 * s || dx == 60 * s) && dy >= 20 * s && dy <= 30 * s);
        if (onFrame) return 0x000000FFu; // pen stays 1x1 under DrawPicture scaling
        int x = dx / s, y = dy / s;
        if (x >= 4 && x < 12 && y >= 4 && y < 12) return src32(x - 4, y - 4);
        if (x >= 20 && x < 28 && y >= 4 && y < 12) return expand16(src16(x - 20, y - 4));
        if (x == 36 && y >= 4 && y < 6) return src32(2, 2 + (y - 4));
        if ((y >= 20 && y < 30 && x >= 4 && x < 24) || (y >= 30 && y < 40 && x >= 4 && x < 14)) return 0x00FF0000u;
        return 0x00FFFFFFu;
    };
    auto toIndex = [&](uint32_t rgb) -> uint32_t {
        auto c = [](uint32_t v) { return static_cast<uint16_t>(v * 257u); };
        return cqd.color2Index({c((rgb >> 16) & 0xFFu), c((rgb >> 8) & 0xFFu), c(rgb & 0xFFu)});
    };
    // Exhaustively compare dstRect plus a 2-pixel margin (margin must stay untouched/white)
    auto verify = [&](const char* what, int s, int ox, int oy, int depth, const std::function<uint32_t(int, int)>& read) {
        SCOPED_TRACE(::testing::Message() << what << " scale=" << s);
        int mismatches = 0;
        for (int dy = -2; dy < 48 * s + 2; ++dy) {
            for (int dx = -2; dx < 64 * s + 2; ++dx) {
                bool in = dx >= 0 && dy >= 0 && dx < 64 * s && dy < 48 * s;
                uint32_t rgb = in ? expected(dx, dy, s) : 0x00FFFFFFu;
                uint32_t want = depth == 32 ? rgb : toIndex(rgb);
                uint32_t got = read(ox + dx, oy + dy);
                if (got != want && ++mismatches <= 5) {
                    ADD_FAILURE() << "pixel (" << dx << "," << dy << ") got 0x" << std::hex << got << " want 0x" << want;
                }
            }
        }
        EXPECT_EQ(mismatches, 0);
    };

    // ---- 8-bit screen port: 1:1 (translated) and 2x ----
    auto readScreen = [&](int x, int y) -> uint32_t {
        return mem.read8(COLOR_VRAM_BASE + static_cast<uint32_t>(y * 640 + x));
    };
    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {100, 200, 148, 264}));
    verify("screen8", 1, 200, 100, 8, readScreen);
    qd.clearScreen(false);
    ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, winPort, picH, {200, 300, 296, 428}));
    verify("screen8", 2, 300, 200, 8, readScreen);

    // ---- 8-bit indexed and 32-bit direct offscreen ports: 1:1 and 2x ----
    for (int depth : {8, 32}) {
        const int W = 140, H = 104;
        uint32_t offPort = mem.newPtr(108, true);
        cqd.initCGrafPort(offPort, {0, 0, H, W}, {0, 0, H, W});
        int rb = W * depth / 8;
        uint32_t buf = mem.newPtr(static_cast<uint32_t>(rb * H), true);
        uint32_t pm = mem.derefHandle(mem.read32(offPort + 2));
        mem.write32(pm + 0, buf);
        mem.write16(pm + 4, static_cast<uint16_t>(0x8000u | static_cast<uint16_t>(rb)));
        mem.writeRect(pm + 6, {0, 0, H, W});
        mem.write16(pm + 30, depth == 32 ? 16u : 0u);
        mem.write16(pm + 32, static_cast<uint16_t>(depth));
        mem.write16(pm + 34, depth == 32 ? 3u : 1u);
        mem.write16(pm + 36, 8u);
        mem.write32(pm + 42, depth == 32 ? 0u : cqd.mainClut());
        auto fillWhite = [&]() {
            for (int i = 0; i < W * H; ++i) {
                if (depth == 32) mem.write32(buf + static_cast<uint32_t>(i * 4), 0x00FFFFFFu);
                else             mem.write8(buf + static_cast<uint32_t>(i), 0u);
            }
        };
        auto readOff = [&](int x, int y) -> uint32_t {
            uint32_t a = buf + static_cast<uint32_t>(y * rb);
            return depth == 32 ? (mem.read32(a + static_cast<uint32_t>(x * 4)) & 0x00FFFFFFu)
                               : mem.read8(a + static_cast<uint32_t>(x));
        };
        const char* name = depth == 32 ? "offscreen32" : "offscreen8";
        qd.clearScreen(false);
        fillWhite();
        ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, offPort, picH, {3, 5, 51, 69}));
        verify(name, 1, 5, 3, depth, readOff);
        fillWhite();
        ASSERT_TRUE(PictDecoder::drawPicture(mem, qd, cqd, offPort, picH, {4, 6, 100, 134}));
        verify(name, 2, 6, 4, depth, readOff);
        // Offscreen replay never touches screen VRAM
        EXPECT_EQ(readScreen(10, 10), 0u);
        EXPECT_EQ(readScreen(150, 150), 0u);
        cqd.closeCGrafPort(offPort);
        mem.disposePtr(buf);
        mem.disposePtr(offPort);
    }

    mem.disposeHandle(picH);
    mem.disposePtr(params);
    mem.disposeHandle(lPolyH);
    mem.disposeHandle(boxPolyH);
    mem.disposePtr(pm32);
    mem.disposePtr(px32);
    mem.disposePtr(pm16);
    mem.disposePtr(px16);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

// =========================================================================
// Direct-Color CopyBits Fast-Path Verification: unscaled 8->8 & 32->8 srcCopy/ditherCopy/transparent
// =========================================================================
TEST_F(ColorQDFixture, ColorQDFastPath8BitAnd32BitDirectBlitExactnessAndThroughput) {
    qd.setDisplayMode(640, 480, 8);
    cqd.initMainDevice(640, 480, 8);
    uint32_t winPort = mem.newPtr(156, true);
    cqd.initCGrafPort(winPort, {0, 0, 480, 640}, {0, 0, 480, 640});
    cqd.syncQuickDrawFromPort(winPort);
    qd.clearScreen(false);

    // 1. Unscaled 8->8 identity srcCopy + transparent exactness (256x128)
    constexpr int kW = 256, kH = 128;
    uint32_t src8Px = mem.newPtr(kW * kH, true);
    uint32_t src8PM = mem.newPtr(50, true);
    mem.write32(src8PM, src8Px);
    mem.write16(src8PM + 4u, static_cast<uint16_t>(0x8000u | kW));
    mem.writeRect(src8PM + 6u, {0, 0, kH, kW});
    mem.write16(src8PM + 30u, 0u);
    mem.write16(src8PM + 32u, 8u);
    mem.write16(src8PM + 34u, 1u);
    mem.write16(src8PM + 36u, 8u);
    mem.write32(src8PM + 42u, cqd.mainClut());
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            mem.write8(src8Px + static_cast<uint32_t>(y * kW + x), static_cast<uint8_t>((x + y) & 0xFF));
        }
    }
    cqd.copyBits(winPort, src8PM, winPort + 2, {0, 0, kH, kW}, {10, 20, 10 + kH, 20 + kW}, srcCopy);
    const uint8_t* vram = mem.vram();
    int mismatches = 0;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            if (vram[(10 + y) * 640 + (20 + x)] != static_cast<uint8_t>((x + y) & 0xFF)) ++mismatches;
        }
    }
    EXPECT_EQ(mismatches, 0);

    // 2. Unscaled 32->8 srcCopy, ditherCopy (mode 64), and transparent (mode 36)
    uint32_t src32Px = mem.newPtr(kW * kH * 4, true);
    uint32_t src32PM = mem.newPtr(50, true);
    mem.write32(src32PM, src32Px);
    mem.write16(src32PM + 4u, static_cast<uint16_t>(0x8000u | (kW * 4)));
    mem.writeRect(src32PM + 6u, {0, 0, kH, kW});
    mem.write16(src32PM + 30u, 16u);
    mem.write16(src32PM + 32u, 32u);
    mem.write16(src32PM + 34u, 3u);
    mem.write16(src32PM + 36u, 8u);
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            uint32_t argb = (y == 0 && x < 16) ? 0x00FFFFFFu // white transparent stripe
                          : ((uint32_t(x) << 16) | (uint32_t((y * 2) & 0xFF) << 8) | 0x80u);
            mem.write32(src32Px + static_cast<uint32_t>((y * kW + x) * 4), argb);
        }
    }
    // srcCopy
    cqd.copyBits(winPort, src32PM, winPort + 2, {0, 0, kH, kW}, {150, 20, 150 + kH, 20 + kW}, srcCopy);
    const uint8_t redRef = static_cast<uint8_t>(cqd.color2Index({0xFFFF, 0x0000, 0x8080}));
    EXPECT_EQ(vram[(150 + 0) * 640 + (20 + 255)], redRef);

    // ditherCopy: mid-gray/blue region produces >= 2 distinct palette indices
    cqd.copyBits(winPort, src32PM, winPort + 2, {0, 0, kH, kW}, {300, 20, 300 + kH, 20 + kW}, srcCopy | 64);
    std::set<uint8_t> ditherSet;
    for (int y = 32; y < 48; ++y) {
        for (int x = 120; x < 136; ++x) {
            ditherSet.insert(vram[(300 + y) * 640 + (20 + x)]);
        }
    }
    EXPECT_GE(ditherSet.size(), 2u);

    // transparent skips pure white (port back color)
    cqd.setRGBBackColor(winPort, {0xFFFF, 0xFFFF, 0xFFFF});
    mem.vram()[300 * 640 + 305] = 77u;
    cqd.copyBits(winPort, src32PM, winPort + 2, {0, 0, 16, 16}, {300, 300, 316, 316}, transparent);
    EXPECT_EQ(vram[300 * 640 + 305], 77u);
    EXPECT_NE(vram[305 * 640 + 305], 77u);

    // 3. Throughput sanity: 8 repeated 32->8 unscaled srcCopy blits (256x128 each = 262k pixels) finish cleanly
    for (int i = 0; i < 8; ++i) {
        cqd.copyBits(winPort, src32PM, winPort + 2, {0, 0, kH, kW}, {150, 20, 150 + kH, 20 + kW}, srcCopy);
    }
    EXPECT_EQ(vram[(150 + 0) * 640 + (20 + 255)], redRef);

    mem.disposePtr(src32PM);
    mem.disposePtr(src32Px);
    mem.disposePtr(src8PM);
    mem.disposePtr(src8Px);
    cqd.closeCGrafPort(winPort);
    mem.disposePtr(winPort);
}

} // namespace
} // namespace mac
