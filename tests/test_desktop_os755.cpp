#include "emulator_config.h"
#include "mac_desktop.h"
#include "m68k.h"
#include "memory.h"
#include "quickdraw.h"
#include "toolbox.h"

#include <gtest/gtest.h>
#include <filesystem>
#include <string>

namespace mac {
namespace {

class DesktopOS755Fixture : public ::testing::Test {
protected:
    Memory mem;
    M68kCPU cpu{mem};
    QuickDraw qd{mem};
    Toolbox tb{mem, cpu, qd};
    MacDesktop desktop{mem, cpu, qd, tb};

    void SetUp() override {
        qd.setColorMode(true);
        desktop.reset(true);
    }
};

TEST_F(DesktopOS755Fixture, GrowBoxGeometryAndNoScrollbarOverlap) {
    // FinderHD is opened by default on reset(true)
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->kind, DeskWinKind::FinderHD);
    EXPECT_TRUE(desktop.windowHasGrowBox(*hd));

    MacRect grow = desktop.windowGrowRect(*hd);
    EXPECT_EQ(grow.left, hd->rect.right - 16);
    EXPECT_EQ(grow.top, hd->rect.bottom - 16);
    EXPECT_EQ(grow.right, hd->rect.right);
    EXPECT_EQ(grow.bottom, hd->rect.bottom);
    EXPECT_EQ(grow.width(), 16);
    EXPECT_EQ(grow.height(), 16);

    MacRect vsb = desktop.windowVScrollRect(*hd);
    EXPECT_EQ(vsb.bottom, hd->rect.bottom - 15);
    EXPECT_EQ(vsb.left, hd->rect.right - 16);

    // Clicking even the shared top-left pixel of the 16x16 grow box starts resize, NOT scrolling
    desktop.onMouseDown(grow.left, grow.top, false, false, false);
    EXPECT_TRUE(desktop.isResizingWindow());
    desktop.onMouseUp(grow.left, grow.top);
    EXPECT_FALSE(desktop.isResizingWindow());

    // Clicking the scrollbar down arrow above the grow box does NOT start resize
    desktop.onMouseDown(vsb.left + 8, grow.top - 4, false, false, false);
    EXPECT_FALSE(desktop.isResizingWindow());
    desktop.onMouseUp(vsb.left + 8, grow.top - 4);

    // Non-resizable windows (e.g. Calculator, About This Macintosh) do NOT have grow boxes
    desktop.onMouseDown(16, 10, false, false, false); // Apple menu
    desktop.onMouseDown(24, 21 + 16 + 9 + 16 + 8, false, false, false); // Calculator (item 3)
    const DeskWindow* calc = desktop.activeWindow();
    ASSERT_NE(calc, nullptr);
    EXPECT_EQ(calc->kind, DeskWinKind::Calculator);
    EXPECT_FALSE(desktop.windowHasGrowBox(*calc));
    desktop.onMouseDown(calc->rect.right - 6, calc->rect.bottom - 6, false, false, false);
    EXPECT_FALSE(desktop.isResizingWindow());
    desktop.onMouseUp(calc->rect.right - 6, calc->rect.bottom - 6);
}

TEST_F(DesktopOS755Fixture, FinderLiveGrowShrinkMinMaxClampAndRelease) {
    desktop.setHiResMode(true); // 1024x684 gives generous room to grow & shrink
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    MacRect orig = hd->rect;
    int gx = orig.right - 8;
    int gy = orig.bottom - 8;

    // 1. Click inside grow box -> live resize begins
    desktop.onMouseDown(gx, gy, false, false, false);
    EXPECT_TRUE(desktop.isResizingWindow());

    // 2. Live drag-grow (+140px wider, +90px taller)
    desktop.onMouseMove(gx + 140, gy + 90, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.left, orig.left);
    EXPECT_EQ(hd->rect.top, orig.top);
    EXPECT_EQ(hd->rect.right, orig.right + 140);
    EXPECT_EQ(hd->rect.bottom, orig.bottom + 90);

    // 3. Live drag-shrink (-60px narrower, -40px shorter from original)
    desktop.onMouseMove(gx - 60, gy - 40, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.right, orig.right - 60);
    EXPECT_EQ(hd->rect.bottom, orig.bottom - 40);

    // 4. Min-size clamp (Finder min = 180 x 120)
    desktop.onMouseMove(0, 0, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.width(), 180);
    EXPECT_EQ(hd->rect.height(), 120);

    // 5. Max screen-bounds clamp (screenWidth - 2, screenHeight - 2)
    desktop.onMouseMove(4000, 4000, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.right, qd.screenWidth() - 2);
    EXPECT_EQ(hd->rect.bottom, qd.screenHeight() - 2);

    // 6. Release mouse -> stops resizing, further mouse moves do NOT alter size
    MacRect releasedRect = hd->rect;
    desktop.onMouseUp(4000, 4000);
    EXPECT_FALSE(desktop.isResizingWindow());
    desktop.onMouseMove(300, 300, true);
    desktop.onMouseMove(350, 350, false);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.right, releasedRect.right);
    EXPECT_EQ(hd->rect.bottom, releasedRect.bottom);
}

TEST_F(DesktopOS755Fixture, WebBrowserGrowBoxLiveReflowMinSizeAndScrollClamp) {
    desktop.setHiResMode(true);

    // Load tall multi-paragraph HTML page
    std::string tallHtml = "<html><body><h1>Mac OS 7.5.5 Resize Test</h1>";
    for (int i = 0; i < 45; ++i) {
        tallHtml += "<p>Paragraph " + std::to_string(i) +
                    " verifying smooth live WebEngine reflow during ClassicMac grow-box resize.</p>";
    }
    tallHtml += "</body></html>";
    tb.webEngine().loadHtml("about:resizetest", tallHtml, false);

    // Open embedded MacWeb 7.5 via Control Strip slot 3 ('Web')
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.tick();

    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    EXPECT_TRUE(desktop.windowHasGrowBox(*wb));

    // Shrink down to min dimensions -> WebBrowser must clamp cleanly to 320 x 180
    MacRect startRect = wb->rect;
    int gx = startRect.right - 6;
    int gy = startRect.bottom - 6;
    desktop.onMouseDown(gx, gy, false, false, false);
    ASSERT_TRUE(desktop.isResizingWindow());
    desktop.onMouseMove(0, 0, true);
    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    EXPECT_EQ(wb->rect.width(), 320);
    EXPECT_EQ(wb->rect.height(), 180);
    int narrowContentH = tb.webEngine().contentHeight();
    EXPECT_GT(narrowContentH, 400);

    // Scroll to the very bottom while narrow & short
    desktop.onMouseUp(0, 0);
    tb.webEngine().scrollTo(narrowContentH);
    desktop.render();
    int scrolledNarrowY = tb.webEngine().scrollY();
    EXPECT_GT(scrolledNarrowY, 200);

    // Now drag grow box wide & tall -> WebEngine reflows shorter and scrollY clamps cleanly!
    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    int ngx = wb->rect.right - 6;
    int ngy = wb->rect.bottom - 6;
    desktop.onMouseDown(ngx, ngy, false, false, false);
    desktop.onMouseMove(qd.screenWidth() - 10, qd.screenHeight() - 10, true);
    desktop.onMouseUp(qd.screenWidth() - 10, qd.screenHeight() - 10);

    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    EXPECT_GT(wb->rect.width(), 800);
    EXPECT_GT(wb->rect.height(), 500);
    int wideContentH = tb.webEngine().contentHeight();
    EXPECT_LT(wideContentH, narrowContentH);
    int pageH = std::max(40, (wb->rect.height() - 16 - 16) - 43);
    int expectedMaxScroll = std::max(0, wideContentH - pageH);
    EXPECT_LE(tb.webEngine().scrollY(), expectedMaxScroll);
    EXPECT_LT(tb.webEngine().scrollY(), scrolledNarrowY);

    // Zooming then grabbing grow box clears zoomed flag cleanly
    int zoomX = wb->rect.right - 14;
    int zoomY = wb->rect.top - 10;
    desktop.onMouseDown(zoomX, zoomY, false, false, false);
    desktop.onMouseUp(zoomX, zoomY);
    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    EXPECT_TRUE(wb->zoomed);

    MacRect grow = desktop.windowGrowRect(*wb);
    desktop.onMouseDown(grow.left + 8, grow.top + 8, false, false, false);
    desktop.onMouseMove(grow.left - 80, grow.top - 40, true);
    desktop.onMouseUp(grow.left - 80, grow.top - 40);
    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    EXPECT_FALSE(wb->zoomed);
}

TEST_F(DesktopOS755Fixture, TeachTextGrowBoxClampsScrollAndShadedWindowIgnoresGrow) {
    // Open SimpleText via Apple Menu -> item 7
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false);
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);
    desktop.tick();

    const DeskWindow* tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    ASSERT_EQ(tt->kind, DeskWinKind::TeachText);
    EXPECT_TRUE(desktop.windowHasGrowBox(*tt));

    // Shrink SimpleText to min size (180x120) so it has plenty of vertical scroll range
    MacRect g = desktop.windowGrowRect(*tt);
    desktop.onMouseDown(g.left + 8, g.top + 8, false, false, false);
    desktop.onMouseMove(10, 10, true);
    desktop.onMouseUp(10, 10);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    EXPECT_EQ(tt->rect.width(), 180);
    EXPECT_EQ(tt->rect.height(), 120);

    // Scroll down via mouse wheel
    for (int i = 0; i < 20; ++i) desktop.onMouseWheel(2);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    int scrolledY = tt->scrollY;
    EXPECT_GT(scrolledY, 40);

    // Switch to HiRes and grow SimpleText very tall -> scrollY clamps down cleanly
    desktop.setHiResMode(true);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    for (int i = 0; i < 20; ++i) desktop.onMouseWheel(2);
    // Shrink first so Read Me wraps deeply, scroll down, then expand tall
    g = desktop.windowGrowRect(*tt);
    desktop.onMouseDown(g.left + 8, g.top + 8, false, false, false);
    desktop.onMouseMove(0, 0, true);
    desktop.onMouseUp(0, 0);
    for (int i = 0; i < 25; ++i) desktop.onMouseWheel(2);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    int deepScroll = tt->scrollY;
    EXPECT_GT(deepScroll, 50);

    g = desktop.windowGrowRect(*tt);
    desktop.onMouseDown(g.left + 8, g.top + 8, false, false, false);
    desktop.onMouseMove(900, 620, true);
    desktop.onMouseUp(900, 620);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    EXPECT_LT(tt->scrollY, deepScroll);
    EXPECT_EQ(tt->scrollY, 0);

    // WindowShade collapse: double-click title bar -> grow box rect must NOT start resize
    MacRect rectBeforeShade = tt->rect;
    desktop.onMouseDown(rectBeforeShade.left + 60, rectBeforeShade.top - 10, false, false, true);
    desktop.onMouseUp(rectBeforeShade.left + 60, rectBeforeShade.top - 10);
    tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    EXPECT_TRUE(tt->shaded);

    MacRect shadedGrow = desktop.windowGrowRect(*tt);
    desktop.onMouseDown(shadedGrow.left + 8, shadedGrow.top + 8, false, false, false);
    EXPECT_FALSE(desktop.isResizingWindow());
    desktop.onMouseUp(shadedGrow.left + 8, shadedGrow.top + 8);
}

TEST_F(DesktopOS755Fixture, FinderListViewHorizontalScrollAndGrowClampsScrollX) {
    // Switch View -> by Name (View menu is at x=112..154, item 1 is "by Name")
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 16 + 8);

    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    // Shrink FinderHD to min width 180 so List View overflows horizontally (contentW=310 > 162)
    MacRect g = desktop.windowGrowRect(*hd);
    desktop.onMouseDown(g.left + 8, g.top + 8, false, false, false);
    desktop.onMouseMove(0, 0, true);
    desktop.onMouseUp(0, 0);

    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.width(), 180);
    EXPECT_EQ(hd->scrollX, 0);

    // Click right arrow of horizontal scrollbar
    MacRect hsb = desktop.windowHScrollRect(*hd);
    desktop.onMouseDown(hsb.right - 8, hsb.top + 8, false, false, false);
    desktop.onMouseUp(hsb.right - 8, hsb.top + 8);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_GT(hd->scrollX, 0);

    // Grow FinderHD wider (> 360px) -> scrollX clamps back to 0 cleanly
    g = desktop.windowGrowRect(*hd);
    desktop.onMouseDown(g.left + 8, g.top + 8, false, false, false);
    desktop.onMouseMove(hd->rect.left + 400, hd->rect.top + 220, true);
    desktop.onMouseUp(hd->rect.left + 400, hd->rect.top + 220);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_GT(hd->rect.width(), 360);
    EXPECT_EQ(hd->scrollX, 0);
}

TEST(EmulatorConfigOS755Test, TurboForce640AndCpuArchRoundTripAndLegacyCompat) {
    namespace fs = std::filesystem;
    fs::path tmpIni = fs::temp_directory_path() / "classicmac_test_turbo_arch.ini";
    std::error_code ec;
    fs::remove(tmpIni, ec);

    // 1. Verify defaults
    EmulatorConfig def;
    EXPECT_TRUE(def.turboSpeed);
    EXPECT_FALSE(def.force640x480);
    EXPECT_EQ(def.cpuArch, "auto");

    // 2. Round-trip non-default values via file I/O
    EmulatorConfig orig;
    orig.turboSpeed = false;
    orig.force640x480 = true;
    orig.cpuArch = "68k";
    ASSERT_TRUE(orig.saveToFile(tmpIni.string()));

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.loadFromFile(tmpIni.string()));
    EXPECT_FALSE(loaded.turboSpeed);
    EXPECT_TRUE(loaded.force640x480);
    EXPECT_EQ(loaded.cpuArch, "68k");

    // 3. Round-trip PPC arch + turbo true
    orig.turboSpeed = true;
    orig.force640x480 = false;
    orig.cpuArch = "ppc";
    EmulatorConfig loaded2;
    ASSERT_TRUE(loaded2.parseString(orig.serialize()));
    EXPECT_TRUE(loaded2.turboSpeed);
    EXPECT_FALSE(loaded2.force640x480);
    EXPECT_EQ(loaded2.cpuArch, "ppc");

    // 4. Backward compatibility with legacy classicmac.ini (no [cpu] section)
    const std::string legacyIni =
        "[display]\n"
        "color_mode = false\n"
        "hires_mode = false\n"
        "[audio]\n"
        "muted = true\n";
    EmulatorConfig legacy;
    ASSERT_TRUE(legacy.parseString(legacyIni));
    EXPECT_FALSE(legacy.colorMode);
    EXPECT_FALSE(legacy.hiResMode);
    EXPECT_TRUE(legacy.muteAudio);
    EXPECT_TRUE(legacy.turboSpeed);
    EXPECT_FALSE(legacy.force640x480);
    EXPECT_EQ(legacy.cpuArch, "auto");

    // 5. Alias normalization (powerpc -> ppc, m68k -> 68k) & section flexibility
    EmulatorConfig aliasCfg;
    ASSERT_TRUE(aliasCfg.parseString("turbo_speed=false\nforce_640x480=1\ncpu_arch=PowerPC\n"));
    EXPECT_FALSE(aliasCfg.turboSpeed);
    EXPECT_TRUE(aliasCfg.force640x480);
    EXPECT_EQ(aliasCfg.cpuArch, "ppc");

    ASSERT_TRUE(aliasCfg.parseString("[display]\ncpu_arch=m68k\nturbo_speed=on\n"));
    EXPECT_TRUE(aliasCfg.turboSpeed);
    EXPECT_EQ(aliasCfg.cpuArch, "68k");

    fs::remove(tmpIni, ec);
}

} // namespace
} // namespace mac
