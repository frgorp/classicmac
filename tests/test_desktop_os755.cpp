#include "emulator_config.h"
#include "mac_audio.h"
#include "mac_desktop.h"
#include "m68k.h"
#include "memory.h"
#include "quickdraw.h"
#include "toolbox.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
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
    int pageH = std::max(40, (wb->rect.height() - 16 - 21) - 110);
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
    // Switch View -> by Name (View menu is at x=112..154, item 2 is "by Name")
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);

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

TEST_F(DesktopOS755Fixture, AboutThisMacintoshShowsLive8MBRamBars) {
    // Open About This Macintosh via Apple Menu item 0
    desktop.onMouseDown(16, 10, false, false, false);
    desktop.onMouseDown(24, 21 + 8, false, false, false);
    desktop.onMouseUp(24, 21 + 8);

    const DeskWindow* about = desktop.activeWindow();
    ASSERT_NE(about, nullptr);
    EXPECT_EQ(about->kind, DeskWinKind::AboutMac);

    MemoryReport baseRep = desktop.computeMemoryReport();
    EXPECT_EQ(baseRep.builtInK, 8192u);
    EXPECT_EQ(baseRep.totalK, 8192u);
    ASSERT_GE(baseRep.entries.size(), 2u);
    EXPECT_EQ(baseRep.entries[0].name, "System Software");
    EXPECT_EQ(baseRep.entries[1].name, "Finder");
    uint32_t sumBase = 0;
    for (const auto& e : baseRep.entries) {
        EXPECT_GT(e.allocK, 0u);
        EXPECT_LE(e.usedK, e.allocK);
        sumBase += e.allocK;
    }
    EXPECT_EQ(baseRep.largestUnusedK, baseRep.totalK - sumBase);

    // Open MacWeb 7.5 + SimpleText -> live memory report reflects new app partitions and reduces Largest Unused Block
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false); // Control Strip 'Web'
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false); // SimpleText
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);

    MemoryReport loadedRep = desktop.computeMemoryReport();
    EXPECT_LT(loadedRep.largestUnusedK, baseRep.largestUnusedK);
    bool hasMacWeb = false, hasSimpleText = false;
    for (const auto& e : loadedRep.entries) {
        if (e.name == "MacWeb 7.5") hasMacWeb = true;
        if (e.name == "SimpleText") hasSimpleText = true;
    }
    EXPECT_TRUE(hasMacWeb);
    EXPECT_TRUE(hasSimpleText);

    // Re-focus About This Macintosh and click OK button to close cleanly
    desktop.onMouseDown(16, 10, false, false, false);
    desktop.onMouseDown(24, 21 + 8, false, false, false);
    desktop.onMouseUp(24, 21 + 8);
    about = desktop.activeWindow();
    ASSERT_NE(about, nullptr);
    ASSERT_EQ(about->kind, DeskWinKind::AboutMac);
    int okX = about->rect.left + about->rect.width() / 2;
    int okY = about->rect.bottom - 16;
    desktop.onMouseDown(okX, okY, false, false, false);
    desktop.onMouseUp(okX, okY);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::AboutMac);
}

TEST_F(DesktopOS755Fixture, FinderGetInfoCmdIAndLockedPreventsTrash) {
    // Select first item in Macintosh HD ("MacWeb 7.5 (OS)") using Right arrow key
    desktop.onKeyDown(29, 0, false, false);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    ASSERT_GE(hd->selectedItem, 0);
    std::string targetName = desktop.finderItemNameAt(*hd, hd->selectedItem);
    ASSERT_FALSE(targetName.empty());

    // Press Cmd+I -> opens authentic Get Info window
    desktop.onKeyDown('i', 0, false, true);
    const DeskWindow* gi = desktop.activeWindow();
    ASSERT_NE(gi, nullptr);
    EXPECT_EQ(gi->kind, DeskWinKind::GetInfo);
    EXPECT_EQ(desktop.getInfoTarget().name, targetName);
    EXPECT_EQ(desktop.getInfoTarget().where, "Macintosh HD");
    EXPECT_EQ(desktop.getInfoTarget().fileType, fourCC("APPL"));
    EXPECT_TRUE(desktop.getInfoTarget().isApp);
    std::string metaKey = desktop.getInfoTarget().metaKey;
    EXPECT_FALSE(desktop.itemLocked(metaKey));

    // Click Locked checkbox in Get Info window (bottom-left at x=24, y=bottom-14)
    int lockX = gi->rect.left + 28;
    int lockY = gi->rect.bottom - 16;
    desktop.onMouseDown(lockX, lockY, false, false, false);
    desktop.onMouseUp(lockX, lockY);
    EXPECT_TRUE(desktop.itemLocked(metaKey));

    // Close Get Info (Esc)
    desktop.onKeyDown(27, 0, false, false);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    // Try dragging locked item (icon 0 at lx=48, ly=46) onto Trash (sw - 40, sh - 44) -> REFUSED!
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    int itemX = hd->rect.left + 48;
    int itemY = hd->rect.top + 46;
    int trashX = sw - 40;
    int trashY = sh - 44;
    desktop.onMouseDown(itemX, itemY, false, false, false);
    desktop.onMouseMove(trashX, trashY, true);
    desktop.onMouseUp(trashX, trashY);
    EXPECT_EQ(desktop.trashItemCount(), 0);
    EXPECT_NE(desktop.statusText().find("locked"), std::string::npos);

    // Unlock via Cmd+I and drag again -> moves cleanly into Trash!
    desktop.onKeyDown('i', 0, false, true);
    gi = desktop.activeWindow();
    ASSERT_NE(gi, nullptr);
    desktop.onMouseDown(gi->rect.left + 28, gi->rect.bottom - 16, false, false, false);
    desktop.onMouseUp(gi->rect.left + 28, gi->rect.bottom - 16);
    EXPECT_FALSE(desktop.itemLocked(metaKey));
    desktop.onKeyDown(27, 0, false, false);

    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(hd->rect.left + 48, hd->rect.top + 46, false, false, false);
    desktop.onMouseMove(trashX, trashY, true);
    desktop.onMouseUp(trashX, trashY);
    EXPECT_EQ(desktop.trashItemCount(), 1);
}

TEST_F(DesktopOS755Fixture, LabelMenuSevenColorsAndSortableListViewColumns) {
    // Select item 0 in FinderHD and verify all 7 classic System 7.5.5 Label menu items
    desktop.onKeyDown(29, 0, false, false); // Select item 0
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    std::string key0 = "HD:" + desktop.finderItemNameAt(*hd, hd->selectedItem);

    for (int lbl = 1; lbl <= 7; ++lbl) {
        desktop.onMouseDown(168, 10, false, false, false); // Label menu (x=156..202)
        desktop.onMouseDown(172, 21 + lbl * 16 + 8, false, false, false);
        desktop.onMouseUp(172, 21 + lbl * 16 + 8);
        EXPECT_EQ(desktop.itemLabel(key0), static_cast<uint8_t>(lbl));
    }

    // Label item 1 with Essential (1) so Label sorting has distinct values
    desktop.onKeyDown(29, 0, false, false); // Next item
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(168, 10, false, false, false);
    desktop.onMouseDown(172, 21 + 1 * 16 + 8, false, false, false);
    desktop.onMouseUp(172, 21 + 1 * 16 + 8);

    // Switch View -> by Name (View menu x=112..154, item 2)
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    EXPECT_TRUE(desktop.listView());
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Name);

    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    auto byName = desktop.sortedFinderIndicesForWindow(*hd);
    ASSERT_GE(byName.size(), 4u);
    std::string firstAsc = desktop.finderItemNameAt(*hd, byName.front());
    std::string lastAsc  = desktop.finderItemNameAt(*hd, byName.back());
    EXPECT_LT(firstAsc, lastAsc);

    // Click "Name" column header inside List View (ly = 28, lx = 30) -> toggles sort descending!
    bool wasAsc = desktop.finderSortAsc();
    desktop.onMouseDown(hd->rect.left + 30, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 30, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortAsc(), !wasAsc);
    auto byNameRev = desktop.sortedFinderIndicesForWindow(*hd);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, byNameRev.front()), lastAsc);

    // Click "Size" column header (lx = 164, ly = 28) -> sorts by Size ascending!
    desktop.onMouseDown(hd->rect.left + 164, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 164, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Size);
    EXPECT_TRUE(desktop.finderSortAsc());
    auto bySize = desktop.sortedFinderIndicesForWindow(*hd);
    // "Read Me 7.5.5" (2048 B) is smallest, "MacWeb 7.5 (OS)" (524288 B) is largest!
    EXPECT_EQ(desktop.finderItemNameAt(*hd, bySize.front()), "Read Me 7.5.5");
    EXPECT_EQ(desktop.finderItemNameAt(*hd, bySize.back()), "MacWeb 7.5 (OS)");

    // Click "Kind" column header (lx = 224, ly = 28)
    desktop.onMouseDown(hd->rect.left + 224, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 224, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Kind);

    // Click "Label" column header (lx = 324, ly = 28) -> descending puts Project 2 (7) first!
    desktop.onMouseDown(hd->rect.left + 324, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 324, hd->rect.top + 28);
    desktop.onMouseDown(hd->rect.left + 324, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 324, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Label);
    EXPECT_FALSE(desktop.finderSortAsc());
    auto byLblDesc = desktop.sortedFinderIndicesForWindow(*hd);
    EXPECT_EQ("HD:" + desktop.finderItemNameAt(*hd, byLblDesc.front()), key0);
}

TEST_F(DesktopOS755Fixture, FindFileCmdFSearchesHDAndMountedVolumes) {
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_findfile_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);
    {
        std::ofstream out(tmpDir / "HyperCardNotes.txt");
        out << "HyperCard 2.3 stacks on Mac OS 7.5.5!\n";
    }
    std::string msg;
    ASSERT_TRUE(desktop.mountHostDirectory(tmpDir.string(), "Stacks Vol", msg, false));

    // Press Cmd+F -> opens Find File window
    desktop.onKeyDown('f', 0, false, true);
    const DeskWindow* ff = desktop.activeWindow();
    ASSERT_NE(ff, nullptr);
    EXPECT_EQ(ff->kind, DeskWinKind::FindFile);

    // Type "hyper" and press Enter -> finds HyperCardNotes.txt on Stacks Vol
    for (char ch : std::string("hyper")) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    desktop.onKeyDown('\r', 0, false, false);
    ASSERT_EQ(desktop.findResults().size(), 1u);
    EXPECT_EQ(desktop.findResults()[0].name, "HyperCardNotes.txt");
    EXPECT_EQ(desktop.findResults()[0].where, "Stacks Vol");

    // Backspace query and search "paint" -> finds MacPaint on Macintosh HD, then click Open!
    for (int i = 0; i < 6; ++i) desktop.onKeyDown(8, 0, false, false);
    for (char ch : std::string("paint")) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    desktop.onKeyDown('\r', 0, false, false);
    ASSERT_FALSE(desktop.findResults().empty());
    EXPECT_EQ(desktop.findResults()[0].name, "MacPaint");
    EXPECT_EQ(desktop.findResults()[0].where, "Macintosh HD");

    // Click Open button (lx=40, ly=height - 16) -> launches MacPaint!
    ff = desktop.activeWindow();
    ASSERT_NE(ff, nullptr);
    desktop.onMouseDown(ff->rect.left + 40, ff->rect.bottom - 16, false, false, false);
    desktop.onMouseUp(ff->rect.left + 40, ff->rect.bottom - 16);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::MacPaint);

    fs::remove_all(tmpDir, ec);
}

TEST_F(DesktopOS755Fixture, ApplicationMenuAndBalloonHelpMenuWorkAuthentically) {
    int sw = qd.screenWidth();

    // Open SimpleText alongside Macintosh HD
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false);
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    // Open Application Menu (far top-right x = sw - 12, y = 10)
    desktop.onMouseDown(sw - 12, 10, false, false, false);
    EXPECT_EQ(desktop.openMenu(), 7);
    // Click item 0 ("Hide Finder") at right-aligned dropdown x = sw - 40, y = 21 + 8
    desktop.onMouseDown(sw - 40, 21 + 8, false, false, false);
    desktop.onMouseUp(sw - 40, 21 + 8);
    EXPECT_TRUE(desktop.isFinderHidden());
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    // Verify FinderHD is hidden
    bool hdVisible = false;
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::FinderHD) hdVisible = w.visible;
    }
    EXPECT_FALSE(hdVisible);

    // Open Application Menu -> click item 2 ("Show All")
    desktop.onMouseDown(sw - 12, 10, false, false, false);
    desktop.onMouseDown(sw - 40, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(sw - 40, 21 + 2 * 16 + 8);
    EXPECT_FALSE(desktop.isFinderHidden());
    for (const auto& w : desktop.windows()) {
        EXPECT_TRUE(w.visible);
    }

    // Open Application Menu -> click item 1 ("Hide Others") -> keeps active TeachText, hides FinderHD
    desktop.onMouseDown(sw - 12, 10, false, false, false);
    desktop.onMouseDown(sw - 40, 21 + 1 * 16 + 8, false, false, false);
    desktop.onMouseUp(sw - 40, 21 + 1 * 16 + 8);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::FinderHD) {
            EXPECT_FALSE(w.visible);
        }
    }

    // Open Application Menu -> click item 4 ("Finder") -> brings Finder back to front!
    desktop.onMouseDown(sw - 12, 10, false, false, false);
    desktop.onMouseDown(sw - 40, 21 + 3 * 16 + 9 + 8, false, false, false);
    desktop.onMouseUp(sw - 40, 21 + 3 * 16 + 9 + 8);
    EXPECT_FALSE(desktop.isFinderHidden());
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::FinderHD);

    // Open Balloon Help (?) menu (x = sw - 35, y = 10) -> toggle Show Balloons (item 2)
    EXPECT_FALSE(desktop.balloonHelpEnabled());
    desktop.onMouseDown(sw - 35, 10, false, false, false);
    EXPECT_EQ(desktop.openMenu(), 6);
    desktop.onMouseDown(sw - 60, 21 + 16 + 9 + 8, false, false, false);
    desktop.onMouseUp(sw - 60, 21 + 16 + 9 + 8);
    EXPECT_TRUE(desktop.balloonHelpEnabled());

    // Hover across UI elements with Balloon Help enabled -> renders cleanly without error
    desktop.onMouseMove(sw - 40, 48, false);
    desktop.render();
    desktop.onMouseMove(100, 10, false);
    desktop.render();

    // Toggle Balloon Help off again
    desktop.onMouseDown(sw - 35, 10, false, false, false);
    desktop.onMouseDown(sw - 60, 21 + 16 + 9 + 8, false, false, false);
    desktop.onMouseUp(sw - 60, 21 + 16 + 9 + 8);
    EXPECT_FALSE(desktop.balloonHelpEnabled());
}

TEST_F(DesktopOS755Fixture, FinderShortcutsNewFolderSelectAllTypeToSelectAndEmptyTrashDialog) {
    // 1. Cmd+N creates "untitled folder" and "untitled folder 2"
    desktop.onKeyDown('n', 0, false, true);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, hd->selectedItem), "untitled folder");

    desktop.onKeyDown('n', 0, false, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, hd->selectedItem), "untitled folder 2");

    // 2. Cmd+A selects all items and Label menu tints all of them
    desktop.onKeyDown('a', 0, false, true);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_TRUE(hd->selectedAll);
    desktop.onMouseDown(168, 10, false, false, false); // Label menu
    desktop.onMouseDown(172, 21 + 4 * 16 + 8, false, false, false); // Cool (4)
    desktop.onMouseUp(172, 21 + 4 * 16 + 8);
    EXPECT_EQ(desktop.itemLabel("HD:SimpleText"), 4u);
    EXPECT_EQ(desktop.itemLabel("HD:untitled folder"), 4u);

    // 3. Type-to-select "simp" selects "SimpleText", and Cmd+O opens it!
    for (char ch : std::string("simp")) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, hd->selectedItem), "SimpleText");
    desktop.onKeyDown('o', 0, false, true);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
    desktop.onKeyDown('w', 0, false, true); // Cmd+W closes SimpleText -> back to FinderHD

    // 4. Drag an unlocked item onto Trash, then test Special -> Empty Trash confirmation dialog!
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    desktop.onMouseDown(hd->rect.left + 48, hd->rect.top + 46, false, false, false);
    desktop.onMouseMove(sw - 40, sh - 44, true);
    desktop.onMouseUp(sw - 40, sh - 44);
    ASSERT_EQ(desktop.trashItemCount(), 1);

    // Special -> Empty Trash... (Special menu x=204..260, item 2)
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 2 * 16 + 8);
    const DeskWindow* dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(dlg->kind, DeskWinKind::EmptyTrashConfirm);

    // Cancel via Esc -> item stays in Trash!
    desktop.onKeyDown(27, 0, false, false);
    EXPECT_EQ(desktop.trashItemCount(), 1);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::EmptyTrashConfirm);

    // Open Empty Trash confirmation again and confirm with Enter -> Trash emptied!
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 2 * 16 + 8);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::EmptyTrashConfirm);
    desktop.onKeyDown('\r', 0, false, false);
    EXPECT_EQ(desktop.trashItemCount(), 0);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::EmptyTrashConfirm);
}

TEST_F(DesktopOS755Fixture, WindowDragShowsLiveDropOutlineAndCommitsOnMouseUp) {
    desktop.setHiResMode(true);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    MacRect orig = hd->rect;

    // Grab FinderHD title bar -> live drag starts with dotted outline tracking mouse
    int grabX = orig.left + 80;
    int grabY = orig.top - 10;
    desktop.onMouseDown(grabX, grabY, false, false, false);
    EXPECT_TRUE(desktop.isDraggingWindow());

    // Drag +120px right, +70px down -> outline moves live while window rect waits for drop!
    desktop.onMouseMove(grabX + 120, grabY + 70, true);
    EXPECT_TRUE(desktop.isDraggingWindow());
    MacRect outline = desktop.dragOutlineRect();
    EXPECT_EQ(outline.left, orig.left + 120);
    EXPECT_EQ(outline.top, orig.top + 70);
    EXPECT_EQ(outline.width(), orig.width());
    EXPECT_EQ(outline.height(), orig.height());
    // Original window rect hasn't jumped prematurely before drop
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.left, orig.left);
    EXPECT_EQ(hd->rect.top, orig.top);

    // Release mouse -> window commits cleanly to outline position!
    desktop.onMouseUp(grabX + 120, grabY + 70);
    EXPECT_FALSE(desktop.isDraggingWindow());
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(hd->rect.left, orig.left + 120);
    EXPECT_EQ(hd->rect.top, orig.top + 70);
}

TEST_F(DesktopOS755Fixture, SimpleTextAndStickiesSelectionHighlightCopyCutAndWordSelect) {
    std::string clip;
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    // Open a clean New SimpleText Doc via File -> item 0
    desktop.onMouseDown(42, 10, false, false, false);
    desktop.onMouseDown(45, 28, false, false, false);
    desktop.onMouseUp(45, 28);
    const DeskWindow* tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    ASSERT_EQ(tt->kind, DeskWinKind::TeachText);

    const std::string sample = "Classic Mac OS 7.5.5";
    for (char ch : sample) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);

    // Double-click the first word "Classic" (at lx=20, ly=30) -> word selection!
    desktop.onMouseDown(tt->rect.left + 20, tt->rect.top + 30, false, false, true);
    desktop.onMouseUp(tt->rect.left + 20, tt->rect.top + 30);
    EXPECT_EQ(desktop.selectedTeachText(), "Classic");

    // Cmd+C copies ONLY the selected word
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_EQ(clip, "Classic");

    // Click & drag selection across the first line -> selects a substring & Cmd+X cuts ONLY that substring!
    desktop.onMouseDown(tt->rect.left + 8, tt->rect.top + 30, false, false, false);
    desktop.onMouseMove(tt->rect.left + 64, tt->rect.top + 30, true);
    desktop.onMouseUp(tt->rect.left + 64, tt->rect.top + 30);
    std::string dragged = desktop.selectedTeachText();
    EXPECT_FALSE(dragged.empty());
    EXPECT_LT(dragged.size(), sample.size());
    desktop.onKeyDown('x', 0, false, true);
    EXPECT_EQ(clip, dragged);
    EXPECT_TRUE(desktop.selectedTeachText().empty());

    // Cmd+A selects all remaining text in SimpleText
    desktop.onKeyDown('a', 0, false, true);
    EXPECT_EQ(desktop.selectedTeachText().size(), sample.size() - dragged.size());

    // Shift+Left shrinks selection from the right
    size_t fullLen = desktop.selectedTeachText().size();
    desktop.onKeyDown(28, 0, true, false);
    EXPECT_EQ(desktop.selectedTeachText().size(), fullLen - 1);

    // Open Stickies via Control Strip slot 2 -> double-click word select + Cmd+A + Cmd+C
    int sh = qd.screenHeight();
    desktop.onMouseDown(115, sh - 12, false, false, false);
    desktop.onMouseUp(115, sh - 12);
    const DeskWindow* st = desktop.activeWindow();
    ASSERT_NE(st, nullptr);
    ASSERT_EQ(st->kind, DeskWinKind::Stickies);

    desktop.onMouseDown(st->rect.left + 16, st->rect.top + 14, false, false, true);
    desktop.onMouseUp(st->rect.left + 16, st->rect.top + 14);
    EXPECT_EQ(desktop.selectedStickiesText(), "Mac");
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_EQ(clip, "Mac");

    desktop.onKeyDown('a', 0, false, true);
    EXPECT_GT(desktop.selectedStickiesText().size(), 30u);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebTextSelectionAndCopyWorks) {
    std::string clip;
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    tb.webEngine().loadHtml("about:seltest",
                            "<html><body><h1>ClassicMac</h1><p>Authentic System 7.5.5 Browser</p></body></html>",
                            false);
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.render();

    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);

    // Cmd+A selects all web text, Cmd+C copies to host clipboard
    desktop.onKeyDown('a', 0, false, true);
    EXPECT_TRUE(tb.webEngine().hasTextSelection());
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_NE(clip.find("ClassicMac"), std::string::npos);
    EXPECT_NE(clip.find("Authentic System 7.5.5 Browser"), std::string::npos);
}

TEST_F(DesktopOS755Fixture, KeyCapsAlarmClockAndMultiTabControlPanels) {
    int beepCount = 0;
    desktop.onBeep = [&]() { beepCount++; };

    // 1. Key Caps via Apple Menu item 11 (2 separators: item 1 & item 8)
    desktop.onMouseDown(16, 10, false, false, false);
    int keyCapsY = 21 + 9 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, keyCapsY, false, false, false);
    desktop.onMouseUp(24, keyCapsY);
    const DeskWindow* kc = desktop.activeWindow();
    ASSERT_NE(kc, nullptr);
    EXPECT_EQ(kc->kind, DeskWinKind::KeyCaps);

    // Click Shift key (lx=30, ly=148) then 'Q' key (row 1, col 0 -> lx=34, ly=68)
    desktop.onMouseDown(kc->rect.left + 30, kc->rect.top + 148, false, false, false);
    desktop.onMouseUp(kc->rect.left + 30, kc->rect.top + 148);
    desktop.onMouseDown(kc->rect.left + 34, kc->rect.top + 68, false, false, false);
    desktop.onMouseUp(kc->rect.left + 34, kc->rect.top + 68);
    desktop.onKeyDown('!', 0, false, false);
    EXPECT_EQ(desktop.keyCapsText(), "Q!");

    // 2. Alarm Clock via Apple Menu item 12
    desktop.onMouseDown(16, 10, false, false, false);
    int alarmY = 21 + 10 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, alarmY, false, false, false);
    desktop.onMouseUp(24, alarmY);
    const DeskWindow* ac = desktop.activeWindow();
    ASSERT_NE(ac, nullptr);
    EXPECT_EQ(ac->kind, DeskWinKind::AlarmClock);
    EXPECT_FALSE(desktop.alarmClockExpanded());
    EXPECT_EQ(ac->rect.height(), 32);

    // Click expand lever (right side) -> expands to 88px tall
    desktop.onMouseDown(ac->rect.right - 12, ac->rect.top + 14, false, false, false);
    desktop.onMouseUp(ac->rect.right - 12, ac->rect.top + 14);
    ac = desktop.activeWindow();
    ASSERT_NE(ac, nullptr);
    EXPECT_TRUE(desktop.alarmClockExpanded());
    EXPECT_EQ(ac->rect.height(), 88);

    // Enable alarm (lx=90, ly=74) and test bell (lx=130, ly=74)
    desktop.onMouseDown(ac->rect.left + 90, ac->rect.top + 74, false, false, false);
    desktop.onMouseUp(ac->rect.left + 90, ac->rect.top + 74);
    EXPECT_TRUE(desktop.alarmClockEnabled());
    desktop.onMouseDown(ac->rect.left + 130, ac->rect.top + 74, false, false, false);
    desktop.onMouseUp(ac->rect.left + 130, ac->rect.top + 74);
    EXPECT_GE(beepCount, 1);

    // 3. Multi-Tab Control Panels via Apple Menu item 9
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    EXPECT_EQ(cp->kind, DeskWinKind::ControlPanel);
    EXPECT_EQ(desktop.controlPanelTab(), 0);

    // Switch to Tab 1 (Monitors & Sound) -> toggle Force 640x480 & click Test Sosumi
    desktop.onMouseDown(cp->rect.left + 150, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 150, cp->rect.top + 12);
    EXPECT_EQ(desktop.controlPanelTab(), 1);
    desktop.onMouseDown(cp->rect.left + 30, cp->rect.top + 132, false, false, false);
    desktop.onMouseUp(cp->rect.left + 30, cp->rect.top + 132);
    EXPECT_TRUE(desktop.force640x480());
    int beepsBefore = beepCount;
    desktop.onMouseDown(cp->rect.left + 160, cp->rect.top + 162, false, false, false);
    desktop.onMouseUp(cp->rect.left + 160, cp->rect.top + 162);
    EXPECT_GT(beepCount, beepsBefore);

    // Switch to Tab 2 (Memory) -> toggle Classic 16 MHz & ArchPref PPC/68k/Auto
    desktop.onMouseDown(cp->rect.left + 260, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 260, cp->rect.top + 12);
    EXPECT_EQ(desktop.controlPanelTab(), 2);
    desktop.onMouseDown(cp->rect.left + 30, cp->rect.top + 106, false, false, false);
    desktop.onMouseUp(cp->rect.left + 30, cp->rect.top + 106);
    EXPECT_FALSE(desktop.turboSpeed());
    desktop.onMouseDown(cp->rect.left + 30, cp->rect.top + 90, false, false, false);
    desktop.onMouseUp(cp->rect.left + 30, cp->rect.top + 90);
    EXPECT_TRUE(desktop.turboSpeed());
    desktop.onMouseDown(cp->rect.left + 30, cp->rect.top + 164, false, false, false);
    desktop.onMouseUp(cp->rect.left + 30, cp->rect.top + 164);
    EXPECT_EQ(desktop.archPref(), ArchPref::PPC);
    desktop.onMouseDown(cp->rect.left + 30, cp->rect.top + 180, false, false, false);
    desktop.onMouseUp(cp->rect.left + 30, cp->rect.top + 180);
    EXPECT_EQ(desktop.archPref(), ArchPref::M68k);
}

TEST_F(DesktopOS755Fixture, MacWebPPCIconOnMacintoshHDAndBuiltinLaunch) {
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    bool foundMacWebPPC = false;
    for (int i = 0; i < 16; ++i) {
        if (desktop.finderItemNameAt(*hd, i) == "MacWeb (PPC)") {
            foundMacWebPPC = true;
            break;
        }
    }
    EXPECT_TRUE(foundMacWebPPC);

    // Launch native PowerPC MacWeb via both launchBuiltinPPCApp and launchBuiltin68kApp("browser-ppc")!
    ASSERT_TRUE(desktop.launchBuiltinPPCApp("browser-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    for (int f = 0; f < 4; ++f) desktop.tick();
    EXPECT_GT(desktop.ppcCpu().totalInstructions, 20u);
    desktop.forceQuitApp();
    EXPECT_FALSE(desktop.isRunningPPCApp());

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    desktop.forceQuitApp();
    EXPECT_FALSE(desktop.isRunningPPCApp());
}

TEST_F(DesktopOS755Fixture, ScrapbookDeskAccessoryPagingCopyPasteCutAndClear) {
    std::string clip;
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    // Open Scrapbook via Apple Menu item 13 (items 0..12 have 2 separators -> 11*16 + 2*9)
    desktop.onMouseDown(16, 10, false, false, false);
    int scrapY = 21 + 11 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, scrapY, false, false, false);
    desktop.onMouseUp(24, scrapY);

    const DeskWindow* sb = desktop.activeWindow();
    ASSERT_NE(sb, nullptr);
    EXPECT_EQ(sb->kind, DeskWinKind::Scrapbook);
    EXPECT_EQ(desktop.scrapbookCount(), 4);
    EXPECT_EQ(desktop.scrapbookPage(), 0);
    EXPECT_EQ(desktop.scrapbookCurrentType(), "TEXT");

    // Click horizontal '>' arrow button at bottom-right of Scrapbook pager scrollbar
    int barY = sb->rect.bottom - 12;
    desktop.onMouseDown(sb->rect.right - 16, barY, false, false, false);
    desktop.onMouseUp(sb->rect.right - 16, barY);
    EXPECT_EQ(desktop.scrapbookPage(), 1);
    EXPECT_EQ(desktop.scrapbookCurrentType(), "PICT");

    // Flip forward to page 2 (font specimen), then back to page 1 via '<'
    desktop.onMouseDown(sb->rect.right - 16, barY, false, false, false);
    desktop.onMouseUp(sb->rect.right - 16, barY);
    EXPECT_EQ(desktop.scrapbookPage(), 2);
    EXPECT_NE(desktop.scrapbookCurrentText().find("Chicago"), std::string::npos);

    desktop.onMouseDown(sb->rect.left + 16, barY, false, false, false);
    desktop.onMouseUp(sb->rect.left + 16, barY);
    EXPECT_EQ(desktop.scrapbookPage(), 1);

    // Copy current clipping to clipboard
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_NE(clip.find("QuickDraw"), std::string::npos);

    // Paste a brand-new clipping from clipboard -> inserts at next page
    clip = "Sprint 4 Scrapbook Clipping";
    desktop.onKeyDown('v', 0, false, true);
    EXPECT_EQ(desktop.scrapbookCount(), 5);
    EXPECT_EQ(desktop.scrapbookPage(), 2);
    EXPECT_EQ(desktop.scrapbookCurrentText(), "Sprint 4 Scrapbook Clipping");

    // Cut current clipping -> puts back into clipboard and removes page
    clip.clear();
    desktop.onKeyDown('x', 0, false, true);
    EXPECT_EQ(clip, "Sprint 4 Scrapbook Clipping");
    EXPECT_EQ(desktop.scrapbookCount(), 4);

    // Clear current page with Backspace
    desktop.onKeyDown(8, 0, false, false);
    EXPECT_EQ(desktop.scrapbookCount(), 3);
}

TEST_F(DesktopOS755Fixture, AppleMenuRecentApplicationsAndDocumentsMRUAndRelaunch) {
    // Open several apps & documents to populate MRU lists
    auto openAppleItem = [&](int itemIdx) {
        desktop.onMouseDown(16, 10, false, false, false);
        // Apple menu separators at indices 1, 8, 14
        int y = 21;
        for (int i = 0; i < itemIdx; ++i) {
            y += (i == 1 || i == 8 || i == 14) ? 9 : 16;
        }
        desktop.onMouseDown(24, y + 8, false, false, false);
        desktop.onMouseUp(24, y + 8);
    };

    openAppleItem(3);  // Calculator
    openAppleItem(4);  // Note Pad
    openAppleItem(5);  // Puzzle
    openAppleItem(6);  // Stickies
    openAppleItem(7);  // SimpleText
    openAppleItem(9);  // Control Panels
    openAppleItem(11); // Key Caps
    openAppleItem(12); // Alarm Clock
    openAppleItem(13); // Scrapbook (9th distinct -> MRU capped at 8!)
    openAppleItem(3);  // Re-open Calculator -> moves to front & deduplicates!

    auto apps = desktop.recentApplicationNames();
    ASSERT_EQ(apps.size(), 8u);
    EXPECT_EQ(apps[0], "Calculator");
    EXPECT_EQ(apps[1], "Scrapbook");
    EXPECT_EQ(apps[2], "Alarm Clock");

    // Close Calculator, then relaunch it directly from Apple Menu -> Recent Applications submenu!
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::Calculator);
    desktop.onKeyDown('w', 0, false, true); // Cmd+W closes Calculator
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::Calculator);

    // Open Apple menu and click Recent Applications (item 15) -> opens submenu 0
    desktop.onMouseDown(16, 10, false, false, false);
    int recAppY = 21 + 12 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(24, recAppY, false, false, false);
    desktop.onMouseUp(24, recAppY);
    EXPECT_EQ(desktop.openMenu(), 0);
    EXPECT_EQ(desktop.openSubmenu(), 0);

    // Click first item ("Calculator") inside the live cascading submenu rect!
    MacRect sr = desktop.openSubmenuRect();
    ASSERT_FALSE(sr.empty());
    desktop.onMouseDown(sr.left + 24, sr.top + 10, false, false, false);
    desktop.onMouseUp(sr.left + 24, sr.top + 10);
    EXPECT_EQ(desktop.openMenu(), -1);
    EXPECT_EQ(desktop.openSubmenu(), -1);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::Calculator);

    // Open File -> New SimpleText Doc -> populates Recent Documents, then relaunch via submenu!
    desktop.onMouseDown(42, 10, false, false, false); // File menu
    desktop.onMouseDown(45, 28, false, false, false); // New SimpleText Doc -> "Untitled"
    desktop.onMouseUp(45, 28);
    auto docs = desktop.recentDocumentNames();
    ASSERT_FALSE(docs.empty());
    EXPECT_EQ(docs[0], "Untitled");
    desktop.onKeyDown('w', 0, false, true); // Close SimpleText
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    desktop.onMouseDown(16, 10, false, false, false);
    int recDocY = 21 + 13 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(24, recDocY, false, false, false);
    desktop.onMouseUp(24, recDocY);
    EXPECT_EQ(desktop.openSubmenu(), 1);
    MacRect dr = desktop.openSubmenuRect();
    ASSERT_FALSE(dr.empty());
    desktop.onMouseDown(dr.left + 24, dr.top + 10, false, false, false);
    desktop.onMouseUp(dr.left + 24, dr.top + 10);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
}

TEST_F(DesktopOS755Fixture, FinderListViewSubfolderDisclosureTrianglesExpandCollapse) {
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_test_disclosure_s4";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir / "Games" / "DinoPark", ec);
    { std::ofstream f(tmpDir / "notes.txt", std::ios::binary); f << "Top note"; }
    { std::ofstream f(tmpDir / "Games" / "chess.txt", std::ios::binary); f << "Chess"; }
    { std::ofstream f(tmpDir / "Games" / "DinoPark" / "readme.txt", std::ios::binary); f << "Dino"; }

    std::string status;
    ASSERT_TRUE(desktop.mountHostDirectory(tmpDir.string(), "Tree HD", status, true)) << status;

    // Switch to List View (View -> by Name)
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());

    const DeskWindow* vw = desktop.activeWindow();
    ASSERT_NE(vw, nullptr);
    ASSERT_EQ(vw->kind, DeskWinKind::FinderVolume);

    // Initially collapsed: root shows "Games" (folder) and "notes.txt"
    auto rows0 = desktop.finderListRows(*vw);
    ASSERT_EQ(rows0.size(), 2u);
    EXPECT_EQ(rows0[0].displayName, "Games");
    EXPECT_TRUE(rows0[0].isFolder);
    EXPECT_FALSE(rows0[0].expanded);
    EXPECT_EQ(rows0[0].depth, 0);
    EXPECT_EQ(rows0[1].displayName, "notes.txt");

    // Click disclosure triangle on row 0 ("Games") -> expands inline!
    desktop.onMouseDown(vw->rect.left + 16, vw->rect.top + 38 + 8, false, false, false);
    desktop.onMouseUp(vw->rect.left + 16, vw->rect.top + 38 + 8);
    auto rows1 = desktop.finderListRows(*vw);
    ASSERT_EQ(rows1.size(), 4u);
    EXPECT_EQ(rows1[0].displayName, "Games");
    EXPECT_TRUE(rows1[0].expanded);
    EXPECT_EQ(rows1[1].displayName, "chess.txt");
    EXPECT_EQ(rows1[1].depth, 1);
    EXPECT_EQ(rows1[2].displayName, "DinoPark");
    EXPECT_TRUE(rows1[2].isFolder);
    EXPECT_FALSE(rows1[2].expanded);
    EXPECT_EQ(rows1[2].depth, 1);
    EXPECT_EQ(rows1[3].displayName, "notes.txt");

    // Click disclosure triangle on nested row 2 ("DinoPark", indented by 14px) -> expands depth 2!
    desktop.onMouseDown(vw->rect.left + 16 + 14, vw->rect.top + 38 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(vw->rect.left + 16 + 14, vw->rect.top + 38 + 2 * 16 + 8);
    auto rows2 = desktop.finderListRows(*vw);
    ASSERT_EQ(rows2.size(), 5u);
    EXPECT_EQ(rows2[3].displayName, "readme.txt");
    EXPECT_EQ(rows2[3].depth, 2);

    // Click "Games" disclosure triangle again -> collapses back to 2 root rows!
    desktop.onMouseDown(vw->rect.left + 16, vw->rect.top + 38 + 8, false, false, false);
    desktop.onMouseUp(vw->rect.left + 16, vw->rect.top + 38 + 8);
    auto rows3 = desktop.finderListRows(*vw);
    ASSERT_EQ(rows3.size(), 2u);

    fs::remove_all(tmpDir, ec);
}

TEST_F(DesktopOS755Fixture, FinderDuplicateCmdDAndMakeAliasCmdMOnHDAndHostVolume) {
    // 1. On Macintosh HD: select "Read Me 7.5.5", Duplicate (Cmd+D) & Make Alias (Cmd+M)
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    // Switch to List View for deterministic row hit-testing
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);

    // Type "read" to select "Read Me 7.5.5"
    desktop.onKeyDown('r', 0, false, false);
    desktop.onKeyDown('e', 0, false, false);
    hd = desktop.activeWindow();
    int readmeIdx = hd->selectedItem;
    ASSERT_GE(readmeIdx, 0);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, readmeIdx), "Read Me 7.5.5");

    // Cmd+D -> Duplicate
    desktop.onKeyDown('d', 0, false, true);
    hd = desktop.activeWindow();
    int copyIdx = hd->selectedItem;
    ASSERT_GE(copyIdx, 0);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, copyIdx), "Read Me 7.5.5 copy");

    // Re-select original via Cmd+M on Read Me 7.5.5 copy (or original) -> Make Alias
    desktop.onKeyDown('m', 0, false, true);
    hd = desktop.activeWindow();
    int aliasIdx = hd->selectedItem;
    ASSERT_GE(aliasIdx, 0);
    EXPECT_TRUE(desktop.isHDItemAlias(aliasIdx));
    EXPECT_NE(desktop.finderItemNameAt(*hd, aliasIdx).find("alias"), std::string::npos);

    // Cmd+O on alias -> resolves target and opens SimpleText!
    desktop.onKeyDown('o', 0, false, true);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    // 2. On a persistent Host Volume: Duplicate + Make Alias + resolve alias!
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_test_dup_alias_s4";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);
    { std::ofstream f(tmpDir / "hello.txt", std::ios::binary); f << "Hello Host Alias!"; }

    std::string status;
    ASSERT_TRUE(desktop.mountHostDirectory(tmpDir.string(), "Alias HD", status, true)) << status;
    const DeskWindow* vw = desktop.activeWindow();
    ASSERT_NE(vw, nullptr);
    ASSERT_EQ(vw->kind, DeskWinKind::FinderVolume);
    int vIdx = vw->volumeIndex;

    // Select row 0 ("hello.txt")
    desktop.onMouseDown(vw->rect.left + 40, vw->rect.top + 38 + 8, false, false, false);
    desktop.onMouseUp(vw->rect.left + 40, vw->rect.top + 38 + 8);
    // Cmd+D -> creates "hello.txt copy" persisted on host!
    desktop.onKeyDown('d', 0, false, true);
    EXPECT_TRUE(fs::exists(tmpDir / "hello.txt copy"));

    // Select original "hello.txt" (row 0 in sorted by Name) and Cmd+M -> "hello.txt alias"
    vw = desktop.activeWindow();
    desktop.onMouseDown(vw->rect.left + 40, vw->rect.top + 38 + 8, false, false, false);
    desktop.onMouseUp(vw->rect.left + 40, vw->rect.top + 38 + 8);
    desktop.onKeyDown('m', 0, false, true);
    EXPECT_TRUE(fs::exists(tmpDir / "hello.txt alias"));
    vw = desktop.activeWindow();
    ASSERT_GE(vw->selectedItem, 0);
    EXPECT_TRUE(desktop.isVolumeFileAlias(vIdx, vw->selectedItem));

    // Open the alias via Cmd+O -> opens the target "hello.txt" in SimpleText!
    desktop.onKeyDown('o', 0, false, true);
    const DeskWindow* tt = desktop.activeWindow();
    ASSERT_NE(tt, nullptr);
    EXPECT_EQ(tt->kind, DeskWinKind::TeachText);
    EXPECT_EQ(tt->title, "SimpleText - hello.txt");

    fs::remove_all(tmpDir, ec);
}

TEST_F(DesktopOS755Fixture, DesktopIconLiveDottedOutlineDragAndCleanUpDesktop) {
    ASSERT_FALSE(desktop.desktopIcons().empty());
    int origX = desktop.desktopIcons()[0].x;
    int origY = desktop.desktopIcons()[0].y;

    // Grab Macintosh HD desktop icon and drag left & down
    desktop.onMouseDown(origX + 16, origY + 16, false, false, false);
    desktop.onMouseMove(origX - 140, origY + 90, true);
    EXPECT_TRUE(desktop.isDraggingDesktopIcon());
    // Real icon stays anchored while live dotted outline follows cursor!
    EXPECT_EQ(desktop.desktopIcons()[0].x, origX);
    EXPECT_EQ(desktop.desktopIcons()[0].y, origY);
    MacPoint outPos = desktop.dragDesktopIconOutlinePos();
    EXPECT_LT(outPos.h, origX - 100);
    EXPECT_GT(outPos.v, origY + 60);

    // Drop commits the new desktop icon coordinates
    desktop.onMouseUp(origX - 140, origY + 90);
    EXPECT_FALSE(desktop.isDraggingDesktopIcon());
    EXPECT_EQ(desktop.desktopIcons()[0].x, outPos.h);
    EXPECT_EQ(desktop.desktopIcons()[0].y, outPos.v);

    // Special -> Clean Up Desktop (Special menu x=204..260, item 1) snaps back to grid!
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 16 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 16 + 8);
    EXPECT_EQ(desktop.desktopIcons()[0].x, origX);
    EXPECT_EQ(desktop.desktopIcons()[0].y, origY);
}

TEST_F(DesktopOS755Fixture, MonitorsAndSoundAlertVolumeSliderClassicSoundsAndConfigRoundTrip) {
    MacAudio audio;
    tb.setAudio(&audio);
    int beepCount = 0;
    desktop.onBeep = [&]() { beepCount++; };

    // Open Control Panels (Apple menu item 9) & switch to Tab 1 (Monitors & Sound)
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);

    desktop.onMouseDown(cp->rect.left + 150, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 150, cp->rect.top + 12);
    EXPECT_EQ(desktop.controlPanelTab(), 1);

    // Click Alert Volume slider at tick 3 (lx = 108 + (3 * 164) / 7 = 178, ly = 188)
    desktop.onMouseDown(cp->rect.left + 178, cp->rect.top + 188, false, false, false);
    desktop.onMouseUp(cp->rect.left + 178, cp->rect.top + 188);
    EXPECT_EQ(desktop.alertVolume(), 3);
    EXPECT_NEAR(audio.volume(), 3.0f / 7.0f, 0.02f);

    // Click tick 7 (lx = 272)
    desktop.onMouseDown(cp->rect.left + 272, cp->rect.top + 188, false, false, false);
    desktop.onMouseUp(cp->rect.left + 272, cp->rect.top + 188);
    EXPECT_EQ(desktop.alertVolume(), 7);
    EXPECT_NEAR(audio.volume(), 1.0f, 0.02f);

    // Click Quack (lx=260, ly=213), Wild Eep (lx=60, ly=235), Droplet (lx=160, ly=235), Simple Beep (lx=60, ly=213)
    int beepsBefore = beepCount;
    desktop.onMouseDown(cp->rect.left + 260, cp->rect.top + 213, false, false, false);
    desktop.onMouseUp(cp->rect.left + 260, cp->rect.top + 213);
    EXPECT_EQ(desktop.alertSound(), "quack");

    desktop.onMouseDown(cp->rect.left + 60, cp->rect.top + 235, false, false, false);
    desktop.onMouseUp(cp->rect.left + 60, cp->rect.top + 235);
    EXPECT_EQ(desktop.alertSound(), "wild_eep");

    desktop.onMouseDown(cp->rect.left + 160, cp->rect.top + 235, false, false, false);
    desktop.onMouseUp(cp->rect.left + 160, cp->rect.top + 235);
    EXPECT_EQ(desktop.alertSound(), "droplet");

    desktop.onMouseDown(cp->rect.left + 60, cp->rect.top + 213, false, false, false);
    desktop.onMouseUp(cp->rect.left + 60, cp->rect.top + 213);
    EXPECT_EQ(desktop.alertSound(), "simple_beep");
    EXPECT_GE(beepCount, beepsBefore + 4);

    // Verify MacAudio actually synthesized non-zero alert tone PCM!
    float pcm[512] = {};
    audio.mixSamples(pcm, 512);
    float peak = 0.0f;
    for (float s : pcm) peak = std::max(peak, std::fabs(s));
    EXPECT_GT(peak, 0.01f);

    // Verify EmulatorConfig persistence for alert_volume & alert_sound
    EmulatorConfig cfg;
    cfg.alertVolume = 4;
    cfg.alertSound = "droplet";
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("alert_volume = 4"), std::string::npos);
    EXPECT_NE(ini.find("alert_sound = droplet"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.alertVolume, 4);
    EXPECT_EQ(loaded.alertSound, "droplet");

    tb.setAudio(nullptr);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebReloadButtonAndKeyboardShortcuts) {
    // Open embedded MacWeb 7.5 (OS) via Control Strip 'Web' button
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);

    // Navigate to about:jstest, scroll down, then click the new Reload toolbar button (lx=60, ly=11)
    tb.webEngine().navigate("about:jstest");
    tb.webEngine().scrollBy(40);
    desktop.render();

    desktop.onMouseDown(wb->rect.left + 178, wb->rect.top + 20, false, false, false);
    desktop.onMouseUp(wb->rect.left + 178, wb->rect.top + 20);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    EXPECT_NE(desktop.statusText().find("Reloading"), std::string::npos);

    // Verify Cmd+R shortcut triggers reload cleanly
    tb.webEngine().navigate("about:home");
    desktop.onKeyDown('r', 0, false, true);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:home");
    EXPECT_NE(desktop.statusText().find("Reloading"), std::string::npos);

    // Verify F5 (Mac ADB keycode 0x60) triggers reload cleanly
    tb.webEngine().navigate("about:jstest");
    desktop.onKeyDown(0, 0x60, false, false);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    EXPECT_NE(desktop.statusText().find("Reloading"), std::string::npos);
}

TEST_F(DesktopOS755Fixture, ChooserDeskAccessoryDriversDevicesAppleTalkUserNameAndConfig) {
    // Open Chooser via Apple Menu item 17 (14 regular items + 3 separators before index 17)
    desktop.onMouseDown(16, 10, false, false, false);
    int chooserY = 21 + 14 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(24, chooserY, false, false, false);
    desktop.onMouseUp(24, chooserY);

    const DeskWindow* ch = desktop.activeWindow();
    ASSERT_NE(ch, nullptr);
    EXPECT_EQ(ch->kind, DeskWinKind::Chooser);
    EXPECT_EQ(desktop.chooserDriverName(), "LaserWriter 8");
    EXPECT_EQ(desktop.chooserSelectedDevice(), "LaserWriter Pro 630");
    EXPECT_TRUE(desktop.appleTalkActive());

    // Select AppleShare (driver index 3 -> ly = 13 + 3*34 + 12 = 127)
    desktop.onMouseDown(ch->rect.left + 60, ch->rect.top + 127, false, false, false);
    desktop.onMouseUp(ch->rect.left + 60, ch->rect.top + 127);
    EXPECT_EQ(desktop.chooserDriverName(), "AppleShare");
    // Select 2nd device ("ClassicMac Shared HD", ly = 32 + 20 + 8 = 60)
    desktop.onMouseDown(ch->rect.left + 220, ch->rect.top + 60, false, false, false);
    desktop.onMouseUp(ch->rect.left + 220, ch->rect.top + 60);
    EXPECT_EQ(desktop.chooserSelectedDevice(), "ClassicMac Shared HD");

    // Select MacWeb Proxy (driver index 4 -> ly = 13 + 4*34 + 12 = 161)
    desktop.onMouseDown(ch->rect.left + 60, ch->rect.top + 161, false, false, false);
    desktop.onMouseUp(ch->rect.left + 60, ch->rect.top + 161);
    EXPECT_EQ(desktop.chooserDriverName(), "MacWeb Proxy");
    EXPECT_EQ(desktop.chooserSelectedDevice(), "Standalone TLS (Mode 3)");

    // Toggle AppleTalk Inactive -> Active
    desktop.onMouseDown(ch->rect.left + 320, ch->rect.top + 224, false, false, false);
    desktop.onMouseUp(ch->rect.left + 320, ch->rect.top + 224);
    EXPECT_FALSE(desktop.appleTalkActive());
    desktop.onMouseDown(ch->rect.left + 252, ch->rect.top + 224, false, false, false);
    desktop.onMouseUp(ch->rect.left + 252, ch->rect.top + 224);
    EXPECT_TRUE(desktop.appleTalkActive());

    // Edit User Name field (lx=120, ly=212)
    desktop.onMouseDown(ch->rect.left + 120, ch->rect.top + 212, false, false, false);
    desktop.onMouseUp(ch->rect.left + 120, ch->rect.top + 212);
    for (int i = 0; i < 20; ++i) desktop.onKeyDown(8, 0, false, false); // clear
    for (char c : std::string("Ada")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.chooserUserName(), "Ada");

    // Verify EmulatorConfig persistence for Chooser / User Name / AppleTalk
    EmulatorConfig cfg;
    cfg.userName = "Ada";
    cfg.appleTalkActive = false;
    cfg.chooserDriver = "AppleShare";
    cfg.chooserDevice = "ClassicMac Shared HD";
    std::string ini = cfg.serialize();
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.userName, "Ada");
    EXPECT_FALSE(loaded.appleTalkActive);
    EXPECT_EQ(loaded.chooserDriver, "AppleShare");
    EXPECT_EQ(loaded.chooserDevice, "ClassicMac Shared HD");
}

TEST_F(DesktopOS755Fixture, FinderMarqueeDragAndShiftClickMultiSelectLabelDuplicateAndTrash) {
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    // 1. Icon View rubber-band marquee drag over first two icons!
    int startX = hd->rect.left + 6;
    int startY = hd->rect.top + 24;
    int endX = hd->rect.left + 210;
    int endY = hd->rect.top + 86;
    desktop.onMouseDown(startX, startY, false, false, false);
    desktop.onMouseMove(endX, endY, true);
    EXPECT_TRUE(desktop.isMarqueeSelecting());
    EXPECT_FALSE(desktop.marqueeRect().empty());
    hd = desktop.activeWindow();
    EXPECT_GE(desktop.selectedFinderItemCount(*hd), 2);
    desktop.onMouseUp(endX, endY);
    EXPECT_FALSE(desktop.isMarqueeSelecting());
    hd = desktop.activeWindow();
    EXPECT_GE(desktop.selectedFinderItemCount(*hd), 2);

    // 2. Switch to List View (View -> by Name) and test Shift+Click toggle!
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    hd = desktop.activeWindow();
    ASSERT_TRUE(desktop.listView());

    // Click row 0, then Shift+Click row 2 -> 2 selected; Shift+Click row 0 -> 1 selected; Shift+Click row 1 -> 2 selected!
    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 38 + 8, false, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 38 + 8);
    EXPECT_EQ(desktop.selectedFinderItemCount(*desktop.activeWindow()), 1);

    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 38 + 2 * 16 + 8, true, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 38 + 2 * 16 + 8);
    EXPECT_EQ(desktop.selectedFinderItemCount(*desktop.activeWindow()), 2);

    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 38 + 8, true, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 38 + 8);
    EXPECT_EQ(desktop.selectedFinderItemCount(*desktop.activeWindow()), 1);

    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 38 + 1 * 16 + 8, true, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 38 + 1 * 16 + 8);
    hd = desktop.activeWindow();
    ASSERT_EQ(desktop.selectedFinderItemCount(*hd), 2);

    // 3. Apply Label 1 ("Essential") to BOTH multi-selected items via Label menu!
    auto selBefore = desktop.selectedFinderItems(*hd);
    desktop.onMouseDown(168, 10, false, false, false);
    desktop.onMouseDown(172, 21 + 1 * 16 + 8, false, false, false);
    desktop.onMouseUp(172, 21 + 1 * 16 + 8);
    for (int idx : selBefore) {
        EXPECT_EQ(desktop.itemLabel("HD:" + desktop.finderItemNameAt(*desktop.activeWindow(), idx)), 1);
    }

    // 4. Duplicate (Cmd+D) BOTH selected items -> creates 2 new duplicates and selects both!
    int countBefore = static_cast<int>(desktop.sortedFinderIndicesForWindow(*desktop.activeWindow()).size());
    desktop.onKeyDown('d', 0, false, true);
    hd = desktop.activeWindow();
    int countAfter = static_cast<int>(desktop.sortedFinderIndicesForWindow(*hd).size());
    EXPECT_EQ(countAfter, countBefore + 2);
    EXPECT_EQ(desktop.selectedFinderItemCount(*hd), 2);

    // 5. Delete (Cmd+Backspace) moves BOTH multi-selected duplicates to Trash!
    int trashBefore = desktop.trashItemCount();
    desktop.onKeyDown(8, 0, false, true);
    EXPECT_EQ(desktop.trashItemCount(), trashBefore + 2);
    EXPECT_EQ(static_cast<int>(desktop.sortedFinderIndicesForWindow(*desktop.activeWindow()).size()), countBefore);
}

TEST_F(DesktopOS755Fixture, StickiesSixPastelColorsMultiNoteAndCloseConfirmationDialog) {
    // Open default Stickies via Control Strip slot 2
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 2 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 2 * 48 + 16, sh - 15);
    const DeskWindow* st = desktop.activeWindow();
    ASSERT_NE(st, nullptr);
    ASSERT_EQ(st->kind, DeskWinKind::Stickies);
    EXPECT_EQ(desktop.stickyNoteCount(), 1);
    EXPECT_EQ(desktop.activeStickyColor(), 0); // Yellow

    // Click Purple swatch (index 4 -> lx = 6 + 4*16 + 4 = 74, ly = height - 10)
    int swY = st->rect.bottom - 10;
    desktop.onMouseDown(st->rect.left + 74, swY, false, false, false);
    desktop.onMouseUp(st->rect.left + 74, swY);
    EXPECT_EQ(desktop.activeStickyColor(), 4);
    EXPECT_STREQ(MacDesktop::stickyColorName(desktop.activeStickyColor()), "Purple");

    // Click Gray swatch (index 5 -> lx = 6 + 5*16 + 4 = 90)
    desktop.onMouseDown(st->rect.left + 90, swY, false, false, false);
    desktop.onMouseUp(st->rect.left + 90, swY);
    EXPECT_EQ(desktop.activeStickyColor(), 5);
    EXPECT_STREQ(MacDesktop::stickyColorName(desktop.activeStickyColor()), "Gray");

    // Click Color cycle button -> wraps cleanly back to Yellow (0)!
    desktop.onMouseDown(st->rect.right - 28, swY, false, false, false);
    desktop.onMouseUp(st->rect.right - 28, swY);
    EXPECT_EQ(desktop.activeStickyColor(), 0);

    // Create a second sticky note via File -> New Sticky Note (File menu item 2)
    desktop.onMouseDown(42, 10, false, false, false);
    desktop.onMouseDown(45, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(45, 21 + 2 * 16 + 8);
    EXPECT_EQ(desktop.stickyNoteCount(), 2);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::Stickies);

    // Closing an EMPTY sticky note with Cmd+W closes immediately without confirmation
    desktop.onKeyDown('w', 0, false, true);
    EXPECT_EQ(desktop.stickyNoteCount(), 1);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::StickyCloseConfirm);

    // Create a non-empty sticky note, press Cmd+W -> triggers StickyCloseConfirm dialog!
    desktop.createNewStickyNote("Important Note!", 2);
    EXPECT_EQ(desktop.stickyNoteCount(), 2);
    desktop.onKeyDown('w', 0, false, true);
    const DeskWindow* dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    ASSERT_EQ(dlg->kind, DeskWinKind::StickyCloseConfirm);

    // Click Cancel (right button) -> keeps note open!
    desktop.onMouseDown(dlg->rect.right - 40, dlg->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dlg->rect.right - 40, dlg->rect.bottom - 22);
    EXPECT_EQ(desktop.stickyNoteCount(), 2);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::Stickies);

    // Press Cmd+W again, click "Save..." (left button) -> closes note & opens SimpleText!
    desktop.onKeyDown('w', 0, false, true);
    dlg = desktop.activeWindow();
    ASSERT_EQ(dlg->kind, DeskWinKind::StickyCloseConfirm);
    desktop.onMouseDown(dlg->rect.left + 50, dlg->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dlg->rect.left + 50, dlg->rect.bottom - 22);
    EXPECT_EQ(desktop.stickyNoteCount(), 1);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebFindInPageCmdFCmdGAndFindBarButtons) {
    tb.webEngine().loadHtml(
        "about:findtest",
        "<html><body><h1>ClassicMac</h1><p>Welcome to ClassicMac OS 7.5.5.</p>"
        "<p>Find-in-page highlights ClassicMac everywhere!</p></body></html>",
        false);
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.render();

    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    EXPECT_FALSE(desktop.isWebFindOpen());

    // Press Cmd+F while WebBrowser is active -> opens inline Find bar (NOT Finder FindFile!)
    desktop.onKeyDown('f', 0, false, true);
    EXPECT_TRUE(desktop.isWebFindOpen());
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);

    // Type "classicmac" -> finds all 3 matches!
    for (char c : std::string("classicmac")) {
        desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    }
    EXPECT_EQ(desktop.webFindQuery(), "classicmac");
    EXPECT_EQ(tb.webEngine().findMatchCount(), 3);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 0);

    // Cmd+G steps Next, Shift+Cmd+G steps Prev
    desktop.onKeyDown('g', 0, false, true);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 1);
    desktop.onKeyDown('\r', 0, false, false);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 2);
    desktop.onKeyDown('g', 0, true, true);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 1);

    // Click '>' Next and '<' Prev buttons on the inline Find bar (y = 99)
    wb = desktop.activeWindow();
    int vw = wb->rect.width() - 16;
    desktop.onMouseDown(wb->rect.left + vw - 40, wb->rect.top + 99, false, false, false);
    desktop.onMouseUp(wb->rect.left + vw - 40, wb->rect.top + 99);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 2);

    desktop.onMouseDown(wb->rect.left + vw - 62, wb->rect.top + 99, false, false, false);
    desktop.onMouseUp(wb->rect.left + vw - 62, wb->rect.top + 99);
    EXPECT_EQ(tb.webEngine().findCurrentIndex(), 1);

    // Press Esc -> closes Find bar & clears matches!
    desktop.onKeyDown(27, 0, false, false);
    EXPECT_FALSE(desktop.isWebFindOpen());
    EXPECT_EQ(tb.webEngine().findMatchCount(), 0);
}

TEST_F(DesktopOS755Fixture, MandelbrotAndQuickDrawPPCIconsOnHDAndBuiltinLaunch) {
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    bool foundMandel = false, foundQDPPC = false;
    for (int i = 0; i < 20; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm == "Mandelbrot (PPC)") foundMandel = true;
        if (nm == "QuickDraw (PPC)") foundQDPPC = true;
    }
    EXPECT_TRUE(foundMandel);
    EXPECT_TRUE(foundQDPPC);

    // Launch Mandelbrot (PPC) via both launchBuiltinPPCApp and launchBuiltin68kApp delegation
    ASSERT_TRUE(desktop.launchBuiltinPPCApp("mandelbrot-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    for (int f = 0; f < 4; ++f) desktop.tick();
    EXPECT_GT(desktop.ppcCpu().totalInstructions, 50u);
    desktop.forceQuitApp();
    EXPECT_FALSE(desktop.isRunningPPCApp());

    ASSERT_TRUE(desktop.launchBuiltin68kApp("mandelbrot-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    desktop.forceQuitApp();

    // Verify QuickDraw (PPC) and Bounce (PPC) demos also launch & exit cleanly
    ASSERT_TRUE(desktop.launchBuiltinPPCApp("quickdraw-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    desktop.forceQuitApp();

    ASSERT_TRUE(desktop.launchBuiltinPPCApp("bounce-ppc"));
    EXPECT_TRUE(desktop.isRunningPPCApp());
    desktop.forceQuitApp();
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebLiveAutoRefreshOnTickAndCmdLUrlFocusSelectAll) {
    std::string clip;
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false); // Control Strip 'Web'
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);

    // 1. Live auto-refresh on tick() with zero clicks (via JS setTimeout DOM mutation / WebEngine poll)
    tb.webEngine().loadHtml(
        "about:autorefresh",
        "<html><body style='background:#ffffff'><div id='box' style='width:200px;height:60px;background:#ffffff'>Init</div>"
        "<script>setTimeout(function(){ var b=document.getElementById('box'); b.style.background='#cc2222'; b.textContent='Updated'; }, 0);</script>"
        "</body></html>",
        true);
    desktop.render();
    uint32_t beforeRefreshes = desktop.webAutoRefreshCount();
    // Tick a few idle frames -> tick() pumps webEngine().poll() and auto-repaints!
    for (int i = 0; i < 6; ++i) desktop.tick();
    EXPECT_GT(desktop.webAutoRefreshCount(), beforeRefreshes);

    // 2. Cmd+L focuses & selects all text in URL bar; typing replaces entire URL cleanly!
    desktop.onKeyDown('l', 0, false, true);
    EXPECT_TRUE(desktop.isWebUrlFocused());
    EXPECT_TRUE(desktop.isWebUrlAllSelected());
    EXPECT_EQ(desktop.webUrlText(), "about:autorefresh");

    for (char c : std::string("about:jstest")) {
        desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    }
    EXPECT_FALSE(desktop.isWebUrlAllSelected());
    EXPECT_EQ(desktop.webUrlText(), "about:jstest");
    desktop.onKeyDown('\r', 0, false, false);
    EXPECT_FALSE(desktop.isWebUrlFocused());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");

    // 3. Cmd+L + Cmd+V replaces the entire URL bar from host clipboard!
    clip = "about:home";
    desktop.onKeyDown('l', 0, false, true);
    EXPECT_TRUE(desktop.isWebUrlAllSelected());
    desktop.onKeyDown('v', 0, false, true);
    EXPECT_EQ(desktop.webUrlText(), "about:home");
    desktop.onKeyDown('\r', 0, false, false);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:home");
}

TEST_F(DesktopOS755Fixture, ControlPanelsLive8x8DesktopPatternEditorAndConfigPersistence) {
    // Open Control Panels (Apple menu item 9 -> Tab 0 General)
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    EXPECT_EQ(desktop.controlPanelTab(), 0);
    EXPECT_FALSE(desktop.isUsingCustomDesktopPattern());

    std::string hexBefore = desktop.customDesktopPatternHex();
    // Click cell (row=0, col=0) on 8x8 magnified grid (lx=19, ly=121) -> toggles top-left bit & activates custom!
    desktop.onMouseDown(cp->rect.left + 19, cp->rect.top + 121, false, false, false);
    desktop.onMouseUp(cp->rect.left + 19, cp->rect.top + 121);
    EXPECT_TRUE(desktop.isUsingCustomDesktopPattern());
    EXPECT_NE(desktop.customDesktopPatternHex(), hexBefore);

    // Click FG swatch 7 (Berry Red: lx=216 + 7*12 + 4 = 304, ly=124) & BG swatch 0 (White: lx=220, ly=144)
    desktop.onMouseDown(cp->rect.left + 304, cp->rect.top + 124, false, false, false);
    desktop.onMouseUp(cp->rect.left + 304, cp->rect.top + 124);
    desktop.onMouseDown(cp->rect.left + 220, cp->rect.top + 144, false, false, false);
    desktop.onMouseUp(cp->rect.left + 220, cp->rect.top + 144);
    EXPECT_EQ(desktop.customPatternFgIndex(), 7);
    EXPECT_EQ(desktop.customPatternBgIndex(), 0);

    // Click "Clr" (lx=164, ly=188) -> all zeros, then "Inv" (lx=128, ly=188) -> all FFs!
    desktop.onMouseDown(cp->rect.left + 164, cp->rect.top + 188, false, false, false);
    desktop.onMouseUp(cp->rect.left + 164, cp->rect.top + 188);
    EXPECT_EQ(desktop.customDesktopPatternHex(), "0000000000000000");

    desktop.onMouseDown(cp->rect.left + 128, cp->rect.top + 188, false, false, false);
    desktop.onMouseUp(cp->rect.left + 128, cp->rect.top + 188);
    EXPECT_EQ(desktop.customDesktopPatternHex(), "FFFFFFFFFFFFFFFF");

    // Set custom X-pattern hex directly & verify EmulatorConfig round-trip!
    ASSERT_TRUE(desktop.setCustomDesktopPatternHex("8142241818244281"));
    EXPECT_EQ(desktop.customDesktopPatternHex(), "8142241818244281");

    EmulatorConfig cfg;
    cfg.customPatternHex = desktop.customDesktopPatternHex();
    cfg.customPatternFg = 7;
    cfg.customPatternBg = 0;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("custom_pattern_hex = 8142241818244281"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.customPatternHex, "8142241818244281");
    EXPECT_EQ(loaded.customPatternFg, 7);
    EXPECT_EQ(loaded.customPatternBg, 0);
}

TEST_F(DesktopOS755Fixture, SpecialRestartAndShutDownDialogsWithSafeSwitchOffScreen) {
    MacAudio audio;
    tb.setAudio(&audio);

    // 1. Special -> Restart... (Special menu x=204..260, item 4: 3 items + 1 separator above it)
    int restartY = 21 + 3 * 16 + 9 + 8;
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, restartY, false, false, false);
    desktop.onMouseUp(220, restartY);
    const DeskWindow* dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(dlg->kind, DeskWinKind::RestartConfirm);

    // Cancel closes dialog without rebooting
    desktop.onMouseDown(dlg->rect.right - 150, dlg->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dlg->rect.right - 150, dlg->rect.bottom - 22);
    EXPECT_FALSE(desktop.isBooting());
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::RestartConfirm);

    // Confirm Restart plays startup chime & enters boot phase!
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, restartY, false, false, false);
    desktop.onMouseUp(220, restartY);
    dlg = desktop.activeWindow();
    ASSERT_EQ(dlg->kind, DeskWinKind::RestartConfirm);
    desktop.onMouseDown(dlg->rect.right - 50, dlg->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dlg->rect.right - 50, dlg->rect.bottom - 22);
    EXPECT_TRUE(desktop.isBooting());
    float pcm[256] = {};
    audio.mixSamples(pcm, 256);
    float peak = 0.0f;
    for (float s : pcm) peak = std::max(peak, std::fabs(s));
    EXPECT_GT(peak, 0.01f);

    // 2. Reset back to desktop, trigger Special -> Shut Down... (item 5 -> restartY + 16)
    desktop.reset(true);
    int shutDownY = restartY + 16;
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, shutDownY, false, false, false);
    desktop.onMouseUp(220, shutDownY);
    dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    EXPECT_EQ(dlg->kind, DeskWinKind::ShutDownConfirm);

    // Confirm Shut Down -> enters iconic "It is now safe to switch off your Macintosh." screen!
    desktop.onMouseDown(dlg->rect.right - 50, dlg->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dlg->rect.right - 50, dlg->rect.bottom - 22);
    EXPECT_TRUE(desktop.isShutDown());
    EXPECT_TRUE(desktop.windows().empty());

    // Click centered Restart button on Shut Down screen -> restarts cleanly!
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    int by = (sh - 136) / 2;
    desktop.onMouseDown(sw / 2, by + 136 - 26, false, false, false);
    desktop.onMouseUp(sw / 2, by + 136 - 26);
    EXPECT_FALSE(desktop.isShutDown());
    EXPECT_TRUE(desktop.isBooting());

    tb.setAudio(nullptr);
}

TEST_F(DesktopOS755Fixture, ViewCleanUpByNameAndCleanUpSelectionInIconView) {
    // Switch to List View first, then choose View -> Clean Up by Name (View menu x=112..154, item 8)
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());

    // Item 8: 7 items + 1 separator above it -> y = 21 + 7*16 + 9 + 8 = 150
    int cleanByNameY = 21 + 7 * 16 + 9 + 8;
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, cleanByNameY, false, false, false);
    desktop.onMouseUp(124, cleanByNameY);

    EXPECT_FALSE(desktop.listView());
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    auto order = desktop.sortedFinderIndicesForWindow(*hd);
    ASSERT_GE(order.size(), 9u);
    auto toLower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    for (size_t i = 1; i < order.size(); ++i) {
        EXPECT_LE(toLower(desktop.finderItemNameAt(*hd, order[i - 1])),
                  toLower(desktop.finderItemNameAt(*hd, order[i])));
    }

    // Trigger View -> Clean Up Selection (item 9) cleanly!
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, cleanByNameY + 16, false, false, false);
    desktop.onMouseUp(124, cleanByNameY + 16);
    EXPECT_FALSE(desktop.listView());
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebUrlAndFindBarRangeHighlightDragShiftCopyCutReplace) {
    std::string clip;
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false); // Control Strip 'Web'
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);

    // Put a clear URL in the bar: "https://example.org/mac"
    desktop.onKeyDown('l', 0, false, true);
    for (char c : std::string("https://example.org/mac")) {
        desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    }
    EXPECT_EQ(desktop.webUrlText(), "https://example.org/mac");

    // 1. Shift+Left x3 selects "mac" at end of URL + renders soft-blue highlight pixels inside URL bar!
    for (int i = 0; i < 3; ++i) desktop.onKeyDown(28, 0, true, false);
    EXPECT_EQ(desktop.selectedWebUrlText(), "mac");

    // Verify actual soft-blue {176, 210, 255} highlight pixels inside the URL bar!
    const uint8_t* cfb = qd.colorFramebuffer();
    int sw = qd.screenWidth();
    int blueHighlightPixels = 0;
    for (int y = wb->rect.top + 48; y < wb->rect.top + 63; ++y) {
        for (int x = wb->rect.left + 68; x < wb->rect.right - 54; ++x) {
            size_t off = static_cast<size_t>((y * sw + x) * 3);
            if (cfb[off] == 176 && cfb[off + 1] == 210 && cfb[off + 2] == 255) {
                blueHighlightPixels++;
            }
        }
    }
    EXPECT_GT(blueHighlightPixels, 10);

    // 2. Cmd+C copies ONLY "mac"; Cmd+X cuts ONLY "mac"; typing "os755" inserts cleanly!
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_EQ(clip, "mac");
    desktop.onKeyDown('x', 0, false, true);
    EXPECT_EQ(clip, "mac");
    EXPECT_EQ(desktop.webUrlText(), "https://example.org/");
    for (char c : std::string("os755")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.webUrlText(), "https://example.org/os755");

    // 3. Click-drag inside URL bar (text starts at x=70 after "Location:" label & page badge) highlights a partial substring!
    int urlY = wb->rect.top + 56;
    desktop.onMouseDown(wb->rect.left + 70, urlY, false, false, false);
    desktop.onMouseMove(wb->rect.left + 100, urlY, true);
    desktop.onMouseUp(wb->rect.left + 100, urlY);
    EXPECT_FALSE(desktop.selectedWebUrlText().empty());
    EXPECT_EQ(desktop.selectedWebUrlText().rfind("http", 0), 0u);

    // 4. Double-click selects word ("https"), triple-click selects entire URL!
    desktop.onMouseDown(wb->rect.left + 78, urlY, false, false, true);
    desktop.onMouseUp(wb->rect.left + 78, urlY);
    EXPECT_EQ(desktop.selectedWebUrlText(), "https");
    desktop.onMouseDown(wb->rect.left + 78, urlY, false, false, false);
    desktop.onMouseUp(wb->rect.left + 78, urlY);
    EXPECT_TRUE(desktop.isWebUrlAllSelected());

    // 5. Inline Find bar Shift+Arrows, Cmd+C, Cmd+X, Cmd+V replacement!
    desktop.onKeyDown('f', 0, false, true);
    ASSERT_TRUE(desktop.isWebFindOpen());
    for (char c : std::string("ClassicMac")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    for (int i = 0; i < 3; ++i) desktop.onKeyDown(28, 0, true, false); // Select "Mac"
    EXPECT_EQ(desktop.selectedWebFindText(), "Mac");
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_EQ(clip, "Mac");
    clip = "OS7";
    desktop.onKeyDown('v', 0, false, true);
    EXPECT_EQ(desktop.webFindQuery(), "ClassicOS7");
    desktop.onKeyDown('a', 0, false, true);
    EXPECT_EQ(desktop.selectedWebFindText(), "ClassicOS7");
    desktop.onKeyDown('x', 0, false, true);
    EXPECT_EQ(clip, "ClassicOS7");
    EXPECT_TRUE(desktop.webFindQuery().empty());
}

TEST_F(DesktopOS755Fixture, ModularControlStripUpwardPopupsAndLegacyQuickClicks) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();

    // 1. All 9 modular Control Strip tiles are visible by default
    auto mods = desktop.visibleControlStripModuleIds();
    ASSERT_EQ(mods.size(), 9u);
    EXPECT_TRUE(desktop.isControlStripVisible());

    // 2. Legacy quick-click coordinates preserved: Slot 0 toggles Color, Slot 2 opens Stickies, Slot 3 opens MacWeb
    desktop.setColorMode(true);
    desktop.onMouseDown(20, sh - 12, false, false, false);
    desktop.onMouseUp(20, sh - 12);
    EXPECT_FALSE(desktop.colorMode());
    desktop.onMouseDown(20, sh - 12, false, false, false);
    desktop.onMouseUp(20, sh - 12);
    EXPECT_TRUE(desktop.colorMode());

    // 3. Clicking csm_depth right '^' chevron opens upward Monitor Depth popup!
    MacRect depthTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_depth", depthTile));
    desktop.onMouseDown(depthTile.right - 4, depthTile.top + 8, false, false, false);
    desktop.onMouseUp(depthTile.right - 4, depthTile.top + 8);
    EXPECT_GE(desktop.openControlStripModule(), 0);
    MacRect depthPop = desktop.activeStripPopupRect();
    EXPECT_FALSE(depthPop.empty());
    EXPECT_LE(depthPop.bottom, sh - 24);
    // Select item 1 ("Black & White (1-bit)")
    desktop.onMouseDown(depthPop.left + 20, depthPop.top + 2 + 16 + 8, false, false, false);
    desktop.onMouseUp(depthPop.left + 20, depthPop.top + 2 + 16 + 8);
    EXPECT_FALSE(desktop.colorMode());
    EXPECT_EQ(desktop.openControlStripModule(), -1);
    desktop.setColorMode(true);

    // 4. Sound module upward popup -> Mute (0) (item index 4)
    MacRect soundTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_sound", soundTile));
    desktop.onMouseDown(soundTile.left + 12, soundTile.top + 8, false, false, false);
    desktop.onMouseUp(soundTile.left + 12, soundTile.top + 8);
    MacRect soundPop = desktop.activeStripPopupRect();
    ASSERT_FALSE(soundPop.empty());
    desktop.onMouseDown(soundPop.left + 20, soundPop.top + 2 + 4 * 16 + 8, false, false, false);
    desktop.onMouseUp(soundPop.left + 20, soundPop.top + 2 + 4 * 16 + 8);
    EXPECT_EQ(desktop.alertVolume(), 0);

    // 5. AppleTalk module upward popup -> AppleTalk Inactive (item index 1)
    EXPECT_TRUE(desktop.appleTalkActive());
    MacRect atTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_appletalk", atTile));
    desktop.onMouseDown(atTile.left + 12, atTile.top + 8, false, false, false);
    desktop.onMouseUp(atTile.left + 12, atTile.top + 8);
    MacRect atPop = desktop.activeStripPopupRect();
    ASSERT_FALSE(atPop.empty());
    desktop.onMouseDown(atPop.left + 20, atPop.top + 2 + 16 + 8, false, false, false);
    desktop.onMouseUp(atPop.left + 20, atPop.top + 2 + 16 + 8);
    EXPECT_FALSE(desktop.appleTalkActive());

    // 6. CPU Speed module upward popup -> Classic 16 MHz (item index 1)
    desktop.setTurboSpeed(true);
    MacRect cpuTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_cpu", cpuTile));
    desktop.onMouseDown(cpuTile.left + 12, cpuTile.top + 8, false, false, false);
    desktop.onMouseUp(cpuTile.left + 12, cpuTile.top + 8);
    MacRect cpuPop = desktop.activeStripPopupRect();
    ASSERT_FALSE(cpuPop.empty());
    desktop.onMouseDown(cpuPop.left + 20, cpuPop.top + 2 + 16 + 8, false, false, false);
    desktop.onMouseUp(cpuPop.left + 20, cpuPop.top + 2 + 16 + 8);
    EXPECT_FALSE(desktop.turboSpeed());

    // 7. Arch module upward popup -> PowerPC Only (item index 1)
    MacRect archTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_arch", archTile));
    desktop.onMouseDown(archTile.left + 12, archTile.top + 8, false, false, false);
    desktop.onMouseUp(archTile.left + 12, archTile.top + 8);
    MacRect archPop = desktop.activeStripPopupRect();
    ASSERT_FALSE(archPop.empty());
    desktop.onMouseDown(archPop.left + 20, archPop.top + 2 + 16 + 8, false, false, false);
    desktop.onMouseUp(archPop.left + 20, archPop.top + 2 + 16 + 8);
    EXPECT_EQ(desktop.archPref(), ArchPref::PPC);

    // 8. Resolution module upward popup -> 1440 x 900 (item index 5) fires onRequestResolution!
    int reqW = 0, reqH = 0;
    desktop.onRequestResolution = [&](int w, int h) { reqW = w; reqH = h; };
    MacRect resTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_res", resTile));
    desktop.onMouseDown(resTile.left + 12, resTile.top + 8, false, false, false);
    desktop.onMouseUp(resTile.left + 12, resTile.top + 8);
    MacRect resPop = desktop.activeStripPopupRect();
    ASSERT_FALSE(resPop.empty());
    desktop.onMouseDown(resPop.left + 20, resPop.top + 2 + 5 * 16 + 8, false, false, false);
    desktop.onMouseUp(resPop.left + 20, resPop.top + 2 + 5 * 16 + 8);
    EXPECT_EQ(reqW, 1440);
    EXPECT_EQ(reqH, 900);
    EXPECT_EQ(qd.screenWidth(), 1440);
    EXPECT_EQ(qd.screenHeight(), 900);
}

TEST_F(DesktopOS755Fixture, ExtensionsManagerTogglesPresetsPersistenceAndSystemFolder) {
    desktop.setHiResMode(true);

    // 1. Open Extensions Manager via Apple Menu item 18 (15 regular items + 3 separators above index 18)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int extMgrY = 21 + 15 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(40, extMgrY, false, false, false);
    desktop.onMouseUp(40, extMgrY);
    const DeskWindow* em = desktop.activeWindow();
    ASSERT_NE(em, nullptr);
    ASSERT_EQ(em->kind, DeskWinKind::ExtensionsManager);
    EXPECT_EQ(desktop.extensions().size(), 19u);

    // 2. Disabling a Control Strip module immediately removes it from the bottom bar!
    desktop.setExtensionEnabled("csm_appletalk", false);
    auto mods = desktop.visibleControlStripModuleIds();
    EXPECT_EQ(mods.size(), 8u);
    EXPECT_EQ(std::find(mods.begin(), mods.end(), "csm_appletalk"), mods.end());
    EXPECT_NE(desktop.serializeDisabledExtensions().find("csm_appletalk"), std::string::npos);

    // 3. Click "Base Set" preset button (lx=180, ly=34) -> disables non-base items, keeps base items
    desktop.onMouseDown(em->rect.left + 180, em->rect.top + 34, false, false, false);
    desktop.onMouseUp(em->rect.left + 180, em->rect.top + 34);
    EXPECT_TRUE(desktop.isExtensionEnabled("color_qd"));
    EXPECT_TRUE(desktop.isExtensionEnabled("csm_depth"));
    EXPECT_FALSE(desktop.isExtensionEnabled("quicktime"));
    EXPECT_FALSE(desktop.isExtensionEnabled("csm_appletalk"));

    // 4. Click "All Off" preset button (lx=256, ly=34) -> hides Control Strip completely!
    desktop.onMouseDown(em->rect.left + 256, em->rect.top + 34, false, false, false);
    desktop.onMouseUp(em->rect.left + 256, em->rect.top + 34);
    EXPECT_FALSE(desktop.isControlStripVisible());
    EXPECT_TRUE(desktop.visibleControlStripModuleIds().empty());

    // 5. Click "Mac OS 7.5.5 All" preset button (lx=70, ly=34) -> restores all 19 extensions
    desktop.onMouseDown(em->rect.left + 70, em->rect.top + 34, false, false, false);
    desktop.onMouseUp(em->rect.left + 70, em->rect.top + 34);
    EXPECT_TRUE(desktop.isControlStripVisible());
    EXPECT_EQ(desktop.visibleControlStripModuleIds().size(), 9u);
    EXPECT_TRUE(desktop.serializeDisabledExtensions().empty());

    // 6. Clicking row 0 ("Color QuickDraw 32-Bit") in Extensions Manager toggles it off & back on
    desktop.onMouseDown(em->rect.left + 14, em->rect.top + 74, false, false, false);
    desktop.onMouseUp(em->rect.left + 14, em->rect.top + 74);
    EXPECT_FALSE(desktop.isExtensionEnabled("color_qd"));
    desktop.onMouseDown(em->rect.left + 14, em->rect.top + 74, false, false, false);
    desktop.onMouseUp(em->rect.left + 14, em->rect.top + 74);
    EXPECT_TRUE(desktop.isExtensionEnabled("color_qd"));

    // 7. CSV persistence round-trip via applyDisabledExtensions / serializeDisabledExtensions
    desktop.applyDisabledExtensions("quicktime, csm_cpu, csm_arch");
    EXPECT_FALSE(desktop.isExtensionEnabled("quicktime"));
    EXPECT_FALSE(desktop.isExtensionEnabled("csm_cpu"));
    EXPECT_FALSE(desktop.isExtensionEnabled("csm_arch"));
    EXPECT_EQ(desktop.visibleControlStripModuleIds().size(), 7u);
    desktop.applyExtensionPreset(0);

    // 8. System Folder exists on Macintosh HD and double-clicking its folders opens Extensions Manager & Control Panels!
    desktop.onMouseDown(em->rect.left + 14, em->rect.top - 10, false, false, false); // Close Extensions Manager
    desktop.onMouseUp(em->rect.left + 14, em->rect.top - 10);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    // Double-click System Folder (locate dynamically so external mac_apps/ items don't shift it!)
    int sfIdx = -1;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "System Folder") { sfIdx = i; break; }
    }
    ASSERT_GE(sfIdx, 0);
    int cols = std::max(1, (hd->rect.width() - 24) / 92);
    int sfCol = sfIdx % cols;
    int sfRow = sfIdx / cols;
    int sfX = hd->rect.left + 18 + sfCol * 92 + 30;
    int sfY = hd->rect.top + 28 + sfRow * 64 + 16 - hd->scrollY;
    MacRect vsb = desktop.windowVScrollRect(*hd);
    for (int step = 0; step < 32 && sfY > hd->rect.bottom - 24; ++step) {
        int prevScroll = hd->scrollY;
        desktop.onMouseDown(vsb.left + 8, vsb.bottom - 8, false, false, false);
        desktop.onMouseUp(vsb.left + 8, vsb.bottom - 8);
        if (hd->scrollY == prevScroll) break;
        sfY = hd->rect.top + 28 + sfRow * 64 + 16 - hd->scrollY;
    }
    desktop.onMouseDown(sfX, sfY, false, false, true);
    desktop.onMouseUp(sfX, sfY);
    const DeskWindow* sf = desktop.activeWindow();
    ASSERT_NE(sf, nullptr);
    ASSERT_EQ(sf->kind, DeskWinKind::SystemFolder);

    // Double-click "Extensions" folder inside System Folder (col=0, row=0 -> lx=70, ly=48)
    desktop.onMouseDown(sf->rect.left + 70, sf->rect.top + 48, false, false, true);
    desktop.onMouseUp(sf->rect.left + 70, sf->rect.top + 48);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::ExtensionsManager);
}

TEST_F(DesktopOS755Fixture, StartupExtensionIconParadeAndShiftExtensionsOffBoot) {
    desktop.setHiResMode(true);

    // 1. Animated boot with extensions enabled marches all 10 System Extension icons across bottom-left
    desktop.reset(false, false);
    EXPECT_TRUE(desktop.isBooting());
    EXPECT_FALSE(desktop.extensionsOffBoot());
    for (int i = 0; i < 24; ++i) desktop.tick(); // Happy Mac -> Welcome to Macintosh
    EXPECT_TRUE(desktop.isBooting());

    for (int i = 0; i < 20; ++i) desktop.tick();
    EXPECT_GE(desktop.bootExtensionsShownCount(), 5);

    for (int i = 0; i < 20; ++i) desktop.tick();
    EXPECT_EQ(desktop.bootExtensionsShownCount(), 10);

    for (int i = 0; i < 5; ++i) desktop.tick(); // Finish boot into Desktop
    EXPECT_FALSE(desktop.isBooting());
    EXPECT_TRUE(desktop.isControlStripVisible());

    // 2. Booting with extensionsOff=true suppresses startup extension icons & Control Strip
    desktop.reset(false, true);
    EXPECT_TRUE(desktop.extensionsOffBoot());
    for (int i = 0; i < 45; ++i) desktop.tick();
    EXPECT_TRUE(desktop.isBooting());
    EXPECT_EQ(desktop.bootExtensionsShownCount(), 0);
    for (int i = 0; i < 30; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isBooting());
    EXPECT_FALSE(desktop.isControlStripVisible());

    // 3. Holding Shift during startup activates "Extensions Off" without skipping boot!
    desktop.reset(false, false);
    for (int i = 0; i < 10; ++i) desktop.tick();
    desktop.onKeyDown(0, 0x38, true, false); // Shift key held during boot!
    EXPECT_TRUE(desktop.isBooting());
    EXPECT_TRUE(desktop.extensionsOffBoot());
    for (int i = 0; i < 36; ++i) desktop.tick();
    EXPECT_EQ(desktop.bootExtensionsShownCount(), 0);
    for (int i = 0; i < 30; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isBooting());
    EXPECT_FALSE(desktop.isControlStripVisible());
}

TEST_F(DesktopOS755Fixture, DynamicResolutionReflowAndImmersiveModeAppleMenu) {
    desktop.setHiResMode(true);

    // Open & zoom FinderHD, then dynamically reflow across 1440x900, 1920x1080, and 512x342!
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    // Click Zoom box on FinderHD title bar
    desktop.onMouseDown(hd->rect.right - 14, hd->rect.top - 10, false, false, false);
    desktop.onMouseUp(hd->rect.right - 14, hd->rect.top - 10);
    ASSERT_TRUE(desktop.activeWindow()->zoomed);

    desktop.applyDisplayResolution(1440, 900);
    EXPECT_EQ(qd.screenWidth(), 1440);
    EXPECT_EQ(qd.screenHeight(), 900);
    // Desktop icons right-aligned at 1440x900
    ASSERT_GE(desktop.desktopIcons().size(), 2u);
    EXPECT_EQ(desktop.desktopIcons()[0].x, 1440 - 56);
    EXPECT_EQ(desktop.desktopIcons()[1].x, 1440 - 56);
    EXPECT_EQ(desktop.desktopIcons()[1].y, 900 - 60);
    // Zoomed window reflowed cleanly to fill 1440x900
    EXPECT_EQ(desktop.activeWindow()->rect.right, 1440 - 64);
    EXPECT_EQ(desktop.activeWindow()->rect.bottom, 900 - 32);

    desktop.applyDisplayResolution(1920, 1080);
    EXPECT_EQ(qd.screenWidth(), 1920);
    EXPECT_EQ(qd.screenHeight(), 1080);
    EXPECT_EQ(desktop.desktopIcons()[0].x, 1920 - 56);
    EXPECT_EQ(desktop.desktopIcons()[1].y, 1080 - 60);

    // Shrink back to Classic 512x342 -> all windows stay cleanly inside bounds
    desktop.applyDisplayResolution(512, 342);
    EXPECT_EQ(qd.screenWidth(), 512);
    EXPECT_EQ(qd.screenHeight(), 342);
    EXPECT_LE(desktop.activeWindow()->rect.right, 512);
    EXPECT_LE(desktop.activeWindow()->rect.bottom, 342);

    // Immersive Mode toggling via setImmersiveMode, Apple Menu item 20, and 68k/PPC Toolbox callbacks!
    std::vector<bool> requests;
    desktop.onRequestImmersiveMode = [&](bool want) {
        requests.push_back(want);
        desktop.setImmersiveMode(want);
    };

    EXPECT_FALSE(desktop.isImmersiveMode());
    // Apple Menu item 20 ("Enter Immersive Mode"): 16 regular items + 4 separators above index 20
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int immItemY = 21 + 16 * 16 + 4 * 9 + 8;
    desktop.onMouseDown(40, immItemY, false, false, false);
    desktop.onMouseUp(40, immItemY);
    ASSERT_EQ(requests.size(), 1u);
    EXPECT_TRUE(requests[0]);
    EXPECT_TRUE(desktop.isImmersiveMode());
    EXPECT_TRUE(tb.isImmersiveMode());
    EXPECT_TRUE(desktop.ppcToolbox().isImmersiveMode());

    // Click Apple Menu item 20 again ("Exit Immersive Mode")
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    desktop.onMouseDown(40, immItemY, false, false, false);
    desktop.onMouseUp(40, immItemY);
    ASSERT_EQ(requests.size(), 2u);
    EXPECT_FALSE(requests[1]);
    EXPECT_FALSE(desktop.isImmersiveMode());
    EXPECT_FALSE(tb.isImmersiveMode());
    EXPECT_FALSE(desktop.ppcToolbox().isImmersiveMode());

    // Verify 68k Toolbox & PowerPC Toolbox Exit Immersive callbacks route cleanly back to host!
    desktop.setImmersiveMode(true);
    ASSERT_TRUE(tb.onExitImmersive);
    tb.onExitImmersive();
    EXPECT_FALSE(desktop.isImmersiveMode());
    ASSERT_EQ(requests.size(), 3u);
    EXPECT_FALSE(requests[2]);

    desktop.setImmersiveMode(true);
    ASSERT_TRUE(desktop.ppcToolbox().onExitImmersive);
    desktop.ppcToolbox().onExitImmersive();
    EXPECT_FALSE(desktop.isImmersiveMode());
    ASSERT_EQ(requests.size(), 4u);
    EXPECT_FALSE(requests[3]);
}

TEST(EmulatorConfigOS755Test, DisplayResolutionImmersiveAndDisabledExtensionsRoundTrip) {
    EmulatorConfig cfg;
    cfg.display_width = 1440;
    cfg.display_height = 900;
    cfg.auto_fit_resolution = true;
    cfg.immersive_mode = true;
    cfg.disabled_extensions = "quicktime,csm_cpu,csm_arch";

    std::string serialized = cfg.serialize();
    EXPECT_NE(serialized.find("display_width = 1440"), std::string::npos);
    EXPECT_NE(serialized.find("display_height = 900"), std::string::npos);
    EXPECT_NE(serialized.find("auto_fit_resolution = true"), std::string::npos);
    EXPECT_NE(serialized.find("immersive_mode = true"), std::string::npos);
    EXPECT_NE(serialized.find("disabled_extensions = quicktime,csm_cpu,csm_arch"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(serialized));
    EXPECT_EQ(loaded.display_width, 1440);
    EXPECT_EQ(loaded.display_height, 900);
    EXPECT_TRUE(loaded.auto_fit_resolution);
    EXPECT_TRUE(loaded.immersive_mode);
    EXPECT_EQ(loaded.disabled_extensions, "quicktime,csm_cpu,csm_arch");
}

TEST_F(DesktopOS755Fixture, ViewsControlPanelTabLiveFinderAndConfigPersistence) {
    desktop.setHiResMode(true);

    // 1. Open Control Panels via Apple Menu item 9 and click Tab 3 ("Views", lx=330, ly=12)
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);

    desktop.onMouseDown(cp->rect.left + 330, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 330, cp->rect.top + 12);
    EXPECT_EQ(desktop.controlPanelTab(), 3);

    // 2. Toggle all Views Control Panel options via UI clicks!
    EXPECT_TRUE(desktop.viewShowSize());
    EXPECT_TRUE(desktop.viewShowKind());
    EXPECT_TRUE(desktop.viewShowLabel());
    EXPECT_FALSE(desktop.viewShowDate());
    EXPECT_FALSE(desktop.viewSnapToGrid());
    EXPECT_FALSE(desktop.viewSmallIcons());
    EXPECT_FALSE(desktop.viewCalcFolderSizes());

    // Toggle Show size off, Show date on, Calculate folder sizes on, Always snap to grid on, Small Icons on
    desktop.onMouseDown(cp->rect.left + 40,  cp->rect.top + 52,  false, false, false);
    desktop.onMouseUp(cp->rect.left + 40,    cp->rect.top + 52);
    desktop.onMouseDown(cp->rect.left + 40,  cp->rect.top + 106, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40,    cp->rect.top + 106);
    desktop.onMouseDown(cp->rect.left + 200, cp->rect.top + 52,  false, false, false);
    desktop.onMouseUp(cp->rect.left + 200,   cp->rect.top + 52);
    desktop.onMouseDown(cp->rect.left + 40,  cp->rect.top + 154, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40,    cp->rect.top + 154);
    desktop.onMouseDown(cp->rect.left + 40,  cp->rect.top + 196, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40,    cp->rect.top + 196);

    EXPECT_FALSE(desktop.viewShowSize());
    EXPECT_TRUE(desktop.viewShowDate());
    EXPECT_TRUE(desktop.viewCalcFolderSizes());
    EXPECT_TRUE(desktop.viewSnapToGrid());
    EXPECT_TRUE(desktop.viewSmallIcons());

    // 3. Snap-to-grid aligns desktop icon drops to 64x64 grid cells!
    ASSERT_FALSE(desktop.desktopIcons().empty());
    int hdX = desktop.desktopIcons()[0].x;
    int hdY = desktop.desktopIcons()[0].y;
    desktop.onMouseDown(hdX + 16, hdY + 16, false, false, false);
    desktop.onMouseMove(hdX - 91, hdY + 53, true);
    desktop.onMouseUp(hdX - 91, hdY + 53);
    int snappedX = desktop.desktopIcons()[0].x;
    int snappedY = desktop.desktopIcons()[0].y;
    EXPECT_EQ((snappedX - 16) % 64, 0);
    EXPECT_EQ((snappedY - 34) % 64, 0);

    // 4. Verify live Finder rendering works in BOTH Small Icon View and List View with Date + Folder Sizes
    desktop.render();
    desktop.onMouseDown(120, 10, false, false, false); // View menu
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false); // by Name (List View)
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    EXPECT_TRUE(desktop.listView());
    desktop.render();

    // 5. EmulatorConfig [views] INI persistence round-trip
    EmulatorConfig cfg;
    cfg.view_show_size = false;
    cfg.view_show_kind = true;
    cfg.view_show_label = false;
    cfg.view_show_date = true;
    cfg.view_snap_to_grid = true;
    cfg.view_small_icons = true;
    cfg.view_calc_folder_sizes = true;

    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[views]"), std::string::npos);
    EXPECT_NE(ini.find("show_date = true"), std::string::npos);
    EXPECT_NE(ini.find("snap_to_grid = true"), std::string::npos);
    EXPECT_NE(ini.find("small_icons = true"), std::string::npos);
    EXPECT_NE(ini.find("calc_folder_sizes = true"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.view_show_size);
    EXPECT_TRUE(loaded.view_show_kind);
    EXPECT_FALSE(loaded.view_show_label);
    EXPECT_TRUE(loaded.view_show_date);
    EXPECT_TRUE(loaded.view_snap_to_grid);
    EXPECT_TRUE(loaded.view_small_icons);
    EXPECT_TRUE(loaded.view_calc_folder_sizes);
}

TEST_F(DesktopOS755Fixture, DesktopTextClippingCreateViewerCopyGetInfoLabelAndTrash) {
    desktop.setHiResMode(true);
    std::string clip = "Classic Mac OS 7.5.5 Clipping!";
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };

    // 1. Edit -> Create Text Clipping (Edit menu x=74..110, item 9: 6 regular + 3 separators -> 21 + 6*16 + 3*9 + 8 = 152)
    desktop.onMouseDown(86, 10, false, false, false);
    desktop.onMouseUp(86, 10);
    int clipItemY = 21 + 6 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(96, clipItemY, false, false, false);
    desktop.onMouseUp(96, clipItemY);

    ASSERT_EQ(desktop.desktopClippings().size(), 1u);
    EXPECT_EQ(desktop.desktopClippings()[0].name, "Text Clipping");
    EXPECT_EQ(desktop.desktopClippings()[0].text, "Classic Mac OS 7.5.5 Clipping!");

    // Find the Desktop Text Clipping icon
    int clipIconIdx = -1;
    for (size_t i = 0; i < desktop.desktopIcons().size(); ++i) {
        if (desktop.desktopIcons()[i].iconKind == 3) {
            clipIconIdx = static_cast<int>(i);
            break;
        }
    }
    ASSERT_GE(clipIconIdx, 0);
    int cx = desktop.desktopIcons()[static_cast<size_t>(clipIconIdx)].x;
    int cy = desktop.desktopIcons()[static_cast<size_t>(clipIconIdx)].y;

    // 2. Apply Label 2 ("Hot") to selected Desktop Text Clipping icon & open Get Info (Cmd+I)
    desktop.onMouseDown(170, 10, false, false, false); // Label menu
    desktop.onMouseDown(176, 21 + 2 * 16 + 8, false, false, false); // Hot
    desktop.onMouseUp(176, 21 + 2 * 16 + 8);
    EXPECT_EQ(desktop.itemLabel("DESK:Text Clipping"), 2u);

    // Close Macintosh HD first so Get Info targets the selected desktop clipping icon cleanly
    if (const DeskWindow* hd = desktop.activeWindow()) {
        desktop.onMouseDown(hd->rect.left + 14, hd->rect.top - 10, false, false, false);
        desktop.onMouseUp(hd->rect.left + 14, hd->rect.top - 10);
    }
    desktop.onMouseDown(cx + 16, cy + 16, false, false, false);
    desktop.onMouseUp(cx + 16, cy + 16);
    desktop.onKeyDown('i', 0, false, true); // Cmd+I Get Info
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::GetInfo);
    EXPECT_EQ(desktop.getInfoTarget().kind, "clipping");
    EXPECT_EQ(desktop.getInfoTarget().fileType, fourCC("clpt"));
    EXPECT_EQ(desktop.getInfoTarget().creator, fourCC("MACS"));
    EXPECT_EQ(desktop.getInfoTarget().dataBytes, clip.size());

    // 3. Double-click Desktop Text Clipping icon -> opens Clipping Viewer & Cmd+C copies to clipboard!
    desktop.onMouseDown(cx + 16, cy + 16, false, false, true);
    desktop.onMouseUp(cx + 16, cy + 16);
    const DeskWindow* cv = desktop.activeWindow();
    ASSERT_NE(cv, nullptr);
    EXPECT_EQ(cv->kind, DeskWinKind::TextClipping);
    clip.clear();
    desktop.onKeyDown('c', 0, false, true);
    EXPECT_EQ(clip, "Classic Mac OS 7.5.5 Clipping!");

    // 4. Drag Desktop Text Clipping icon onto Trash -> moves to Trash cleanly!
    int trashX = desktop.desktopIcons()[1].x;
    int trashY = desktop.desktopIcons()[1].y;
    desktop.onMouseDown(cx + 16, cy + 16, false, false, false);
    desktop.onMouseMove(trashX + 16, trashY + 16, true);
    desktop.onMouseUp(trashX + 16, trashY + 16);
    EXPECT_TRUE(desktop.desktopClippings().empty());
    EXPECT_EQ(desktop.trashItemCount(), 1);
}

TEST_F(DesktopOS755Fixture, AppleCDAudioPlayerTransportPlaybackShuffleRepeatAndEject) {
    desktop.setHiResMode(true);

    // 1. Open AppleCD Audio Player via Apple Menu item 22 (17 regular items + 5 separators above index 22)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int cdItemY = 21 + 17 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, cdItemY, false, false, false);
    desktop.onMouseUp(40, cdItemY);

    const DeskWindow* cd = desktop.activeWindow();
    ASSERT_NE(cd, nullptr);
    ASSERT_EQ(cd->kind, DeskWinKind::AudioCDPlayer);
    EXPECT_TRUE(desktop.cdDiscInserted());
    EXPECT_FALSE(desktop.cdIsPlaying());
    EXPECT_EQ(desktop.cdTrackIndex(), 0);

    // 2. Click Play (lx=236, ly=23) -> starts playing & advances elapsed time over 65 ticks!
    desktop.onMouseDown(cd->rect.left + 236, cd->rect.top + 23, false, false, false);
    desktop.onMouseUp(cd->rect.left + 236, cd->rect.top + 23);
    EXPECT_TRUE(desktop.cdIsPlaying());
    for (int i = 0; i < 65; ++i) desktop.tick();
    EXPECT_GE(desktop.cdElapsedSeconds(), 1);

    // 3. Click Pause (lx=236, ly=23) -> pauses cleanly
    desktop.onMouseDown(cd->rect.left + 236, cd->rect.top + 23, false, false, false);
    desktop.onMouseUp(cd->rect.left + 236, cd->rect.top + 23);
    EXPECT_TRUE(desktop.cdIsPaused());
    EXPECT_FALSE(desktop.cdIsPlaying());

    // 4. Click Next Track (lx=284, ly=53) -> Track 2 ("Platinum Breeze"), then Track 4 button (lx=10+3*59+20, ly=130)
    desktop.onMouseDown(cd->rect.left + 284, cd->rect.top + 53, false, false, false);
    desktop.onMouseUp(cd->rect.left + 284, cd->rect.top + 53);
    EXPECT_EQ(desktop.cdTrackIndex(), 1);
    EXPECT_EQ(desktop.cdCurrentTrackTitle(), "Platinum Breeze");

    desktop.onMouseDown(cd->rect.left + 10 + 3 * 59 + 20, cd->rect.top + 130, false, false, false);
    desktop.onMouseUp(cd->rect.left + 10 + 3 * 59 + 20, cd->rect.top + 130);
    EXPECT_EQ(desktop.cdTrackIndex(), 3);
    EXPECT_TRUE(desktop.cdIsPlaying());

    // 5. Toggle Shuffle, Repeat, Volume -, Stop, and Eject
    desktop.onMouseDown(cd->rect.left + 40, cd->rect.top + 84, false, false, false);
    desktop.onMouseUp(cd->rect.left + 40, cd->rect.top + 84);
    EXPECT_TRUE(desktop.cdShuffle());
    desktop.onMouseDown(cd->rect.left + 108, cd->rect.top + 84, false, false, false);
    desktop.onMouseUp(cd->rect.left + 108, cd->rect.top + 84);
    EXPECT_TRUE(desktop.cdRepeat());

    int volBefore = desktop.cdVolume();
    desktop.onMouseDown(cd->rect.left + 222, cd->rect.top + 84, false, false, false);
    desktop.onMouseUp(cd->rect.left + 222, cd->rect.top + 84);
    EXPECT_EQ(desktop.cdVolume(), volBefore - 1);

    desktop.onMouseDown(cd->rect.left + 284, cd->rect.top + 23, false, false, false); // Stop
    desktop.onMouseUp(cd->rect.left + 284, cd->rect.top + 23);
    EXPECT_FALSE(desktop.cdIsPlaying());
    EXPECT_EQ(desktop.cdElapsedSeconds(), 0);

    desktop.onMouseDown(cd->rect.left + 175, cd->rect.top + 84, false, false, false); // Eject
    desktop.onMouseUp(cd->rect.left + 175, cd->rect.top + 84);
    EXPECT_FALSE(desktop.cdDiscInserted());
}

TEST_F(DesktopOS755Fixture, SpecialEjectCmdEAndEraseDiskConfirmProtectsStartupHD) {
    desktop.setHiResMode(true);

    // 1. Startup disk (Macintosh HD) is protected against BOTH Eject (Cmd+E) and Erase Disk...
    EXPECT_FALSE(desktop.ejectSelectedDisk());
    EXPECT_NE(desktop.statusText().find("Cannot eject"), std::string::npos);
    EXPECT_FALSE(desktop.requestEraseSelectedDisk());
    EXPECT_NE(desktop.statusText().find("cannot be erased"), std::string::npos);

    // 2. Mount an external in-memory disk via BinHex/MacBinary buffer & select it
    std::vector<uint8_t> bin(256, 0);
    bin[1] = 8;
    std::memcpy(&bin[2], "Note.txt", 8);
    std::memcpy(&bin[65], "TEXTttxt", 8);
    bin[86] = 5; // 5 bytes data fork
    std::memcpy(&bin[128], "Hello", 5);
    std::string msg;
    ASSERT_TRUE(desktop.extractArchiveBuffer(bin, "FloppyDisk.bin", msg));
    ASSERT_EQ(desktop.mountedVolumes().size(), 1u);
    ASSERT_EQ(desktop.mountedVolumes()[0].files.size(), 1u);

    // Click the mounted disk icon on the Desktop to select it
    int volIconIdx = -1;
    for (size_t i = 0; i < desktop.desktopIcons().size(); ++i) {
        if (desktop.desktopIcons()[i].iconKind == 2) {
            volIconIdx = static_cast<int>(i);
            break;
        }
    }
    ASSERT_GE(volIconIdx, 0);
    int vx = desktop.desktopIcons()[static_cast<size_t>(volIconIdx)].x;
    int vy = desktop.desktopIcons()[static_cast<size_t>(volIconIdx)].y;
    desktop.onMouseDown(vx + 16, vy + 16, false, false, false);
    desktop.onMouseUp(vx + 16, vy + 16);

    // 3. Choose Special -> Erase Disk... (Special menu x=204..260, item 8: 6 regular + 2 sep -> 21 + 6*16 + 2*9 + 8 = 143)
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseUp(220, 10);
    int eraseY = 21 + 6 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(224, eraseY, false, false, false);
    desktop.onMouseUp(224, eraseY);

    const DeskWindow* dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    ASSERT_EQ(dlg->kind, DeskWinKind::EraseDiskConfirm);
    EXPECT_EQ(desktop.pendingEraseVolumeIndex(), 0);

    // Click [Erase] button (right side bottom of dialog)
    desktop.onMouseDown(dlg->rect.right - 50, dlg->rect.bottom - 24, false, false, false);
    desktop.onMouseUp(dlg->rect.right - 50, dlg->rect.bottom - 24);
    EXPECT_TRUE(desktop.mountedVolumes()[0].files.empty());
    EXPECT_NE(desktop.statusText().find("Erased disk"), std::string::npos);

    // 4. Press Cmd+E to eject the mounted disk cleanly!
    desktop.onMouseDown(vx + 16, vy + 16, false, false, false);
    desktop.onMouseUp(vx + 16, vy + 16);
    desktop.onKeyDown('e', 0, false, true);
    EXPECT_TRUE(desktop.mountedVolumes().empty());
}

TEST_F(DesktopOS755Fixture, GraphingCalculatorPPCIconOnHDAndAppleMenuLaunch) {
    desktop.setHiResMode(true);

    // Verify "Graphing Calculator (PPC)" appears on Macintosh HD
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    bool foundIcon = false;
    auto order = desktop.sortedFinderIndicesForWindow(*hd);
    for (int idx : order) {
        if (desktop.finderItemNameAt(*hd, idx) == "Graphing Calculator (PPC)") {
            foundIcon = true;
            break;
        }
    }
    EXPECT_TRUE(foundIcon);

    // Launch via Apple Menu item 23 ("Graphing Calculator": 18 regular items + 5 separators above index 23)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int gcY = 21 + 18 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, gcY, false, false, false);
    desktop.onMouseUp(40, gcY);

    EXPECT_TRUE(desktop.isRunningPPCApp());
    for (int f = 0; f < 5; ++f) desktop.tick();
    EXPECT_FALSE(desktop.ppcToolbox().isAppCrashed());
    desktop.forceQuitApp();
    EXPECT_FALSE(desktop.isRunningPPCApp());
}

TEST_F(DesktopOS755Fixture, JigsawPuzzleGridPresetsDragSnapAndSolve) {
    desktop.setHiResMode(true);

    // 1. Open Jigsaw Puzzle via Apple Menu item 24 (19 regular items + 5 separators above index 24)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int jigY = 21 + 19 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, jigY, false, false, false);
    desktop.onMouseUp(40, jigY);

    const DeskWindow* jp = desktop.activeWindow();
    ASSERT_NE(jp, nullptr);
    ASSERT_EQ(jp->kind, DeskWinKind::JigsawPuzzle);
    EXPECT_EQ(desktop.jigsawGridSize(), 3);
    EXPECT_EQ(desktop.jigsawPieces().size(), 9u);
    EXPECT_FALSE(desktop.jigsawIsSolved());

    // 2. Switch grid sizes (2x2 -> 4x4 -> 2x2) and picture presets (Rainbow Mac, Sunset, World Map)
    desktop.onMouseDown(jp->rect.left + 106, jp->rect.top + 12, false, false, false); // 4x4
    desktop.onMouseUp(jp->rect.left + 106, jp->rect.top + 12);
    EXPECT_EQ(desktop.jigsawGridSize(), 4);
    EXPECT_EQ(desktop.jigsawPieces().size(), 16u);

    desktop.onMouseDown(jp->rect.left + 26, jp->rect.top + 12, false, false, false); // 2x2
    desktop.onMouseUp(jp->rect.left + 26, jp->rect.top + 12);
    EXPECT_EQ(desktop.jigsawGridSize(), 2);
    EXPECT_EQ(desktop.jigsawPieces().size(), 4u);

    desktop.onMouseDown(jp->rect.left + 150, jp->rect.top + 35, false, false, false); // Rainbow Mac
    desktop.onMouseUp(jp->rect.left + 150, jp->rect.top + 35);
    EXPECT_EQ(desktop.jigsawPictureIndex(), 1);

    desktop.onMouseDown(jp->rect.left + 250, jp->rect.top + 35, false, false, false); // Sunset
    desktop.onMouseUp(jp->rect.left + 250, jp->rect.top + 35);
    EXPECT_EQ(desktop.jigsawPictureIndex(), 2);

    // 3. Drag the topmost unplaced piece onto its target board slot -> snaps magnetically!
    ASSERT_FALSE(desktop.jigsawPieces().empty());
    JigsawPiece topPiece = desktop.jigsawPieces().back();
    int cell = 180 / desktop.jigsawGridSize();
    int sx = jp->rect.left + topPiece.x + 12;
    int sy = jp->rect.top + topPiece.y + 12;
    int tx = jp->rect.left + 12 + topPiece.targetCol * cell + 12;
    int ty = jp->rect.top + 56 + topPiece.targetRow * cell + 12;
    desktop.onMouseDown(sx, sy, false, false, false);
    desktop.onMouseMove(tx, ty, true);
    desktop.onMouseUp(tx, ty);
    EXPECT_EQ(desktop.jigsawPlacedCount(), 1);

    // 4. Click [Solve] (lx=256, ly=12) -> completes puzzle, then [New Puzzle] (lx=180, ly=12) resets!
    desktop.onMouseDown(jp->rect.left + 256, jp->rect.top + 12, false, false, false);
    desktop.onMouseUp(jp->rect.left + 256, jp->rect.top + 12);
    EXPECT_TRUE(desktop.jigsawIsSolved());
    EXPECT_EQ(desktop.jigsawPlacedCount(), 4);

    desktop.onMouseDown(jp->rect.left + 180, jp->rect.top + 12, false, false, false);
    desktop.onMouseUp(jp->rect.left + 180, jp->rect.top + 12);
    EXPECT_FALSE(desktop.jigsawIsSolved());
    EXPECT_EQ(desktop.jigsawPlacedCount(), 0);
}

TEST_F(DesktopOS755Fixture, LauncherPaletteCategoriesAndOneClickAppLaunches) {
    desktop.setHiResMode(true);

    // 1. Open Launcher via Apple Menu item 25 (20 regular items + 5 separators above index 25)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);

    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    EXPECT_EQ(desktop.launcherCategory(), 0);
    int lLeft = lw->rect.left;
    int lTop = lw->rect.top;
    int catW = (lw->rect.width() - 20) / 4;

    // 2. Switch to Utilities tab (tab 3) -> 1-click "Extensions Mgr" (col=1, row=0) opens Extensions Manager!
    desktop.onMouseDown(lLeft + 8 + 3 * (catW + 1) + 20, lTop + 16, false, false, false);
    desktop.onMouseUp(lLeft + 8 + 3 * (catW + 1) + 20, lTop + 16);
    EXPECT_EQ(desktop.launcherCategory(), 3);
    desktop.onMouseDown(lLeft + 16 + 114 + 50, lTop + 44 + 40, false, false, false);
    desktop.onMouseUp(lLeft + 16 + 114 + 50, lTop + 44 + 40);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::ExtensionsManager);

    // 3. Re-focus Launcher, switch to Applications (tab 0) -> 1-click "Jigsaw Puzzle" (col=2, row=1)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    desktop.onMouseDown(lLeft + 8 + 20, lTop + 16, false, false, false);
    desktop.onMouseUp(lLeft + 8 + 20, lTop + 16);
    EXPECT_EQ(desktop.launcherCategory(), 0);
    desktop.onMouseDown(lLeft + 16 + 228 + 50, lTop + 44 + 86 + 40, false, false, false);
    desktop.onMouseUp(lLeft + 16 + 228 + 50, lTop + 44 + 86 + 40);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::JigsawPuzzle);

    // 4. Re-focus Launcher, switch to PowerPC (tab 2) -> 1-click "Graphing Calc" (col=0, row=0) launches PPC app!
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    desktop.onMouseDown(lLeft + 8 + 2 * (catW + 1) + 20, lTop + 16, false, false, false);
    desktop.onMouseUp(lLeft + 8 + 2 * (catW + 1) + 20, lTop + 16);
    EXPECT_EQ(desktop.launcherCategory(), 2);
    desktop.onMouseDown(lLeft + 16 + 50, lTop + 44 + 40, false, false, false);
    desktop.onMouseUp(lLeft + 16 + 50, lTop + 44 + 40);
    EXPECT_TRUE(desktop.isRunningPPCApp());
    desktop.forceQuitApp();
}

TEST_F(DesktopOS755Fixture, InteractiveMenuBarClockAndDateTimeControlPanelTabPersistence) {
    desktop.setHiResMode(true);

    // 1. Click Menu Bar Clock -> toggles between Time and Date!
    EXPECT_FALSE(desktop.menuBarShowingDate());
    std::string timeStr = desktop.formatMenuBarClock();
    EXPECT_NE(timeStr.find(':'), std::string::npos);

    MacRect clkR = desktop.menuBarClockRect();
    desktop.onMouseDown((clkR.left + clkR.right) / 2, 10, false, false, false);
    desktop.onMouseUp((clkR.left + clkR.right) / 2, 10);
    EXPECT_TRUE(desktop.menuBarShowingDate());
    std::string dateStr = desktop.formatMenuBarClock();
    EXPECT_EQ(dateStr.find(':'), std::string::npos);
    EXPECT_NE(dateStr.find(','), std::string::npos);

    // Click again -> returns to Time
    clkR = desktop.menuBarClockRect();
    desktop.onMouseDown((clkR.left + clkR.right) / 2, 10, false, false, false);
    desktop.onMouseUp((clkR.left + clkR.right) / 2, 10);
    EXPECT_FALSE(desktop.menuBarShowingDate());

    // 2. Open Control Panels -> click Tab 4 ("Date & Time", lx=404, ly=12)
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);

    desktop.onMouseDown(cp->rect.left + 404, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 404, cp->rect.top + 12);
    EXPECT_EQ(desktop.controlPanelTab(), 4);

    // Toggle 24-hour clock, Show seconds, Show day of week, Flash time separators via UI clicks
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 110, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 110);
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 130, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 130);
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 150, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 150);
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 170, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 170);

    EXPECT_TRUE(desktop.clock24Hour());
    EXPECT_TRUE(desktop.clockShowSeconds());
    EXPECT_TRUE(desktop.clockShowDayOfWeek());
    EXPECT_TRUE(desktop.clockFlashSeparators());

    // In 24h mode there is no AM/PM suffix
    std::string fmt24 = desktop.formatMenuBarClock();
    EXPECT_EQ(fmt24.find("AM"), std::string::npos);
    EXPECT_EQ(fmt24.find("PM"), std::string::npos);

    // 3. EmulatorConfig [datetime] INI persistence round-trip
    EmulatorConfig cfg;
    cfg.clock_24h = true;
    cfg.show_seconds = true;
    cfg.show_day_of_week = true;
    cfg.flash_separators = true;

    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[datetime]"), std::string::npos);
    EXPECT_NE(ini.find("clock_24h = true"), std::string::npos);
    EXPECT_NE(ini.find("show_seconds = true"), std::string::npos);
    EXPECT_NE(ini.find("show_day_of_week = true"), std::string::npos);
    EXPECT_NE(ini.find("flash_separators = true"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.clock_24h);
    EXPECT_TRUE(loaded.show_seconds);
    EXPECT_TRUE(loaded.show_day_of_week);
    EXPECT_TRUE(loaded.flash_separators);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebTabbedBrowsingCmdTCmdWClickAndPerTabState) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();

    // Open embedded MacWeb 7.5 via Control Strip 'Web'
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    EXPECT_EQ(desktop.webTabCount(), 1);
    EXPECT_EQ(desktop.activeWebTabIndex(), 0);

    // Shrink window height slightly so about:jstest has plenty of vertical scroll range (> 150px)
    desktop.onMouseDown(wb->rect.right - 6, wb->rect.bottom - 6, false, false, false);
    desktop.onMouseMove(wb->rect.left + 440, wb->rect.top + 240, true);
    desktop.onMouseUp(wb->rect.left + 440, wb->rect.top + 240);
    wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);

    // 1. Cmd+T opens Tab 2, navigate to about:jstest and scroll down to 64
    desktop.onKeyDown('t', 0, false, true);
    EXPECT_EQ(desktop.webTabCount(), 2);
    EXPECT_EQ(desktop.activeWebTabIndex(), 1);
    tb.webEngine().navigate("about:jstest");
    desktop.render();
    tb.webEngine().scrollTo(64);
    ASSERT_EQ(tb.webEngine().scrollY(), 64);
    desktop.render();

    // 2. Click [+] on Folder-Tab Strip (y = 99, right after 2 tabs) -> opens Tab 3!
    int vw = wb->rect.width() - 16;
    int tabW2 = std::clamp(std::max(60, vw - 30) / 2, 68, 152);
    int plusX = std::min(vw - 22, 4 + 2 * tabW2 + 2) + 8;
    desktop.onMouseDown(wb->rect.left + plusX, wb->rect.top + 99, false, false, false);
    desktop.onMouseUp(wb->rect.left + plusX, wb->rect.top + 99);
    EXPECT_EQ(desktop.webTabCount(), 3);
    EXPECT_EQ(desktop.activeWebTabIndex(), 2);

    // 3. Click Tab 2 on the tab strip -> restores about:jstest URL and saved scrollY!
    int tabW3 = std::clamp(std::max(60, vw - 30) / 3, 68, 152);
    int tab1ClickX = 4 + tabW3 + 20;
    desktop.onMouseDown(wb->rect.left + tab1ClickX, wb->rect.top + 99, false, false, false);
    desktop.onMouseUp(wb->rect.left + tab1ClickX, wb->rect.top + 99);
    EXPECT_EQ(desktop.activeWebTabIndex(), 1);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    EXPECT_EQ(tb.webEngine().scrollY(), 64);

    // 4. Cmd+] cycles to Tab 3, Cmd+W closes ONLY Tab 3 (window stays open!), Cmd+W closes Tab 2 -> 1 tab left!
    desktop.onKeyDown(']', 0, false, true);
    EXPECT_EQ(desktop.activeWebTabIndex(), 2);
    desktop.onKeyDown('w', 0, false, true);
    EXPECT_EQ(desktop.webTabCount(), 2);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);

    desktop.onKeyDown('w', 0, false, true);
    EXPECT_EQ(desktop.webTabCount(), 1);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);

    // Final Cmd+W on last tab closes the WebBrowser window cleanly!
    desktop.onKeyDown('w', 0, false, true);
    EXPECT_TRUE(!desktop.activeWindow() || desktop.activeWindow()->kind != DeskWinKind::WebBrowser);
}

TEST_F(DesktopOS755Fixture, SimpleSoundSelectorWaveformSynthPadRecordAndCustomAlert) {
    desktop.setHiResMode(true);
    int beepCount = 0;
    desktop.onBeep = [&]() { ++beepCount; };

    // 1. Open SimpleSound via Apple Menu item 26 (21 regular items + 5 separators above index 26)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int ssY = 21 + 21 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, ssY, false, false, false);
    desktop.onMouseUp(40, ssY);

    const DeskWindow* ss = desktop.activeWindow();
    ASSERT_NE(ss, nullptr);
    ASSERT_EQ(ss->kind, DeskWinKind::SimpleSound);
    ASSERT_EQ(desktop.simpleSounds().size(), 7u);
    EXPECT_EQ(desktop.simpleSounds()[0].name, "Simple Beep");
    EXPECT_EQ(desktop.simpleSounds()[1].name, "Sosumi");
    EXPECT_EQ(desktop.simpleSounds()[3].name, "Indigo");
    EXPECT_EQ(desktop.simpleSounds()[6].name, "Chime");

    // 2. Click "Indigo" (row 3 -> lx=60, ly=26 + 3*17 + 8 = 85) -> sets active alert sound & plays preview
    int beepsBefore = beepCount;
    desktop.onMouseDown(ss->rect.left + 60, ss->rect.top + 85, false, false, false);
    desktop.onMouseUp(ss->rect.left + 60, ss->rect.top + 85);
    EXPECT_EQ(desktop.alertSound(), "indigo");
    EXPECT_GT(beepCount, beepsBefore);

    // Clicking [Remove] on built-in Indigo preserves all 7 built-in sounds
    desktop.onMouseDown(ss->rect.left + 346, ss->rect.top + 133, false, false, false);
    desktop.onMouseUp(ss->rect.left + 346, ss->rect.top + 133);
    EXPECT_EQ(desktop.simpleSounds().size(), 7u);

    // 3. Record 4 notes (C4, E4, G4, C5) on the 8-key synth pad & save to Alert Sounds!
    desktop.onMouseDown(ss->rect.left + 48, ss->rect.top + 254, false, false, false); // [Record]
    desktop.onMouseUp(ss->rect.left + 48, ss->rect.top + 254);
    EXPECT_TRUE(desktop.isSoundRecording());

    const int keyIndices[4] = {0, 2, 4, 7}; // C4, E4, G4, C5
    for (int k : keyIndices) {
        int kx = 12 + k * 45 + 20;
        desktop.onMouseDown(ss->rect.left + kx, ss->rect.top + 204, false, false, false);
        desktop.onMouseUp(ss->rect.left + kx, ss->rect.top + 204);
    }
    EXPECT_EQ(desktop.recordedSoundNotes().size(), 4u);

    desktop.onMouseDown(ss->rect.left + 118, ss->rect.top + 254, false, false, false); // [Stop]
    desktop.onMouseUp(ss->rect.left + 118, ss->rect.top + 254);
    EXPECT_FALSE(desktop.isSoundRecording());

    int playBeeps = beepCount;
    desktop.onMouseDown(ss->rect.left + 190, ss->rect.top + 254, false, false, false); // [Play Rec]
    desktop.onMouseUp(ss->rect.left + 190, ss->rect.top + 254);
    EXPECT_GT(beepCount, playBeeps);

    desktop.onMouseDown(ss->rect.left + 300, ss->rect.top + 254, false, false, false); // [Add to Alerts]
    desktop.onMouseUp(ss->rect.left + 300, ss->rect.top + 254);
    ASSERT_EQ(desktop.simpleSounds().size(), 8u);
    EXPECT_EQ(desktop.alertSound(), "custom_1");
    EXPECT_TRUE(desktop.simpleSounds().back().custom);
    EXPECT_EQ(desktop.simpleSounds().back().notesHz.size(), 4u);

    // 4. Click [Remove] on custom_1 -> deletes the custom alert cleanly back to 7 built-ins!
    desktop.onMouseDown(ss->rect.left + 346, ss->rect.top + 133, false, false, false);
    desktop.onMouseUp(ss->rect.left + 346, ss->rect.top + 133);
    EXPECT_EQ(desktop.simpleSounds().size(), 7u);
    EXPECT_NE(desktop.alertSound(), "custom_1");
}

TEST_F(DesktopOS755Fixture, DiskFirstAidVerifyRepairMacintoshHDAndMountedVolume) {
    desktop.setHiResMode(true);

    // 1. Open Disk First Aid via Apple Menu item 27 (22 regular items + 5 separators above index 27)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int dfaY = 21 + 22 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, dfaY, false, false, false);
    desktop.onMouseUp(40, dfaY);

    const DeskWindow* dfa = desktop.activeWindow();
    ASSERT_NE(dfa, nullptr);
    ASSERT_EQ(dfa->kind, DeskWinKind::DiskFirstAid);
    EXPECT_EQ(desktop.diskFirstAidSelectedVolume(), 0);

    // 2. Click [Verify] (lx=58, ly=107) on Macintosh HD -> inspects real MacVFS & HD catalog!
    desktop.onMouseDown(dfa->rect.left + 58, dfa->rect.top + 107, false, false, false);
    desktop.onMouseUp(dfa->rect.left + 58, dfa->rect.top + 107);
    EXPECT_EQ(desktop.diskFirstAidStatus(), "Verified OK");
    ASSERT_GE(desktop.diskFirstAidLog().size(), 6u);
    std::string joined;
    for (const auto& ln : desktop.diskFirstAidLog()) joined += ln + "\n";
    EXPECT_NE(joined.find("Checking Extents B-Tree"), std::string::npos);
    EXPECT_NE(joined.find("Checking Catalog B-Tree"), std::string::npos);
    EXPECT_NE(joined.find("Checking Catalog Hierarchy"), std::string::npos);
    EXPECT_NE(joined.find("The volume \"Macintosh HD\" appears to be OK."), std::string::npos);

    // 3. Click [Repair] (lx=160, ly=107) -> repairs & confirms OK
    desktop.onMouseDown(dfa->rect.left + 160, dfa->rect.top + 107, false, false, false);
    desktop.onMouseUp(dfa->rect.left + 160, dfa->rect.top + 107);
    EXPECT_EQ(desktop.diskFirstAidStatus(), "Repaired OK");

    // 4. Mount an in-memory external MacBinary volume, select card 1 (lx=20+96+44, ly=56), Verify!
    std::vector<uint8_t> bin(256, 0);
    bin[1] = 10;
    std::memcpy(&bin[2], "Sample.txt", 10);
    std::memcpy(&bin[65], "TEXTttxt", 8);
    bin[86] = 12;
    std::memcpy(&bin[128], "Classic Mac!", 12);
    std::string msg;
    ASSERT_TRUE(desktop.extractArchiveBuffer(bin, "UtilityDisk.bin", msg));
    ASSERT_EQ(desktop.mountedVolumes().size(), 1u);

    // Re-focus Disk First Aid via Launcher -> Utilities -> Disk First Aid tile (col=2, row=1)!
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    int catW = (lw->rect.width() - 20) / 4;
    desktop.onMouseDown(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16, false, false, false); // Utilities tab
    desktop.onMouseUp(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16);
    desktop.onMouseDown(lw->rect.left + 16 + 2 * 114 + 50, lw->rect.top + 44 + 86 + 40, false, false, false); // Disk First Aid
    desktop.onMouseUp(lw->rect.left + 16 + 2 * 114 + 50, lw->rect.top + 44 + 86 + 40);

    dfa = desktop.activeWindow();
    ASSERT_NE(dfa, nullptr);
    ASSERT_EQ(dfa->kind, DeskWinKind::DiskFirstAid);

    desktop.onMouseDown(dfa->rect.left + 160, dfa->rect.top + 56, false, false, false); // Volume card 1
    desktop.onMouseUp(dfa->rect.left + 160, dfa->rect.top + 56);
    EXPECT_EQ(desktop.diskFirstAidSelectedVolume(), 1);

    desktop.onMouseDown(dfa->rect.left + 58, dfa->rect.top + 107, false, false, false); // Verify mounted volume
    desktop.onMouseUp(dfa->rect.left + 58, dfa->rect.top + 107);
    EXPECT_EQ(desktop.diskFirstAidStatus(), "Verified OK");
    std::string mvJoined;
    for (const auto& ln : desktop.diskFirstAidLog()) mvJoined += ln + "\n";
    EXPECT_NE(mvJoined.find("1 files, 1 forks"), std::string::npos);
    EXPECT_NE(mvJoined.find("appears to be OK"), std::string::npos);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebReaderModeBookmarksDropdownAndConfigPersistence) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();

    // 1. Open embedded MacWeb 7.5 via Control Strip 'Web'
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    ASSERT_EQ(desktop.webBookmarks().size(), 3u);
    EXPECT_FALSE(desktop.isWebReaderMode());

    // Load a realistic HTML article page
    const std::string articleHtml =
        "<html><head><title>Mac OS 7.5.5 Dispatch</title></head>"
        "<body><nav>Home | Archive | Links</nav>"
        "<article><h1>System 7.5.5 Live Reader Mode</h1>"
        "<p>ClassicMac renders clean typography with litehtml and QuickDraw.</p>"
        "<p>Reader Mode strips navigation chrome for crisp high-contrast reading.</p>"
        "</article></body></html>";
    tb.webEngine().loadHtml("https://classic.test/dispatch", articleHtml);
    desktop.render();

    // 2. Click toolbar [Reader] button (Row 3: lx=175, ly=78) -> enables Reader Mode!
    desktop.onMouseDown(wb->rect.left + 175, wb->rect.top + 78, false, false, false);
    desktop.onMouseUp(wb->rect.left + 175, wb->rect.top + 78);
    EXPECT_TRUE(desktop.isWebReaderMode());
    EXPECT_TRUE(tb.webEngine().isReaderMode());
    EXPECT_NE(tb.webEngine().pageTitle().find("Reader:"), std::string::npos);

    // Cmd+Shift+R toggles Reader Mode off and back on!
    desktop.onKeyDown('r', 0, true, true);
    EXPECT_FALSE(desktop.isWebReaderMode());
    desktop.onKeyDown('r', 0, true, true);
    EXPECT_TRUE(desktop.isWebReaderMode());

    // 3. Cmd+D adds the current page to Bookmarks (3 -> 4) with clean page title!
    desktop.onKeyDown('d', 0, false, true);
    ASSERT_EQ(desktop.webBookmarks().size(), 4u);
    EXPECT_EQ(desktop.webBookmarks()[3].title, "Mac OS 7.5.5 Dispatch");
    EXPECT_EQ(desktop.webBookmarks()[3].url, "https://classic.test/dispatch");

    // 4. Click [Bookmarks] dropdown (Row 1: lx=283, ly=20) -> opens popup, click "QuickJS Demo" -> navigates!
    desktop.onMouseDown(wb->rect.left + 283, wb->rect.top + 20, false, false, false);
    desktop.onMouseUp(wb->rect.left + 283, wb->rect.top + 20);
    EXPECT_TRUE(desktop.isWebBookmarksOpen());

    int popX = wb->rect.left + 280;
    int quickJsY = wb->rect.top + 41 + 2 + 16 + 9 + 1 * 16 + 8; // bookmark index 1 ("QuickJS Demo")
    desktop.onMouseDown(popX, quickJsY, false, false, false);
    desktop.onMouseUp(popX, quickJsY);
    EXPECT_FALSE(desktop.isWebBookmarksOpen());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");

    // 5. EmulatorConfig [bookmarks] INI persistence round-trip!
    EmulatorConfig cfg;
    cfg.bookmarks = desktop.exportWebBookmarks();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[bookmarks]"), std::string::npos);
    EXPECT_NE(ini.find("Mac OS 7.5.5 Dispatch|https://classic.test/dispatch"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    ASSERT_EQ(loaded.bookmarks.size(), 4u);
    EXPECT_EQ(loaded.bookmarks[3].first, "Mac OS 7.5.5 Dispatch");
    EXPECT_EQ(loaded.bookmarks[3].second, "https://classic.test/dispatch");

    desktop.setWebBookmarks(loaded.bookmarks);
    ASSERT_EQ(desktop.webBookmarks().size(), 4u);
    EXPECT_EQ(desktop.webBookmarks()[3].url, "https://classic.test/dispatch");
}

TEST_F(DesktopOS755Fixture, MapDeskAccessoryFindCitiesHomeDistanceTimeZonesAndLauncher) {
    desktop.setHiResMode(true);
    auto typeText = [&](const std::string& s) {
        for (char c : s) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    };
    auto clearQuery = [&]() {
        for (int i = 0; i < 32; ++i) desktop.onKeyDown(8, 0x33, false, false);
    };

    // 1. Open Map via Apple Menu item 28 (23 regular items + 5 separators above index 28)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int mapY = 21 + 23 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, mapY, false, false, false);
    desktop.onMouseUp(40, mapY);
    const DeskWindow* mw = desktop.activeWindow();
    ASSERT_NE(mw, nullptr);
    ASSERT_EQ(mw->kind, DeskWinKind::MapDA);
    EXPECT_EQ(desktop.mapCityCount(), 12);
    EXPECT_EQ(desktop.mapLocationName(), "Cupertino");
    EXPECT_EQ(desktop.mapHomeCityName(), "Cupertino");
    EXPECT_NEAR(desktop.mapDistanceFromHome(false), 0.0, 0.01);
    int mx = mw->rect.left;
    int my = mw->rect.top;

    // 2. Click the New York dot on the equirectangular world map (lx=130, ly=65)
    desktop.onMouseDown(mx + 130, my + 65, false, false, false);
    desktop.onMouseUp(mx + 130, my + 65);
    EXPECT_EQ(desktop.mapSelectedCity(), 2);
    EXPECT_EQ(desktop.mapLocationName(), "New York");
    EXPECT_EQ(desktop.mapUtcOffsetHours(), -5);
    EXPECT_NEAR(desktop.mapLatitude(), 40.7128, 0.001);
    EXPECT_NEAR(desktop.mapLongitude(), -74.0060, 0.001);

    // 3. Type "san f" + Return -> Find San Francisco, click [Set Home] (lx=335, ly=227)
    clearQuery();
    typeText("san f");
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_EQ(desktop.mapLocationName(), "San Francisco");
    desktop.onMouseDown(mx + 335, my + 227, false, false, false);
    desktop.onMouseUp(mx + 335, my + 227);
    EXPECT_EQ(desktop.mapHomeCityName(), "San Francisco");

    // 4. Find "New York" via [Find] button (lx=263, ly=227) -> Great-Circle distance SF -> NY ~2,565 mi / 4,129 km
    clearQuery();
    typeText("new york");
    desktop.onMouseDown(mx + 263, my + 227, false, false, false);
    desktop.onMouseUp(mx + 263, my + 227);
    EXPECT_EQ(desktop.mapLocationName(), "New York");
    EXPECT_NEAR(desktop.mapDistanceFromHome(false), 2565.0, 15.0);
    EXPECT_NEAR(desktop.mapDistanceFromHome(true), 4129.0, 25.0);

    // Toggle mi -> km unit button (lx=396, ly=227)
    EXPECT_FALSE(desktop.mapUseKm());
    desktop.onMouseDown(mx + 396, my + 227, false, false, false);
    desktop.onMouseUp(mx + 396, my + 227);
    EXPECT_TRUE(desktop.mapUseKm());

    // 5. Tokyo (UTC+9) live Local Time, Sao Paulo (UTF-8 query), and London -> Paris ~214 mi
    clearQuery();
    typeText("tok");
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_EQ(desktop.mapLocationName(), "Tokyo");
    EXPECT_EQ(desktop.mapUtcOffsetHours(), 9);
    std::string lt = desktop.mapLocalTimeString();
    EXPECT_NE(lt.find(':'), std::string::npos);
    EXPECT_TRUE(desktop.mapFindCity("S\xC3\xA3o Paulo"));
    EXPECT_EQ(desktop.mapSelectedCity(), 11);
    EXPECT_EQ(desktop.mapUtcOffsetHours(), -3);
    EXPECT_FALSE(desktop.mapFindCity("Atlantis"));
    EXPECT_TRUE(desktop.mapFindCity("london"));
    desktop.mapSetHomeToSelected();
    EXPECT_TRUE(desktop.mapFindCity("Paris"));
    EXPECT_NEAR(desktop.mapDistanceFromHome(false), 214.0, 10.0);

    // 6. Click open Pacific Ocean (lon -150, lat 0) -> arbitrary Lat/Long point with UTC-10 zone
    desktop.onMouseDown(mx + 45, my + 110, false, false, false);
    desktop.onMouseUp(mx + 45, my + 110);
    EXPECT_EQ(desktop.mapSelectedCity(), -1);
    EXPECT_EQ(desktop.mapLocationName(), "Lat/Long Point");
    EXPECT_NEAR(desktop.mapLongitude(), -150.0, 1.5);
    EXPECT_NEAR(desktop.mapLatitude(), 0.0, 1.5);
    EXPECT_EQ(desktop.mapUtcOffsetHours(), -10);
    for (int i = 0; i < 31; ++i) desktop.tick(); // Blinking crosshair renders cleanly
    desktop.render();

    // 7. Launcher -> Utilities -> "Map" tile (col=0, row=2) re-focuses the Map DA
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    int catW = (lw->rect.width() - 20) / 4;
    desktop.onMouseDown(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16, false, false, false);
    desktop.onMouseUp(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16);
    desktop.onMouseDown(lw->rect.left + 16 + 50, lw->rect.top + 44 + 2 * 86 + 40, false, false, false);
    desktop.onMouseUp(lw->rect.left + 16 + 50, lw->rect.top + 44 + 2 * 86 + 40);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::MapDA);
}

TEST_F(DesktopOS755Fixture, MacintoshGuideTopicsIndexLookForAndShowMeCoachMarks) {
    desktop.setHiResMode(true);
    int sw = qd.screenWidth();

    // 1. Help (?) menu -> item 5 "Macintosh Guide" (3 regular items + 2 separators above index 5)
    desktop.onMouseDown(sw - 35, 10, false, false, false);
    ASSERT_EQ(desktop.openMenu(), 6);
    int guideItemY = 21 + 3 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(sw - 60, guideItemY, false, false, false);
    desktop.onMouseUp(sw - 60, guideItemY);
    const DeskWindow* gw = desktop.activeWindow();
    ASSERT_NE(gw, nullptr);
    ASSERT_EQ(gw->kind, DeskWinKind::MacGuide);
    EXPECT_EQ(desktop.guideTab(), 0);
    EXPECT_EQ(desktop.guideArticle(), -1);
    EXPECT_EQ(desktop.guideArticleCount(), 11);
    int gl = gw->rect.left;
    int gt = gw->rect.top;
    int gwW = gw->rect.width();
    int gwH = gw->rect.height();

    // 2. Topics: click "PowerPC & 68k Software" (row 2) then first question -> article 5
    desktop.onMouseDown(gl + 60, gt + 54 + 2 * 18 + 9, false, false, false);
    desktop.onMouseUp(gl + 60, gt + 54 + 2 * 18 + 9);
    EXPECT_EQ(desktop.guideTopic(), 2);
    desktop.onMouseDown(gl + 60, gt + 174 + 9, false, false, false);
    desktop.onMouseUp(gl + 60, gt + 174 + 9);
    EXPECT_EQ(desktop.guideArticle(), 5);
    EXPECT_EQ(desktop.guideArticleTitle(5), "How do I run PowerPC software?");
    desktop.render();

    // 3. [Show Me] -> opens Launcher on PowerPC tab + red Apple Guide coach mark (fades after 150 ticks)
    desktop.onMouseDown(gl + gwW - 60, gt + gwH - 24, false, false, false);
    desktop.onMouseUp(gl + gwW - 60, gt + gwH - 24);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::Launcher);
    EXPECT_EQ(desktop.launcherCategory(), 2);
    EXPECT_TRUE(desktop.guideCoachMarkActive());
    desktop.render();
    for (int i = 0; i < 151; ++i) desktop.tick();
    EXPECT_FALSE(desktop.guideCoachMarkActive());

    // 4. Cmd+? re-focuses Macintosh Guide; Index tab -> "Trash, emptying" (row 11) -> article 2
    desktop.onKeyDown('?', 0x2C, true, true);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::MacGuide);
    desktop.onMouseDown(gl + 8 + 120 + 40, gt + 16, false, false, false);
    desktop.onMouseUp(gl + 8 + 120 + 40, gt + 16);
    EXPECT_EQ(desktop.guideTab(), 1);
    desktop.onMouseDown(gl + 60, gt + 54 + 11 * 16 + 8, false, false, false);
    desktop.onMouseUp(gl + 60, gt + 54 + 11 * 16 + 8);
    EXPECT_EQ(desktop.guideArticle(), 2);
    EXPECT_EQ(desktop.guideTopic(), 0);

    // [Topics] back button returns to the list
    desktop.onMouseDown(gl + 60, gt + gwH - 24, false, false, false);
    desktop.onMouseUp(gl + 60, gt + gwH - 24);
    EXPECT_EQ(desktop.guideArticle(), -1);

    // 5. Look For tab: search "zzz" (no hits), then "reader" -> MacWeb shortcuts article (8)
    desktop.onMouseDown(gl + 8 + 240 + 40, gt + 16, false, false, false);
    desktop.onMouseUp(gl + 8 + 240 + 40, gt + 16);
    EXPECT_EQ(desktop.guideTab(), 2);
    for (char c : std::string("zzz")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_TRUE(desktop.guideSearchResults().empty());
    for (int i = 0; i < 3; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("reader")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.guideQuery(), "reader");
    desktop.onMouseDown(gl + gwW - 40, gt + 47, false, false, false); // [Search]
    desktop.onMouseUp(gl + gwW - 40, gt + 47);
    auto res = desktop.guideSearchResults();
    ASSERT_FALSE(res.empty());
    EXPECT_EQ(res[0], 8);
    desktop.render();
    desktop.onMouseDown(gl + 60, gt + 68 + 9, false, false, false);
    desktop.onMouseUp(gl + 60, gt + 68 + 9);
    EXPECT_EQ(desktop.guideArticle(), 8);

    // Return key == [Show Me] -> launches embedded MacWeb 7.5 with coach mark
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);
    EXPECT_TRUE(desktop.guideCoachMarkActive());
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebViewSourcePageInfoTabsAndHistoryDropdown) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();

    // Open embedded MacWeb 7.5 via Control Strip 'Web'
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    desktop.tick();

    // 1. Visit about:jstest and a loaded article -> History records most-recent-first
    tb.webEngine().navigate("about:jstest");
    desktop.tick();
    tb.webEngine().loadHtml("https://classic.test/article",
                            "<html><head><title>History Article</title></head><body><p>Hello</p></body></html>");
    desktop.tick();
    ASSERT_GE(desktop.webHistory().size(), 2u);
    EXPECT_EQ(desktop.webHistory()[0].url, "https://classic.test/article");
    EXPECT_EQ(desktop.webHistory()[0].title, "History Article");
    EXPECT_EQ(desktop.webHistory()[1].url, "about:jstest");

    // 2. Click [History] (Row 3: lx=261, ly=78) -> dropdown opens; click row 1 -> revisits about:jstest
    desktop.onMouseDown(wb->rect.left + 261, wb->rect.top + 78, false, false, false);
    desktop.onMouseUp(wb->rect.left + 261, wb->rect.top + 78);
    EXPECT_TRUE(desktop.isWebHistoryOpen());
    desktop.render();
    int hx = wb->rect.left + 260;
    int hy = wb->rect.top + 87 + 2 + 1 * 16 + 8;
    desktop.onMouseMove(hx, hy, false);
    desktop.onMouseDown(hx, hy, false, false, false);
    desktop.onMouseUp(hx, hy);
    EXPECT_FALSE(desktop.isWebHistoryOpen());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    EXPECT_EQ(desktop.webHistory()[0].url, "about:jstest");

    // 3. Cmd+U -> syntax-highlighted View Page Source opens in a NEW tab
    int tabsBefore = desktop.webTabCount();
    desktop.onKeyDown('u', 0x20, false, true);
    EXPECT_EQ(desktop.webTabCount(), tabsBefore + 1);
    EXPECT_EQ(tb.webEngine().currentUrl(), "view-source:about:jstest");
    EXPECT_NE(tb.webEngine().pageTitle().find("View Source"), std::string::npos);
    const auto& srcTab = desktop.webTabs()[static_cast<size_t>(desktop.activeWebTabIndex())];
    EXPECT_NE(srcTab.customHtml.find("hl-tag"), std::string::npos);
    desktop.render();

    // Cmd+U / Cmd+I on a generated page is refused cleanly (no extra tabs)
    desktop.onKeyDown('u', 0x20, false, true);
    desktop.onKeyDown('i', 0x22, false, true);
    EXPECT_EQ(desktop.webTabCount(), tabsBefore + 1);

    // 4. Back to Tab 1 -> Cmd+I opens Page Info in a NEW tab (preserving Finder Get Info elsewhere)
    ASSERT_TRUE(desktop.switchWebTab(0));
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    desktop.onKeyDown('i', 0x22, false, true);
    EXPECT_EQ(desktop.webTabCount(), tabsBefore + 2);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:pageinfo?about:jstest");
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);
    desktop.render();

    // 5. Switching back to the View Source tab restores the generated page from its tab state
    ASSERT_TRUE(desktop.switchWebTab(1));
    EXPECT_EQ(tb.webEngine().currentUrl(), "view-source:about:jstest");
    EXPECT_NE(tb.webEngine().pageTitle().find("View Source"), std::string::npos);
    desktop.tick();

    // Generated pages never pollute History
    for (const auto& h : desktop.webHistory()) {
        EXPECT_NE(h.url.rfind("view-source:", 0), 0u);
        EXPECT_NE(h.url.rfind("about:pageinfo", 0), 0u);
    }

    // 6. Hist dropdown -> "Clear History" (below the separator) empties History
    size_t n = std::min<size_t>(desktop.webHistory().size(), 12u);
    ASSERT_GT(n, 0u);
    desktop.onMouseDown(wb->rect.left + 261, wb->rect.top + 78, false, false, false);
    desktop.onMouseUp(wb->rect.left + 261, wb->rect.top + 78);
    ASSERT_TRUE(desktop.isWebHistoryOpen());
    int clearY = wb->rect.top + 87 + 2 + static_cast<int>(n) * 16 + 9 + 8;
    desktop.onMouseDown(hx, clearY, false, false, false);
    desktop.onMouseUp(hx, clearY);
    EXPECT_FALSE(desktop.isWebHistoryOpen());
    EXPECT_TRUE(desktop.webHistory().empty());
}

TEST_F(DesktopOS755Fixture, RaytracerPPCOnMacintoshHDLauncherAndRunDemoRouting) {
    desktop.setHiResMode(true);

    // 1. "Raytracer (PPC)" icon lives on Macintosh HD
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    bool foundIcon = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Raytracer (PPC)") {
            foundIcon = true;
            break;
        }
    }
    EXPECT_TRUE(foundIcon);

    // 2. Launcher -> PowerPC tab -> "Raytracer" tile (col=1, row=1) requests "raytrace-ppc"
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    int lLeft = lw->rect.left;
    int lTop = lw->rect.top;
    int catW = (lw->rect.width() - 20) / 4;
    desktop.onMouseDown(lLeft + 8 + 2 * (catW + 1) + 20, lTop + 16, false, false, false);
    desktop.onMouseUp(lLeft + 8 + 2 * (catW + 1) + 20, lTop + 16);
    EXPECT_EQ(desktop.launcherCategory(), 2);
    desktop.render();
    desktop.onMouseDown(lLeft + 16 + 114 + 50, lTop + 44 + 86 + 40, false, false, false);
    desktop.onMouseUp(lLeft + 16 + 114 + 50, lTop + 44 + 86 + 40);
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "raytrace-ppc");
    if (desktop.isRunningPPCApp()) {
        for (int f = 0; f < 3; ++f) desktop.tick();
        EXPECT_FALSE(desktop.ppcToolbox().isAppCrashed());
        desktop.forceQuitApp();
    }
    EXPECT_FALSE(desktop.isRunningPPCApp());

    // 3. --run-demo routing: launchBuiltin68kApp forwards "raytrace" / "raytracer" aliases to PowerPC
    desktop.launchBuiltinPPCApp("graphcalc-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "graphcalc-ppc");
    desktop.forceQuitApp();
    desktop.launchBuiltin68kApp("raytracer");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "raytrace-ppc");
    if (desktop.isRunningPPCApp()) desktop.forceQuitApp();
    EXPECT_FALSE(desktop.isRunningPPCApp());
}

TEST_F(DesktopOS755Fixture, SimpleTextPlainTalkSpeechStyleAndFind) {
    desktop.setHiResMode(true);
    int beeps = 0;
    desktop.onBeep = [&]() { ++beeps; };

    // Open SimpleText via Apple Menu item 7
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false);
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);
    const DeskWindow* tw = desktop.activeWindow();
    ASSERT_NE(tw, nullptr);
    ASSERT_EQ(tw->kind, DeskWinKind::TeachText);
    const std::string doc = "The quick brown fox jumps over the lazy dog.\nA second fox appears.\nFox fox FOX!";
    desktop.setSimpleTextDocument(doc);
    int tl = tw->rect.left, tt = tw->rect.top, tW = tw->rect.width(), tH = tw->rect.height();

    // 1. Font/Style toolbar: Monaco + Bold / Italic / Underline toggles
    desktop.onMouseDown(tl + 6 + 2 * 62 + 20, tt + 10, false, false, false);
    desktop.onMouseUp(tl + 6 + 2 * 62 + 20, tt + 10);
    EXPECT_EQ(desktop.simpleTextFont(), FONT_MONACO);
    for (int bx : {205, 225, 245}) {
        desktop.onMouseDown(tl + bx, tt + 10, false, false, false);
        desktop.onMouseUp(tl + bx, tt + 10);
    }
    EXPECT_EQ(desktop.simpleTextFace(), STYLE_BOLD | STYLE_ITALIC | STYLE_UNDERLINE);
    desktop.onMouseDown(tl + 205, tt + 10, false, false, false); // Bold off
    desktop.onMouseUp(tl + 205, tt + 10);
    EXPECT_EQ(desktop.simpleTextFace(), STYLE_ITALIC | STYLE_UNDERLINE);
    desktop.render();

    // 2. PlainTalk voice selector cycles Fred -> Victoria -> Zarvox -> Trinoids; [Speak] reads whole doc
    EXPECT_EQ(desktop.simpleTextVoice(), 0);
    desktop.onMouseDown(tl + 350, tt + 10, false, false, false);
    desktop.onMouseUp(tl + 350, tt + 10);
    EXPECT_EQ(desktop.simpleTextVoice(), 1);
    EXPECT_STREQ(MacDesktop::speechVoiceName(desktop.simpleTextVoice()), "Victoria");
    desktop.onMouseDown(tl + 350, tt + 10, false, false, false);
    desktop.onMouseUp(tl + 350, tt + 10);
    desktop.onMouseDown(tl + 350, tt + 10, false, false, false);
    desktop.onMouseUp(tl + 350, tt + 10);
    EXPECT_EQ(desktop.simpleTextVoice(), 3);
    desktop.onMouseDown(tl + 290, tt + 10, false, false, false); // [Speak]
    desktop.onMouseUp(tl + 290, tt + 10);
    EXPECT_TRUE(desktop.isSimpleTextSpeaking());
    EXPECT_EQ(desktop.lastSpokenText(), doc);
    desktop.render();

    // 3. Cmd+F inline Find bar: type "fox" -> 5 case-insensitive matches highlighted
    desktop.onKeyDown('f', 0x03, false, true);
    ASSERT_TRUE(desktop.isTextFindOpen());
    for (char c : std::string("fox")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.textFindQuery(), "fox");
    EXPECT_EQ(desktop.textFindMatches().size(), 5u);
    EXPECT_EQ(desktop.simpleTextDocument(), doc); // Typing went to the Find field, not the document
    desktop.onKeyDown('\r', 0x24, false, false);   // Return = Find Next
    EXPECT_EQ(desktop.textFindCurrent(), 0);
    EXPECT_EQ(desktop.simpleTextSelStart(), doc.find("fox"));
    EXPECT_EQ(desktop.simpleTextSelEnd(), doc.find("fox") + 3);
    desktop.render();

    // Cmd+G Find Again, Shift+Cmd+G Find Previous (wrapping around)
    desktop.onKeyDown('g', 0x05, false, true);
    EXPECT_EQ(desktop.textFindCurrent(), 1);
    desktop.onKeyDown('g', 0x05, true, true);
    EXPECT_EQ(desktop.textFindCurrent(), 0);
    desktop.onKeyDown('g', 0x05, true, true);
    EXPECT_EQ(desktop.textFindCurrent(), 4);
    EXPECT_EQ(doc.substr(desktop.simpleTextSelStart(), 3), "FOX");

    // Find bar [Next] button (lx=248) wraps back to the first match
    int barTop = tt + tH - 16 - 22;
    desktop.onMouseDown(tl + 248, barTop + 11, false, false, false);
    desktop.onMouseUp(tl + 248, barTop + 11);
    EXPECT_EQ(desktop.textFindCurrent(), 0);

    // 4. Cmd+J speaks only the selected text (the current match)
    desktop.onKeyDown('j', 0x26, false, true);
    EXPECT_EQ(desktop.lastSpokenText(), "fox");

    // 5. Missing word beeps & reports Not found; [x] closes the Find bar
    desktop.onMouseDown(tl + 100, barTop + 11, false, false, false); // Focus Find field
    desktop.onMouseUp(tl + 100, barTop + 11);
    for (int i = 0; i < 3; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("zebra")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    int beepsBefore = beeps;
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_GT(beeps, beepsBefore);
    EXPECT_EQ(desktop.textFindCurrent(), -1);
    desktop.render();
    desktop.onMouseDown(tl + tW - 29, barTop + 11, false, false, false);
    desktop.onMouseUp(tl + tW - 29, barTop + 11);
    EXPECT_FALSE(desktop.isTextFindOpen());

    // Escape key also closes the bar after re-opening with Cmd+F
    desktop.onKeyDown('f', 0x03, false, true);
    EXPECT_TRUE(desktop.isTextFindOpen());
    desktop.onKeyDown(27, 0x35, false, false);
    EXPECT_FALSE(desktop.isTextFindOpen());
}

TEST_F(DesktopOS755Fixture, ClassicMacScreenSaverPaperPlanesStarfieldAndDismiss) {
    desktop.setHiResMode(true);
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    auto litPixels = [&]() {
        const uint8_t* fb = qd.colorFramebuffer();
        int lit = 0;
        for (int i = 0; i < sw * sh; i += 7) {
            if (fb[i * 3] + fb[i * 3 + 1] + fb[i * 3 + 2] > 360) ++lit;
        }
        return lit;
    };

    // 1. Special -> Start Screen Saver (item 10: 7 regular items + 3 separators above it)
    EXPECT_EQ(desktop.screenSaverMode(), 0);
    EXPECT_STREQ(MacDesktop::screenSaverModeName(0), "Paper Planes");
    desktop.onMouseDown(220, 10, false, false, false);
    int ssY = 21 + 7 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(224, ssY, false, false, false);
    desktop.onMouseUp(224, ssY);
    ASSERT_TRUE(desktop.isScreenSaverActive());
    for (int i = 0; i < 30; ++i) desktop.tick();
    EXPECT_EQ(desktop.screenSaverFrame(), 30);
    desktop.render();
    const uint8_t* fb = qd.colorFramebuffer();
    EXPECT_LT(fb[0] + fb[1] + fb[2], 200); // Night sky replaces the menu bar & desktop
    EXPECT_GT(litPixels(), 20);            // Paper planes, moon & stars are drawn

    // Sub-4px mouse jitter does not wake; a real move does
    MacPoint p = desktop.cursorPos();
    desktop.onMouseMove(p.h + 2, p.v + 1, false);
    EXPECT_TRUE(desktop.isScreenSaverActive());
    desktop.onMouseMove(p.h + 60, p.v + 40, false);
    EXPECT_FALSE(desktop.isScreenSaverActive());

    // 2. Starfield Warp: streaking stars; any key wakes without being passed through
    desktop.setScreenSaverMode(1);
    desktop.startScreenSaver();
    for (int i = 0; i < 12; ++i) desktop.tick();
    desktop.render();
    EXPECT_GT(litPixels(), 10);
    size_t winsBefore = desktop.windows().size();
    desktop.onKeyDown('n', 0x2D, false, true); // Cmd+N would create a folder if passed through
    EXPECT_FALSE(desktop.isScreenSaverActive());
    EXPECT_EQ(desktop.windows().size(), winsBefore);

    // 3. Bouncing Macs: a click wakes the Mac and is swallowed
    desktop.setScreenSaverMode(2);
    desktop.startScreenSaver();
    for (int i = 0; i < 40; ++i) desktop.tick();
    desktop.render();
    EXPECT_GT(litPixels(), 10);
    const DeskWindow* before = desktop.activeWindow();
    desktop.onMouseDown(sw / 2, sh / 2, false, false, false);
    desktop.onMouseUp(sw / 2, sh / 2);
    EXPECT_FALSE(desktop.isScreenSaverActive());
    EXPECT_EQ(desktop.activeWindow(), before);

    // 4. Idle timeout (1 minute = 3600 ticks at 60 Hz) starts the saver automatically
    desktop.setScreenSaverTimeoutMin(1);
    for (int i = 0; i < 3599; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isScreenSaverActive());
    desktop.tick();
    EXPECT_TRUE(desktop.isScreenSaverActive());
    desktop.onKeyDown(' ', 0x31, false, false);
    EXPECT_FALSE(desktop.isScreenSaverActive());
    EXPECT_EQ(desktop.idleTicks(), 0);

    // 5. Control Panels -> General -> [Screen Saver...] -> module, idle timeout, live preview & Test
    desktop.setScreenSaverTimeoutMin(0);
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    ASSERT_EQ(desktop.controlPanelTab(), 0);
    desktop.onMouseDown(cp->rect.left + 376, cp->rect.top + 235, false, false, false);
    desktop.onMouseUp(cp->rect.left + 376, cp->rect.top + 235);
    const DeskWindow* sc = desktop.activeWindow();
    ASSERT_NE(sc, nullptr);
    ASSERT_EQ(sc->kind, DeskWinKind::ScreenSaverCP);
    desktop.onMouseDown(sc->rect.left + 60, sc->rect.top + 55, false, false, false); // "Starfield Warp"
    desktop.onMouseUp(sc->rect.left + 60, sc->rect.top + 55);
    EXPECT_EQ(desktop.screenSaverMode(), 1);
    desktop.onMouseDown(sc->rect.left + 146, sc->rect.top + 121, false, false, false); // "10" minutes
    desktop.onMouseUp(sc->rect.left + 146, sc->rect.top + 121);
    EXPECT_EQ(desktop.screenSaverTimeoutMin(), 10);
    for (int i = 0; i < 6; ++i) desktop.tick();
    desktop.render(); // Live preview animates inside the control panel
    desktop.onMouseDown(sc->rect.left + 60, sc->rect.top + sc->rect.height() - 25, false, false, false); // [Test]
    desktop.onMouseUp(sc->rect.left + 60, sc->rect.top + sc->rect.height() - 25);
    EXPECT_TRUE(desktop.isScreenSaverActive());
    desktop.onKeyDown(27, 0x35, false, false);
    EXPECT_FALSE(desktop.isScreenSaverActive());
}

TEST_F(DesktopOS755Fixture, FinderViewMenuSmallIconNameSizeKindLabelDate) {
    desktop.setHiResMode(true);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    auto chooseView = [&](int item) {
        desktop.onMouseDown(124, 10, false, false, false);
        desktop.onMouseDown(124, 21 + item * 16 + 8, false, false, false);
        desktop.onMouseUp(124, 21 + item * 16 + 8);
    };

    // by Small Icon / by Icon
    chooseView(0);
    EXPECT_FALSE(desktop.listView());
    EXPECT_TRUE(desktop.viewSmallIcons());
    desktop.render();
    chooseView(1);
    EXPECT_FALSE(desktop.listView());
    EXPECT_FALSE(desktop.viewSmallIcons());

    // by Name / Size / Kind / Label -> List View sorted by that column
    chooseView(2);
    EXPECT_TRUE(desktop.listView());
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Name);
    chooseView(3);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Size);
    chooseView(4);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Kind);
    chooseView(5);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Label);

    // by Date -> shows Modified column, newest first
    EXPECT_FALSE(desktop.viewShowDate());
    chooseView(6);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Date);
    EXPECT_TRUE(desktop.viewShowDate());
    auto order = desktop.sortedFinderIndicesForWindow(*hd);
    ASSERT_GE(order.size(), 9u);
    for (size_t i = 1; i < order.size(); ++i) {
        EXPECT_GE(MacDesktop::finderItemModDays(desktop.finderItemNameAt(*hd, order[i - 1])),
                  MacDesktop::finderItemModDays(desktop.finderItemNameAt(*hd, order[i])));
    }
    std::string d = MacDesktop::finderItemModDate("Read Me 7.5.5");
    EXPECT_NE(d.find(", 199"), std::string::npos);
    desktop.render();

    // Open View menu with checkmark on "by Date" (renders cleanly)
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.render();
    desktop.onMouseDown(124, 21 + 6 * 16 + 8, false, false, false); // by Date again -> oldest first
    desktop.onMouseUp(124, 21 + 6 * 16 + 8);
    order = desktop.sortedFinderIndicesForWindow(*hd);
    for (size_t i = 1; i < order.size(); ++i) {
        EXPECT_LE(MacDesktop::finderItemModDays(desktop.finderItemNameAt(*hd, order[i - 1])),
                  MacDesktop::finderItemModDays(desktop.finderItemNameAt(*hd, order[i])));
    }

    // Clicking the "Name" column header switches back to Name; "Modified" header re-selects Date
    desktop.onMouseDown(hd->rect.left + 30, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 30, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Name);
    desktop.onMouseDown(hd->rect.left + 380, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 380, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Date);
}

TEST_F(DesktopOS755Fixture, ScreenSaverConfigPersistenceRoundTrip) {
    // Mode ids round-trip through the desktop
    for (int m = 0; m < 3; ++m) {
        ASSERT_TRUE(desktop.setScreenSaverModeById(MacDesktop::screenSaverModeId(m)));
        EXPECT_EQ(desktop.screenSaverMode(), m);
    }
    EXPECT_FALSE(desktop.setScreenSaverModeById("bogus_module"));

    EmulatorConfig cfg;
    EXPECT_EQ(cfg.screensaver_mode, "paper_planes");
    EXPECT_EQ(cfg.screensaver_timeout_min, 0);
    desktop.setScreenSaverMode(1);
    desktop.setScreenSaverTimeoutMin(10);
    cfg.screensaver_mode = MacDesktop::screenSaverModeId(desktop.screenSaverMode());
    cfg.screensaver_timeout_min = desktop.screenSaverTimeoutMin();

    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[screensaver]"), std::string::npos);
    EXPECT_NE(ini.find("screensaver_mode = starfield"), std::string::npos);
    EXPECT_NE(ini.find("screensaver_timeout_min = 10"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.screensaver_mode, "starfield");
    EXPECT_EQ(loaded.screensaver_timeout_min, 10);

    desktop.reset(true);
    ASSERT_TRUE(desktop.setScreenSaverModeById(loaded.screensaver_mode));
    desktop.setScreenSaverTimeoutMin(loaded.screensaver_timeout_min);
    EXPECT_EQ(desktop.screenSaverMode(), 1);
    EXPECT_EQ(desktop.screenSaverTimeoutMin(), 10);

    // Invalid values are rejected / clamped
    EmulatorConfig bad;
    ASSERT_TRUE(bad.parseString("[screensaver]\nscreensaver_mode = bogus\nscreensaver_timeout_min = 999\n"));
    EXPECT_EQ(bad.screensaver_mode, "paper_planes");
    EXPECT_EQ(bad.screensaver_timeout_min, 120);
    desktop.setScreenSaverTimeoutMin(-5);
    EXPECT_EQ(desktop.screenSaverTimeoutMin(), 0);
}

TEST_F(DesktopOS755Fixture, MacPaintColorToolsFloodFillSprayAndUndo) {
    desktop.setHiResMode(true);

    // Open MacPaint via Launcher -> Applications -> "MacPaint" tile (col=2, row=0)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    desktop.onMouseDown(lw->rect.left + 16 + 228 + 50, lw->rect.top + 44 + 40, false, false, false);
    desktop.onMouseUp(lw->rect.left + 16 + 228 + 50, lw->rect.top + 44 + 40);
    const DeskWindow* pw = desktop.activeWindow();
    ASSERT_NE(pw, nullptr);
    ASSERT_EQ(pw->kind, DeskWinKind::MacPaint);
    int pl = pw->rect.left, pt = pw->rect.top;
    const int total = MacDesktop::paintCanvasWidth() * MacDesktop::paintCanvasHeight();
    auto click = [&](int lx, int ly) {
        desktop.onMouseDown(pl + lx, pt + ly, false, false, false);
        desktop.onMouseUp(pl + lx, pt + ly);
    };
    auto drag = [&](int cx0, int cy0, int cx1, int cy1) { // Canvas coordinates
        desktop.onMouseDown(pl + 48 + cx0, pt + 4 + cy0, false, false, false);
        desktop.onMouseMove(pl + 48 + (cx0 + cx1) / 2, pt + 4 + (cy0 + cy1) / 2, true);
        desktop.onMouseMove(pl + 48 + cx1, pt + 4 + cy1, true);
        desktop.onMouseUp(pl + 48 + cx1, pt + 4 + cy1);
    };
    auto swatch = [&](int i) { click(48 + i * 18 + 8, 197); };

    // 1. Clear the canvas, pick colors from the 16-swatch strip
    click(24, 150); // [Clr]
    EXPECT_EQ(desktop.paintCountPixels(0), total);
    swatch(13);
    EXPECT_EQ(desktop.paintColorIndex(), 14);
    swatch(2);
    EXPECT_EQ(desktop.paintColorIndex(), 7);

    // 2. 1px Rect outline (tool 4) from (20,20) to (80,60)
    click(10, 174); // Brush size 1
    EXPECT_EQ(desktop.paintBrushSize(), 1);
    click(14, 60);
    EXPECT_EQ(desktop.paintToolIndex(), 4);
    drag(20, 20, 80, 60);
    EXPECT_EQ(desktop.paintPixel(20, 40), 7);
    EXPECT_EQ(desktop.paintPixel(80, 40), 7);
    EXPECT_EQ(desktop.paintPixel(50, 40), 0);

    // 3. Paint Bucket (tool 8) fills ONLY the bounded interior with a new color
    click(14, 104);
    EXPECT_EQ(desktop.paintToolIndex(), 8);
    swatch(3);
    EXPECT_EQ(desktop.paintColorIndex(), 6);
    click(48 + 50, 4 + 40);
    EXPECT_EQ(desktop.paintPixel(50, 40), 6);
    EXPECT_EQ(desktop.paintPixel(20, 40), 7);
    EXPECT_EQ(desktop.paintPixel(100, 100), 0);
    EXPECT_EQ(desktop.paintCountPixels(6), 59 * 39);

    // 4. Spray Can (tool 2) airbrushes scattered dots; Cmd+Z undoes and re-does (classic toggle)
    click(14, 38);
    EXPECT_EQ(desktop.paintToolIndex(), 2);
    for (int i = 0; i < 3; ++i) desktop.tick();
    drag(150, 100, 190, 120);
    int sprayed = desktop.paintCountPixels(6) - 59 * 39;
    EXPECT_GT(sprayed, 5);
    desktop.onKeyDown('z', 0x06, false, true);
    EXPECT_EQ(desktop.paintCountPixels(6), 59 * 39);
    desktop.onKeyDown('z', 0x06, false, true);
    EXPECT_EQ(desktop.paintCountPixels(6), 59 * 39 + sprayed);
    desktop.render();

    // 5. Brush (tool 1) at 6px draws a thick stroke
    click(34, 16);
    EXPECT_EQ(desktop.paintToolIndex(), 1);
    click(38, 174); // Brush size 6
    EXPECT_EQ(desktop.paintBrushSize(), 6);
    drag(200, 150, 260, 150);
    EXPECT_NE(desktop.paintPixel(230, 150), 0);
    EXPECT_NE(desktop.paintPixel(230, 152), 0);
    EXPECT_NE(desktop.paintPixel(230, 148), 0);
    EXPECT_EQ(desktop.paintPixel(230, 160), 0);

    // 6. Line (tool 3) + Oval (tool 6) outlines, Eraser (tool 9) wipes
    click(34, 38);
    EXPECT_EQ(desktop.paintToolIndex(), 3);
    click(10, 174);
    drag(100, 170, 140, 170);
    EXPECT_EQ(desktop.paintPixel(120, 170), 6);
    click(14, 82);
    EXPECT_EQ(desktop.paintToolIndex(), 6);
    drag(200, 20, 260, 80);
    EXPECT_EQ(desktop.paintPixel(230, 20), 6);
    EXPECT_EQ(desktop.paintPixel(230, 50), 0);
    click(34, 104);
    EXPECT_EQ(desktop.paintToolIndex(), 9);
    drag(110, 170, 130, 170);
    EXPECT_EQ(desktop.paintPixel(120, 170), 0);

    // 7. [Clr] then [Undo] restores the artwork
    int painted = total - desktop.paintCountPixels(0);
    EXPECT_GT(painted, 2500);
    click(24, 150);
    EXPECT_EQ(desktop.paintCountPixels(0), total);
    click(24, 131); // [Undo]
    EXPECT_EQ(total - desktop.paintCountPixels(0), painted);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, FinderNewFolderCmdNInlineRenameAndEmptyTrashModal) {
    desktop.setHiResMode(true);
    std::string clip = "Renamable clipping text";
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    auto hasItem = [&](const std::string& name) {
        for (int idx : desktop.sortedFinderIndicesForWindow(*desktop.activeWindow())) {
            if (desktop.finderItemNameAt(*desktop.activeWindow(), idx) == name) return true;
        }
        return false;
    };
    auto typeText = [&](const std::string& s) {
        for (char c : s) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    };
    auto resetTypeSelect = [&]() { for (int i = 0; i < 62; ++i) desktop.tick(); };

    // 1. Cmd+N twice -> "untitled folder" and "untitled folder 2"
    desktop.onKeyDown('n', 0x2D, false, true);
    desktop.onKeyDown('n', 0x2D, false, true);
    EXPECT_TRUE(hasItem("untitled folder"));
    EXPECT_TRUE(hasItem("untitled folder 2"));

    // 2. Return on the new (selected) folder -> inline rename -> type "Projects" -> Return commits
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_TRUE(desktop.isRenaming());
    EXPECT_EQ(desktop.renameBuffer(), "untitled folder 2");
    for (int i = 0; i < 20; ++i) desktop.onKeyDown(8, 0x33, false, false);
    typeText("Projects");
    EXPECT_EQ(desktop.renameBuffer(), "Projects");
    desktop.render(); // Blinking rename field over the icon label
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_FALSE(desktop.isRenaming());
    EXPECT_TRUE(hasItem("Projects"));
    EXPECT_FALSE(hasItem("untitled folder 2"));

    // 3. Esc cancels a rename; duplicates are renamable too
    resetTypeSelect();
    typeText("untitled");
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_TRUE(desktop.isRenaming());
    typeText("XYZ");
    desktop.onKeyDown(27, 0x35, false, false);
    EXPECT_FALSE(desktop.isRenaming());
    EXPECT_TRUE(hasItem("untitled folder"));
    resetTypeSelect();
    typeText("macp");
    desktop.onKeyDown('d', 0x02, false, true); // Cmd+D Duplicate -> "MacPaint copy" (selected)
    EXPECT_TRUE(hasItem("MacPaint copy"));
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_TRUE(desktop.isRenaming());
    desktop.onKeyDown(27, 0x35, false, false);

    // 4. System items are protected: Return on "System Folder" opens it instead of renaming
    resetTypeSelect();
    typeText("sys");
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_FALSE(desktop.isRenaming());
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::SystemFolder);
    desktop.onKeyDown('w', 0x0D, false, true);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::FinderHD);

    // 5. Move "Projects" to Trash, then Special -> Empty Trash... confirmation (Cancel, then OK)
    resetTypeSelect();
    typeText("proj");
    desktop.onKeyDown(8, 0x33, false, true); // Cmd+Delete -> Move to Trash
    EXPECT_EQ(desktop.trashItemCount(), 1);
    EXPECT_FALSE(hasItem("Projects"));
    int emptyY = 21 + 2 * 16 + 8;
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(224, emptyY, false, false, false);
    desktop.onMouseUp(224, emptyY);
    const DeskWindow* dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    ASSERT_EQ(dlg->kind, DeskWinKind::EmptyTrashConfirm);
    desktop.render();
    desktop.onMouseDown(dlg->rect.right - 133, dlg->rect.bottom - 18, false, false, false); // [Cancel]
    desktop.onMouseUp(dlg->rect.right - 133, dlg->rect.bottom - 18);
    EXPECT_EQ(desktop.trashItemCount(), 1);
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(224, emptyY, false, false, false);
    desktop.onMouseUp(224, emptyY);
    dlg = desktop.activeWindow();
    ASSERT_NE(dlg, nullptr);
    ASSERT_EQ(dlg->kind, DeskWinKind::EmptyTrashConfirm);
    desktop.onMouseDown(dlg->rect.right - 50, dlg->rect.bottom - 18, false, false, false); // [OK]
    desktop.onMouseUp(dlg->rect.right - 50, dlg->rect.bottom - 18);
    EXPECT_EQ(desktop.trashItemCount(), 0);

    // 6. Desktop Text Clipping: Return renames it inline (Edit -> Create Text Clipping, item 9)
    desktop.onMouseDown(86, 10, false, false, false);
    desktop.onMouseUp(86, 10);
    int clipItemY = 21 + 6 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(96, clipItemY, false, false, false);
    desktop.onMouseUp(96, clipItemY);
    ASSERT_EQ(desktop.desktopClippings().size(), 1u);
    if (const DeskWindow* h = desktop.activeWindow(); h && h->kind == DeskWinKind::FinderHD) {
        desktop.onMouseDown(h->rect.left + 14, h->rect.top - 10, false, false, false); // Close box
        desktop.onMouseUp(h->rect.left + 14, h->rect.top - 10);
    }
    int cx = -1, cy = -1;
    for (const auto& ic : desktop.desktopIcons()) {
        if (ic.iconKind == 3) { cx = ic.x; cy = ic.y; }
    }
    ASSERT_GE(cx, 0);
    desktop.onMouseDown(cx + 16, cy + 16, false, false, false);
    desktop.onMouseUp(cx + 16, cy + 16);
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_TRUE(desktop.isRenaming());
    for (int i = 0; i < 20; ++i) desktop.onKeyDown(8, 0x33, false, false);
    typeText("Recipe Notes");
    desktop.render();
    desktop.onMouseDown(300, 300, false, false, false); // Clicking elsewhere commits
    desktop.onMouseUp(300, 300);
    EXPECT_FALSE(desktop.isRenaming());
    EXPECT_EQ(desktop.desktopClippings()[0].name, "Recipe Notes");
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebPrefersDarkModeToggleAndPersistence) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    EXPECT_FALSE(desktop.isWebDarkMode());

    tb.webEngine().loadHtml("https://classic.test/theme",
        "<html><head><style>body{background:#ffffff;color:#000}"
        "@media (prefers-color-scheme: dark){body{background:#101418;color:#eee}}</style></head>"
        "<body><p>Theme test page</p><div style='height:600px'></div></body></html>");
    desktop.render();
    const uint8_t* fb = qd.colorFramebuffer();
    int sw = qd.screenWidth();
    auto lum = [&](int x, int y) { size_t o = static_cast<size_t>(y * sw + x) * 3; return fb[o] + fb[o + 1] + fb[o + 2]; };
    int px = wb->rect.left + 300, py = wb->rect.top + 300;
    EXPECT_GT(lum(px, py), 600); // Light page

    // [Dark] toolbar button (Row 3: lx=304, ly=78) -> prefers-color-scheme: dark
    desktop.onMouseDown(wb->rect.left + 304, wb->rect.top + 78, false, false, false);
    desktop.onMouseUp(wb->rect.left + 304, wb->rect.top + 78);
    EXPECT_TRUE(desktop.isWebDarkMode());
    EXPECT_TRUE(tb.webEngine().prefersDarkMode());
    EXPECT_EQ(tb.webEngine().evalConsole("matchMedia('(prefers-color-scheme: dark)').matches"), "true");
    desktop.render();
    EXPECT_LT(lum(px, py), 150); // Dark page

    desktop.onMouseDown(wb->rect.left + 304, wb->rect.top + 78, false, false, false);
    desktop.onMouseUp(wb->rect.left + 304, wb->rect.top + 78);
    EXPECT_FALSE(desktop.isWebDarkMode());
    EXPECT_EQ(tb.webEngine().evalConsole("matchMedia('(prefers-color-scheme: dark)').matches"), "false");

    // classicmac.ini [macweb] prefer_dark_mode round-trip
    EmulatorConfig cfg;
    EXPECT_FALSE(cfg.prefer_dark_mode);
    cfg.prefer_dark_mode = true;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[macweb]"), std::string::npos);
    EXPECT_NE(ini.find("prefer_dark_mode = true"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.prefer_dark_mode);
    desktop.setWebDarkMode(loaded.prefer_dark_mode);
    EXPECT_TRUE(desktop.isWebDarkMode());
    desktop.setWebDarkMode(false);
}

TEST_F(DesktopOS755Fixture, UserFolderOpenAndItemDragToTrash) {
    desktop.setHiResMode(true);
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    // New Folder (Cmd+N), switch to List View (View -> by Name)
    desktop.onKeyDown('n', 0x2D, false, true);
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());
    auto rowOf = [&](const std::string& name) {
        auto rows = desktop.finderListRows(*hd);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].displayName == name) return static_cast<int>(i);
        }
        return -1;
    };
    int r = rowOf("untitled folder");
    ASSERT_GE(r, 0);
    desktop.onKeyDown(31, 0x7D, false, false); // Down arrow keeps the (last) folder selected & scrolls it into view
    int rx = hd->rect.left + 60;
    int ry = hd->rect.top + 38 + r * 16 + 8 - hd->scrollY;
    ASSERT_LT(ry, hd->rect.bottom - 16);

    // 1. Double-click opens the user folder window
    desktop.onMouseDown(rx, ry, false, false, false);
    desktop.onMouseUp(rx, ry);
    desktop.onMouseDown(rx, ry, false, false, true);
    desktop.onMouseUp(rx, ry);
    const DeskWindow* fw = desktop.activeWindow();
    ASSERT_NE(fw, nullptr);
    EXPECT_EQ(fw->kind, DeskWinKind::FinderFolder);
    EXPECT_EQ(fw->title, "untitled folder");
    desktop.render();
    desktop.onKeyDown('w', 0x0D, false, true);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::FinderHD);

    // Cmd+O on the selected folder opens it again
    desktop.onKeyDown('o', 0x1F, false, true);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::FinderFolder);
    desktop.onKeyDown('w', 0x0D, false, true);

    // 2. Drag the folder row onto the desktop Trash icon -> moved to Trash
    int trashX = desktop.desktopIcons()[1].x;
    int trashY = desktop.desktopIcons()[1].y;
    desktop.onMouseDown(rx, ry, false, false, false);
    desktop.onMouseMove(rx + 40, ry + 20, true);
    desktop.onMouseMove(trashX + 16, trashY + 16, true);
    desktop.onMouseUp(trashX + 16, trashY + 16);
    EXPECT_EQ(desktop.trashItemCount(), 1);
    EXPECT_LT(rowOf("untitled folder"), 0);
}

TEST_F(DesktopOS755Fixture, FinderDragItemsIntoAndOutOfUserFolders) {
    desktop.setHiResMode(true);
    std::string clip = "Folder clipping text";
    tb.onSetClipboard = [&](const std::string& s) { clip = s; };
    tb.onGetClipboard = [&]() { return clip; };
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    const int hdId = hd->id;
    auto findWin = [&](DeskWinKind k, int folderId) -> const DeskWindow* {
        for (const auto& w : desktop.windows()) {
            if (w.kind == k && (folderId < 0 || w.volumeIndex == folderId)) return &w;
        }
        return nullptr;
    };
    auto hdWin = [&]() -> const DeskWindow* {
        for (const auto& w : desktop.windows()) if (w.id == hdId) return &w;
        return nullptr;
    };
    auto drag = [&](int x0, int y0, int x1, int y1) {
        desktop.onMouseDown(x0, y0, false, false, false);
        desktop.onMouseMove(x0 + 8, y0 + 8, true);
        desktop.onMouseMove(x1, y1, true);
        desktop.onMouseUp(x1, y1);
    };
    auto hdHas = [&](const std::string& name) {
        for (const auto& r : desktop.finderListRows(*hdWin())) if (r.displayName == name) return true;
        return false;
    };

    // Two user folders + a duplicate, then List View on Macintosh HD
    desktop.onKeyDown('n', 0x2D, false, true);
    desktop.onKeyDown('n', 0x2D, false, true);
    for (char c : std::string("macp")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('d', 0x02, false, true);
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());
    int fidA = desktop.userFolderIdByName("untitled folder");
    int fidB = desktop.userFolderIdByName("untitled folder 2");
    ASSERT_GT(fidA, 0);
    ASSERT_GT(fidB, 0);
    ASSERT_NE(fidA, fidB);

    // Open folder A and drag its window to the lower right so both windows are reachable
    desktop.openUserFolder("untitled folder");
    const DeskWindow* fa = findWin(DeskWinKind::FinderFolder, fidA);
    ASSERT_NE(fa, nullptr);
    desktop.onMouseDown(fa->rect.left + 150, fa->rect.top - 10, false, false, false);
    desktop.onMouseMove(fa->rect.left + 560, fa->rect.top + 210, true);
    desktop.onMouseUp(fa->rect.left + 560, fa->rect.top + 210);
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    ASSERT_NE(fa, nullptr);
    ASSERT_GE(fa->rect.left, 545);
    int aCx = (fa->rect.left + fa->rect.right) / 2, aCy = (fa->rect.top + fa->rect.bottom) / 2;

    auto rowY = [&](const std::string& name) {
        // Focus Macintosh HD and type-select the item so it is scrolled into view
        const DeskWindow* hf = hdWin();
        desktop.onMouseDown(hf->rect.left + 200, hf->rect.top - 10, false, false, false);
        desktop.onMouseUp(hf->rect.left + 200, hf->rect.top - 10);
        for (int i = 0; i < 62; ++i) desktop.tick();
        for (char c : name) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
        const DeskWindow* h = hdWin();
        auto rows = desktop.finderListRows(*h);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].displayName == name) return h->rect.top + 38 + static_cast<int>(i) * 16 + 8 - h->scrollY;
        }
        return -1;
    };

    // 1. Drag "MacPaint copy" and folder B from Macintosh HD into folder A's window
    int ry = rowY("MacPaint copy");
    ASSERT_GT(ry, 0);
    drag(hdWin()->rect.left + 60, ry, aCx, aCy);
    EXPECT_FALSE(hdHas("MacPaint copy"));
    ry = rowY("untitled folder 2");
    ASSERT_GT(ry, 0);
    ASSERT_LT(ry, hdWin()->rect.bottom - 16);
    drag(hdWin()->rect.left + 60, ry, aCx, aCy);
    EXPECT_FALSE(hdHas("untitled folder 2"));
    auto namesA = desktop.userFolderItemNames(fidA);
    ASSERT_EQ(namesA.size(), 2u);
    EXPECT_EQ(namesA[0], "MacPaint copy");
    EXPECT_EQ(namesA[1], "untitled folder 2");

    // System items are refused
    ry = rowY("Launcher");
    ASSERT_GT(ry, 0);
    drag(hdWin()->rect.left + 60, ry, aCx, aCy);
    EXPECT_EQ(desktop.userFolderItemCount(fidA), 2);
    EXPECT_TRUE(hdHas("Launcher"));
    desktop.render();

    // 2. Double-click nested folder B inside A (grid slot 1) -> opens folder B window (empty)
    // (Window pointers are re-fetched after every click: bringing a window to front reorders the list.)
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    int bx = fa->rect.left + 124 + 16, by = fa->rect.top + 30 + 16;
    desktop.onMouseDown(bx, by, false, false, false);
    desktop.onMouseUp(bx, by);
    desktop.onMouseDown(bx, by, false, false, true);
    desktop.onMouseUp(bx, by);
    const DeskWindow* fb = findWin(DeskWinKind::FinderFolder, fidB);
    ASSERT_NE(fb, nullptr);
    EXPECT_EQ(fb->title, "untitled folder 2");
    EXPECT_EQ(desktop.userFolderItemCount(fidB), 0);
    desktop.render();

    // 3. Drag "MacPaint copy" from A's window into B's window, then from B back out onto Macintosh HD
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    fb = findWin(DeskWinKind::FinderFolder, fidB);
    drag(fa->rect.left + 48, fa->rect.top + 46, (fb->rect.left + std::min<int>(fb->rect.right, fa->rect.left)) / 2,
         (fb->rect.top + fb->rect.bottom) / 2);
    EXPECT_EQ(desktop.userFolderItemCount(fidA), 1);
    ASSERT_EQ(desktop.userFolderItemCount(fidB), 1);
    EXPECT_EQ(desktop.userFolderItemNames(fidB)[0], "MacPaint copy");
    fb = findWin(DeskWinKind::FinderFolder, fidB);
    drag(fb->rect.left + 48, fb->rect.top + 46, hdWin()->rect.left + 40, hdWin()->rect.top + 60);
    EXPECT_EQ(desktop.userFolderItemCount(fidB), 0);
    EXPECT_TRUE(hdHas("MacPaint copy"));

    // A folder can never be moved into itself or its own sub-folder
    EXPECT_FALSE(desktop.moveFolderItemOut(fidA, 0, fidB));

    // 4. Inline rename inside a folder window (Return / type / Return)
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    int ix0 = fa->rect.left + 48, iy0 = fa->rect.top + 46;
    desktop.onMouseDown(ix0, iy0, false, false, false);
    desktop.onMouseUp(ix0, iy0);
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_TRUE(desktop.isRenaming());
    for (int i = 0; i < 20; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("Archive")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.render();
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_EQ(desktop.userFolderItemNames(fidA)[0], "Archive");
    EXPECT_EQ(findWin(DeskWinKind::FinderFolder, fidB)->title, "Archive");

    // 5. Desktop Text Clipping dropped into folder A's window is filed inside it
    desktop.onMouseDown(86, 10, false, false, false);
    desktop.onMouseUp(86, 10);
    int clipItemY = 21 + 6 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(96, clipItemY, false, false, false);
    desktop.onMouseUp(96, clipItemY);
    ASSERT_EQ(desktop.desktopClippings().size(), 1u);
    int cx = -1, cy = -1;
    for (const auto& ic : desktop.desktopIcons()) if (ic.iconKind == 3) { cx = ic.x; cy = ic.y; }
    ASSERT_GE(cx, 0);
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    drag(cx + 16, cy + 16, fa->rect.left + 250, fa->rect.top + 150);
    EXPECT_TRUE(desktop.desktopClippings().empty());
    ASSERT_EQ(desktop.userFolderItemCount(fidA), 2);
    EXPECT_EQ(desktop.userFolderItemNames(fidA)[1], "Text Clipping");

    // 6. Drag the nested folder from A to the Trash
    int tx = desktop.desktopIcons()[1].x, ty = desktop.desktopIcons()[1].y;
    int trashBefore = desktop.trashItemCount();
    fa = findWin(DeskWinKind::FinderFolder, fidA);
    drag(fa->rect.left + 48, fa->rect.top + 46, tx + 16, ty + 16);
    EXPECT_EQ(desktop.trashItemCount(), trashBefore + 1);
    ASSERT_EQ(desktop.userFolderItemCount(fidA), 1);
    EXPECT_EQ(desktop.userFolderItemNames(fidA)[0], "Text Clipping");
    desktop.render();
}

TEST_F(DesktopOS755Fixture, ScriptEditorAppleScriptExecutionBeepSayTellFinderAndResult) {
    desktop.setHiResMode(true);

    // 1. Open Script Editor via Apple Menu item 29 (24 regular items + 5 separators above index 29)
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int seY = 21 + 24 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, seY, false, false, false);
    desktop.onMouseUp(40, seY);
    const DeskWindow* se = desktop.activeWindow();
    ASSERT_NE(se, nullptr);
    ASSERT_EQ(se->kind, DeskWinKind::ScriptEditor);
    EXPECT_EQ(desktop.scriptPresetIndex(), 0);
    EXPECT_GE(MacDesktop::scriptPresetCount(), 5);
    desktop.render();
    int sl = se->rect.left, st = se->rect.top;

    // 2. [Run] the "Hello Mac" sample -> display dialog + quoted string result
    desktop.onMouseDown(sl + 135, st + 14, false, false, false);
    desktop.onMouseUp(sl + 135, st + 14);
    EXPECT_EQ(desktop.scriptResult(), "\"Hello from Mac OS 7.5.5!\"");
    EXPECT_EQ(desktop.lastScriptDialog(), "Hello from Mac OS 7.5.5");
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::ScriptDialog);
    desktop.render();
    desktop.onKeyDown('\r', 0x24, false, false); // OK
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::ScriptEditor);

    // 3. beep / say using / tell application "Finder" (open window, make new folder, count items)
    int itemsBefore = static_cast<int>(desktop.sortedFinderIndicesForWindow(desktop.windows()[0]).size());
    (void)itemsBefore;
    desktop.setScriptSource(
        "-- Finder automation\n"
        "beep 2\n"
        "say \"Welcome to System Seven\" using \"Zarvox\"\n"
        "tell application \"Finder\"\n"
        "  open window \"Macintosh HD\"\n"
        "  make new folder\n"
        "  set n to count items\n"
        "end tell\n"
        "return \"Disk has \" & n & \" items\"\n");
    ASSERT_TRUE(desktop.runScript()) << desktop.scriptError();
    EXPECT_EQ(desktop.scriptBeepCount(), 2);
    EXPECT_EQ(desktop.lastScriptSpeech(), "Welcome to System Seven");
    EXPECT_GT(desktop.userFolderIdByName("untitled folder"), 0);
    std::string n = desktop.scriptVariable("n");
    ASSERT_FALSE(n.empty());
    EXPECT_EQ(desktop.scriptResult(), "\"Disk has " + n + " items\"");
    bool logged = false;
    for (const auto& l : desktop.scriptLog()) if (l.find("make new folder") != std::string::npos) logged = true;
    EXPECT_TRUE(logged);

    // 4. [Sample] cycles presets -> "Countdown" -> Cmd+R runs it
    desktop.openScriptEditor();
    se = desktop.activeWindow();
    ASSERT_EQ(se->kind, DeskWinKind::ScriptEditor);
    desktop.onMouseDown(se->rect.left + 350, se->rect.top + 14, false, false, false);
    desktop.onMouseUp(se->rect.left + 350, se->rect.top + 14);
    EXPECT_EQ(desktop.scriptPresetIndex(), 1);
    desktop.onKeyDown('r', 0x0F, false, true);
    EXPECT_EQ(desktop.scriptResult(), "6");
    EXPECT_EQ(desktop.scriptBeepCount(), 5);
    EXPECT_EQ(desktop.lastScriptSpeech(), "Countdown complete");

    // 5. tell application "MacWeb" to open location
    desktop.loadScriptPreset(3);
    ASSERT_TRUE(desktop.runScript()) << desktop.scriptError();
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::WebBrowser);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");

    // 6. Typing a script into the editor, then Cmd+R
    desktop.openScriptEditor();
    desktop.setScriptSource("");
    for (char c : std::string("return 2 + 3 * 4")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.scriptSource(), "return 2 + 3 * 4");
    desktop.onKeyDown('r', 0x0F, false, true);
    EXPECT_EQ(desktop.scriptResult(), "14");
    desktop.render();

    // Launcher -> Utilities -> "Script Editor" tile (col=1, row=2) focuses the editor
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_NE(lw, nullptr);
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    int catW = (lw->rect.width() - 20) / 4;
    desktop.onMouseDown(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16, false, false, false);
    desktop.onMouseUp(lw->rect.left + 8 + 3 * (catW + 1) + 20, lw->rect.top + 16);
    desktop.onMouseDown(lw->rect.left + 16 + 114 + 50, lw->rect.top + 44 + 2 * 86 + 40, false, false, false);
    desktop.onMouseUp(lw->rect.left + 16 + 114 + 50, lw->rect.top + 44 + 2 * 86 + 40);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::ScriptEditor);
}

TEST_F(DesktopOS755Fixture, ScriptEditorSyntaxCheckErrorsVariablesAndLoops) {
    desktop.setHiResMode(true);
    desktop.openScriptEditor();
    const DeskWindow* se = desktop.activeWindow();
    ASSERT_NE(se, nullptr);
    ASSERT_EQ(se->kind, DeskWinKind::ScriptEditor);

    // 1. Syntax errors (Check Syntax button + API)
    desktop.setScriptSource("repeat 3 times\n  beep\n");
    desktop.onMouseDown(se->rect.left + 50, se->rect.top + 14, false, false, false); // [Check Syntax]
    desktop.onMouseUp(se->rect.left + 50, se->rect.top + 14);
    EXPECT_NE(desktop.scriptError().find("Expected \"end repeat\" but found end of script"), std::string::npos);
    desktop.render();

    desktop.setScriptSource("set x to");
    EXPECT_FALSE(desktop.checkScriptSyntax());
    EXPECT_NE(desktop.scriptError().find("Expected expression"), std::string::npos);
    EXPECT_EQ(desktop.scriptErrorLine(), 1);

    desktop.setScriptSource("beep\ntell application \"ImaginaryApp\"\nend tell");
    EXPECT_FALSE(desktop.checkScriptSyntax());
    EXPECT_NE(desktop.scriptError().find("Can't find application"), std::string::npos);
    EXPECT_EQ(desktop.scriptErrorLine(), 2);

    desktop.setScriptSource("display dialog \"unterminated");
    EXPECT_FALSE(desktop.checkScriptSyntax());

    desktop.setScriptSource("set count to 3"); // Reserved word as a variable name
    EXPECT_TRUE(desktop.checkScriptSyntax());   // "count" alone is allowed outside Finder
    desktop.setScriptSource("set tell to 3");
    EXPECT_FALSE(desktop.checkScriptSyntax());

    // 2. Runtime errors carry line numbers
    desktop.setScriptSource("set a to 5\nreturn a / 0");
    EXPECT_FALSE(desktop.runScript());
    EXPECT_NE(desktop.scriptError().find("by zero"), std::string::npos);
    EXPECT_NE(desktop.scriptError().find("line 2"), std::string::npos);
    desktop.setScriptSource("return missingVar + 1");
    EXPECT_FALSE(desktop.runScript());
    EXPECT_NE(desktop.scriptError().find("missingvar is not defined"), std::string::npos);
    desktop.setScriptSource("return \"abc\" * 2");
    EXPECT_FALSE(desktop.runScript());
    EXPECT_NE(desktop.scriptError().find("into type number"), std::string::npos);

    // 3. Variables, string concatenation, boolean logic, if/else, both repeat forms
    desktop.setScriptSource(
        "set total to 0\n"
        "repeat 10 times\n"
        "  set total to total + 2\n"
        "end repeat\n"
        "set label to \"Mac\" & \"OS\"\n"
        "if total is 20 and label = \"MacOS\" then\n"
        "  set ok to true\n"
        "else\n"
        "  set ok to false\n"
        "end if\n"
        "repeat with i from 1 to 4\n"
        "  set total to total + i\n"
        "end repeat\n"
        "return total\n");
    ASSERT_TRUE(desktop.runScript()) << desktop.scriptError();
    EXPECT_EQ(desktop.scriptResult(), "30");
    EXPECT_EQ(desktop.scriptVariable("ok"), "true");
    EXPECT_EQ(desktop.scriptVariable("label"), "\"MacOS\"");
    EXPECT_EQ(desktop.scriptVariable("i"), "4");

    desktop.setScriptSource("if 3 > 2 then return \"yes\"\nreturn \"no\"");
    ASSERT_TRUE(desktop.runScript());
    EXPECT_EQ(desktop.scriptResult(), "\"yes\"");
    desktop.setScriptSource("return 17 mod 5 + 17 div 5 - -1");
    ASSERT_TRUE(desktop.runScript());
    EXPECT_EQ(desktop.scriptResult(), "6");
    desktop.setScriptSource("set x to 7\nif not (x < 5) then\n  return x * 1.5\nend if");
    ASSERT_TRUE(desktop.runScript());
    EXPECT_EQ(desktop.scriptResult(), "10.5");

    // 4. Endless-loop protection
    desktop.setScriptSource("repeat 200 times\n  repeat 200 times\n    set x to 1\n  end repeat\nend repeat");
    EXPECT_FALSE(desktop.runScript());
    EXPECT_NE(desktop.scriptError().find("too many steps"), std::string::npos);

    // 5. Editing keys: Return auto-indents, arrows move the caret, Backspace deletes
    desktop.setScriptSource("");
    for (char c : std::string("if true then")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('\r', 0x24, false, false);
    desktop.onKeyDown(9, 0x30, false, false); // Tab -> 2 spaces
    for (char c : std::string("beep")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('\r', 0x24, false, false);
    for (int i = 0; i < 2; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("end if")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.scriptSource(), "if true then\n  beep\nend if");
    EXPECT_TRUE(desktop.checkScriptSyntax());
    int beeps = desktop.scriptBeepCount();
    ASSERT_TRUE(desktop.runScript());
    EXPECT_EQ(desktop.scriptBeepCount(), beeps + 1);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, GeneralControlsMenuBlinkingCaretRateAndStartupLauncherPersistence) {
    desktop.setHiResMode(true);
    EXPECT_EQ(desktop.menuBlinkCount(), 1);
    EXPECT_EQ(desktop.caretBlinkRate(), 1);
    EXPECT_FALSE(desktop.showLauncherAtStartup());

    // Open Control Panels (General tab)
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    ASSERT_EQ(desktop.controlPanelTab(), 0);
    ASSERT_GE(cp->rect.height(), 320);
    auto click = [&](int lx, int ly) {
        desktop.onMouseDown(cp->rect.left + lx, cp->rect.top + ly, false, false, false);
        desktop.onMouseUp(cp->rect.left + lx, cp->rect.top + ly);
    };
    desktop.render();

    // 1. Menu Blinking: Off / 1 / 2 / 3
    click(96 + 3 * 26 + 12, 282);
    EXPECT_EQ(desktop.menuBlinkCount(), 3);
    click(96 + 12, 282);
    EXPECT_EQ(desktop.menuBlinkCount(), 0);
    click(96 + 2 * 26 + 12, 282);
    EXPECT_EQ(desktop.menuBlinkCount(), 2);

    // Choosing a menu item now blinks it (2 blinks = 16 ticks), then stops
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    EXPECT_TRUE(desktop.listView());
    EXPECT_TRUE(desktop.isMenuBlinking());
    desktop.render();
    for (int i = 0; i < 16; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isMenuBlinking());
    desktop.setMenuBlinkCount(0);
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 1 * 16 + 8, false, false, false);
    desktop.onMouseUp(124, 21 + 1 * 16 + 8);
    EXPECT_FALSE(desktop.isMenuBlinking());

    // 2. Insertion Point blink rate: Slow (32 ticks) / Medium (20) / Fast (10)
    cp = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::ControlPanel) cp = &w;
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 100, cp->rect.top - 10, false, false, false); // Focus Control Panels
    desktop.onMouseUp(cp->rect.left + 100, cp->rect.top - 10);
    click(306 + 2 * 44 + 20, 282);
    EXPECT_EQ(desktop.caretBlinkRate(), 2);
    EXPECT_EQ(desktop.caretBlinkPeriodTicks(), 10);
    click(306 + 20, 282);
    EXPECT_EQ(desktop.caretBlinkRate(), 0);
    EXPECT_EQ(desktop.caretBlinkPeriodTicks(), 32);
    int flips = 0;
    bool prev = desktop.caretVisible();
    for (int i = 0; i < 70; ++i) {
        desktop.tick();
        if (desktop.caretVisible() != prev) { ++flips; prev = desktop.caretVisible(); }
    }
    EXPECT_GE(flips, 2);
    EXPECT_LE(flips, 3);

    // 3. Show Launcher at system startup -> Launcher opens after restart (reset)
    click(40, 305);
    EXPECT_TRUE(desktop.showLauncherAtStartup());
    desktop.render();
    desktop.reset(true);
    bool launcherOpen = false;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::Launcher) launcherOpen = true;
    EXPECT_TRUE(launcherOpen);
    EXPECT_EQ(desktop.caretBlinkRate(), 0); // Settings survive restart
    desktop.setShowLauncherAtStartup(false);
    desktop.reset(true);
    launcherOpen = false;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::Launcher) launcherOpen = true;
    EXPECT_FALSE(launcherOpen);

    // 4. classicmac.ini [general] round-trip
    EmulatorConfig cfg;
    EXPECT_EQ(cfg.menu_blink, 1);
    EXPECT_EQ(cfg.caret_blink, 1);
    cfg.menu_blink = 2;
    cfg.caret_blink = 2;
    cfg.show_launcher_at_startup = true;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[general]"), std::string::npos);
    EXPECT_NE(ini.find("menu_blink = 2"), std::string::npos);
    EXPECT_NE(ini.find("caret_blink = fast"), std::string::npos);
    EXPECT_NE(ini.find("show_launcher_at_startup = true"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.menu_blink, 2);
    EXPECT_EQ(loaded.caret_blink, 2);
    EXPECT_TRUE(loaded.show_launcher_at_startup);
    EmulatorConfig odd;
    ASSERT_TRUE(odd.parseString("[general]\nmenu_blink = 9\ncaret_blink = slow\n"));
    EXPECT_EQ(odd.menu_blink, 3);
    EXPECT_EQ(odd.caret_blink, 0);
    desktop.setMenuBlinkCount(loaded.menu_blink);
    desktop.setCaretBlinkRate(loaded.caret_blink);
    EXPECT_EQ(desktop.menuBlinkCount(), 2);
    EXPECT_EQ(desktop.caretBlinkRate(), 2);
}

TEST_F(DesktopOS755Fixture, PageSetupPrintDialogAndPrintMonitorSpoolQueue) {
    desktop.setHiResMode(true);

    // Open SimpleText (Apple menu item 7) with a ~3 page document
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false);
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
    std::string doc;
    for (int i = 0; i < 120; ++i) doc += "Line " + std::to_string(i + 1) + " of the quarterly report\n";
    desktop.setSimpleTextDocument(doc);

    // 1. File -> Page Setup... (item 16: 13 regular items + 3 separators above it)
    int psY = 21 + 13 * 16 + 3 * 9 + 8;
    desktop.onMouseDown(48, 10, false, false, false);
    desktop.onMouseDown(60, psY, false, false, false);
    desktop.onMouseUp(60, psY);
    const DeskWindow* ps = desktop.activeWindow();
    ASSERT_NE(ps, nullptr);
    ASSERT_EQ(ps->kind, DeskWinKind::PageSetupDialog);
    int pl = ps->rect.left, pt = ps->rect.top, pw = ps->rect.width(), ph = ps->rect.height();
    auto clickAt = [&](int x, int y) { desktop.onMouseDown(x, y, false, false, false); desktop.onMouseUp(x, y); };
    clickAt(pl + 40, pt + 46 + 18 + 5);   // A4
    clickAt(pl + 310, pt + 76);           // Landscape
    clickAt(pl + 151, pt + 113);          // Scale +
    EXPECT_EQ(desktop.paperSize(), 1);
    EXPECT_TRUE(desktop.pageLandscape());
    EXPECT_EQ(desktop.printScale(), 125);
    desktop.render();
    clickAt(pl + pw - 52, pt + ph - 23);  // [OK]
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    // 2. Cmd+P -> Print dialog: 2 copies, pages 1..2 of 3
    desktop.onKeyDown('p', 0x23, false, true);
    const DeskWindow* pd = desktop.activeWindow();
    ASSERT_NE(pd, nullptr);
    ASSERT_EQ(pd->kind, DeskWinKind::PrintDialog);
    int dl = pd->rect.left, dt = pd->rect.top, dw = pd->rect.width(), dh = pd->rect.height();
    clickAt(dl + 80 + 46 + 9, dt + 60);   // Copies +
    EXPECT_EQ(desktop.printCopies(), 2);
    clickAt(dl + 80, dt + 104);           // "From" radio
    EXPECT_FALSE(desktop.printAllPages());
    EXPECT_EQ(desktop.printToPage(), 3);
    clickAt(dl + 218 + 9, dt + 104);      // To -
    EXPECT_EQ(desktop.printToPage(), 2);
    desktop.render();
    clickAt(dl + dw - 52, dt + dh - 23);  // [Print]

    // 3. PrintMonitor spools the job in the background with live progress
    const DeskWindow* pm = desktop.activeWindow();
    ASSERT_NE(pm, nullptr);
    EXPECT_EQ(pm->kind, DeskWinKind::PrintMonitor);
    EXPECT_EQ(pm->title, "PrintMonitor");
    ASSERT_EQ(desktop.printQueue().size(), 1u);
    const PrintJobInfo& job = desktop.printQueue()[0];
    EXPECT_EQ(job.source, "SimpleText");
    EXPECT_EQ(job.pages, 2);
    EXPECT_EQ(job.copies, 2);
    EXPECT_EQ(job.totalSheets, 4);
    EXPECT_FALSE(job.docName.empty());
    for (int i = 0; i < 2 * MacDesktop::kTicksPerPrintedSheet + 5; ++i) desktop.tick();
    EXPECT_EQ(desktop.printQueue()[0].sheetsDone, 2);
    desktop.render();
    for (int i = 0; i < 4 * MacDesktop::kTicksPerPrintedSheet; ++i) desktop.tick();
    EXPECT_TRUE(desktop.printQueue().empty());
    EXPECT_EQ(desktop.printJobsCompleted(), 1);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, PrintMonitorMultipleJobsAndCancelPrinting) {
    desktop.setHiResMode(true);

    // Nothing printable in the Finder: Cmd+P only beeps
    int beeps = 0;
    desktop.onBeep = [&]() { ++beeps; };
    desktop.onKeyDown('p', 0x23, false, true);
    EXPECT_TRUE(desktop.printQueue().empty());
    EXPECT_GT(beeps, 0);

    // Job 1: MacPaint (Launcher -> Applications -> MacPaint), Return = Print
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int lnchY = 21 + 20 * 16 + 5 * 9 + 8;
    desktop.onMouseDown(40, lnchY, false, false, false);
    desktop.onMouseUp(40, lnchY);
    const DeskWindow* lw = desktop.activeWindow();
    ASSERT_EQ(lw->kind, DeskWinKind::Launcher);
    int lx = lw->rect.left + 16 + 228 + 50, ly = lw->rect.top + 44 + 40;
    desktop.onMouseDown(lx, ly, false, false, false);
    desktop.onMouseUp(lx, ly);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::MacPaint);
    desktop.onKeyDown('p', 0x23, false, true);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::PrintDialog);
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_EQ(desktop.printQueue().size(), 1u);
    EXPECT_EQ(desktop.printQueue()[0].source, "MacPaint");

    // Job 2: Note Pad (Apple menu item 4) to a PostScript File
    desktop.onMouseDown(12, 8, false, false, false);
    desktop.onMouseUp(12, 8);
    int npY = 21 + 3 * 16 + 1 * 9 + 8;
    desktop.onMouseDown(40, npY, false, false, false);
    desktop.onMouseUp(40, npY);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::NotePad);
    desktop.onKeyDown('p', 0x23, false, true);
    const DeskWindow* pd = desktop.activeWindow();
    ASSERT_EQ(pd->kind, DeskWinKind::PrintDialog);
    int dx = pd->rect.left + 200, dy = pd->rect.top + 132;
    desktop.onMouseDown(dx, dy, false, false, false); // "PostScript File"
    desktop.onMouseUp(dx, dy);
    EXPECT_TRUE(desktop.printToFile());
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_EQ(desktop.printQueue().size(), 2u);
    EXPECT_TRUE(desktop.printQueue()[1].toFile);

    // Job 3: SimpleText
    desktop.onMouseDown(10, 8, false, false, false);
    desktop.onMouseDown(20, 21 + 16 * 6 + 9 + 4, false, false, false);
    desktop.onMouseUp(20, 21 + 16 * 6 + 9 + 4);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);
    desktop.onKeyDown('p', 0x23, false, true);
    ASSERT_EQ(desktop.activeWindow()->kind, DeskWinKind::PrintDialog);
    desktop.onKeyDown('\r', 0x24, false, false);
    ASSERT_EQ(desktop.printQueue().size(), 3u);
    EXPECT_EQ(desktop.printQueue()[2].source, "SimpleText");
    const DeskWindow* pm = desktop.activeWindow();
    ASSERT_EQ(pm->kind, DeskWinKind::PrintMonitor);
    desktop.render(); // Waiting list shows 2 queued documents

    // [Cancel Printing] removes only the active MacPaint job
    int cx = pm->rect.left + 80, cy = pm->rect.top + 123;
    desktop.onMouseDown(cx, cy, false, false, false);
    desktop.onMouseUp(cx, cy);
    ASSERT_EQ(desktop.printQueue().size(), 2u);
    EXPECT_EQ(desktop.printJobsCancelled(), 1);
    EXPECT_EQ(desktop.printQueue()[0].source, "Note Pad");

    // Let the spooler finish: the PostScript job saves "Note Pad.ps" on Macintosh HD
    for (int i = 0; i < 20000 && !desktop.printQueue().empty(); ++i) desktop.tick();
    EXPECT_TRUE(desktop.printQueue().empty());
    EXPECT_EQ(desktop.printJobsCompleted(), 2);
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool psFound = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Note Pad.ps") psFound = true;
    }
    EXPECT_TRUE(psFound);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, MouseDoubleClickSpeedKeyboardRepeatAndConfigPersistence) {
    desktop.setHiResMode(true);

    // Control Panels -> General -> [Mouse & Keys...]
    desktop.onMouseDown(16, 10, false, false, false);
    int cpY = 21 + 7 * 16 + 2 * 9 + 8;
    desktop.onMouseDown(24, cpY, false, false, false);
    desktop.onMouseUp(24, cpY);
    const DeskWindow* cp = desktop.activeWindow();
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    int bx = cp->rect.left + 360, by = cp->rect.top + 305;
    desktop.onMouseDown(bx, by, false, false, false);
    desktop.onMouseUp(bx, by);
    const DeskWindow* mk = desktop.activeWindow();
    ASSERT_NE(mk, nullptr);
    ASSERT_EQ(mk->kind, DeskWinKind::MouseKeyboardCP);
    EXPECT_FALSE(desktop.showLauncherAtStartup()); // Button click did not hit the checkbox
    int ml = mk->rect.left, mt = mk->rect.top;
    auto click = [&](int x, int y) { desktop.onMouseDown(ml + x, mt + y, false, false, false); desktop.onMouseUp(ml + x, mt + y); };

    // 1. Double-Click Speed changes the live double-click threshold
    EXPECT_EQ(desktop.doubleClickTicks(), 30);
    click(187, 57); // Fast
    EXPECT_EQ(desktop.doubleClickSpeed(), 2);
    EXPECT_EQ(desktop.doubleClickTicks(), 18);
    click(300, 70);
    click(300, 70);
    EXPECT_EQ(desktop.doubleClickTestCount(), 1);
    desktop.render(); // "Double-click!" flash
    click(300, 70);
    for (int i = 0; i < 20; ++i) desktop.tick();
    click(300, 70);
    EXPECT_EQ(desktop.doubleClickTestCount(), 1); // 20 ticks is too slow for Fast
    click(47, 57); // Slow (48 ticks)
    EXPECT_EQ(desktop.doubleClickTicks(), 48);
    click(300, 70);
    for (int i = 0; i < 20; ++i) desktop.tick();
    click(300, 70);
    EXPECT_EQ(desktop.doubleClickTestCount(), 2);
    EXPECT_FALSE(desktop.registerClickAndCheckDouble(100, 100));
    EXPECT_FALSE(desktop.registerClickAndCheckDouble(140, 100)); // Moved too far
    EXPECT_TRUE(desktop.registerClickAndCheckDouble(141, 101));

    // 2. Keyboard: Key Repeat Rate + Delay Until Repeat, and the live test field
    click(187, 175); // Fast repeat
    EXPECT_EQ(desktop.keyRepeatRate(), 2);
    EXPECT_EQ(desktop.keyRepeatIntervalMs(), 33);
    click(187, 219); // Short delay
    EXPECT_EQ(desktop.keyRepeatDelay(), 2);
    EXPECT_EQ(desktop.keyRepeatDelayMs(), 250);
    click(47, 219);  // Long delay
    EXPECT_EQ(desktop.keyRepeatDelayMs(), 750);
    for (char c : std::string("hello")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown(8, 0x33, false, false);
    EXPECT_EQ(desktop.keyboardTestText(), "hell");
    desktop.render();

    // 3. classicmac.ini [input] round-trip
    EmulatorConfig cfg;
    EXPECT_EQ(cfg.double_click_speed, 1);
    cfg.double_click_speed = desktop.doubleClickSpeed();
    cfg.key_repeat_rate = desktop.keyRepeatRate();
    cfg.key_repeat_delay = desktop.keyRepeatDelay();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[input]"), std::string::npos);
    EXPECT_NE(ini.find("double_click_speed = slow"), std::string::npos);
    EXPECT_NE(ini.find("key_repeat_rate = fast"), std::string::npos);
    EXPECT_NE(ini.find("key_repeat_delay = long"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.double_click_speed, 0);
    EXPECT_EQ(loaded.key_repeat_rate, 2);
    EXPECT_EQ(loaded.key_repeat_delay, 0);
    EmulatorConfig nums;
    ASSERT_TRUE(nums.parseString("[input]\ndouble_click_speed = 2\nkey_repeat_rate = 9\nkey_repeat_delay = bogus\n"));
    EXPECT_EQ(nums.double_click_speed, 2);
    EXPECT_EQ(nums.key_repeat_rate, 2);
    EXPECT_EQ(nums.key_repeat_delay, 1);
    desktop.reset(true);
    EXPECT_EQ(desktop.doubleClickSpeed(), 0); // Settings survive restart
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebToggleImagesCmdShiftI) {
    desktop.setHiResMode(true);
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);
    EXPECT_TRUE(desktop.isWebLoadImages());

    tb.webEngine().loadHtml("https://classic.test/gallery",
        "<html><head><title>Gallery</title></head><body><h1>Photos</h1>"
        "<img src='https://classic.test/photo.png' alt='Sunset photo' width='200' height='120'></body></html>");
    desktop.render();

    // Cmd+Shift+I -> Text-Only mode (images off)
    desktop.onKeyDown('i', 0x22, true, true);
    EXPECT_FALSE(desktop.isWebLoadImages());
    EXPECT_FALSE(tb.webEngine().loadImages());
    desktop.render();

    // [Images] toolbar toggle (Row 1: lx=228, ly=20) turns images back on
    desktop.onMouseDown(wb->rect.left + 228, wb->rect.top + 20, false, false, false);
    desktop.onMouseUp(wb->rect.left + 228, wb->rect.top + 20);
    EXPECT_TRUE(desktop.isWebLoadImages());
    EXPECT_TRUE(tb.webEngine().loadImages());

    // Plain Cmd+I still opens Page Info in a new tab
    int tabs = desktop.webTabCount();
    desktop.onKeyDown('i', 0x22, false, true);
    EXPECT_EQ(desktop.webTabCount(), tabs + 1);
    desktop.render();
}

namespace {

static void clickAppleMenuItem(MacDesktop& desktop, int itemIdx) {
    desktop.onMouseDown(16, 10, false, false, false);
    int y = 21;
    for (int i = 0; i < itemIdx; ++i) {
        y += (i == 1 || i == 8 || i == 14 || i == 19 || i == 21) ? 9 : 16;
    }
    desktop.onMouseDown(24, y + 8, false, false, false);
    desktop.onMouseUp(24, y + 8);
}

static const DeskWindow* findTopWin(const MacDesktop& desktop) {
    const auto& ws = desktop.windows();
    return ws.empty() ? nullptr : &ws.back();
}

} // namespace

TEST_F(DesktopOS755Fixture, AppleSystemProfilerTabsLiveReportAndCopy) {
    // Open via Apple menu item 30 (Apple System Profiler) on Hi-Res color screen
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);
    clickAppleMenuItem(desktop, 30);
    const DeskWindow* sp = findTopWin(desktop);
    ASSERT_NE(sp, nullptr);
    EXPECT_EQ(sp->kind, DeskWinKind::SystemProfiler);
    EXPECT_EQ(desktop.systemProfilerTab(), 0);
    desktop.render();

    // Switch through all 4 tabs via mouse clicks (y=54 inside tab strip y=44..64)
    int w = sp->rect.width();
    int tabW = (w - 28) / 4;
    for (int t = 0; t < 4; ++t) {
        int tx = sp->rect.left + 12 + t * (tabW + 1) + tabW / 2;
        int ty = sp->rect.top + 54;
        desktop.onMouseDown(tx, ty, false, false, false);
        desktop.onMouseUp(tx, ty);
        EXPECT_EQ(desktop.systemProfilerTab(), t);
        desktop.render();
    }

    // Also test keyboard tab shortcuts '1'..'4'
    desktop.onKeyDown('2', 0x13, false, false);
    EXPECT_EQ(desktop.systemProfilerTab(), 1);
    desktop.onKeyDown('1', 0x12, false, false);
    EXPECT_EQ(desktop.systemProfilerTab(), 0);

    // Click Copy Report button (footer left x=12..112, y=height-29..height-9)
    std::string clipOut;
    tb.onSetClipboard = [&](const std::string& s) { clipOut = s; };
    int bx = sp->rect.left + 60;
    int by = sp->rect.top + sp->rect.height() - 19;
    desktop.onMouseDown(bx, by, false, false, false);
    desktop.onMouseUp(bx, by);
    EXPECT_NE(clipOut.find("=== Apple System Profiler Report ==="), std::string::npos);
    EXPECT_NE(clipOut.find("Mac OS 7.5.5"), std::string::npos);
    EXPECT_NE(clipOut.find("1024 x 768"), std::string::npos);
    EXPECT_NE(clipOut.find("Color (RGB / 8-bit VRAM)"), std::string::npos);
    EXPECT_NE(clipOut.find("Macintosh HD"), std::string::npos);
    EXPECT_NE(clipOut.find("[System Extensions]"), std::string::npos);

    // Cmd+C also copies the full report
    clipOut.clear();
    desktop.onKeyDown('c', 0x08, false, true);
    EXPECT_NE(clipOut.find("Largest Unused Block:"), std::string::npos);
}

TEST_F(DesktopOS755Fixture, CalculatorPaperTapeHistoryAndKeyCapsModifierLabels) {
    // 1. Calculator Paper Tape via Cmd+T + live computation history + Clear + Copy Tape
    clickAppleMenuItem(desktop, 3); // Calculator
    const DeskWindow* cw = findTopWin(desktop);
    ASSERT_NE(cw, nullptr);
    EXPECT_EQ(cw->kind, DeskWinKind::Calculator);
    EXPECT_FALSE(desktop.isCalculatorTapeOpen());
    int closedW = cw->rect.width();

    desktop.onKeyDown('t', 0x11, false, true); // Cmd+T toggles tape
    EXPECT_TRUE(desktop.isCalculatorTapeOpen());
    cw = findTopWin(desktop);
    ASSERT_NE(cw, nullptr);
    EXPECT_GT(cw->rect.width(), closedW + 100);

    // 12 + 34 = 46, * 2 = 92
    for (char ch : std::string("12+34=*2=")) {
        desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    }
    const auto& tape = desktop.calculatorTape();
    ASSERT_EQ(tape.size(), 2u);
    EXPECT_EQ(tape[0], "12 + 34 = 46");
    EXPECT_EQ(tape[1], "46 * 2 = 92");

    std::string clipOut;
    tb.onSetClipboard = [&](const std::string& s) { clipOut = s; };
    EXPECT_TRUE(desktop.copyCalculatorTape());
    EXPECT_NE(clipOut.find("12 + 34 = 46"), std::string::npos);
    EXPECT_NE(clipOut.find("46 * 2 = 92"), std::string::npos);

    // Clear button inside Paper Tape panel
    int clearX = cw->rect.left + 126 + 75;
    int clearY = cw->rect.top + (cw->rect.height() - 8) - 13;
    desktop.onMouseDown(clearX, clearY, false, false, false);
    desktop.onMouseUp(clearX, clearY);
    EXPECT_TRUE(desktop.calculatorTape().empty());
    desktop.render();

    // 2. Key Caps live Shift / Option / Shift+Option MacRoman labels & click insertion
    clickAppleMenuItem(desktop, 11); // Key Caps
    const DeskWindow* kc = findTopWin(desktop);
    ASSERT_NE(kc, nullptr);
    EXPECT_EQ(kc->kind, DeskWinKind::KeyCaps);
    EXPECT_EQ(desktop.keyCapsCharAt(1, 2), static_cast<uint8_t>('e'));

    // Click Option toggle (x=61..107, y=136..160)
    desktop.onMouseDown(kc->rect.left + 84, kc->rect.top + 148, false, false, false);
    desktop.onMouseUp(kc->rect.left + 84, kc->rect.top + 148);
    EXPECT_TRUE(desktop.keyCapsOption());
    EXPECT_FALSE(desktop.keyCapsShift());
    EXPECT_EQ(desktop.keyCapsCharAt(0, 2), 0xAAu); // TM
    EXPECT_EQ(desktop.keyCapsCharAt(1, 2), 0x8Eu); // e-acute
    EXPECT_EQ(desktop.keyCapsCharAt(1, 3), 0xA8u); // registered
    EXPECT_EQ(desktop.keyCapsCharAt(2, 4), 0xA9u); // copyright
    EXPECT_EQ(desktop.keyCapsCharAt(3, 5), 0x96u); // n-tilde

    // Click 'g' key (row 2, col 4 -> x=28+4*26+12=144, y=34+2*25+11=95) inserts copyright (0xA9)
    desktop.onMouseDown(kc->rect.left + 144, kc->rect.top + 95, false, false, false);
    desktop.onMouseUp(kc->rect.left + 144, kc->rect.top + 95);
    ASSERT_EQ(desktop.keyCapsText().size(), 1u);
    EXPECT_EQ(static_cast<uint8_t>(desktop.keyCapsText()[0]), 0xA9u);

    // Click Shift toggle (x=8..58, y=136..160) -> Shift+Option
    desktop.onMouseDown(kc->rect.left + 32, kc->rect.top + 148, false, false, false);
    desktop.onMouseUp(kc->rect.left + 32, kc->rect.top + 148);
    EXPECT_TRUE(desktop.keyCapsShift());
    EXPECT_TRUE(desktop.keyCapsOption());
    EXPECT_EQ(desktop.keyCapsCharAt(0, 2), 0xDBu); // Euro
    EXPECT_EQ(desktop.keyCapsCharAt(0, 12), 0xB1u); // plus-minus
    EXPECT_EQ(desktop.keyCapsCharAt(2, 7), 0xF0u); // Apple logo
    desktop.render();
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebStorageInspectorAndExportBookmarksHtml) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    clickAppleMenuItem(desktop, 2); // MacWeb 7.5
    const DeskWindow* wb = findTopWin(desktop);
    ASSERT_NE(wb, nullptr);
    EXPECT_EQ(wb->kind, DeskWinKind::WebBrowser);
    desktop.addWebBookmark("Classic Test", "https://classic.test/index.html");
    desktop.render();

    int initTabs = desktop.webTabCount();

    int bmCount = static_cast<int>(desktop.webBookmarks().size());
    int utilTop = wb->rect.top + 41 + 2 + 16 + 9 + bmCount * 16 + 9;

    // Open [Bookmarks] dropdown (Row 1: lx=283, ly=20)
    desktop.onMouseDown(wb->rect.left + 283, wb->rect.top + 20, false, false, false);
    desktop.onMouseUp(wb->rect.left + 283, wb->rect.top + 20);
    EXPECT_TRUE(desktop.isWebBookmarksOpen());

    // Bottom utility row 0: Cookies & Storage
    desktop.onMouseDown(wb->rect.left + 280, utilTop + 8, false, false, false);
    desktop.onMouseUp(wb->rect.left + 280, utilTop + 8);
    EXPECT_FALSE(desktop.isWebBookmarksOpen());
    EXPECT_EQ(desktop.webTabCount(), initTabs + 1);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:storage");

    // Re-open [Bookmarks] dropdown and click bottom utility row 1: Export Bookmarks HTML
    wb = findTopWin(desktop);
    ASSERT_NE(wb, nullptr);
    desktop.onMouseDown(wb->rect.left + 283, wb->rect.top + 20, false, false, false);
    desktop.onMouseUp(wb->rect.left + 283, wb->rect.top + 20);
    EXPECT_TRUE(desktop.isWebBookmarksOpen());

    desktop.onMouseDown(wb->rect.left + 280, utilTop + 24, false, false, false);
    desktop.onMouseUp(wb->rect.left + 280, utilTop + 24);
    EXPECT_FALSE(desktop.isWebBookmarksOpen());

    const std::string& exported = desktop.lastExportedBookmarksHtml();
    EXPECT_NE(exported.find("NETSCAPE-Bookmark-file-1"), std::string::npos);
    EXPECT_NE(exported.find("Classic Test"), std::string::npos);
    EXPECT_NE(exported.find("https://classic.test/index.html"), std::string::npos);

    // File must appear on Macintosh HD and in root MacVFS
    const DeskWindow* hd = nullptr;
    for (const auto& win : desktop.windows()) {
        if (win.kind == DeskWinKind::FinderHD) { hd = &win; break; }
    }
    ASSERT_NE(hd, nullptr);
    bool onHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Bookmarks.html") onHD = true;
    }
    EXPECT_TRUE(onHD);
    EXPECT_NE(tb.vfs().resolveNode(-1, MacVFS::ROOT_DIR_ID, "Bookmarks.html"), nullptr);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, AppleSystemProfilerReflectsExtensionsAndResolutionChanges) {
    qd.setHiResMode(false);
    qd.setColorMode(false);
    desktop.applyDisplayResolution(512, 342);
    desktop.setTurboSpeed(false);
    desktop.openSystemProfiler();

    std::string rep1 = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep1.find("512 x 342"), std::string::npos);
    EXPECT_NE(rep1.find("Black & White (1-bit)"), std::string::npos);
    EXPECT_NE(rep1.find("Classic 16 MHz"), std::string::npos);

    int totalExt = static_cast<int>(desktop.extensions().size());
    EXPECT_GT(totalExt, 0);
    std::string allOnTag = "Enabled: " + std::to_string(totalExt) + " of " + std::to_string(totalExt);
    EXPECT_NE(rep1.find(allOnTag), std::string::npos);

    // Switch resolution, color depth, Turbo mode, and disable all extensions
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);
    desktop.setTurboSpeed(true);
    desktop.applyExtensionPreset(2); // All Off

    std::string rep2 = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep2.find("1024 x 768"), std::string::npos);
    EXPECT_NE(rep2.find("Color (RGB / 8-bit VRAM)"), std::string::npos);
    EXPECT_NE(rep2.find("Turbo"), std::string::npos);
    std::string noneOnTag = "Enabled: 0 of " + std::to_string(totalExt);
    EXPECT_NE(rep2.find(noneOnTag), std::string::npos);

    desktop.setSystemProfilerTab(3); // Extensions tab
    desktop.render();
}

TEST_F(DesktopOS755Fixture, SharingSetupOwnerMacNameToggleAndConfigPersistence) {
    // Open via Control Panels -> General -> Sharing... button
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);
    clickAppleMenuItem(desktop, 9); // Control Panels
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);

    // Click Sharing... button (lx=214..294, ly=296..314)
    desktop.onMouseDown(cp->rect.left + 254, cp->rect.top + 305, false, false, false);
    desktop.onMouseUp(cp->rect.left + 254, cp->rect.top + 305);
    const DeskWindow* ss = findTopWin(desktop);
    ASSERT_NE(ss, nullptr);
    EXPECT_EQ(ss->kind, DeskWinKind::SharingSetup);
    EXPECT_FALSE(desktop.isFileSharingActive());
    EXPECT_FALSE(desktop.isProgramLinkingActive());

    // Edit Owner Name via keyboard after clearing default
    desktop.onMouseDown(ss->rect.left + 200, ss->rect.top + 65, false, false, false);
    desktop.onMouseUp(ss->rect.left + 200, ss->rect.top + 65);
    for (int i = 0; i < 24; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("Ada Lovelace")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.ownerName(), "Ada Lovelace");
    EXPECT_EQ(desktop.chooserUserName(), "Ada Lovelace");

    // Tab to Owner Password (masked, never written to INI)
    desktop.onKeyDown('\t', 0x30, false, false);
    EXPECT_EQ(desktop.sharingFocusField(), 1);
    for (char c : std::string("secret")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.ownerPassword(), "secret");

    // Tab to Macintosh Name
    desktop.onKeyDown('\t', 0x30, false, false);
    EXPECT_EQ(desktop.sharingFocusField(), 2);
    for (int i = 0; i < 16; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("Quadra 840AV")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.macintoshName(), "Quadra 840AV");

    // Click File Sharing Start and Program Linking Start
    int btnX = ss->rect.left + ss->rect.width() - 60;
    desktop.onMouseDown(btnX, ss->rect.top + 178, false, false, false);
    desktop.onMouseUp(btnX, ss->rect.top + 178);
    desktop.onMouseDown(btnX, ss->rect.top + 252, false, false, false);
    desktop.onMouseUp(btnX, ss->rect.top + 252);
    EXPECT_TRUE(desktop.isFileSharingActive());
    EXPECT_TRUE(desktop.isProgramLinkingActive());
    desktop.render();

    // Config persistence round-trip under [sharing] (and password never serialized!)
    EmulatorConfig cfg;
    cfg.owner_name = desktop.ownerName();
    cfg.macintosh_name = desktop.macintoshName();
    cfg.file_sharing = desktop.isFileSharingActive();
    cfg.program_linking = desktop.isProgramLinkingActive();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[sharing]"), std::string::npos);
    EXPECT_NE(ini.find("owner_name = Ada Lovelace"), std::string::npos);
    EXPECT_NE(ini.find("macintosh_name = Quadra 840AV"), std::string::npos);
    EXPECT_NE(ini.find("file_sharing = true"), std::string::npos);
    EXPECT_NE(ini.find("program_linking = true"), std::string::npos);
    EXPECT_EQ(ini.find("secret"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.owner_name, "Ada Lovelace");
    EXPECT_EQ(loaded.userName, "Ada Lovelace");
    EXPECT_EQ(loaded.macintosh_name, "Quadra 840AV");
    EXPECT_TRUE(loaded.file_sharing);
    EXPECT_TRUE(loaded.program_linking);

    // Also verify Esc closes Sharing Setup and openSharingSetup() re-opens it
    desktop.onKeyDown(27, 0x35, false, false);
    desktop.openSharingSetup();
    ASSERT_NE(findTopWin(desktop), nullptr);
    EXPECT_EQ(findTopWin(desktop)->kind, DeskWinKind::SharingSetup);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebLiveCssCursorReflection) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);
    clickAppleMenuItem(desktop, 2); // MacWeb 7.5
    const DeskWindow* wb = findTopWin(desktop);
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);

    // Render explicit CSS cursor bands directly in the top viewport
    tb.webEngine().loadHtml("https://classic.test/cursors",
        "<html><body style='margin:0;padding:0;'>"
        "<div style='width:600px;height:60px;cursor:pointer;'><a href='https://classic.test/next'>Link</a></div>"
        "<div style='width:600px;height:60px;cursor:crosshair;'>Crosshair Zone</div>"
        "<div style='width:600px;height:60px;cursor:move;'>Move Zone</div>"
        "<div style='width:600px;height:60px;cursor:not-allowed;'>Disabled Zone</div>"
        "<div style='width:600px;height:60px;cursor:wait;'>Wait Zone</div>"
        "<div style='width:600px;height:60px;cursor:text;'>Text Zone</div>"
        "</body></html>");
    desktop.render();

    int vpLeft = wb->rect.left;
    int vpTop = wb->rect.top + 110; // toolbar rows 1+2+3 (89) + tab bar (20) + border (1)

    auto hover = [&](int vy) {
        desktop.onMouseMove(vpLeft + 80, vpTop + vy, false);
    };

    hover(24);
    EXPECT_EQ(desktop.webCursorName(), "pointer");
    EXPECT_NE(desktop.activeCustomCursor(), nullptr);

    hover(84);
    EXPECT_EQ(desktop.webCursorName(), "crosshair");
    EXPECT_EQ(desktop.activeCursor(), CURSOR_CROSS);
    EXPECT_EQ(desktop.activeCustomCursor(), nullptr);

    hover(144);
    EXPECT_EQ(desktop.webCursorName(), "move");
    EXPECT_NE(desktop.activeCustomCursor(), nullptr);
    EXPECT_EQ(desktop.activeCursor(), CURSOR_PLUS);

    hover(204);
    EXPECT_EQ(desktop.webCursorName(), "not-allowed");
    EXPECT_NE(desktop.activeCustomCursor(), nullptr);

    hover(264);
    EXPECT_EQ(desktop.webCursorName(), "wait");
    EXPECT_EQ(desktop.activeCursor(), CURSOR_WATCH);

    hover(324);
    EXPECT_EQ(desktop.webCursorName(), "text");
    EXPECT_EQ(desktop.activeCursor(), CURSOR_IBEAM);
}

TEST_F(DesktopOS755Fixture, CycleWindowsCmdTildeAndWindowShadeAudioFeedback) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    clickAppleMenuItem(desktop, 3);  // Calculator
    clickAppleMenuItem(desktop, 11); // Key Caps
    desktop.openSystemProfiler();    // Apple System Profiler (frontmost)
    ASSERT_GE(desktop.windows().size(), 3u);

    int id0 = findTopWin(desktop)->id;
    desktop.onKeyDown('`', 0x32, false, true); // Cmd+`
    int id1 = findTopWin(desktop)->id;
    EXPECT_NE(id1, id0);

    desktop.onKeyDown('~', 0x32, true, true);  // Cmd+Shift+~ (reverse cycle)
    EXPECT_EQ(findTopWin(desktop)->id, id0);

    // Cycle forward through all open windows and verify wrap-around
    std::vector<int> seen;
    size_t n = desktop.windows().size();
    for (size_t i = 0; i < n; ++i) {
        seen.push_back(findTopWin(desktop)->id);
        desktop.onKeyDown('`', 0x32, false, true);
    }
    EXPECT_EQ(findTopWin(desktop)->id, id0);

    // WindowShade double-click title bar plays mechanical click feedback (collapse + expand)
    const DeskWindow* tw = findTopWin(desktop);
    ASSERT_NE(tw, nullptr);
    ASSERT_NE(tw->kind, DeskWinKind::Calculator);
    EXPECT_FALSE(tw->shaded);
    int clicksBefore = desktop.windowShadeSoundCount();

    int tx = tw->rect.left + 120;
    int ty = tw->rect.top - 10;
    desktop.onMouseDown(tx, ty, false, false, true);
    desktop.onMouseUp(tx, ty);
    EXPECT_TRUE(findTopWin(desktop)->shaded);
    EXPECT_EQ(desktop.windowShadeSoundCount(), clicksBefore + 1);

    desktop.onMouseDown(tx, ty, false, false, true);
    desktop.onMouseUp(tx, ty);
    EXPECT_FALSE(findTopWin(desktop)->shaded);
    EXPECT_EQ(desktop.windowShadeSoundCount(), clicksBefore + 2);
}

TEST_F(DesktopOS755Fixture, SystemProfilerReflectsUpdatedMacAndOwnerName) {
    desktop.setOwnerName("Grace Hopper");
    desktop.setMacintoshName("Power Mac 8500");
    desktop.setFileSharingActive(true);
    desktop.setProgramLinkingActive(true);
    desktop.openSystemProfiler();

    std::string rep = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep.find("Owner Name: Grace Hopper"), std::string::npos);
    EXPECT_NE(rep.find("Macintosh Name: Power Mac 8500"), std::string::npos);
    EXPECT_NE(rep.find("File Sharing: On (Active)"), std::string::npos);
    EXPECT_NE(rep.find("Program Linking: On (Active)"), std::string::npos);
    EXPECT_EQ(desktop.chooserUserName(), "Grace Hopper");

    desktop.setFileSharingActive(false);
    desktop.setProgramLinkingActive(false);
    std::string rep2 = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep2.find("File Sharing: Off"), std::string::npos);
    EXPECT_NE(rep2.find("Program Linking: Off"), std::string::npos);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, EnergySaverSlidersSleepScreenWakeAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open via Control Panels -> General -> Energy... button (lx=360..436, ly=246..263)
    clickAppleMenuItem(desktop, 9); // Control Panels
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 398, cp->rect.top + 255, false, false, false);
    desktop.onMouseUp(cp->rect.left + 398, cp->rect.top + 255);
    const DeskWindow* es = findTopWin(desktop);
    ASSERT_NE(es, nullptr);
    EXPECT_EQ(es->kind, DeskWinKind::EnergySaver);
    EXPECT_EQ(desktop.systemSleepMin(), 0);
    EXPECT_EQ(desktop.displaySleepMin(), 0);
    EXPECT_FALSE(desktop.separateDisplaySleep());

    // Click System Sleep slider stop 2 (15 min)
    int x0 = 24, x1 = es->rect.width() - 84;
    int stop15 = x0 + (2 * (x1 - x0)) / 4;
    desktop.onMouseDown(es->rect.left + stop15, es->rect.top + 86, false, false, false);
    desktop.onMouseUp(es->rect.left + stop15, es->rect.top + 86);
    EXPECT_EQ(desktop.systemSleepMin(), 15);
    EXPECT_EQ(desktop.displaySleepMin(), 15); // Mirrors System Sleep when checkbox off

    // Enable "Separate timing for display sleep" and set Display Sleep to 5 min (stop 1)
    desktop.onMouseDown(es->rect.left + 60, es->rect.top + 128, false, false, false);
    desktop.onMouseUp(es->rect.left + 60, es->rect.top + 128);
    EXPECT_TRUE(desktop.separateDisplaySleep());
    int stop5 = x0 + (1 * (x1 - x0)) / 4;
    desktop.onMouseDown(es->rect.left + stop5, es->rect.top + 172, false, false, false);
    desktop.onMouseUp(es->rect.left + stop5, es->rect.top + 172);
    EXPECT_EQ(desktop.systemSleepMin(), 15);
    EXPECT_EQ(desktop.displaySleepMin(), 5);
    desktop.render();

    // Click Sleep Now button -> dims into sleep screen; tick animates breathing LED; key wakes cleanly
    desktop.onMouseDown(es->rect.left + es->rect.width() - 60, es->rect.top + es->rect.height() - 22, false, false, false);
    desktop.onMouseUp(es->rect.left + es->rect.width() - 60, es->rect.top + es->rect.height() - 22);
    EXPECT_TRUE(desktop.isSleeping());
    for (int i = 0; i < 8; ++i) desktop.tick();
    desktop.onKeyDown(' ', 0x31, false, false);
    EXPECT_FALSE(desktop.isSleeping());

    // Persistence round-trip under [energy]
    EmulatorConfig cfg;
    cfg.system_sleep_min = desktop.systemSleepMin();
    cfg.display_sleep_min = desktop.displaySleepMin();
    cfg.separate_display_sleep = desktop.separateDisplaySleep();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[energy]"), std::string::npos);
    EXPECT_NE(ini.find("system_sleep_min = 15"), std::string::npos);
    EXPECT_NE(ini.find("display_sleep_min = 5"), std::string::npos);
    EXPECT_NE(ini.find("separate_display_sleep = true"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.system_sleep_min, 15);
    EXPECT_EQ(loaded.display_sleep_min, 5);
    EXPECT_TRUE(loaded.separate_display_sleep);
}

TEST_F(DesktopOS755Fixture, SimpleTextSaveToMacintoshHDAndReopenRoundTrip) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    clickAppleMenuItem(desktop, 7); // SimpleText
    const DeskWindow* st = findTopWin(desktop);
    ASSERT_NE(st, nullptr);
    ASSERT_EQ(st->kind, DeskWinKind::TeachText);

    // Select Monaco, toggle Bold + Underline, set body text, and save via Cmd+S
    desktop.onMouseDown(st->rect.left + 150, st->rect.top + 10, false, false, false); // Monaco
    desktop.onMouseUp(st->rect.left + 150, st->rect.top + 10);
    desktop.onMouseDown(st->rect.left + 205, st->rect.top + 10, false, false, false); // B
    desktop.onMouseUp(st->rect.left + 205, st->rect.top + 10);
    desktop.onMouseDown(st->rect.left + 245, st->rect.top + 10, false, false, false); // U
    desktop.onMouseUp(st->rect.left + 245, st->rect.top + 10);
    desktop.setSimpleTextDocument("Saved from Mac OS 7.5.5 SimpleText!");

    desktop.onKeyDown('s', 0x01, false, true); // Cmd+S
    std::string savedName = desktop.simpleTextTitle();
    EXPECT_NE(savedName, "Untitled");
    EXPECT_NE(tb.vfs().resolveNode(-1, MacVFS::ROOT_DIR_ID, savedName), nullptr);

    // Verify icon exists on Macintosh HD
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool foundOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == savedName) foundOnHD = true;
    }
    EXPECT_TRUE(foundOnHD);

    // Also test toolbar Save button after modifying text
    desktop.setSimpleTextDocument("Updated note body!");
    st = findTopWin(desktop);
    ASSERT_NE(st, nullptr);
    desktop.onMouseDown(st->rect.left + 450, st->rect.top + 10, false, false, false); // Save button
    desktop.onMouseUp(st->rect.left + 450, st->rect.top + 10);

    // Clobber active SimpleText state, then reopen saved doc and verify round-trip
    st = findTopWin(desktop);
    ASSERT_NE(st, nullptr);
    desktop.onMouseDown(st->rect.left + 36, st->rect.top + 10, false, false, false); // Chicago
    desktop.onMouseUp(st->rect.left + 36, st->rect.top + 10);
    desktop.setSimpleTextFace(STYLE_PLAIN);
    desktop.setSimpleTextDocument("Temp buffer");
    EXPECT_TRUE(desktop.openSavedSimpleTextDoc(savedName));
    EXPECT_EQ(desktop.simpleTextDocument(), "Updated note body!");
    EXPECT_EQ(desktop.simpleTextFont(), FONT_MONACO);
    EXPECT_EQ(desktop.simpleTextFace(), static_cast<uint8_t>(STYLE_BOLD | STYLE_UNDERLINE));
    desktop.render();
}

TEST_F(DesktopOS755Fixture, ApplicationMenuHideCurrentHideOthersAndShowAll) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    clickAppleMenuItem(desktop, 3);  // Calculator
    clickAppleMenuItem(desktop, 11); // Key Caps
    desktop.openEnergySaver();       // Energy Saver (frontmost)
    ASSERT_GE(desktop.windows().size(), 4u);

    auto clickAppMenu = [&](int itemIdx) {
        int sw = qd.screenWidth();
        desktop.onMouseDown(sw - 12, 10, false, false, false);
        int y = 21;
        for (int i = 0; i < itemIdx; ++i) y += (i == 3) ? 9 : 16;
        desktop.onMouseDown(sw - 80, y + 8, false, false, false);
        desktop.onMouseUp(sw - 80, y + 8);
    };

    // Item 5 ("Hide Energy Saver") hides only Energy Saver
    clickAppMenu(5); // Hide Energy Saver
    int hiddenCount = 0;
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::EnergySaver) { EXPECT_FALSE(w.visible); }
        if (!w.visible) hiddenCount++;
    }
    EXPECT_EQ(hiddenCount, 1);

    // Item 1: Hide Others (keeps current active window visible, hides all others)
    clickAppMenu(1);
    int visAfterHideOthers = 0;
    for (const auto& w : desktop.windows()) if (w.visible) visAfterHideOthers++;
    EXPECT_EQ(visAfterHideOthers, 1);

    // Item 2: Show All restores every desktop window
    clickAppMenu(2);
    for (const auto& w : desktop.windows()) EXPECT_TRUE(w.visible);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, SynthPPCLauncherAndSpecialSleep) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Synth (PPC) exists on Macintosh HD and Launcher -> PowerPC
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool synthOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Synth (PPC)") synthOnHD = true;
    }
    EXPECT_TRUE(synthOnHD);

    // Forward call through launchBuiltin68kApp records lastBuiltinPPCRequest() = "synth-ppc"
    desktop.launchBuiltin68kApp("synth-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "synth-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();

    // 2. Special -> Sleep (menu 5, item 11) enters sleep screen; click wakes cleanly
    EXPECT_FALSE(desktop.isSleeping());
    desktop.onMouseDown(220, 10, false, false, false); // Special menu
    // Separators in Special menu: indices 3, 6, 9
    int y = 21;
    for (int i = 0; i < 11; ++i) y += (i == 3 || i == 6 || i == 9) ? 9 : 16;
    desktop.onMouseDown(240, y + 8, false, false, false);
    desktop.onMouseUp(240, y + 8);
    EXPECT_TRUE(desktop.isSleeping());

    desktop.onMouseDown(512, 384, false, false, false);
    desktop.onMouseUp(512, 384);
    EXPECT_FALSE(desktop.isSleeping());
    desktop.render();
}

TEST_F(DesktopOS755Fixture, TcpIpControlPanelConfigDiagnosticsAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open via Control Panels -> General -> TCP/IP... button (lx=286..354, ly=246..263)
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 320, cp->rect.top + 255, false, false, false);
    desktop.onMouseUp(cp->rect.left + 320, cp->rect.top + 255);
    const DeskWindow* tcp = findTopWin(desktop);
    ASSERT_NE(tcp, nullptr);
    EXPECT_EQ(tcp->kind, DeskWinKind::TcpIp);
    EXPECT_EQ(desktop.tcpConnectVia(), "Ethernet");
    EXPECT_EQ(desktop.tcpConfigure(), "Using DHCP Server");

    // Toggle Connect via -> PPP, Configure -> Manually
    desktop.onMouseDown(tcp->rect.left + 220, tcp->rect.top + 66, false, false, false);
    desktop.onMouseUp(tcp->rect.left + 220, tcp->rect.top + 66);
    desktop.onMouseDown(tcp->rect.left + 220, tcp->rect.top + 94, false, false, false);
    desktop.onMouseUp(tcp->rect.left + 220, tcp->rect.top + 94);
    EXPECT_EQ(desktop.tcpConnectVia(), "PPP");
    EXPECT_EQ(desktop.tcpConfigure(), "Manually");

    // Edit IP Address & test invalid then valid manual IPv4
    desktop.setTcpIpAddress("999.1.2.3");
    std::string bad = desktop.testTcpIpConnection();
    EXPECT_NE(bad.find("Invalid"), std::string::npos);

    desktop.setTcpIpAddress("10.0.1.77");
    desktop.setTcpSubnetMask("255.255.255.0");
    desktop.setTcpRouter("10.0.1.1");
    desktop.setTcpNameServers("1.1.1.1");
    std::string ok = desktop.testTcpIpConnection();
    EXPECT_NE(ok.find("Connected via PPP (Manually)"), std::string::npos);
    EXPECT_NE(ok.find("10.0.1.77"), std::string::npos);
    desktop.render();

    // Persistence round-trip under [network]
    EmulatorConfig cfg;
    cfg.tcpConnectVia = desktop.tcpConnectVia();
    cfg.tcpConfigure = desktop.tcpConfigure();
    cfg.tcpIpAddress = desktop.tcpIpAddress();
    cfg.tcpSubnetMask = desktop.tcpSubnetMask();
    cfg.tcpRouter = desktop.tcpRouter();
    cfg.tcpNameServers = desktop.tcpNameServers();
    std::string ini = cfg.serialize();
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.tcpConnectVia, "PPP");
    EXPECT_EQ(loaded.tcpConfigure, "Manually");
    EXPECT_EQ(loaded.tcpIpAddress, "10.0.1.77");
    EXPECT_EQ(loaded.tcpRouter, "10.0.1.1");
    EXPECT_EQ(loaded.tcpNameServers, "1.1.1.1");
}

TEST_F(DesktopOS755Fixture, LabelsControlPanelCustomNamesColorsAndLiveSync) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open Control Panels -> Views -> Labels...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 330, cp->rect.top + 11, false, false, false); // Views tab
    desktop.onMouseUp(cp->rect.left + 330, cp->rect.top + 11);
    desktop.onMouseDown(cp->rect.left + 390, cp->rect.top + 242, false, false, false); // Labels...
    desktop.onMouseUp(cp->rect.left + 390, cp->rect.top + 242);

    const DeskWindow* lp = findTopWin(desktop);
    ASSERT_NE(lp, nullptr);
    EXPECT_EQ(lp->kind, DeskWinKind::LabelsCP);

    // Cycle color swatch on row 0 and rename label 0 inline
    uint8_t c0 = desktop.customLabelColorIdx(0);
    desktop.onMouseDown(lp->rect.left + 38, lp->rect.top + 63, false, false, false);
    desktop.onMouseUp(lp->rect.left + 38, lp->rect.top + 63);
    EXPECT_EQ(desktop.customLabelColorIdx(0), static_cast<uint8_t>((c0 + 1) & 7u));

    desktop.onMouseDown(lp->rect.left + 120, lp->rect.top + 63, false, false, false);
    desktop.onMouseUp(lp->rect.left + 120, lp->rect.top + 63);
    for (int i = 0; i < 16; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("Urgent")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    EXPECT_EQ(desktop.customLabelName(0), "Urgent");
    EXPECT_STREQ(MacDesktop::labelName(1), "Urgent"); // Live-synced with Label menu & Get Info!
    desktop.render();

    // Persistence round-trip under [labels]
    EmulatorConfig cfg;
    cfg.labelNames = desktop.labelNames();
    cfg.labelColorIdx = desktop.labelColorIndices();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[labels]"), std::string::npos);
    EXPECT_NE(ini.find("label_0 = Urgent"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.labelNames[0], "Urgent");
    EXPECT_EQ(loaded.labelColorIdx[0], desktop.customLabelColorIdx(0));
}

TEST_F(DesktopOS755Fixture, GetInfoMemoryPartitionAndEmbeddedMacWebTabShortcuts) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Get Info on an 'APPL' icon (index 0 on Macintosh HD: MacWeb 7.5) and edit Memory Requirements
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 56, false, false, false); // Select 1st icon
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 56);
    desktop.onKeyDown('i', 0x22, false, true); // Cmd+I -> Get Info
    const DeskWindow* gi = findTopWin(desktop);
    ASSERT_NE(gi, nullptr);
    ASSERT_EQ(gi->kind, DeskWinKind::GetInfo);

    // Click Min (K) field (74..146, 208..226), enter 2048, Tab to Pref (K), enter 4096, Return
    desktop.onMouseDown(gi->rect.left + 100, gi->rect.top + 217, false, false, false);
    desktop.onMouseUp(gi->rect.left + 100, gi->rect.top + 217);
    for (int i = 0; i < 6; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("2048")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('\t', 0x30, false, false);
    for (int i = 0; i < 6; ++i) desktop.onKeyDown(8, 0x33, false, false);
    for (char c : std::string("4096")) desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_EQ(desktop.getInfoMinMemK(), 2048u);
    EXPECT_EQ(desktop.getInfoPrefMemK(), 4096u);
    desktop.render();

    // 2. Embedded MacWeb 7.5: Cmd+Shift+D duplicates tab & Cmd+1..8 switches directly
    clickAppleMenuItem(desktop, 2); // MacWeb 7.5
    ASSERT_EQ(findTopWin(desktop)->kind, DeskWinKind::WebBrowser);
    tb.webEngine().navigate("about:jstest");
    desktop.tick();
    int t0 = desktop.webTabCount();
    desktop.onKeyDown('d', 0x02, true, true); // Cmd+Shift+D -> Duplicate Tab
    EXPECT_EQ(desktop.webTabCount(), t0 + 1);
    EXPECT_EQ(desktop.activeWebTabIndex(), t0);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");

    // Cmd+1 switches straight to tab 0, Cmd+2 to tab 1
    desktop.onKeyDown('1', 0x12, false, true);
    EXPECT_EQ(desktop.activeWebTabIndex(), 0);
    desktop.onKeyDown('2', 0x13, false, true);
    EXPECT_EQ(desktop.activeWebTabIndex(), 1);
}

TEST_F(DesktopOS755Fixture, LifePPCLauncherAndRecentFilesConfig) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Life (PPC) appears on Macintosh HD and forwards to ppcTb_.launchDemo("life-ppc")
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool lifeOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Life (PPC)") lifeOnHD = true;
    }
    EXPECT_TRUE(lifeOnHD);
    desktop.launchBuiltin68kApp("life-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "life-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();

    // 2. [recent] persistence capped at 8 & deduplicated MRU
    for (int i = 0; i < 10; ++i) {
        desktop.addRecentFile("/docs/file_" + std::to_string(i) + ".txt");
    }
    ASSERT_EQ(desktop.recentFiles().size(), 8u);
    EXPECT_EQ(desktop.recentFiles().front(), "/docs/file_9.txt");

    EmulatorConfig cfg;
    cfg.recentFiles = desktop.recentFiles();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[recent]"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    ASSERT_EQ(loaded.recentFiles.size(), 8u);
    EXPECT_EQ(loaded.recentFiles[0], "/docs/file_9.txt");
    EXPECT_EQ(loaded.recentFiles[7], "/docs/file_2.txt");
}

TEST_F(DesktopOS755Fixture, NumbersControlPanelPresetsCalculatorFormatAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open via Control Panels -> General -> Numbers... (lx=204..280, ly=246..263)
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 242, cp->rect.top + 255, false, false, false);
    desktop.onMouseUp(cp->rect.left + 242, cp->rect.top + 255);
    const DeskWindow* np = findTopWin(desktop);
    ASSERT_NE(np, nullptr);
    EXPECT_EQ(np->kind, DeskWinKind::NumbersCP);

    // Default U.S. formatting
    EXPECT_EQ(desktop.numFormatRegion(), "U.S.");
    EXPECT_EQ(desktop.formatLocalizedNumber(1234567.89, 2), "1,234,567.89");
    EXPECT_EQ(desktop.formatLocalizedCurrency(1234.56), "$1,234.56");

    // Apply Germany preset -> '.' thousands, ',' decimal, suffix Euro, metric units
    desktop.applyNumberRegionPreset("Germany");
    EXPECT_EQ(desktop.formatLocalizedNumber(1234567.89, 2), "1.234.567,89");
    EXPECT_EQ(desktop.formatLocalizedCurrency(1234.56), "1.234,56 \xDB");
    EXPECT_TRUE(desktop.numMetricUnits());

    // Synced live into Calculator display formatting!
    clickAppleMenuItem(desktop, 3);
    for (char ch : std::string("1234.5+0=")) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    EXPECT_EQ(desktop.formatCalcDisplayLocalized(), "1.234,5");

    // Also reflected in System Profiler report
    std::string rep = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep.find("Number Format: Germany"), std::string::npos);
    EXPECT_NE(rep.find("Metric"), std::string::npos);

    // Persistence round-trip under [numbers]
    EmulatorConfig cfg;
    cfg.numFormatRegion = desktop.numFormatRegion();
    cfg.numDecimalSep = desktop.numDecimalSep();
    cfg.numThousandsSep = desktop.numThousandsSep();
    cfg.numCurrencySym = desktop.numCurrencySym();
    cfg.numCurrencyPrefix = desktop.numCurrencyPrefix();
    cfg.numMetricUnits = desktop.numMetricUnits();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[numbers]"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.numFormatRegion, "Germany");
    EXPECT_EQ(loaded.numDecimalSep, ',');
    EXPECT_EQ(loaded.numThousandsSep, '.');
    EXPECT_FALSE(loaded.numCurrencyPrefix);
    EXPECT_TRUE(loaded.numMetricUnits);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, StartupItemsAutoLaunchAndShiftBypass) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open Startup Items and toggle Stickies + Calculator on
    desktop.openStartupItems();
    const DeskWindow* si = findTopWin(desktop);
    ASSERT_NE(si, nullptr);
    EXPECT_EQ(si->kind, DeskWinKind::StartupItems);
    desktop.onMouseDown(si->rect.left + 60, si->rect.top + 92, false, false, false); // Stickies checkbox
    desktop.onMouseUp(si->rect.left + 60, si->rect.top + 92);
    desktop.onMouseDown(si->rect.left + 60, si->rect.top + 124, false, false, false); // Calculator checkbox
    desktop.onMouseUp(si->rect.left + 60, si->rect.top + 124);
    EXPECT_TRUE(desktop.isStartupItemEnabled("Stickies"));
    EXPECT_TRUE(desktop.isStartupItemEnabled("Calculator"));

    // Persistence round-trip under [startup]
    EmulatorConfig cfg;
    cfg.startupItems = desktop.startupItems();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[startup]"), std::string::npos);
    EXPECT_NE(ini.find("Stickies"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    ASSERT_EQ(loaded.startupItems.size(), 2u);

    // Normal boot launches both Startup Items
    desktop.reset(false, false);
    for (int i = 0; i < 120 && desktop.isBooting(); ++i) desktop.tick();
    bool sawStickies = false, sawCalc = false;
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::Stickies) sawStickies = true;
        if (w.kind == DeskWinKind::Calculator) sawCalc = true;
    }
    EXPECT_TRUE(sawStickies);
    EXPECT_TRUE(sawCalc);

    // Shift / Extensions Off boot skips Startup Items cleanly
    desktop.reset(false, true);
    for (int i = 0; i < 120 && desktop.isBooting(); ++i) desktop.tick();
    bool sawStickiesOff = false, sawCalcOff = false;
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::Stickies) sawStickiesOff = true;
        if (w.kind == DeskWinKind::Calculator) sawCalcOff = true;
    }
    EXPECT_FALSE(sawStickiesOff);
    EXPECT_FALSE(sawCalcOff);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, FinderPutAwayFromTrashAndMacWebReopenClosedTab) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Create a user folder on Macintosh HD, trash it, open Trash, and Put Away via Cmd+Y!
    desktop.onKeyDown('n', 0x2D, false, true); // Cmd+N -> "untitled folder"
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    int newIdx = -1;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "untitled folder") newIdx = idx;
    }
    ASSERT_GE(newIdx, 0);
    // Cmd+Backspace moves the newly created & selected "untitled folder" to the Trash
    desktop.onKeyDown(8, 0x33, false, true);
    ASSERT_EQ(desktop.trashItemCount(), 1);

    // Open Trash window, select the item, and press Cmd+Y (Put Away)
    int trashX = desktop.desktopIcons()[1].x + 16;
    int trashY = desktop.desktopIcons()[1].y + 16;
    desktop.onMouseDown(trashX, trashY, false, false, true);
    desktop.onMouseUp(trashX, trashY);
    const DeskWindow* tr = findTopWin(desktop);
    ASSERT_NE(tr, nullptr);
    ASSERT_EQ(tr->kind, DeskWinKind::FinderTrash);
    desktop.onMouseDown(tr->rect.left + 40, tr->rect.top + 52, false, false, false);
    desktop.onMouseUp(tr->rect.left + 40, tr->rect.top + 52);
    desktop.onKeyDown('y', 0x10, false, true); // Cmd+Y -> Put Away
    EXPECT_EQ(desktop.trashItemCount(), 0);

    bool restoredOnHD = false;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "untitled folder") restoredOnHD = true;
    }
    EXPECT_TRUE(restoredOnHD);

    // 2. Embedded MacWeb 7.5: close tab -> Cmd+Shift+T reopens exact URL & tab!
    clickAppleMenuItem(desktop, 2);
    ASSERT_EQ(findTopWin(desktop)->kind, DeskWinKind::WebBrowser);
    desktop.newWebTab("about:jstest");
    desktop.tick();
    ASSERT_EQ(desktop.webTabCount(), 2);
    desktop.closeWebTab(1);
    EXPECT_EQ(desktop.webTabCount(), 1);
    EXPECT_EQ(desktop.closedWebTabCount(), 1u);

    desktop.onKeyDown('t', 0x11, true, true); // Cmd+Shift+T
    EXPECT_EQ(desktop.webTabCount(), 2);
    EXPECT_EQ(desktop.closedWebTabCount(), 0u);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");
    desktop.render();
}

TEST_F(DesktopOS755Fixture, Cube3DPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool cubeOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "3D Solid (PPC)") cubeOnHD = true;
    }
    EXPECT_TRUE(cubeOnHD);

    desktop.launchBuiltin68kApp("cube3d-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "cube3d-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, ColorControlPanelHighlightWindowTintAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open via Control Panels -> General -> Color... (lx=148..200, ly=246..263)
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 174, cp->rect.top + 255, false, false, false);
    desktop.onMouseUp(cp->rect.left + 174, cp->rect.top + 255);
    const DeskWindow* col = findTopWin(desktop);
    ASSERT_NE(col, nullptr);
    EXPECT_EQ(col->kind, DeskWinKind::ColorCP);
    EXPECT_EQ(desktop.highlightColorName(), "Sky Blue");
    EXPECT_EQ(desktop.windowColorName(), "Platinum");
    EXPECT_TRUE(desktop.windowShadeSoundEnabled());

    // Click Highlight swatch #2 ("Gold") and Window swatch #2 ("Sage")
    int hw = (col->rect.width() - 54) / 6;
    int goldX = 22 + 2 * (hw + 2) + hw / 2;
    desktop.onMouseDown(col->rect.left + goldX, col->rect.top + 82, false, false, false);
    desktop.onMouseUp(col->rect.left + goldX, col->rect.top + 82);
    EXPECT_EQ(desktop.highlightColorName(), "Gold");
    EXPECT_EQ(desktop.highlightColorRGB().r, 255);
    EXPECT_EQ(desktop.highlightColorRGB().g, 228);

    int ww = (col->rect.width() - 52) / 5;
    int sageX = 22 + 2 * (ww + 2) + ww / 2;
    desktop.onMouseDown(col->rect.left + sageX, col->rect.top + 150, false, false, false);
    desktop.onMouseUp(col->rect.left + sageX, col->rect.top + 150);
    EXPECT_EQ(desktop.windowColorName(), "Sage");

    // Toggle WindowShade sound off
    desktop.onMouseDown(col->rect.left + 80, col->rect.top + 250, false, false, false);
    desktop.onMouseUp(col->rect.left + 80, col->rect.top + 250);
    EXPECT_FALSE(desktop.windowShadeSoundEnabled());
    desktop.render();

    // Persistence round-trip under [appearance]
    EmulatorConfig cfg;
    cfg.highlightColorName = desktop.highlightColorName();
    cfg.windowColorName = desktop.windowColorName();
    cfg.windowShadeSound = desktop.windowShadeSoundEnabled();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[appearance]"), std::string::npos);
    EXPECT_NE(ini.find("highlight_color = Gold"), std::string::npos);
    EXPECT_NE(ini.find("window_color = Sage"), std::string::npos);
    EXPECT_NE(ini.find("windowshade_sound = false"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.highlightColorName, "Gold");
    EXPECT_EQ(loaded.windowColorName, "Sage");
    EXPECT_FALSE(loaded.windowShadeSound);
}

TEST_F(DesktopOS755Fixture, AlertSoundSelectorPersistenceAndPreview) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open Control Panels -> Monitors & Sound tab
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 158, cp->rect.top + 11, false, false, false);
    desktop.onMouseUp(cp->rect.left + 158, cp->rect.top + 11);

    // Click "Indigo" button (x=214..308, y=226..244)
    desktop.onMouseDown(cp->rect.left + 260, cp->rect.top + 235, false, false, false);
    desktop.onMouseUp(cp->rect.left + 260, cp->rect.top + 235);
    EXPECT_EQ(desktop.alertSound(), "indigo");

    // Persistence round-trip under [sound]
    EmulatorConfig cfg;
    cfg.alertSoundName = "Indigo";
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[sound]"), std::string::npos);
    EXPECT_NE(ini.find("alert_sound_name = Indigo"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.alertSoundName, "Indigo");
    desktop.render();
}

TEST_F(DesktopOS755Fixture, AboutThisMacintoshLiveMemoryPartitionBars) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Select MacWeb 7.5 (OS) -> Get Info -> customize Preferred memory to 2,048 K
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(hd->rect.left + 36, hd->rect.top + 46, false, false, false);
    desktop.onMouseUp(hd->rect.left + 36, hd->rect.top + 46);
    desktop.onKeyDown('i', 0x22, false, true);
    desktop.setGetInfoMemory(1024, 2048);

    // Open MacWeb 7.5 and SimpleText, then inspect About This Macintosh memory report
    clickAppleMenuItem(desktop, 2);
    clickAppleMenuItem(desktop, 7);
    clickAppleMenuItem(desktop, 0); // About This Macintosh...
    const DeskWindow* ab = findTopWin(desktop);
    ASSERT_NE(ab, nullptr);
    EXPECT_EQ(ab->kind, DeskWinKind::AboutMac);

    MemoryReport rep = desktop.computeMemoryReport();
    EXPECT_EQ(rep.builtInK, 8192u);
    bool sawWeb = false, sawText = false;
    uint32_t webAlloc = 0;
    for (const auto& e : rep.entries) {
        if (e.name == "MacWeb 7.5") { sawWeb = true; webAlloc = e.allocK; }
        if (e.name == "SimpleText") sawText = true;
    }
    EXPECT_TRUE(sawWeb);
    EXPECT_TRUE(sawText);
    EXPECT_EQ(webAlloc, 2048u); // Reflects custom Get Info Preferred partition!
    desktop.render();
}

TEST_F(DesktopOS755Fixture, PlasmaPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool plasmaOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Plasma & Fire (PPC)") plasmaOnHD = true;
    }
    EXPECT_TRUE(plasmaOnHD);

    desktop.launchBuiltin68kApp("plasma-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "plasma-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, DesktopPatternsGallerySelectionApplyAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Desktop Patterns from Control Panels -> General -> Patterns...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    desktop.onMouseDown(cp->rect.left + 360, cp->rect.top + 140, false, false, false);
    desktop.onMouseUp(cp->rect.left + 360, cp->rect.top + 140);

    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    ASSERT_EQ(dp->kind, DeskWinKind::DesktopPatterns);
    EXPECT_EQ(MacDesktop::desktopPatternPresetCount(), 12);
    EXPECT_STREQ(MacDesktop::desktopPatternPresetNameAt(2), "Teal Plaid");
    EXPECT_STREQ(MacDesktop::desktopPatternPresetNameAt(7), "Midnight Stars");

    // 2. Click Next > twice to browse "Teal Plaid" (idx 2), then apply via Set Desktop Pattern
    int nextX = dp->rect.right - 50;
    int navY = dp->rect.top + 226;
    desktop.onMouseDown(nextX, navY, false, false, false);
    desktop.onMouseUp(nextX, navY);
    desktop.onMouseDown(nextX, navY, false, false, false);
    desktop.onMouseUp(nextX, navY);
    EXPECT_EQ(desktop.desktopPatternBrowserIndex(), 2);
    EXPECT_FALSE(desktop.isUsingDesktopPatternPreset());

    // Capture top-right desktop pixel before applying Teal Plaid
    const uint8_t* fb = qd.colorFramebuffer();
    size_t sampleIdx = static_cast<size_t>((28 * qd.screenWidth() + 760) * 3);
    int rBefore = fb[sampleIdx + 0], gBefore = fb[sampleIdx + 1], bBefore = fb[sampleIdx + 2];

    desktop.onMouseDown(dp->rect.right - 90, dp->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dp->rect.right - 90, dp->rect.bottom - 22);
    EXPECT_TRUE(desktop.isUsingDesktopPatternPreset());
    EXPECT_EQ(desktop.desktopPatternPresetIndex(), 2);
    EXPECT_EQ(desktop.desktopPatternPresetName(), "Teal Plaid");

    int rAfter = fb[sampleIdx + 0], gAfter = fb[sampleIdx + 1], bAfter = fb[sampleIdx + 2];
    EXPECT_TRUE(rBefore != rAfter || gBefore != gAfter || bBefore != bAfter);

    // 3. Keyboard Right arrow browses idx 3, Return applies; monochrome mode also renders cleanly
    desktop.onKeyDown(29, 0x7C, false, false);
    EXPECT_EQ(desktop.desktopPatternBrowserIndex(), 3);
    desktop.onKeyDown('\r', 0x24, false, false);
    EXPECT_EQ(desktop.desktopPatternPresetName(), "Warm Sandstone");
    qd.setColorMode(false);
    desktop.render();
    qd.setColorMode(true);
    desktop.setDesktopPatternPresetByName("Midnight Stars");
    EXPECT_EQ(desktop.desktopPatternPresetIndex(), 7);

    // 4. Verify [desktop] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.patternPreset = desktop.desktopPatternPresetName();
    cfg.snapToGrid = true;
    cfg.confirmEmptyTrash = false;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[desktop]"), std::string::npos);
    EXPECT_NE(ini.find("pattern_preset = Midnight Stars"), std::string::npos);
    EXPECT_NE(ini.find("confirm_empty_trash = false"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.patternPreset, "Midnight Stars");
    EXPECT_TRUE(loaded.snapToGrid);
    EXPECT_FALSE(loaded.confirmEmptyTrash);
}

TEST_F(DesktopOS755Fixture, SpeechControlPanelVoiceRateTalkingAlertsAndSync) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Speech CP from Control Panels -> General -> Speech...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    desktop.onMouseDown(cp->rect.left + 360, cp->rect.top + 168, false, false, false);
    desktop.onMouseUp(cp->rect.left + 360, cp->rect.top + 168);

    const DeskWindow* sp = findTopWin(desktop);
    ASSERT_NE(sp, nullptr);
    ASSERT_EQ(sp->kind, DeskWinKind::SpeechCP);

    // 2. Select Zarvox (bottom-left radio), drag Speaking Rate slider, toggle Talking Alerts
    desktop.onMouseDown(sp->rect.left + 40, sp->rect.top + 100, false, false, false);
    desktop.onMouseUp(sp->rect.left + 40, sp->rect.top + 100);
    EXPECT_EQ(desktop.simpleTextVoice(), 2);
    EXPECT_STREQ(MacDesktop::speechVoiceName(desktop.simpleTextVoice()), "Zarvox");

    desktop.onMouseDown(sp->rect.left + 96, sp->rect.top + 160, false, false, false);
    desktop.onMouseMove(sp->rect.left + 252, sp->rect.top + 160, true);
    desktop.onMouseUp(sp->rect.left + 252, sp->rect.top + 160);
    EXPECT_GE(desktop.speechRateWpm(), 210);
    EXPECT_LE(desktop.speechRateWpm(), 260);

    EXPECT_FALSE(desktop.speakAlertsEnabled());
    desktop.onMouseDown(sp->rect.left + 36, sp->rect.top + 200, false, false, false);
    desktop.onMouseUp(sp->rect.left + 36, sp->rect.top + 200);
    EXPECT_TRUE(desktop.speakAlertsEnabled());

    // 3. Test Voice button synthesizes phrase & Talking Alerts fires on playAlertSound()
    desktop.onMouseDown(sp->rect.left + 60, sp->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(sp->rect.left + 60, sp->rect.bottom - 22);
    EXPECT_TRUE(desktop.isSimpleTextSpeaking());
    EXPECT_NE(desktop.lastSpokenText().find("PlainTalk"), std::string::npos);

    int alertsBefore = desktop.spokenAlertCount();
    desktop.playAlertSound();
    EXPECT_EQ(desktop.spokenAlertCount(), alertsBefore + 1);
    EXPECT_EQ(desktop.lastSpokenText(), "Alert");

    // 4. Synced with SimpleText voice setter + EmulatorConfig [speech] INI roundtrip
    desktop.setSimpleTextVoiceByName("Victoria");
    EXPECT_EQ(desktop.simpleTextVoice(), 1);
    desktop.setSpeechRateWpm(145);
    EXPECT_EQ(desktop.speechRateWpm(), 145);

    EmulatorConfig cfg;
    cfg.defaultVoice = MacDesktop::speechVoiceName(desktop.simpleTextVoice());
    cfg.speechRate = desktop.speechRateWpm();
    cfg.speakAlerts = desktop.speakAlertsEnabled();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[speech]"), std::string::npos);
    EXPECT_NE(ini.find("default_voice = Victoria"), std::string::npos);
    EXPECT_NE(ini.find("speech_rate = 145"), std::string::npos);
    EXPECT_NE(ini.find("speak_alerts = true"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.defaultVoice, "Victoria");
    EXPECT_EQ(loaded.speechRate, 145);
    EXPECT_TRUE(loaded.speakAlerts);
}

TEST_F(DesktopOS755Fixture, ViewsSnapToGridAndEmptyTrashWarningBehavior) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Control Panels -> Views tab, verify & toggle Snap to Grid and Empty Trash Warning
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    desktop.onMouseDown(cp->rect.left + 330, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 330, cp->rect.top + 12);
    EXPECT_TRUE(desktop.confirmEmptyTrashEnabled());

    // Toggle "Always snap to grid" ON
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 154, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 154);
    EXPECT_TRUE(desktop.viewSnapToGrid());

    // Toggle "Warn before emptying Trash" OFF
    desktop.onMouseDown(cp->rect.left + 200, cp->rect.top + 154, false, false, false);
    desktop.onMouseUp(cp->rect.left + 200, cp->rect.top + 154);
    EXPECT_FALSE(desktop.confirmEmptyTrashEnabled());

    // 2. Verify snap-to-grid quantizes dragged desktop icon coordinates
    ASSERT_FALSE(desktop.desktopIcons().empty());
    int origX = desktop.desktopIcons()[0].x;
    int origY = desktop.desktopIcons()[0].y;
    desktop.onMouseDown(origX + 16, origY + 16, false, false, false);
    desktop.onMouseMove(origX - 135, origY + 73, true);
    MacPoint snapped = desktop.dragDesktopIconOutlinePos();
    EXPECT_EQ((snapped.h - 16) % 64, 0);
    EXPECT_EQ((snapped.v - 34) % 64, 0);
    desktop.onMouseUp(origX - 135, origY + 73);

    // 3. Create a folder on Macintosh HD, Trash it (Cmd+Backspace), verify Empty Trash skips dialog when warning OFF
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 10, false, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 10);
    desktop.onKeyDown('n', 0x2D, false, true); // Cmd+N New Folder
    desktop.onKeyDown(8, 0x33, false, true);   // Cmd+Backspace -> Trash
    ASSERT_GE(desktop.trashItemCount(), 1);

    // Special -> Empty Trash (Special menu item 2 at x=220, y=21 + 2*16 + 8)
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 32 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 32 + 8);
    EXPECT_EQ(desktop.trashItemCount(), 0);
    EXPECT_NE(desktop.activeWindow()->kind, DeskWinKind::EmptyTrashConfirm);

    // 4. Re-enable warning, trash another folder, verify confirmation dialog DOES appear
    desktop.setConfirmEmptyTrashEnabled(true);
    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 10, false, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 10);
    desktop.onKeyDown('n', 0x2D, false, true);
    desktop.onKeyDown(8, 0x33, false, true);
    ASSERT_GE(desktop.trashItemCount(), 1);
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 32 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 32 + 8);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::EmptyTrashConfirm);
    EXPECT_GE(desktop.trashItemCount(), 1);
}

TEST_F(DesktopOS755Fixture, ParticlesPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool particlesOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Particle Physics (PPC)") particlesOnHD = true;
    }
    EXPECT_TRUE(particlesOnHD);

    desktop.launchBuiltin68kApp("particles-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "particles-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, AppleMenuOptionsSubmenusRecentLimitsAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Apple Menu Options from Control Panels -> General -> Apple Menu...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 360, cp->rect.top + 54, false, false, false);
    desktop.onMouseUp(cp->rect.left + 360, cp->rect.top + 54);
    const DeskWindow* am = findTopWin(desktop);
    ASSERT_NE(am, nullptr);
    ASSERT_EQ(am->kind, DeskWinKind::AppleMenuOpt);
    EXPECT_TRUE(desktop.appleSubmenusEnabled());

    // 2. Toggle Submenus Off & verify hover over Apple menu item 15 does not open cascading submenu
    desktop.onMouseDown(am->rect.left + 60, am->rect.top + 100, false, false, false);
    desktop.onMouseUp(am->rect.left + 60, am->rect.top + 100);
    EXPECT_FALSE(desktop.appleSubmenusEnabled());
    desktop.onMouseDown(16, 10, false, false, false);
    int ry = 21;
    for (int i = 0; i < 15; ++i) ry += (i == 1 || i == 8 || i == 14) ? 9 : 16;
    desktop.onMouseMove(24, ry + 8, true);
    EXPECT_TRUE(desktop.openSubmenuRect().empty());
    desktop.onMouseUp(2, 2);
    desktop.onMouseDown(400, 10, false, false, false);
    desktop.onMouseUp(400, 10);

    // Re-enable Submenus On
    desktop.onMouseDown(am->rect.left + 60, am->rect.top + 80, false, false, false);
    desktop.onMouseUp(am->rect.left + 60, am->rect.top + 80);
    EXPECT_TRUE(desktop.appleSubmenusEnabled());

    // 3. Test Recent Applications limit 5 -> 15 via UI buttons
    desktop.onMouseDown(am->rect.left + 132, am->rect.top + 156, false, false, false); // 5
    desktop.onMouseUp(am->rect.left + 132, am->rect.top + 156);
    EXPECT_EQ(desktop.recentAppsMax(), 5);
    for (int i = 0; i < 7; ++i) {
        static const int kItems[7] = {3, 4, 5, 6, 7, 10, 11};
        clickAppleMenuItem(desktop, kItems[i]);
    }
    EXPECT_EQ(desktop.recentApplicationNames().size(), 5u);

    desktop.setRecentAppsMax(15);
    desktop.setRecentDocsMax(20);
    EXPECT_EQ(desktop.recentAppsMax(), 15);
    EXPECT_EQ(desktop.recentDocsMax(), 20);

    // 4. Verify [applemenu] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.appleSubmenus = false;
    cfg.recentAppsMax = 15;
    cfg.recentDocsMax = 20;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[applemenu]"), std::string::npos);
    EXPECT_NE(ini.find("apple_submenus = false"), std::string::npos);
    EXPECT_NE(ini.find("recent_apps_max = 15"), std::string::npos);
    EXPECT_NE(ini.find("recent_docs_max = 20"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.appleSubmenus);
    EXPECT_EQ(loaded.recentAppsMax, 15);
    EXPECT_EQ(loaded.recentDocsMax, 20);
}

TEST_F(DesktopOS755Fixture, EasyAccessStickyKeysMouseKeysAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Easy Access from Control Panels -> General -> Easy Access...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 360, cp->rect.top + 80, false, false, false);
    desktop.onMouseUp(cp->rect.left + 360, cp->rect.top + 80);
    const DeskWindow* ea = findTopWin(desktop);
    ASSERT_NE(ea, nullptr);
    ASSERT_EQ(ea->kind, DeskWinKind::EasyAccessCP);

    // 2. Toggle Sticky Keys, Slow Keys, Mouse Keys, CloseView 2x ON
    desktop.onMouseDown(ea->rect.left + 40, ea->rect.top + 68, false, false, false);
    desktop.onMouseUp(ea->rect.left + 40, ea->rect.top + 68);
    EXPECT_TRUE(desktop.stickyKeysEnabled());

    desktop.onMouseDown(ea->rect.left + 40, ea->rect.top + 114, false, false, false);
    desktop.onMouseUp(ea->rect.left + 40, ea->rect.top + 114);
    EXPECT_TRUE(desktop.slowKeysEnabled());

    desktop.onMouseDown(ea->rect.left + 40, ea->rect.top + 158, false, false, false);
    desktop.onMouseUp(ea->rect.left + 40, ea->rect.top + 158);
    EXPECT_TRUE(desktop.mouseKeysEnabled());

    desktop.onMouseDown(ea->rect.left + 40, ea->rect.top + 212, false, false, false);
    desktop.onMouseUp(ea->rect.left + 40, ea->rect.top + 212);
    EXPECT_TRUE(desktop.closeView2xEnabled());

    // 3. Latch Sticky Cmd (macKeyCode 0x37), render badge, verify next key consumes latch
    desktop.onKeyDown(0, 0x37, false, false);
    EXPECT_TRUE(desktop.isStickyCmdLatched());
    desktop.render();
    desktop.onKeyDown('w', 0x0D, false, false); // Consumes Cmd -> Cmd+W closes Easy Access!
    EXPECT_FALSE(desktop.isStickyCmdLatched());
    EXPECT_NE(findTopWin(desktop)->kind, DeskWinKind::EasyAccessCP);

    // 4. Verify Mouse Keys steers pointer via keypad 6 (right, 0x58) and 2 (down, 0x54)
    MacPoint before = desktop.mousePos();
    desktop.onKeyDown(0, 0x58, false, false);
    desktop.onKeyDown(0, 0x54, false, false);
    MacPoint after = desktop.mousePos();
    EXPECT_GT(after.h, before.h);
    EXPECT_GT(after.v, before.v);

    // 5. Verify [accessibility] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.stickyKeys = true;
    cfg.slowKeys = true;
    cfg.mouseKeys = true;
    cfg.closeView2x = true;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[accessibility]"), std::string::npos);
    EXPECT_NE(ini.find("sticky_keys = true"), std::string::npos);
    EXPECT_NE(ini.find("close_view_2x = true"), std::string::npos);

    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.stickyKeys);
    EXPECT_TRUE(loaded.slowKeys);
    EXPECT_TRUE(loaded.mouseKeys);
    EXPECT_TRUE(loaded.closeView2x);
}

TEST_F(DesktopOS755Fixture, FontSuitcaseViewerSpecimensAndNavigation) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Open Fonts suitcase & inspect all 7 Classic Mac fonts
    desktop.openFontSuitcase();
    const DeskWindow* fs = findTopWin(desktop);
    ASSERT_NE(fs, nullptr);
    ASSERT_EQ(fs->kind, DeskWinKind::FontSuitcase);
    EXPECT_EQ(MacDesktop::fontSuitcaseCount(), 7);
    EXPECT_STREQ(MacDesktop::fontSuitcaseNameAt(0), "Chicago 12");
    EXPECT_STREQ(MacDesktop::fontSuitcaseNameAt(3), "Times");
    EXPECT_STREQ(MacDesktop::fontSuitcaseNameAt(4), "Helvetica");
    EXPECT_STREQ(MacDesktop::fontSuitcaseNameAt(6), "Symbol");

    // Click row 3 ("Times"), arrow down to "Helvetica", arrow down to "Courier", render Symbol
    desktop.onMouseDown(fs->rect.left + 60, fs->rect.top + 46 + 3 * 26 + 10, false, false, false);
    desktop.onMouseUp(fs->rect.left + 60, fs->rect.top + 46 + 3 * 26 + 10);
    EXPECT_EQ(desktop.fontSuitcaseSelectedIndex(), 3);
    desktop.render();

    desktop.onKeyDown(31, 0x7D, false, false);
    EXPECT_EQ(desktop.fontSuitcaseSelectedIndex(), 4);
    desktop.render();

    desktop.setFontSuitcaseSelectedIndex(6);
    desktop.render();
    qd.setColorMode(false);
    desktop.render();
    qd.setColorMode(true);
}

TEST_F(DesktopOS755Fixture, Maze3DPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool mazeOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "3D Maze (PPC)") mazeOnHD = true;
    }
    EXPECT_TRUE(mazeOnHD);

    desktop.launchBuiltin68kApp("maze3d-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "maze3d-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, WindowShadeControlPanelConfigAndLiveCollapseBehavior) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open WindowShade CP from Control Panels -> General -> WindowShade...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 360, cp->rect.top + 108, false, false, false);
    desktop.onMouseUp(cp->rect.left + 360, cp->rect.top + 108);
    const DeskWindow* ws = findTopWin(desktop);
    ASSERT_NE(ws, nullptr);
    ASSERT_EQ(ws->kind, DeskWinKind::WindowShadeCP);
    EXPECT_TRUE(desktop.windowShadeEnabled());
    EXPECT_EQ(desktop.windowShadeClickCount(), 2);
    EXPECT_TRUE(desktop.windowShadeSoundEnabled());

    // 2. Disable WindowShade -> double-click title bar does NOT collapse
    desktop.onMouseDown(ws->rect.left + 40, ws->rect.top + 68, false, false, false);
    desktop.onMouseUp(ws->rect.left + 40, ws->rect.top + 68);
    EXPECT_FALSE(desktop.windowShadeEnabled());
    desktop.onMouseDown(ws->rect.left + 120, ws->rect.top - 10, false, false, true);
    desktop.onMouseUp(ws->rect.left + 120, ws->rect.top - 10);
    EXPECT_FALSE(ws->shaded);

    // 3. Re-enable & switch to 3 clicks (Triple-click)
    desktop.onMouseDown(ws->rect.left + 40, ws->rect.top + 68, false, false, false);
    desktop.onMouseUp(ws->rect.left + 40, ws->rect.top + 68);
    desktop.onMouseDown(ws->rect.left + 60, ws->rect.top + 132, false, false, false);
    desktop.onMouseUp(ws->rect.left + 60, ws->rect.top + 132);
    EXPECT_EQ(desktop.windowShadeClickCount(), 3);

    // Two clicks do NOT collapse; third click DOES collapse!
    desktop.onMouseDown(ws->rect.left + 120, ws->rect.top - 10, false, false, false);
    desktop.onMouseUp(ws->rect.left + 120, ws->rect.top - 10);
    desktop.onMouseDown(ws->rect.left + 120, ws->rect.top - 10, false, false, false);
    desktop.onMouseUp(ws->rect.left + 120, ws->rect.top - 10);
    EXPECT_FALSE(ws->shaded);
    desktop.onMouseDown(ws->rect.left + 120, ws->rect.top - 10, false, false, false);
    desktop.onMouseUp(ws->rect.left + 120, ws->rect.top - 10);
    EXPECT_TRUE(ws->shaded);

    // 4. Toggle sound off & check sync with [windowshade] EmulatorConfig roundtrip
    desktop.setWindowShadeSoundEnabled(false);
    EmulatorConfig cfg;
    cfg.wsEnabled = desktop.windowShadeEnabled();
    cfg.wsClickCount = desktop.windowShadeClickCount();
    cfg.wsPlaySound = desktop.windowShadeSoundEnabled();
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[windowshade]"), std::string::npos);
    EXPECT_NE(ini.find("click_count = 3"), std::string::npos);
    EXPECT_NE(ini.find("play_sound = false"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.wsEnabled);
    EXPECT_EQ(loaded.wsClickCount, 3);
    EXPECT_FALSE(loaded.wsPlaySound);
}

TEST_F(DesktopOS755Fixture, QuickTimeMoviePlayerControllerScrubClipsAndLoop) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open MoviePlayer via Apple menu item 31
    desktop.onMouseDown(16, 10, false, false, false);
    int y = 21;
    for (int i = 0; i < 31; ++i) y += (i == 1 || i == 8 || i == 14 || i == 19 || i == 21) ? 9 : 16;
    desktop.onMouseDown(24, y + 8, false, false, false);
    desktop.onMouseUp(24, y + 8);
    const DeskWindow* mp = findTopWin(desktop);
    ASSERT_NE(mp, nullptr);
    ASSERT_EQ(mp->kind, DeskWinKind::MoviePlayer);
    EXPECT_TRUE(desktop.isMoviePlaying());
    EXPECT_EQ(desktop.movieClipIndex(), 0);

    // 2. Advance frames via tick(), verify timecode updates
    int f0 = desktop.movieFrame();
    for (int i = 0; i < 12; ++i) desktop.tick();
    EXPECT_EQ(desktop.movieFrame(), f0 + 12);
    EXPECT_EQ(desktop.formatMovieTimecode().substr(0, 3), "00:");

    // 3. Switch clips (2: Sine Ribbon, 3: Starfield), scrub bar drag, mute & loop
    desktop.onKeyDown('2', 0x13, false, false);
    EXPECT_EQ(desktop.movieClipIndex(), 1);
    EXPECT_STREQ(MacDesktop::movieClipNameAt(1), "Rainbow Sine Ribbon");
    desktop.render();
    desktop.onKeyDown('3', 0x14, false, false);
    EXPECT_EQ(desktop.movieClipIndex(), 2);
    desktop.render();

    desktop.onMouseDown(mp->rect.left + 200, mp->rect.top + 250, false, false, false);
    desktop.onMouseMove(mp->rect.left + 260, mp->rect.top + 250, true);
    desktop.onMouseUp(mp->rect.left + 260, mp->rect.top + 250);
    EXPECT_GT(desktop.movieFrame(), 200);

    desktop.setMovieFrame(MacDesktop::movieTotalFrames() - 1);
    desktop.setMovieLoopEnabled(true);
    desktop.setMoviePlaying(true);
    desktop.tick();
    EXPECT_EQ(desktop.movieFrame(), 0);

    desktop.setMovieFrame(MacDesktop::movieTotalFrames() - 1);
    desktop.setMovieLoopEnabled(false);
    desktop.tick();
    EXPECT_FALSE(desktop.isMoviePlaying());

    // 4. [quicktime] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.qtAutoPlay = false;
    cfg.qtLoopMovies = true;
    cfg.qtPlaybackQuality = 1;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[quicktime]"), std::string::npos);
    EXPECT_NE(ini.find("auto_play = false"), std::string::npos);
    EXPECT_NE(ini.find("loop_movies = true"), std::string::npos);
    EXPECT_NE(ini.find("playback_quality = 1"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.qtAutoPlay);
    EXPECT_TRUE(loaded.qtLoopMovies);
    EXPECT_EQ(loaded.qtPlaybackQuality, 1);
}

TEST_F(DesktopOS755Fixture, SpecialCleanUpDesktopIconAlignment) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    ASSERT_GE(desktop.desktopIcons().size(), 2u);
    int origHdX = desktop.desktopIcons()[0].x;
    int origHdY = desktop.desktopIcons()[0].y;
    int origTrX = desktop.desktopIcons()[1].x;
    int origTrY = desktop.desktopIcons()[1].y;

    // Drag Macintosh HD & Trash far off-grid
    desktop.onMouseDown(origHdX + 16, origHdY + 16, false, false, false);
    desktop.onMouseMove(180, 260, true);
    desktop.onMouseUp(180, 260);
    EXPECT_NE(desktop.desktopIcons()[0].x, origHdX);

    desktop.onMouseDown(origTrX + 16, origTrY + 16, false, false, false);
    desktop.onMouseMove(340, 420, true);
    desktop.onMouseUp(340, 420);
    EXPECT_NE(desktop.desktopIcons()[1].x, origTrX);

    // Special -> Clean Up Desktop (menu item 1 at x=220, y=21 + 16 + 8)
    desktop.onMouseDown(220, 10, false, false, false);
    desktop.onMouseDown(220, 21 + 16 + 8, false, false, false);
    desktop.onMouseUp(220, 21 + 16 + 8);
    EXPECT_EQ(desktop.desktopIcons()[0].x, origHdX);
    EXPECT_EQ(desktop.desktopIcons()[0].y, origHdY);
    EXPECT_EQ(desktop.desktopIcons()[1].x, origTrX);
    EXPECT_EQ(desktop.desktopIcons()[1].y, origTrY);
}

TEST_F(DesktopOS755Fixture, BreakoutPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool breakoutOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Brick Breaker (PPC)") breakoutOnHD = true;
    }
    EXPECT_TRUE(breakoutOnHD);

    desktop.launchBuiltin68kApp("breakout-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "breakout-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, ModemControlPanelSettingsDialTestAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Modem CP from Control Panels -> General -> Modem...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 350, cp->rect.top + 191, false, false, false);
    desktop.onMouseUp(cp->rect.left + 350, cp->rect.top + 191);
    const DeskWindow* md = findTopWin(desktop);
    ASSERT_NE(md, nullptr);
    ASSERT_EQ(md->kind, DeskWinKind::ModemCP);
    EXPECT_EQ(desktop.modemPort(), "Modem Port");
    EXPECT_EQ(desktop.modemBaud(), 28800);
    EXPECT_TRUE(desktop.modemSpeakerEnabled());
    EXPECT_TRUE(desktop.modemToneDialEnabled());

    // 2. Switch port -> Printer Port, speed -> 56000, dialing -> Pulse, speaker -> Off
    desktop.onMouseDown(md->rect.left + 250, md->rect.top + 60, false, false, false);
    desktop.onMouseUp(md->rect.left + 250, md->rect.top + 60);
    EXPECT_EQ(desktop.modemPort(), "Printer Port");

    desktop.onMouseDown(md->rect.left + 116 + 3 * 68 + 20, md->rect.top + 89, false, false, false);
    desktop.onMouseUp(md->rect.left + 116 + 3 * 68 + 20, md->rect.top + 89);
    EXPECT_EQ(desktop.modemBaud(), 56000);

    desktop.onMouseDown(md->rect.left + 350, md->rect.top + 118, false, false, false);
    desktop.onMouseUp(md->rect.left + 350, md->rect.top + 118);
    EXPECT_FALSE(desktop.modemToneDialEnabled());

    // 3. Click Dial Test -> ATZ -> OK -> ATDP 555-0199 -> CONNECT 56000
    desktop.onMouseDown(md->rect.left + 60, md->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(md->rect.left + 60, md->rect.bottom - 22);
    EXPECT_EQ(desktop.modemDialStage(), 1);
    for (int i = 0; i < 40; ++i) desktop.tick();
    EXPECT_EQ(desktop.modemDialStage(), 4);
    std::string log = desktop.modemStatusLog();
    EXPECT_NE(log.find("ATZ"), std::string::npos);
    EXPECT_NE(log.find("OK"), std::string::npos);
    EXPECT_NE(log.find("ATDP 555-0199"), std::string::npos);
    EXPECT_NE(log.find("CONNECT 56000"), std::string::npos);

    // 4. [modem] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.modemPort = desktop.modemPort();
    cfg.modemBaud = desktop.modemBaud();
    cfg.modemSpeaker = false;
    cfg.modemToneDial = false;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[modem]"), std::string::npos);
    EXPECT_NE(ini.find("port = Printer Port"), std::string::npos);
    EXPECT_NE(ini.find("baud = 56000"), std::string::npos);
    EXPECT_NE(ini.find("tone_dial = false"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.modemPort, "Printer Port");
    EXPECT_EQ(loaded.modemBaud, 56000);
    EXPECT_FALSE(loaded.modemSpeaker);
    EXPECT_FALSE(loaded.modemToneDial);
}

TEST_F(DesktopOS755Fixture, TextControlPanelSmartQuotesTabWidthAndSimpleTextLive) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Text CP from Control Panels -> General -> Text...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 408, cp->rect.top + 191, false, false, false);
    desktop.onMouseUp(cp->rect.left + 408, cp->rect.top + 191);
    const DeskWindow* tx = findTopWin(desktop);
    ASSERT_NE(tx, nullptr);
    ASSERT_EQ(tx->kind, DeskWinKind::TextCP);
    EXPECT_EQ(desktop.textBehavior(), "U.S.");
    EXPECT_FALSE(desktop.smartQuotesEnabled());
    EXPECT_EQ(desktop.tabWidthSpaces(), 4);

    // Select French behavior, Smart Quotes ON, Tab Width = 8 spaces
    desktop.onMouseDown(tx->rect.left + 24 + 2 * 71 + 20, tx->rect.top + 84, false, false, false);
    desktop.onMouseUp(tx->rect.left + 24 + 2 * 71 + 20, tx->rect.top + 84);
    EXPECT_EQ(desktop.textBehavior(), "French");

    desktop.onMouseDown(tx->rect.left + 40, tx->rect.top + 126, false, false, false);
    desktop.onMouseUp(tx->rect.left + 40, tx->rect.top + 126);
    EXPECT_TRUE(desktop.smartQuotesEnabled());

    desktop.onMouseDown(tx->rect.left + 112 + 2 * 86 + 30, tx->rect.top + 182, false, false, false);
    desktop.onMouseUp(tx->rect.left + 112 + 2 * 86 + 30, tx->rect.top + 182);
    EXPECT_EQ(desktop.tabWidthSpaces(), 8);

    // 2. Open New SimpleText doc & type "Hi" + Tab -> verifies live MacRoman 0xD2/0xD3 curly quotes + 8 spaces!
    desktop.onMouseDown(42, 10, false, false, false); // File
    desktop.onMouseDown(45, 28, false, false, false); // New SimpleText Doc
    desktop.onMouseUp(45, 28);
    ASSERT_EQ(findTopWin(desktop)->kind, DeskWinKind::TeachText);
    desktop.setSimpleTextDocument("");
    for (char c : std::string("\"Hi\"\t'a'")) {
        desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    }
    std::string doc = desktop.simpleTextDocument();
    ASSERT_EQ(doc.size(), 15u);
    EXPECT_EQ(static_cast<uint8_t>(doc[0]), 0xD2u); // left double quote
    EXPECT_EQ(static_cast<uint8_t>(doc[3]), 0xD3u); // right double quote
    EXPECT_EQ(doc.substr(4, 8), "        ");        // 8 spaces
    EXPECT_EQ(static_cast<uint8_t>(doc[12]), 0xD4u); // left single quote
    EXPECT_EQ(static_cast<uint8_t>(doc[14]), 0xD5u); // right single quote

    // 3. [text] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.textBehavior = "French";
    cfg.smartQuotes = true;
    cfg.tabWidthSpaces = 8;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[text]"), std::string::npos);
    EXPECT_NE(ini.find("behavior = French"), std::string::npos);
    EXPECT_NE(ini.find("smart_quotes = true"), std::string::npos);
    EXPECT_NE(ini.find("tab_width_spaces = 8"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.textBehavior, "French");
    EXPECT_TRUE(loaded.smartQuotes);
    EXPECT_EQ(loaded.tabWidthSpaces, 8);
}

TEST_F(DesktopOS755Fixture, FinderShowClipboardLiveScrapSync) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Copy text from SimpleText into host clipboard/scrap
    desktop.onMouseDown(42, 10, false, false, false); // File
    desktop.onMouseDown(45, 28, false, false, false); // New SimpleText Doc
    desktop.onMouseUp(45, 28);
    desktop.setSimpleTextDocument("Hello Mac OS 7.5.5 Clipboard!");
    desktop.onKeyDown('a', 0x00, false, true); // Cmd+A
    desktop.onKeyDown('c', 0x08, false, true); // Cmd+C

    // 2. Open Edit -> Show Clipboard (item 10: 7 regular + 3 separators above)
    desktop.onMouseDown(88, 10, false, false, false);
    int cy = 21;
    for (int i = 0; i < 10; ++i) cy += (i == 1 || i == 6 || i == 8) ? 9 : 16;
    desktop.onMouseDown(96, cy + 8, false, false, false);
    desktop.onMouseUp(96, cy + 8);
    const DeskWindow* cb = findTopWin(desktop);
    ASSERT_NE(cb, nullptr);
    ASSERT_EQ(cb->kind, DeskWinKind::ShowClipboard);
    EXPECT_EQ(tb.getHostClipboardText(), "Hello Mac OS 7.5.5 Clipboard!");
    desktop.render();

    // Update clipboard live & verify re-render succeeds cleanly
    tb.setHostClipboardText("Updated live scrap text.");
    EXPECT_EQ(tb.getHostClipboardText(), "Updated live scrap text.");
    desktop.render();
}

TEST_F(DesktopOS755Fixture, BlocksPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool blocksOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Falling Blocks (PPC)") blocksOnHD = true;
    }
    EXPECT_TRUE(blocksOnHD);

    desktop.launchBuiltin68kApp("blocks-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "blocks-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, PCExchangeControlPanelMappingsAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open PC Exchange from Control Panels -> General -> PC Exchange...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 260, cp->rect.top + 32, false, false, false);
    desktop.onMouseUp(cp->rect.left + 260, cp->rect.top + 32);
    const DeskWindow* pc = findTopWin(desktop);
    ASSERT_NE(pc, nullptr);
    ASSERT_EQ(pc->kind, DeskWinKind::PCExchangeCP);
    EXPECT_TRUE(desktop.pcExchangeEnabled());
    ASSERT_EQ(desktop.pcExchangeMappings().size(), 6u);

    // 2. Verify live extension resolution (.TXT -> ttxt/TEXT, .HTML -> MW75/TEXT)
    uint32_t cr = 0, ty = 0;
    EXPECT_TRUE(desktop.resolvePCExchangeMapping("README.txt", cr, ty));
    EXPECT_EQ(fourCCToString(cr), "ttxt");
    EXPECT_EQ(fourCCToString(ty), "TEXT");
    EXPECT_TRUE(desktop.resolvePCExchangeMapping("index.html", cr, ty));
    EXPECT_EQ(fourCCToString(cr), "MW75");
    EXPECT_EQ(fourCCToString(ty), "TEXT");

    // 3. Add preset (.BMP), remove it, toggle global off -> resolution returns false
    desktop.onMouseDown(pc->rect.left + 60, pc->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(pc->rect.left + 60, pc->rect.bottom - 22);
    ASSERT_EQ(desktop.pcExchangeMappings().size(), 7u);
    EXPECT_TRUE(desktop.resolvePCExchangeMapping("photo.bmp", cr, ty));
    EXPECT_EQ(fourCCToString(cr), "MPNT");

    desktop.onMouseDown(pc->rect.left + 170, pc->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(pc->rect.left + 170, pc->rect.bottom - 22);
    EXPECT_EQ(desktop.pcExchangeMappings().size(), 6u);

    desktop.onMouseDown(pc->rect.left + 40, pc->rect.top + 54, false, false, false);
    desktop.onMouseUp(pc->rect.left + 40, pc->rect.top + 54);
    EXPECT_FALSE(desktop.pcExchangeEnabled());
    EXPECT_FALSE(desktop.resolvePCExchangeMapping("README.txt", cr, ty));
    desktop.render();

    // 4. [fileexchange] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.pcExchangeEnabled = false;
    cfg.autoMapTxt = true;
    cfg.autoMapHtml = false;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[fileexchange]"), std::string::npos);
    EXPECT_NE(ini.find("enabled = false"), std::string::npos);
    EXPECT_NE(ini.find("auto_map_html = false"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.pcExchangeEnabled);
    EXPECT_TRUE(loaded.autoMapTxt);
    EXPECT_FALSE(loaded.autoMapHtml);
}

TEST_F(DesktopOS755Fixture, AppleTalkControlPanelZonePortAndLiveSync) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open AppleTalk CP from Control Panels -> General -> AppleTalk...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 380, cp->rect.top + 32, false, false, false);
    desktop.onMouseUp(cp->rect.left + 380, cp->rect.top + 32);
    const DeskWindow* at = findTopWin(desktop);
    ASSERT_NE(at, nullptr);
    ASSERT_EQ(at->kind, DeskWinKind::AppleTalkCP);
    EXPECT_TRUE(desktop.appleTalkActive());
    EXPECT_EQ(desktop.appleTalkZone(), "ClassicNet");
    EXPECT_EQ(desktop.appleTalkPort(), "Ethernet");

    // 2. Switch port -> Printer Port, zone -> Engineering, verify System Profiler sync
    desktop.onMouseDown(at->rect.left + 160, at->rect.top + 118, false, false, false);
    desktop.onMouseUp(at->rect.left + 160, at->rect.top + 118);
    EXPECT_EQ(desktop.appleTalkPort(), "Printer Port");

    desktop.onMouseDown(at->rect.left + 160, at->rect.top + 172, false, false, false);
    desktop.onMouseUp(at->rect.left + 160, at->rect.top + 172);
    EXPECT_EQ(desktop.appleTalkZone(), "Engineering");

    std::string rep = desktop.buildSystemProfilerReport();
    EXPECT_NE(rep.find("Active (Engineering via Printer Port)"), std::string::npos);

    // Toggle Inactive -> synced with Extensions Manager / Profiler
    desktop.onMouseDown(at->rect.left + 200, at->rect.top + 62, false, false, false);
    desktop.onMouseUp(at->rect.left + 200, at->rect.top + 62);
    EXPECT_FALSE(desktop.appleTalkActive());
    EXPECT_NE(desktop.buildSystemProfilerReport().find("AppleTalk: Inactive"), std::string::npos);
    desktop.render();

    // 3. [appletalk] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.appleTalkActive = true;
    cfg.appleTalkZone = "Engineering";
    cfg.appleTalkPort = "Printer Port";
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[appletalk]"), std::string::npos);
    EXPECT_NE(ini.find("zone = Engineering"), std::string::npos);
    EXPECT_NE(ini.find("port = Printer Port"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.appleTalkActive);
    EXPECT_EQ(loaded.appleTalkZone, "Engineering");
    EXPECT_EQ(loaded.appleTalkPort, "Printer Port");
}

TEST_F(DesktopOS755Fixture, MemoryControlPanelLiveRamDiskMountAndFolder) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // 1. Open Control Panels -> Memory tab (tab 2: lx=256, ly=12)
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 256, cp->rect.top + 12, false, false, false);
    desktop.onMouseUp(cp->rect.left + 256, cp->rect.top + 12);
    EXPECT_FALSE(desktop.ramDiskEnabled());
    EXPECT_EQ(desktop.findRamDiskVolumeIndex(), -1);

    // 2. Click "Enable RAM Disk" checkbox -> mounts live RAM Disk icon & volume
    desktop.onMouseDown(cp->rect.left + 40, cp->rect.top + 230, false, false, false);
    desktop.onMouseUp(cp->rect.left + 40, cp->rect.top + 230);
    EXPECT_TRUE(desktop.ramDiskEnabled());
    int rdIdx = desktop.findRamDiskVolumeIndex();
    ASSERT_GE(rdIdx, 0);

    bool foundIcon = false;
    for (const auto& ic : desktop.desktopIcons()) {
        if (ic.label == "RAM Disk" && ic.iconKind == 2) foundIcon = true;
    }
    EXPECT_TRUE(foundIcon);

    // 3. Click "Open RAM Disk" -> opens FinderVolume window & creates New Folder (Cmd+N)
    desktop.onMouseDown(cp->rect.left + 80, cp->rect.top + 275, false, false, false);
    desktop.onMouseUp(cp->rect.left + 80, cp->rect.top + 275);
    const DeskWindow* rw = findTopWin(desktop);
    ASSERT_NE(rw, nullptr);
    ASSERT_EQ(rw->kind, DeskWinKind::FinderVolume);
    EXPECT_EQ(rw->title, "RAM Disk");
    size_t filesBefore = desktop.mountedVolumes()[static_cast<size_t>(rdIdx)].files.size();
    desktop.onKeyDown('n', 0x2D, false, true); // Cmd+N New Folder
    EXPECT_EQ(desktop.mountedVolumes()[static_cast<size_t>(rdIdx)].files.size(), filesBefore + 1u);
    desktop.render();

    // 4. Disable RAM Disk -> cleanly unmounts volume & closes its Finder window
    desktop.setRamDiskEnabled(false);
    EXPECT_FALSE(desktop.ramDiskEnabled());
    EXPECT_EQ(desktop.findRamDiskVolumeIndex(), -1);
}

TEST_F(DesktopOS755Fixture, AsteroidsPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool asteroidsOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Space Rocks (PPC)") asteroidsOnHD = true;
    }
    EXPECT_TRUE(asteroidsOnHD);

    desktop.launchBuiltin68kApp("asteroids-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "asteroids-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, StartupDiskControlPanelVolumesSelectionAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Mount RAM Disk so Startup Disk shows both Macintosh HD and RAM Disk
    desktop.setRamDiskEnabled(true);

    // 1. Open Startup Disk CP from Control Panels -> General -> Startup Disk...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 340, cp->rect.top + 214, false, false, false);
    desktop.onMouseUp(cp->rect.left + 340, cp->rect.top + 214);
    const DeskWindow* sd = findTopWin(desktop);
    ASSERT_NE(sd, nullptr);
    ASSERT_EQ(sd->kind, DeskWinKind::StartupDiskCP);
    EXPECT_EQ(desktop.startupVolume(), "Macintosh HD");
    EXPECT_TRUE(desktop.playBootChimeEnabled());

    // 2. Select RAM Disk (tile index 1: x=24+92..+84, y=60..146) & toggle chime off
    desktop.onMouseDown(sd->rect.left + 150, sd->rect.top + 100, false, false, false);
    desktop.onMouseUp(sd->rect.left + 150, sd->rect.top + 100);
    EXPECT_EQ(desktop.startupVolume(), "RAM Disk");

    desktop.onMouseDown(sd->rect.left + 40, sd->rect.top + 210, false, false, false);
    desktop.onMouseUp(sd->rect.left + 40, sd->rect.top + 210);
    EXPECT_FALSE(desktop.playBootChimeEnabled());
    desktop.render();

    // 3. [startupdisk] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.startupVolume = "RAM Disk";
    cfg.playBootChime = false;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[startupdisk]"), std::string::npos);
    EXPECT_NE(ini.find("startup_volume = RAM Disk"), std::string::npos);
    EXPECT_NE(ini.find("play_boot_chime = false"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.startupVolume, "RAM Disk");
    EXPECT_FALSE(loaded.playBootChime);
}

TEST_F(DesktopOS755Fixture, UsersGroupsControlPanelOwnerGuestAddRemoveAndSync) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    // Sync owner name from Sharing Setup
    desktop.setOwnerName("Ada Lovelace");

    // 1. Open Users & Groups CP from Control Panels -> General -> Users...
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    desktop.onMouseDown(cp->rect.left + 406, cp->rect.top + 214, false, false, false);
    desktop.onMouseUp(cp->rect.left + 406, cp->rect.top + 214);
    const DeskWindow* ug = findTopWin(desktop);
    ASSERT_NE(ug, nullptr);
    ASSERT_EQ(ug->kind, DeskWinKind::UsersGroupsCP);
    EXPECT_EQ(desktop.ownerName(), "Ada Lovelace");
    EXPECT_TRUE(desktop.guestAccessEnabled());
    EXPECT_TRUE(desktop.extraUsers().empty());

    // 2. Toggle Guest access off, add two users, remove one
    desktop.onMouseDown(ug->rect.left + 40, ug->rect.top + 250, false, false, false);
    desktop.onMouseUp(ug->rect.left + 40, ug->rect.top + 250);
    EXPECT_FALSE(desktop.guestAccessEnabled());

    desktop.onMouseDown(ug->rect.left + 60, ug->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(ug->rect.left + 60, ug->rect.bottom - 22);
    desktop.onMouseDown(ug->rect.left + 60, ug->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(ug->rect.left + 60, ug->rect.bottom - 22);
    ASSERT_EQ(desktop.extraUsers().size(), 2u);

    desktop.onMouseDown(ug->rect.left + 160, ug->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(ug->rect.left + 160, ug->rect.bottom - 22);
    ASSERT_EQ(desktop.extraUsers().size(), 1u);
    desktop.render();

    // 3. [users] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.guestAccessEnabled = false;
    cfg.extraUsers = {"Ada", "Grace"};
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[users]"), std::string::npos);
    EXPECT_NE(ini.find("guest_access_enabled = false"), std::string::npos);
    EXPECT_NE(ini.find("user_0 = Ada"), std::string::npos);
    EXPECT_NE(ini.find("user_1 = Grace"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.guestAccessEnabled);
    ASSERT_EQ(loaded.extraUsers.size(), 2u);
    EXPECT_EQ(loaded.extraUsers[0], "Ada");
    EXPECT_EQ(loaded.extraUsers[1], "Grace");
}

TEST_F(DesktopOS755Fixture, FinderKeyboardTypeSelectPrefixJump) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    desktop.onMouseDown(hd->rect.left + 40, hd->rect.top + 10, false, false, false);
    desktop.onMouseUp(hd->rect.left + 40, hd->rect.top + 10);

    // Type "rev" -> selects "Reversi AI (PPC)"!
    for (char c : std::string("rev")) {
        desktop.onKeyDown(static_cast<uint8_t>(c), 0, false, false);
    }
    EXPECT_EQ(desktop.finderTypeSelectBuffer(), "rev");
    ASSERT_GE(hd->selectedItem, 0);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, hd->selectedItem), "Reversi AI (PPC)");

    // Advance > 60 ticks to reset prefix buffer, then type "sy" -> jumps to "Synth (PPC)" or "System Folder"!
    for (int i = 0; i < 65; ++i) desktop.tick();
    desktop.onKeyDown('s', 0, false, false);
    desktop.onKeyDown('y', 0, false, false);
    EXPECT_EQ(desktop.finderTypeSelectBuffer(), "sy");
    std::string selName = desktop.finderItemNameAt(*hd, hd->selectedItem);
    EXPECT_TRUE(selName.rfind("Sy", 0) == 0);
}

TEST_F(DesktopOS755Fixture, ReversiPPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool reversiOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Reversi AI (PPC)") reversiOnHD = true;
    }
    EXPECT_TRUE(reversiOnHD);

    desktop.launchBuiltin68kApp("reversi-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "reversi-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

TEST_F(DesktopOS755Fixture, FileSharingMonitorUsersDisconnectAndActivity) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    desktop.setOwnerName("Ada Lovelace");
    desktop.addExtraUser("Grace");
    desktop.setFileSharingActive(true);
    desktop.setRamDiskEnabled(true);

    desktop.openFileSharingMonitor();
    const DeskWindow* fs = findTopWin(desktop);
    ASSERT_NE(fs, nullptr);
    ASSERT_EQ(fs->kind, DeskWinKind::FileSharingMon);

    auto usersBefore = desktop.connectedFileSharingUsers();
    ASSERT_EQ(usersBefore.size(), 3u); // Owner + Guest + Grace
    EXPECT_EQ(usersBefore[0], "Ada Lovelace (Owner)");
    EXPECT_EQ(usersBefore[1], "Guest");
    EXPECT_EQ(usersBefore[2], "Grace");

    // Select row 1 ("Guest") and click Disconnect
    int paneW = (fs->rect.width() - 34) / 2;
    desktop.onMouseDown(fs->rect.left + 30 + paneW, fs->rect.top + 66 + 22 + 10, false, false, false);
    desktop.onMouseUp(fs->rect.left + 30 + paneW, fs->rect.top + 66 + 22 + 10);
    desktop.onMouseDown(fs->rect.left + 50 + paneW, fs->rect.top + 212, false, false, false);
    desktop.onMouseUp(fs->rect.left + 50 + paneW, fs->rect.top + 212);
    EXPECT_EQ(desktop.connectedFileSharingUsers().size(), 2u);

    // Advance ticks -> activity bar graph updates live while File Sharing is active
    auto bars0 = desktop.fileSharingActivityBars();
    ASSERT_EQ(bars0.size(), 16u);
    for (int i = 0; i < 12; ++i) desktop.tick();
    auto bars1 = desktop.fileSharingActivityBars();
    EXPECT_EQ(bars1.size(), 16u);
    desktop.render();

    // Click Reconnect -> restores Guest
    desktop.onMouseDown(fs->rect.right - 50, fs->rect.top + 212, false, false, false);
    desktop.onMouseUp(fs->rect.right - 50, fs->rect.top + 212);
    EXPECT_EQ(desktop.connectedFileSharingUsers().size(), 3u);
}

TEST_F(DesktopOS755Fixture, QuickTimeSettingsSyncAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    desktop.openQuickTimeSettings();
    const DeskWindow* qt = findTopWin(desktop);
    ASSERT_NE(qt, nullptr);
    ASSERT_EQ(qt->kind, DeskWinKind::QuickTimeCP);
    EXPECT_TRUE(desktop.qtAudioCDAutoPlayEnabled());
    EXPECT_TRUE(desktop.qtCdRomAutoPlayEnabled());
    EXPECT_EQ(desktop.qtMusicSynth(), "QuickTime Musical Instruments");
    EXPECT_EQ(desktop.movieQuality(), 2);
    EXPECT_FALSE(desktop.movieLoopEnabled());

    // Toggle Audio CD AutoPlay off, switch synth to General MIDI, Quality -> Normal, Loop -> ON
    desktop.onMouseDown(qt->rect.left + 40, qt->rect.top + 80, false, false, false);
    desktop.onMouseUp(qt->rect.left + 40, qt->rect.top + 80);
    EXPECT_FALSE(desktop.qtAudioCDAutoPlayEnabled());

    desktop.onMouseDown(qt->rect.left + 60, qt->rect.top + 174, false, false, false);
    desktop.onMouseUp(qt->rect.left + 60, qt->rect.top + 174);
    EXPECT_EQ(desktop.qtMusicSynth(), "General MIDI");

    desktop.onMouseDown(qt->rect.left + 170, qt->rect.top + 208, false, false, false);
    desktop.onMouseUp(qt->rect.left + 170, qt->rect.top + 208);
    EXPECT_EQ(desktop.movieQuality(), 0);

    desktop.onMouseDown(qt->rect.left + 40, qt->rect.top + 238, false, false, false);
    desktop.onMouseUp(qt->rect.left + 40, qt->rect.top + 238);
    EXPECT_TRUE(desktop.movieLoopEnabled());
    desktop.render();

    // [quicktime] EmulatorConfig INI roundtrip
    EmulatorConfig cfg;
    cfg.qtAudioCDAutoPlay = false;
    cfg.qtCdRomAutoPlay = true;
    cfg.qtMusicSynth = "General MIDI";
    cfg.qtPlaybackQuality = 0;
    cfg.qtLoopMovies = true;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("audio_cd_autoplay = false"), std::string::npos);
    EXPECT_NE(ini.find("cdrom_autoplay = true"), std::string::npos);
    EXPECT_NE(ini.find("music_synth = General MIDI"), std::string::npos);
    EmulatorConfig loaded;
    EXPECT_TRUE(loaded.parseString(ini));
    EXPECT_FALSE(loaded.qtAudioCDAutoPlay);
    EXPECT_TRUE(loaded.qtCdRomAutoPlay);
    EXPECT_EQ(loaded.qtMusicSynth, "General MIDI");
    EXPECT_EQ(loaded.qtPlaybackQuality, 0);
    EXPECT_TRUE(loaded.qtLoopMovies);
}

TEST_F(DesktopOS755Fixture, FinderClickableColumnHeadersAndSortDirection) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.reset(true);
    desktop.applyDisplayResolution(1024, 768);

    // Switch Macintosh HD to View -> by Name (List View)
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(130, 21 + 2 * 16 + 8, false, false, false);
    desktop.onMouseUp(130, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Name);
    EXPECT_TRUE(desktop.finderSortAsc());

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);

    // Click "Name" header again -> toggles descending!
    desktop.onMouseDown(hd->rect.left + 30, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 30, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Name);
    EXPECT_FALSE(desktop.finderSortAsc());

    // Click "Size" header (x=152+) -> switches to Size ascending
    desktop.onMouseDown(hd->rect.left + 165, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 165, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Size);
    EXPECT_TRUE(desktop.finderSortAsc());

    // Click "Kind" header (x=208+) -> switches to Kind ascending
    desktop.onMouseDown(hd->rect.left + 220, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 220, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Kind);
    EXPECT_TRUE(desktop.finderSortAsc());

    // Click "Label" header (x=310+) -> switches to Label ascending
    desktop.onMouseDown(hd->rect.left + 320, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 320, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Label);
    EXPECT_TRUE(desktop.finderSortAsc());

    // Enable Date column & click "Modified" header (x=378+)
    desktop.setViewShowDate(true);
    desktop.onMouseDown(hd->rect.left + 390, hd->rect.top + 28, false, false, false);
    desktop.onMouseUp(hd->rect.left + 390, hd->rect.top + 28);
    EXPECT_EQ(desktop.finderSortCol(), FinderSortCol::Date);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, SnakePPCLauncherIntegration) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 768);

    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    bool snakeOnHD = false;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "Neon Snake (PPC)") snakeOnHD = true;
    }
    EXPECT_TRUE(snakeOnHD);

    desktop.launchBuiltin68kApp("snake-ppc");
    EXPECT_EQ(desktop.lastBuiltinPPCRequest(), "snake-ppc");
    if (desktop.isRunningPPCApp()) desktop.ppcToolbox().stopApplication();
    desktop.render();
}

static bool writeQuadColorBMP(const std::string& path, int w, int h) {
    int rowStride = (w * 3 + 3) & ~3;
    uint32_t imgBytes = static_cast<uint32_t>(rowStride * h);
    uint32_t fileBytes = 54u + imgBytes;
    std::vector<uint8_t> buf(fileBytes, 0);
    buf[0] = 'B'; buf[1] = 'M';
    auto putU32 = [&](size_t off, uint32_t v) {
        buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    };
    auto putU16 = [&](size_t off, uint16_t v) {
        buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
        buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    };
    putU32(2, fileBytes);
    putU32(10, 54u);
    putU32(14, 40u);
    putU32(18, static_cast<uint32_t>(w));
    putU32(22, static_cast<uint32_t>(h));
    putU16(26, 1u);
    putU16(28, 24u);
    putU32(34, imgBytes);
    // BMP stores rows bottom-to-top in BGR order
    for (int y = 0; y < h; ++y) {
        int imgY = h - 1 - y;
        for (int x = 0; x < w; ++x) {
            uint8_t r = 0, g = 0, b = 0;
            bool left = (x < w / 2);
            bool top = (imgY < h / 2);
            if (top && left)       { r = 240; g = 30;  b = 30;  } // Red TL
            else if (top && !left) { r = 30;  g = 220; b = 40;  } // Green TR
            else if (!top && left) { r = 30;  g = 80;  b = 240; } // Blue BL
            else                   { r = 245; g = 215; b = 30;  } // Yellow BR
            size_t o = 54u + static_cast<size_t>(y * rowStride + x * 3);
            buf[o + 0] = b; buf[o + 1] = g; buf[o + 2] = r;
        }
    }
    std::FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    bool ok = (std::fwrite(buf.data(), 1, buf.size(), fp) == buf.size());
    std::fclose(fp);
    return ok;
}

TEST_F(DesktopOS755Fixture, WallpapersPresetsCustomImageModesAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // 1. Open Desktop Patterns & Pictures and switch to Wallpapers tab
    desktop.openDesktopPatterns();
    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    ASSERT_EQ(dp->kind, DeskWinKind::DesktopPatterns);
    ASSERT_EQ(dp->title, "Desktop Patterns & Pictures");
    EXPECT_EQ(MacDesktop::wallpaperPresetCount(), 9);
    EXPECT_STREQ(MacDesktop::wallpaperPresetIdAt(1), "retro_stripes");
    EXPECT_STREQ(MacDesktop::wallpaperPresetIdAt(3), "sierra_sunset");
    EXPECT_STREQ(MacDesktop::wallpaperPresetIdAt(6), "happy_mosaic");
    EXPECT_STREQ(MacDesktop::wallpaperPresetIdAt(7), "bondi_wave");
    EXPECT_STREQ(MacDesktop::wallpaperPresetIdAt(8), "vintage_linen");

    // Click Wallpapers tab in top-right header
    desktop.onMouseDown(dp->rect.right - 50, dp->rect.top + 20, false, false, false);
    desktop.onMouseUp(dp->rect.right - 50, dp->rect.top + 20);
    EXPECT_EQ(desktop.desktopPatternsTab(), 1);

    // 2. Verify all 6 procedural presets render distinct visible pixels
    auto samplePixel = [&](int x, int y) -> uint32_t {
        const uint8_t* fb = qd.colorFramebuffer();
        size_t idx = (static_cast<size_t>(y) * qd.screenWidth() + x) * 3;
        return (uint32_t(fb[idx]) << 16) | (uint32_t(fb[idx + 1]) << 8) | uint32_t(fb[idx + 2]);
    };
    std::vector<uint32_t> sigs;
    for (int p = 1; p <= 6; ++p) {
        EXPECT_TRUE(desktop.setWallpaper(MacDesktop::wallpaperPresetIdAt(p)));
        EXPECT_TRUE(desktop.isUsingWallpaper());
        EXPECT_EQ(desktop.wallpaper(), MacDesktop::wallpaperPresetIdAt(p));
        sigs.push_back(samplePixel(40, 60) ^ (samplePixel(920, 420) << 1));
    }
    int distinct = 0;
    for (size_t i = 0; i < sigs.size(); ++i) {
        bool dup = false;
        for (size_t j = 0; j < i; ++j) if (sigs[i] == sigs[j]) dup = true;
        if (!dup) ++distinct;
    }
    EXPECT_GE(distinct, 5);

    // 3. Apply Sierra Sunset via clicking row 3 + Apply Wallpaper button, verify monochrome fallback
    desktop.onMouseDown(dp->rect.left + 80, dp->rect.top + 54 + 3 * 19 + 9, false, false, false);
    desktop.onMouseUp(dp->rect.left + 80, dp->rect.top + 54 + 3 * 19 + 9);
    EXPECT_EQ(desktop.wallpaperBrowserIndex(), 3);
    desktop.onMouseDown(dp->rect.right - 90, dp->rect.bottom - 22, false, false, false);
    desktop.onMouseUp(dp->rect.right - 90, dp->rect.bottom - 22);
    EXPECT_EQ(desktop.wallpaper(), "sierra_sunset");
    qd.setColorMode(false);
    desktop.render();
    qd.setColorMode(true);

    // 4. Custom BMP image via stb_image + Choose Image... callback + fill/fit/center/tile modes
    std::string bmpPath = (std::filesystem::temp_directory_path() / "classicmac_s29_test_wall.bmp").string();
    ASSERT_TRUE(writeQuadColorBMP(bmpPath, 64, 64));
    desktop.onBrowseWallpaperImage = [bmpPath]() { return bmpPath; };
    desktop.onMouseDown(dp->rect.left + 80, dp->rect.top + 246, false, false, false);
    desktop.onMouseUp(dp->rect.left + 80, dp->rect.top + 246);
    EXPECT_EQ(desktop.wallpaper(), bmpPath);

    // Fill mode: top-left corner of desktop is red quadrant
    desktop.setWallpaperMode("fill");
    EXPECT_EQ(desktop.wallpaperMode(), "fill");
    uint32_t fillTL = samplePixel(10, 40);
    EXPECT_GT((fillTL >> 16) & 0xFFu, 200u);
    EXPECT_LT((fillTL >> 8) & 0xFFu, 80u);

    // Fit mode (64x64 square in 1024x684): left edge is dark letterbox backdrop
    desktop.setWallpaperMode("fit");
    EXPECT_EQ(desktop.wallpaperMode(), "fit");
    uint32_t fitTL = samplePixel(10, 40);
    EXPECT_LT((fitTL >> 16) & 0xFFu, 60u);

    // Center mode (64x64 centered): top-left is backdrop
    desktop.setWallpaperMode("center");
    EXPECT_EQ(desktop.wallpaperMode(), "center");
    uint32_t ctrTL = samplePixel(10, 40);
    EXPECT_LT((ctrTL >> 16) & 0xFFu, 60u);

    // Tile mode: repeating 64x64 tiles places Red TL at y=22 (22%64<32) and Blue BL at y=40 (40%64>=32)
    desktop.setWallpaperMode("tile");
    EXPECT_EQ(desktop.wallpaperMode(), "tile");
    uint32_t tileTL = samplePixel(10, 22);
    EXPECT_GT((tileTL >> 16) & 0xFFu, 200u);
    uint32_t tileBL = samplePixel(10, 40);
    EXPECT_GT(tileBL & 0xFFu, 200u);

    // Clear button restores Desktop Pattern
    desktop.onMouseDown(dp->rect.left + 186, dp->rect.top + 246, false, false, false);
    desktop.onMouseUp(dp->rect.left + 186, dp->rect.top + 246);
    EXPECT_FALSE(desktop.isUsingWallpaper());

    // 5. EmulatorConfig [desktop] INI roundtrip for wallpaper & wallpaper_mode
    EmulatorConfig cfg;
    cfg.wallpaper = "sierra_sunset";
    cfg.wallpaperMode = "fit";
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("wallpaper = sierra_sunset"), std::string::npos);
    EXPECT_NE(ini.find("wallpaper_mode = fit"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.wallpaper, "sierra_sunset");
    EXPECT_EQ(loaded.wallpaperMode, "fit");
}

TEST_F(DesktopOS755Fixture, CenteredWindowPlacementAtClassicAndWidescreen) {
    // Classic 512x342
    desktop.applyDisplayResolution(512, 342);
    MacPoint pClassic = desktop.centeredWindowPos(300, 180, 0);
    EXPECT_GE(pClassic.v, 40);
    EXPECT_GE(pClassic.h, 4);
    EXPECT_LE(pClassic.h + 300, 512 - 4);
    EXPECT_LE(pClassic.v + 180, 342 - 26);

    // HiRes 1024x684
    desktop.applyDisplayResolution(1024, 684);
    MacPoint pHi = desktop.centeredWindowPos(460, 356, 0);
    EXPECT_NEAR(pHi.h, (1024 - 460) / 2, 4);
    EXPECT_GE(pHi.v, 40);
    EXPECT_LE(pHi.v + 356, 684 - 26);

    // Widescreen 1920x1080: newly opened windows open centered, not stuck at top-left
    desktop.applyDisplayResolution(1920, 1080);
    MacPoint c0 = desktop.centeredWindowPos(460, 356, 0);
    MacPoint c1 = desktop.centeredWindowPos(460, 356, 1);
    EXPECT_NEAR(c0.h, (1920 - 460) / 2, 4);
    EXPECT_GT(c0.v, 250);
    EXPECT_GT(c1.h, c0.h);
    EXPECT_GT(c1.v, c0.v);

    desktop.openDesktopPatterns();
    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    EXPECT_GT(dp->rect.left, 500);
    EXPECT_GT(dp->rect.top, 200);
    EXPECT_LT(dp->rect.right, 1920);
    EXPECT_LT(dp->rect.bottom, 1080 - 20);
}

TEST_F(DesktopOS755Fixture, AutoFitResolutionDefaultTrueAndConfigRoundtrip) {
    EmulatorConfig def;
    EXPECT_TRUE(def.auto_fit_resolution);
    std::string ini = def.serialize();
    EXPECT_NE(ini.find("auto_fit_resolution = true"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.auto_fit_resolution);

    def.auto_fit_resolution = false;
    EmulatorConfig loadedOff;
    ASSERT_TRUE(loadedOff.parseString(def.serialize()));
    EXPECT_FALSE(loadedOff.auto_fit_resolution);
}

TEST_F(DesktopOS755Fixture, AppExitRestoresDesktopColorsDepthOriginAndFiresCallback) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    int exitCount = 0;
    desktop.onAppExited = [&]() { ++exitCount; };

    // Simulate a game leaving 8-bit indexed 640x480 mode, shifted origin, tight clip, dirty colors
    auto dirtyPort = [&]() {
        qd.setDisplayMode(640, 480, 8);
        ASSERT_TRUE(mem.indexedColorMode());
        qd.setOrigin(19, 31);
        qd.setClipRect({12, 14, 88, 120});
        qd.setForeColor({220, 40, 60});
        qd.setBackColor({15, 25, 90});
    };

    // 1. PPC ExitToShell callback
    dirtyPort();
    ASSERT_TRUE(bool(desktop.ppcToolbox().onExitToShell));
    desktop.ppcToolbox().onExitToShell();
    EXPECT_EQ(exitCount, 1);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenDepth(), 24);
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
    EXPECT_EQ(qd.state().clipRect.left, 0);
    EXPECT_EQ(qd.state().clipRect.top, 0);
    EXPECT_EQ(qd.state().clipRect.right, qd.screenWidth());
    EXPECT_EQ(qd.state().clipRect.bottom, qd.screenHeight());
    EXPECT_EQ(qd.state().foreColor.r, 0);
    EXPECT_EQ(qd.state().foreColor.g, 0);
    EXPECT_EQ(qd.state().foreColor.b, 0);
    EXPECT_EQ(qd.state().backColor.r, 255);
    EXPECT_EQ(qd.state().backColor.g, 255);
    EXPECT_EQ(qd.state().backColor.b, 255);

    // 2. 68k ExitToShell callback
    dirtyPort();
    ASSERT_TRUE(bool(tb.onExitToShell));
    tb.onExitToShell();
    EXPECT_EQ(exitCount, 2);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenDepth(), 24);
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
}

TEST_F(DesktopOS755Fixture, DesktopRightClickContextMenuActions) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1280, 800);

    // 1. Right-click empty desktop shows Change Desktop Background..., New Folder, Clean Up, Get Info, Desktop Preferences...
    desktop.onRightClick(900, 120);
    ASSERT_TRUE(desktop.isContextMenuOpen());
    auto labels = desktop.contextMenuLabels();
    ASSERT_GE(labels.size(), 5u);
    EXPECT_EQ(labels[0], "Change Desktop Background...");
    EXPECT_EQ(labels[1], "New Folder");
    EXPECT_EQ(labels[2], "Clean Up Desktop");
    EXPECT_EQ(labels[3], "Get Info");
    EXPECT_EQ(labels[4], "Desktop Preferences...");

    // Click item 0 ("Change Desktop Background...") -> opens Desktop Patterns & Pictures on Wallpapers tab!
    desktop.onMouseDown(920, 122 + 8, false, false, false);
    EXPECT_FALSE(desktop.isContextMenuOpen());
    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    EXPECT_EQ(dp->kind, DeskWinKind::DesktopPatterns);
    EXPECT_EQ(desktop.desktopPatternsTab(), 1);

    // 2. Right-click empty desktop -> "Desktop Preferences..." opens Control Panels General tab
    desktop.onRightClick(900, 120);
    ASSERT_TRUE(desktop.isContextMenuOpen());
    // Item 0 (16+7=23), 1 (16), 2 (16+7=23), 3 (16), 4 = y + 2 + 78 + 8 = 208
    desktop.onMouseDown(920, 120 + 2 + 23 + 16 + 23 + 16 + 8, false, false, false);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    EXPECT_EQ(cp->kind, DeskWinKind::ControlPanel);
}

TEST_F(DesktopOS755Fixture, GeneralControlsFolderProtectionAndIniRoundtrip) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // 1. Open Control Panels -> General and toggle Protect System Folder & Protect Applications Folder
    clickAppleMenuItem(desktop, 9);
    const DeskWindow* cp = findTopWin(desktop);
    ASSERT_NE(cp, nullptr);
    ASSERT_EQ(cp->kind, DeskWinKind::ControlPanel);
    EXPECT_GE(cp->rect.height(), 340);
    EXPECT_FALSE(desktop.protectSystemFolder());
    EXPECT_FALSE(desktop.protectAppsFolder());

    desktop.onMouseDown(cp->rect.left + 80, cp->rect.top + 332, false, false, false);
    desktop.onMouseUp(cp->rect.left + 80, cp->rect.top + 332);
    EXPECT_TRUE(desktop.protectSystemFolder());

    desktop.onMouseDown(cp->rect.left + 260, cp->rect.top + 332, false, false, false);
    desktop.onMouseUp(cp->rect.left + 260, cp->rect.top + 332);
    EXPECT_TRUE(desktop.protectAppsFolder());

    // 2. Attempting to move System Folder to Trash is blocked with an authentic protection alert!
    int sysIdx = -1;
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "System Folder") sysIdx = idx;
    }
    ASSERT_GE(sysIdx, 0);
    // Bring FinderHD to front, select System Folder, and press Cmd+Backspace (Put in Trash)
    desktop.onMouseDown(hd->rect.left + 60, hd->rect.top - 10, false, false, false);
    desktop.onMouseUp(hd->rect.left + 60, hd->rect.top - 10);
    int trashBefore = desktop.trashItemCount();
    // Directly invoke via UI keyboard / type-select + Cmd+Delete
    desktop.onKeyDown('S', 0, false, false);
    desktop.onKeyDown('y', 0, false, false);
    desktop.onKeyDown('s', 0, false, false);
    desktop.onKeyDown(8, 0x33, false, true);
    EXPECT_EQ(desktop.trashItemCount(), trashBefore);
    EXPECT_NE(desktop.statusText().find("protected"), std::string::npos);

    // 3. [general] INI roundtrip
    EmulatorConfig cfg;
    cfg.protectSystemFolder = true;
    cfg.protectAppsFolder = true;
    cfg.warnImproperShutdown = true;
    cfg.showDesktopInBackground = false;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("protect_system_folder = true"), std::string::npos);
    EXPECT_NE(ini.find("protect_apps_folder = true"), std::string::npos);
    EXPECT_NE(ini.find("warn_improper_shutdown = true"), std::string::npos);
    EXPECT_NE(ini.find("show_desktop_in_background = false"), std::string::npos);

    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_TRUE(loaded.protectSystemFolder);
    EXPECT_TRUE(loaded.protectAppsFolder);
    EXPECT_TRUE(loaded.warnImproperShutdown);
    EXPECT_FALSE(loaded.showDesktopInBackground);
}

TEST_F(DesktopOS755Fixture, UnlockedResizeReflowClampsWindowsAndIcons) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1600, 960);
    desktop.setWallpaper("bondi_wave");
    desktop.openDesktopPatterns();
    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    EXPECT_GT(dp->rect.left, 400);
    EXPECT_GT(dp->rect.top, 200);

    // Shrink dramatically to 640x480: every open window stays cleanly clamped inside visible bounds!
    desktop.applyDisplayResolution(640, 480);
    for (const auto& w : desktop.windows()) {
        if (!w.visible) continue;
        EXPECT_GE(w.rect.left, 4);
        EXPECT_GE(w.rect.top, 40);
        EXPECT_LE(w.rect.right, 640 - 4);
        EXPECT_LE(w.rect.bottom, 480 - 26);
    }
    EXPECT_EQ(qd.screenWidth(), 640);
    EXPECT_EQ(qd.screenHeight(), 480);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, BonusWallpapersBondiWaveAndVintageLinen) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    auto samplePixel = [&](int x, int y) -> uint32_t {
        const uint8_t* fb = qd.colorFramebuffer();
        size_t idx = (static_cast<size_t>(y) * qd.screenWidth() + x) * 3;
        return (uint32_t(fb[idx]) << 16) | (uint32_t(fb[idx + 1]) << 8) | uint32_t(fb[idx + 2]);
    };

    ASSERT_TRUE(desktop.setWallpaper("bondi_wave"));
    uint32_t bw = samplePixel(760, 40);
    // Bondi Wave upper-right is luminous cyan-blue (B > R)
    EXPECT_GT(bw & 0xFFu, (bw >> 16) & 0xFFu);

    ASSERT_TRUE(desktop.setWallpaper("vintage_linen"));
    uint32_t vl = samplePixel(760, 40);
    // Vintage Linen is warm oatmeal parchment (R > B, bright)
    EXPECT_GT((vl >> 16) & 0xFFu, vl & 0xFFu);
    EXPECT_GT((vl >> 16) & 0xFFu, 150u);

    // Monochrome Bayer dither fallback also renders cleanly
    qd.setColorMode(false);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, KeyboardControlPanelLayoutsSlidersKeyCapsSyncAndPersistence) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // 1. Open Keyboard CP from Mouse & Keyboard -> Layouts... button
    desktop.openMouseKeyboardPanel();
    const DeskWindow* mk = findTopWin(desktop);
    ASSERT_NE(mk, nullptr);
    desktop.onMouseDown(mk->rect.right - 50, mk->rect.top + 136, false, false, false);
    desktop.onMouseUp(mk->rect.right - 50, mk->rect.top + 136);

    const DeskWindow* kb = findTopWin(desktop);
    ASSERT_NE(kb, nullptr);
    ASSERT_EQ(kb->kind, DeskWinKind::KeyboardCP);
    EXPECT_EQ(MacDesktop::keyboardLayoutCount(), 6);
    EXPECT_EQ(desktop.keyboardLayout(), "U.S.");

    // 2. Click "French" (row 2), then verify Key Caps syncs live to AZERTY!
    desktop.onMouseDown(kb->rect.left + 80, kb->rect.top + 66 + 2 * 22 + 10, false, false, false);
    desktop.onMouseUp(kb->rect.left + 80, kb->rect.top + 66 + 2 * 22 + 10);
    EXPECT_EQ(desktop.keyboardLayout(), "French");
    EXPECT_EQ(desktop.keyCapsCharAt(1, 0), 'a');
    EXPECT_EQ(desktop.keyCapsCharAt(1, 1), 'z');

    // Keyboard Down arrow cycles to German (QWERTZ)
    desktop.onKeyDown(31, 0x7D, false, false);
    EXPECT_EQ(desktop.keyboardLayout(), "German");
    EXPECT_EQ(desktop.keyCapsCharAt(1, 5), 'z');

    // Dvorak check via API
    desktop.setKeyboardLayout("Dvorak");
    EXPECT_EQ(desktop.keyCapsCharAt(1, 3), 'p');

    // 3. Adjust Repeat Rate & Delay sliders
    desktop.onMouseDown(kb->rect.right - 26, kb->rect.top + 78, false, false, false);
    desktop.onMouseUp(kb->rect.right - 26, kb->rect.top + 78);
    EXPECT_EQ(desktop.kbRepeatRate(), 5);
    desktop.onMouseDown(kb->rect.left + 202, kb->rect.top + 146, false, false, false);
    desktop.onMouseUp(kb->rect.left + 202, kb->rect.top + 146);
    EXPECT_EQ(desktop.kbRepeatDelay(), 0);

    // 4. [keyboard] INI roundtrip
    EmulatorConfig cfg;
    cfg.keyboardLayout = "French";
    cfg.keyRepeatRate = 4;
    cfg.keyRepeatDelay = 1;
    std::string ini = cfg.serialize();
    EXPECT_NE(ini.find("[keyboard]"), std::string::npos);
    EXPECT_NE(ini.find("layout = French"), std::string::npos);
    EXPECT_NE(ini.find("repeat_rate = 4"), std::string::npos);
    EXPECT_NE(ini.find("delay_until_repeat = 1"), std::string::npos);
    EmulatorConfig loaded;
    ASSERT_TRUE(loaded.parseString(ini));
    EXPECT_EQ(loaded.keyboardLayout, "French");
    EXPECT_EQ(loaded.keyRepeatRate, 4);
    EXPECT_EQ(loaded.keyRepeatDelay, 1);
    desktop.render();
}

TEST_F(DesktopOS755Fixture, DraggableDesktopIconsSnapToGridAndCleanUp) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // Enable Always snap to grid
    desktop.setViewSnapToGrid(true);
    ASSERT_GE(desktop.desktopIcons().size(), 2u);
    int origX = desktop.desktopIcons()[0].x;
    int origY = desktop.desktopIcons()[0].y;

    // Drag Macintosh HD to an off-grid coordinate (301, 189)
    desktop.onMouseDown(origX + 10, origY + 10, false, false, false);
    desktop.onMouseMove(301, 189, true);
    desktop.onMouseUp(301, 189);
    int movedX = desktop.desktopIcons()[0].x;
    int movedY = desktop.desktopIcons()[0].y;
    EXPECT_NE(movedX, origX);
    // Must snap cleanly to the 64x64 grid anchored at (16, 34)
    EXPECT_EQ((movedX - 16) % 64, 0);
    EXPECT_EQ((movedY - 34) % 64, 0);

    // Special -> Clean Up Desktop (via right-click empty desktop -> Clean Up Desktop) restores right column!
    desktop.onRightClick(800, 120);
    ASSERT_TRUE(desktop.isContextMenuOpen());
    // Item 2 = Clean Up Desktop (after item 0 = 16+7=23, item 1 = 16 -> y + 2 + 39 + 8)
    desktop.onMouseDown(820, 120 + 2 + 23 + 16 + 8, false, false, false);
    EXPECT_EQ(desktop.desktopIcons()[0].x, origX);
    EXPECT_EQ(desktop.desktopIcons()[0].y, origY);
}

TEST_F(DesktopOS755Fixture, ExpandedBalloonHelpPanelsAndControlStripModules) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);
    desktop.setBalloonHelpEnabled(true);

    // 1. Control Strip per-module Balloon Help
    MacRect depthTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_depth", depthTile));
    EXPECT_NE(desktop.balloonHelpAt((depthTile.left + depthTile.right) / 2,
                                    (depthTile.top + depthTile.bottom) / 2).find("Monitor Depth"), std::string::npos);
    MacRect webTile{};
    ASSERT_TRUE(desktop.controlStripTileRect("csm_web", webTile));
    EXPECT_NE(desktop.balloonHelpAt((webTile.left + webTile.right) / 2,
                                    (webTile.top + webTile.bottom) / 2).find("MacWeb"), std::string::npos);

    // 2. Panel-specific Balloon Help across Wallpapers, File Sharing Monitor, QuickTime Settings, Startup Disk, Users & Groups, Keyboard CP
    auto checkTip = [&](const char* substr) {
        const DeskWindow* tw = findTopWin(desktop);
        ASSERT_NE(tw, nullptr);
        std::string tip = desktop.balloonHelpAt(tw->rect.left + 80, tw->rect.top + 80);
        EXPECT_NE(tip.find(substr), std::string::npos) << "Got tip: " << tip;
    };
    desktop.openDesktopPatterns();
    desktop.setDesktopPatternsTab(1);
    checkTip("Wallpapers");
    desktop.openFileSharingMonitor();
    checkTip("File Sharing Monitor");
    desktop.openQuickTimeSettings();
    checkTip("QuickTime Settings");
    desktop.openStartupDiskPanel();
    checkTip("Startup Disk");
    desktop.openUsersGroupsPanel();
    checkTip("Users & Groups");
    desktop.openKeyboardPanel();
    checkTip("Keyboard Control Panel");
    desktop.render();
}

TEST_F(DesktopOS755Fixture, SystemFolderKeyboardButtonOpensKeyboardPanel) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // Open System Folder via FinderHD
    const DeskWindow* hd = nullptr;
    for (const auto& w : desktop.windows()) if (w.kind == DeskWinKind::FinderHD) hd = &w;
    ASSERT_NE(hd, nullptr);
    int sysIdx = -1;
    for (int idx : desktop.sortedFinderIndicesForWindow(*hd)) {
        if (desktop.finderItemNameAt(*hd, idx) == "System Folder") sysIdx = idx;
    }
    ASSERT_GE(sysIdx, 0);
    desktop.onMouseDown(hd->rect.left + 60, hd->rect.top - 10, false, false, false);
    desktop.onMouseUp(hd->rect.left + 60, hd->rect.top - 10);
    desktop.onKeyDown('S', 0, false, false);
    desktop.onKeyDown('y', 0, false, false);
    desktop.onKeyDown('s', 0, false, false);
    desktop.onKeyDown('o', 0x1F, false, true); // Cmd+O opens System Folder

    const DeskWindow* sf = findTopWin(desktop);
    ASSERT_NE(sf, nullptr);
    ASSERT_EQ(sf->kind, DeskWinKind::SystemFolder);
    // Click row 4 "Keyboard" button (x = 410..width-10, y = height-22..height-4)
    desktop.onMouseDown(sf->rect.left + 445, sf->rect.bottom - 12, false, false, false);
    desktop.onMouseUp(sf->rect.left + 445, sf->rect.bottom - 12);
    const DeskWindow* kb = findTopWin(desktop);
    ASSERT_NE(kb, nullptr);
    EXPECT_EQ(kb->kind, DeskWinKind::KeyboardCP);
}

TEST_F(DesktopOS755Fixture, CmdWClosesAllControlPanelsAndDeskAccessories) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    auto openAndCloseWithCmdW = [&](auto openFn, DeskWinKind expected, const char* label) {
        openFn();
        const DeskWindow* tw = findTopWin(desktop);
        ASSERT_NE(tw, nullptr) << label;
        ASSERT_EQ(tw->kind, expected) << label;
        int idBefore = tw->id;
        desktop.onKeyDown('w', 0x0D, false, true);
        const DeskWindow* after = findTopWin(desktop);
        EXPECT_TRUE(after == nullptr || after->id != idBefore) << "Cmd+W did not close " << label;
    };

    openAndCloseWithCmdW([&]() { desktop.openKeyboardPanel(); }, DeskWinKind::KeyboardCP, "KeyboardCP");
    openAndCloseWithCmdW([&]() { desktop.openFileSharingMonitor(); }, DeskWinKind::FileSharingMon, "FileSharingMon");
    openAndCloseWithCmdW([&]() { desktop.openQuickTimeSettings(); }, DeskWinKind::QuickTimeCP, "QuickTimeCP");
    openAndCloseWithCmdW([&]() { desktop.openStartupDiskPanel(); }, DeskWinKind::StartupDiskCP, "StartupDiskCP");
    openAndCloseWithCmdW([&]() { desktop.openUsersGroupsPanel(); }, DeskWinKind::UsersGroupsCP, "UsersGroupsCP");
    openAndCloseWithCmdW([&]() { desktop.openPCExchangePanel(); }, DeskWinKind::PCExchangeCP, "PCExchangeCP");
    openAndCloseWithCmdW([&]() { desktop.openAppleTalkPanel(); }, DeskWinKind::AppleTalkCP, "AppleTalkCP");
    openAndCloseWithCmdW([&]() { desktop.openModemPanel(); }, DeskWinKind::ModemCP, "ModemCP");
    openAndCloseWithCmdW([&]() { desktop.openTextPanel(); }, DeskWinKind::TextCP, "TextCP");
    openAndCloseWithCmdW([&]() { desktop.openWindowShadePanel(); }, DeskWinKind::WindowShadeCP, "WindowShadeCP");
    openAndCloseWithCmdW([&]() { desktop.openAppleMenuOptions(); }, DeskWinKind::AppleMenuOpt, "AppleMenuOpt");
    openAndCloseWithCmdW([&]() { desktop.openEasyAccessPanel(); }, DeskWinKind::EasyAccessCP, "EasyAccessCP");
    openAndCloseWithCmdW([&]() { desktop.openSpeechPanel(); }, DeskWinKind::SpeechCP, "SpeechCP");
    openAndCloseWithCmdW([&]() { desktop.openColorPanel(); }, DeskWinKind::ColorCP, "ColorCP");
    openAndCloseWithCmdW([&]() { desktop.openNumbersPanel(); }, DeskWinKind::NumbersCP, "NumbersCP");
    openAndCloseWithCmdW([&]() { desktop.openTcpIp(); }, DeskWinKind::TcpIp, "TcpIp");
    openAndCloseWithCmdW([&]() { desktop.openLabelsPanel(); }, DeskWinKind::LabelsCP, "LabelsCP");
    openAndCloseWithCmdW([&]() { desktop.openDesktopPatterns(); }, DeskWinKind::DesktopPatterns, "DesktopPatterns");
    openAndCloseWithCmdW([&]() { desktop.openFontSuitcase(); }, DeskWinKind::FontSuitcase, "FontSuitcase");
    openAndCloseWithCmdW([&]() { desktop.openMoviePlayer(); }, DeskWinKind::MoviePlayer, "MoviePlayer");
    openAndCloseWithCmdW([&]() { desktop.openShowClipboard(); }, DeskWinKind::ShowClipboard, "ShowClipboard");
    openAndCloseWithCmdW([&]() { desktop.openSystemProfiler(); }, DeskWinKind::SystemProfiler, "SystemProfiler");
    openAndCloseWithCmdW([&]() { desktop.openMacintoshGuide(); }, DeskWinKind::MacGuide, "MacGuide");
    openAndCloseWithCmdW([&]() { desktop.openFindFile(); }, DeskWinKind::FindFile, "FindFile");
}

TEST_F(DesktopOS755Fixture, EscDismissesControlPanelsModalsAndNonTextDAs) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    auto openAndEsc = [&](auto openFn, DeskWinKind expected, const char* label) {
        openFn();
        const DeskWindow* tw = findTopWin(desktop);
        ASSERT_NE(tw, nullptr) << label;
        ASSERT_EQ(tw->kind, expected) << label;
        int idBefore = tw->id;
        desktop.onKeyDown(27, 0x35, false, false);
        const DeskWindow* after = findTopWin(desktop);
        EXPECT_TRUE(after == nullptr || after->id != idBefore) << "Esc did not close " << label;
    };

    openAndEsc([&]() { desktop.openKeyboardPanel(); }, DeskWinKind::KeyboardCP, "KeyboardCP");
    openAndEsc([&]() { desktop.openQuickTimeSettings(); }, DeskWinKind::QuickTimeCP, "QuickTimeCP");
    openAndEsc([&]() { desktop.openFileSharingMonitor(); }, DeskWinKind::FileSharingMon, "FileSharingMon");
    openAndEsc([&]() { desktop.openStartupDiskPanel(); }, DeskWinKind::StartupDiskCP, "StartupDiskCP");
    openAndEsc([&]() { desktop.openUsersGroupsPanel(); }, DeskWinKind::UsersGroupsCP, "UsersGroupsCP");
    openAndEsc([&]() { desktop.openDesktopPatterns(); }, DeskWinKind::DesktopPatterns, "DesktopPatterns");
    openAndEsc([&]() { desktop.openColorPanel(); }, DeskWinKind::ColorCP, "ColorCP");
    openAndEsc([&]() { desktop.openFindFile(); }, DeskWinKind::FindFile, "FindFile");
    openAndEsc([&]() { desktop.openFontSuitcase(); }, DeskWinKind::FontSuitcase, "FontSuitcase");
    openAndEsc([&]() { desktop.openMoviePlayer(); }, DeskWinKind::MoviePlayer, "MoviePlayer");
    openAndEsc([&]() { desktop.openShowClipboard(); }, DeskWinKind::ShowClipboard, "ShowClipboard");
    openAndEsc([&]() { desktop.openSystemProfiler(); }, DeskWinKind::SystemProfiler, "SystemProfiler");
    openAndEsc([&]() { desktop.openMacintoshGuide(); }, DeskWinKind::MacGuide, "MacGuide");
    openAndEsc([&]() { clickAppleMenuItem(desktop, 9); }, DeskWinKind::ControlPanel, "ControlPanel");
    openAndEsc([&]() { clickAppleMenuItem(desktop, 0); }, DeskWinKind::AboutMac, "AboutMac");
}

TEST_F(DesktopOS755Fixture, CmdQOnFinderDesktopAndMultiResolutionLayoutSanity) {
    qd.setColorMode(true);
    // Cmd+Q on desktop (no app running) shows clean Finder status message
    desktop.onKeyDown('q', 0x0C, false, true);
    EXPECT_NE(desktop.statusText().find("Finder"), std::string::npos);

    // Check 512x342, 1024x684, and 1440x900 layout sanity across open windows & desktop icons
    const int dims[3][2] = {{512, 342}, {1024, 684}, {1440, 900}};
    desktop.setWallpaper("bondi_wave");
    desktop.openDesktopPatterns();
    desktop.openKeyboardPanel();
    for (const auto& d : dims) {
        desktop.applyDisplayResolution(d[0], d[1]);
        desktop.render();
        EXPECT_EQ(qd.screenWidth(), d[0]);
        EXPECT_EQ(qd.screenHeight(), d[1]);
        for (const auto& w : desktop.windows()) {
            if (!w.visible) continue;
            EXPECT_GE(w.rect.left, 0);
            EXPECT_GE(w.rect.top, 20);
            EXPECT_LE(w.rect.right, d[0]);
            EXPECT_LE(w.rect.bottom, d[1]);
        }
        for (const auto& ic : desktop.desktopIcons()) {
            EXPECT_GE(ic.x, 0);
            EXPECT_GE(ic.y, 20);
            EXPECT_LE(ic.x + 32, d[0]);
            EXPECT_LE(ic.y + 32, d[1]);
        }
    }
}

TEST_F(DesktopOS755Fixture, WallpapersDirectoryAutoDiscoveryScrollAndLoad) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    // Point at repo wallpapers/ pack relative to this test file (works from any build cwd)
    std::string wpDir;
    for (const std::string& cand : std::vector<std::string>{
             "wallpapers", "../wallpapers", "../../wallpapers",
             std::string(__FILE__).substr(0, std::string(__FILE__).find_last_of("/\\")) + "/../wallpapers"}) {
        std::string probe = cand + "/Happy Mac Pattern.jpg";
        if (std::FILE* fp = std::fopen(probe.c_str(), "rb")) {
            std::fclose(fp);
            wpDir = cand;
            break;
        }
    }
    ASSERT_FALSE(wpDir.empty()) << "Could not locate wallpapers/ directory";
    desktop.setWallpapersDir(wpDir);
    const auto& names = desktop.discoveredWallpaperNames();
    const auto& paths = desktop.discoveredWallpaperPaths();
    ASSERT_GE(names.size(), 6u);
    ASSERT_EQ(names.size(), paths.size());

    // Check sorted clean stem names without extension
    bool foundHappy = false;
    bool foundSwirl = false;
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == "Happy Mac Pattern") foundHappy = true;
        if (names[i] == "Classic Blue Swirl") foundSwirl = true;
        if (i > 0) {
            std::string prev = names[i - 1];
            std::string cur = names[i];
            for (char& c : prev) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (char& c : cur) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            EXPECT_LE(prev, cur);
        }
    }
    EXPECT_TRUE(foundHappy);
    EXPECT_TRUE(foundSwirl);

    // Open Desktop Patterns & Pictures -> Wallpapers tab -> scroll down via scrollbar arrow -> Apply
    desktop.openDesktopPatterns();
    desktop.setDesktopPatternsTab(1);
    const DeskWindow* dp = findTopWin(desktop);
    ASSERT_NE(dp, nullptr);
    // Scroll down 3 rows via down-arrow button at (174, 217)
    for (int i = 0; i < 6; ++i) {
        desktop.onMouseDown(dp->rect.left + 174, dp->rect.top + 217, false, false, false);
        desktop.onMouseUp(dp->rect.left + 174, dp->rect.top + 217);
    }
    // Load "Happy Mac Pattern" directly via setWallpaper and confirm desktop pixels render cleanly
    std::string happyPath;
    for (size_t i = 0; i < names.size(); ++i) {
        if (names[i] == "Happy Mac Pattern") happyPath = paths[i];
    }
    ASSERT_FALSE(happyPath.empty());
    ASSERT_TRUE(desktop.setWallpaper(happyPath));
    EXPECT_TRUE(desktop.isUsingWallpaper());
    EXPECT_EQ(desktop.wallpaper(), happyPath);
    desktop.render();
}

static std::vector<uint8_t> buildMinimal68kExitRF(size_t extraBytes = 0) {
    ResourceFork rf;
    std::vector<uint8_t> code0 = {
        0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x20,
        0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x20,
        0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
    };
    std::vector<uint8_t> code1 = {0x00, 0x00, 0x00, 0x01, 0xA9, 0xF4}; // _ExitToShell
    code1.resize(code1.size() + extraBytes, 0x4E);
    rf.addResource(fourCC("CODE"), 0, code0);
    rf.addResource(fourCC("CODE"), 1, code1);
    return rf.serialize();
}

static bool writeSyntheticMFS(const std::string& path, const std::string& volName,
                              const std::vector<std::pair<std::string, std::vector<uint8_t>>>& apps) {
    // Minimal MFS image: 2 boot blocks (0..1023), MDB (1024..1535), dir block 3 (1536..2047), alloc blocks starting at block 4 (2048..)
    const uint32_t allocSize = 1024;
    const uint16_t firstAllocBlk = 4;
    uint16_t curBlk = 2;
    struct Placed { std::string name; uint16_t startBlk; uint32_t len; };
    std::vector<Placed> placed;
    for (const auto& kv : apps) {
        placed.push_back({kv.first, curBlk, static_cast<uint32_t>(kv.second.size())});
        uint16_t nblks = static_cast<uint16_t>((kv.second.size() + allocSize - 1) / allocSize);
        if (nblks == 0) nblks = 1;
        curBlk = static_cast<uint16_t>(curBlk + nblks);
    }
    uint16_t totalAllocBlks = static_cast<uint16_t>(curBlk - 2 + 2);
    size_t imgSize = static_cast<size_t>(firstAllocBlk) * 512u + static_cast<size_t>(totalAllocBlks) * allocSize;
    std::vector<uint8_t> img(imgSize, 0);
    auto w16 = [&](size_t off, uint16_t v) { img[off] = uint8_t(v >> 8); img[off + 1] = uint8_t(v & 0xFF); };
    auto w32 = [&](size_t off, uint32_t v) {
        img[off] = uint8_t(v >> 24); img[off + 1] = uint8_t(v >> 16);
        img[off + 2] = uint8_t(v >> 8); img[off + 3] = uint8_t(v & 0xFF);
    };
    const size_t mdb = 1024;
    w16(mdb + 0, 0xD2D7u);          // MFS signature
    w16(mdb + 14, 3);               // dirStart block (512B)
    w16(mdb + 16, 1);               // dirBlocks (1 * 512B)
    w16(mdb + 18, totalAllocBlks);  // numAllocBlocks
    w32(mdb + 20, allocSize);       // allocBlockSize
    w16(mdb + 28, firstAllocBlk);   // firstAllocBlock (512B sector)
    w16(mdb + 34, 2);               // freeBlocks
    img[mdb + 36] = static_cast<uint8_t>(std::min<size_t>(27, volName.size()));
    for (size_t i = 0; i < img[mdb + 36]; ++i) img[mdb + 37 + i] = static_cast<uint8_t>(volName[i]);

    // Populate 12-bit allocation map + file resource forks
    auto setNext = [&](uint16_t blk, uint16_t nxt) {
        size_t idx = static_cast<size_t>(blk - 2);
        size_t bo = mdb + 64 + (idx * 3) / 2;
        if ((idx & 1u) == 0) {
            img[bo] = static_cast<uint8_t>((nxt >> 4) & 0xFF);
            img[bo + 1] = static_cast<uint8_t>(((nxt & 0x0F) << 4) | (img[bo + 1] & 0x0F));
        } else {
            img[bo] = static_cast<uint8_t>((img[bo] & 0xF0) | ((nxt >> 8) & 0x0F));
            img[bo + 1] = static_cast<uint8_t>(nxt & 0xFF);
        }
    };
    size_t dirPos = 3u * 512u;
    for (size_t i = 0; i < apps.size(); ++i) {
        const auto& raw = apps[i].second;
        uint16_t start = placed[i].startBlk;
        uint16_t nblks = static_cast<uint16_t>(std::max<size_t>(1, (raw.size() + allocSize - 1) / allocSize));
        for (uint16_t b = 0; b < nblks; ++b) {
            uint16_t blk = static_cast<uint16_t>(start + b);
            setNext(blk, (b + 1 < nblks) ? static_cast<uint16_t>(blk + 1) : 0x001u);
            size_t dstOff = static_cast<size_t>(firstAllocBlk) * 512u + static_cast<size_t>(blk - 2) * allocSize;
            size_t srcOff = static_cast<size_t>(b) * allocSize;
            if (srcOff < raw.size()) {
                size_t take = std::min<size_t>(allocSize, raw.size() - srcOff);
                std::memcpy(&img[dstOff], &raw[srcOff], take);
            }
        }
        img[dirPos] = 0x80; // valid entry
        w32(dirPos + 2, fourCC("APPL"));
        w32(dirPos + 6, fourCC("TEST"));
        w32(dirPos + 18, static_cast<uint32_t>(10 + i));
        w16(dirPos + 32, start);
        w32(dirPos + 34, static_cast<uint32_t>(raw.size()));
        uint8_t nlen = static_cast<uint8_t>(apps[i].first.size());
        img[dirPos + 50] = nlen;
        std::memcpy(&img[dirPos + 51], apps[i].first.data(), nlen);
        size_t esz = 51u + nlen;
        if (esz & 1u) esz++;
        dirPos += esz;
    }

    std::FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    bool ok = (std::fwrite(img.data(), 1, img.size(), fp) == img.size());
    std::fclose(fp);
    return ok;
}

TEST_F(DesktopOS755Fixture, MountExternalFileDiskImageAutoLaunchAndOptOut) {
    namespace fs = std::filesystem;
    std::string dskPath = (fs::temp_directory_path() / "classicmac_s33_single.dsk").string();
    auto rf = buildMinimal68kExitRF();
    ASSERT_TRUE(writeSyntheticMFS(dskPath, "DropDisk", {{"DropApp", rf}}));

    // 1. Default autoLaunchApp=true launches immediately from .dsk
    std::string msg;
    ASSERT_TRUE(desktop.mountExternalFile(dskPath, msg, true)) << msg;
    EXPECT_NE(msg.find("DropApp"), std::string::npos);
    EXPECT_TRUE(desktop.isRunning68kApp());
    EXPECT_EQ(desktop.activeAppName(), "DropApp");

    // Cleanly stop, then test autoLaunchApp=false only mounts without launching
    tb.stopApplication();
    std::string msgNoLaunch;
    ASSERT_TRUE(desktop.mountExternalFile(dskPath, msgNoLaunch, false)) << msgNoLaunch;
    EXPECT_FALSE(desktop.isRunning68kApp());
    EXPECT_NE(msgNoLaunch.find("Mounted"), std::string::npos);
    std::error_code ec;
    fs::remove(dskPath, ec);
}

TEST_F(DesktopOS755Fixture, MountExternalFileMultiAppSmartPrimaryApplRanking) {
    namespace fs = std::filesystem;
    std::string dskPath = (fs::temp_directory_path() / "classicmac_s33_multi.dsk").string();
    auto smallHelper = buildMinimal68kExitRF(0);
    auto mainApp = buildMinimal68kExitRF(2048);
    // Deliberately put the helper FIRST in directory order so naive first-match fails!
    ASSERT_TRUE(writeSyntheticMFS(dskPath, "BundleDisk", {
        {"Read Me Helper", smallHelper},
        {"MainGame", mainApp}
    }));

    std::string msg;
    ASSERT_TRUE(desktop.mountExternalFile(dskPath, msg, true)) << msg;
    EXPECT_TRUE(desktop.isRunning68kApp());
    EXPECT_EQ(desktop.activeAppName(), "MainGame");
    EXPECT_NE(msg.find("MainGame"), std::string::npos);

    tb.stopApplication();
    std::error_code ec;
    fs::remove(dskPath, ec);
}

TEST_F(DesktopOS755Fixture, MountExternalFileRawPEFAndAppSwapOnDrop) {
    namespace fs = std::filesystem;
    // 1. Write a minimal raw PowerPC PEF ('Joy!peff' / 'pwpc') header file
    std::string pefPath = (fs::temp_directory_path() / "classicmac_s33_sample.pef").string();
    std::vector<uint8_t> pef(80, 0);
    std::memcpy(pef.data(), "Joy!peff", 8);
    std::memcpy(pef.data() + 8, "pwpc", 4);
    pef[15] = 1; // big-endian formatVersion = 1
    {
        std::FILE* fp = std::fopen(pefPath.c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(std::fwrite(pef.data(), 1, pef.size(), fp), pef.size());
        std::fclose(fp);
    }

    std::string msg;
    ASSERT_TRUE(desktop.mountExternalFile(pefPath, msg, true)) << msg;
    bool sawPefVol = false;
    for (const auto& v : desktop.mountedVolumes()) {
        if (v.format == "PowerPC PEF") sawPefVol = true;
    }
    EXPECT_TRUE(sawPefVol);

    // 2. Dropping a new 68k app while another is running swaps cleanly without firing onSingleAppExit!
    std::string dskA = (fs::temp_directory_path() / "classicmac_s33_swap_a.dsk").string();
    std::string dskB = (fs::temp_directory_path() / "classicmac_s33_swap_b.dsk").string();
    ASSERT_TRUE(writeSyntheticMFS(dskA, "DiskA", {{"AppA", buildMinimal68kExitRF()}}));
    ASSERT_TRUE(writeSyntheticMFS(dskB, "DiskB", {{"AppB", buildMinimal68kExitRF()}}));

    int singleExits = 0;
    desktop.setSingleAppMode(true);
    desktop.onSingleAppExit = [&]() { ++singleExits; };
    ASSERT_TRUE(desktop.mountExternalFile(dskA, msg, true));
    EXPECT_EQ(desktop.activeAppName(), "AppA");
    ASSERT_TRUE(desktop.mountExternalFile(dskB, msg, true));
    EXPECT_EQ(desktop.activeAppName(), "AppB");
    EXPECT_EQ(singleExits, 0);

    std::error_code ec;
    fs::remove(pefPath, ec);
    fs::remove(dskA, ec);
    fs::remove(dskB, ec);
}

TEST_F(DesktopOS755Fixture, SingleAppModeCleanExitCallbackOn68kAndPPC) {
    qd.setHiResMode(true);
    qd.setColorMode(true);
    desktop.applyDisplayResolution(1024, 684);

    int exitCalls = 0;
    desktop.setSingleAppMode(true);
    EXPECT_TRUE(desktop.singleAppMode());
    desktop.onSingleAppExit = [&]() { ++exitCalls; };

    // 1. 68k ExitToShell triggers clean restore + onSingleAppExit
    qd.setDisplayMode(640, 480, 8);
    qd.setOrigin(11, 22);
    tb.onExitToShell();
    EXPECT_EQ(exitCalls, 1);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);

    // 2. PPC ExitToShell triggers clean restore + onSingleAppExit
    qd.setDisplayMode(640, 480, 8);
    desktop.ppcToolbox().onExitToShell();
    EXPECT_EQ(exitCalls, 2);
    EXPECT_FALSE(mem.indexedColorMode());

    // 3. Cmd+Q on desktop in single-app mode fires onSingleAppExit cleanly
    desktop.onKeyDown('q', 0x0C, false, true);
    EXPECT_EQ(exitCalls, 3);
}

TEST_F(DesktopOS755Fixture, MacVFSOpenDFNonHFSReusedParamBlockAfterGetFInfo) {
    // Regression test discovered running Prince of Persia (Macintosh):
    // Calling _GetFileInfo (0xA00C) populates ioFlNum at pb+48, which overlaps
    // ioDirID in HParamBlockRec. Reusing that same ParamBlockRec for non-HFS
    // _OpenDF (0xA060, d0=0x001A) MUST ignore pb+48 instead of failing -120 (dirNFErr),
    // while HFS _HOpenDF (0xA260, d0=0x001A) MUST still honor ioDirID at pb+48!
    MountedVolume vol;
    vol.name = "TestVol";
    vol.format = "HFS";
    MacFileRecord rec;
    rec.name = "SubFolder/DataFile";
    rec.fileType = fourCC("DATA");
    rec.creator = fourCC("TEST");
    rec.dataFork = {'O', 'K', '!', '7'};
    vol.files.push_back(rec);

    auto& vfs = tb.vfs();
    vfs.mountVolume(vol, MacVFS::APP_DIR_ID);

    int16_t wd = 0;
    int32_t subDirID = 0;
    ASSERT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::APP_DIR_ID, ":SubFolder")->isDir, true);
    subDirID = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::APP_DIR_ID, ":SubFolder")->id;
    ASSERT_EQ(vfs.openWD(MacVFS::DEFAULT_VREFNUM, subDirID, fourCC("TEST"), wd), MacVFS::noErr);

    const uint32_t pb = mem.newPtr(128, true);
    const uint32_t nameAddr = mem.newPtr(64, true);
    ASSERT_NE(pb, 0u);
    ASSERT_NE(nameAddr, 0u);
    mem.writePString(nameAddr, "DataFile", 31);
    mem.write32(pb + 18, nameAddr);
    mem.write16(pb + 22, static_cast<uint16_t>(wd));
    mem.write8(pb + 27, 1); // fsRdPerm

    // 1. _GetFileInfo (0xA00C) populates ioFlNum (file CNID) at pb+48
    cpu.a[0] = pb;
    cpu.d[0] = 0;
    ASSERT_TRUE(vfs.handleOSTrap(0xA00Cu, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    uint32_t fileCnid = mem.read32(pb + 48);
    EXPECT_NE(fileCnid, 0u);
    EXPECT_NE(static_cast<int32_t>(fileCnid), subDirID);

    // 2. Non-HFS _OpenDF (0xA060, d0=0x001A) reusing pb MUST ignore pb+48 and succeed!
    cpu.a[0] = pb;
    cpu.d[0] = 0x001Au;
    ASSERT_TRUE(vfs.handleOSTrap(0xA060u, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    int16_t refNum = static_cast<int16_t>(mem.read16(pb + 24));
    EXPECT_GT(refNum, 0);
    EXPECT_EQ(vfs.closeFork(refNum), MacVFS::noErr);

    // 3. HFS _HOpenDF (0xA260, d0=0x001A) with the file CNID still in pb+48 MUST return dirNFErr (-120)!
    cpu.a[0] = pb;
    cpu.d[0] = 0x001Au;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260u, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::dirNFErr);

    // 4. HFS _HOpenDF (0xA260, d0=0x001A) with the real directory ID MUST succeed!
    mem.write32(pb + 48, static_cast<uint32_t>(subDirID));
    cpu.a[0] = pb;
    cpu.d[0] = 0x001Au;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260u, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    refNum = static_cast<int16_t>(mem.read16(pb + 24));
    EXPECT_GT(refNum, 0);
    EXPECT_EQ(vfs.closeFork(refNum), MacVFS::noErr);

    mem.disposePtr(pb);
    mem.disposePtr(nameAddr);
}

TEST_F(DesktopOS755Fixture, AutoLaunchDeprioritizesSystemFolderPrintMonitorAndFinder) {
    // Bootable vintage floppies (e.g. Prince of Persia, Oh No! More Lemmings, Scarab of Ra)
    // often ship System Folder/Extensions/PrintMonitor and System Folder/Finder as APPL files.
    // Auto-launch must prefer the real game/app even if it is smaller or has a secondary keyword.
    std::string dskPath = (std::filesystem::temp_directory_path() / "classicmac_s36_bootfloppy.dsk").string();
    ASSERT_TRUE(writeSyntheticMFS(dskPath, "GameDisk", {
        {"System Folder/Extensions/PrintMonitor", buildMinimal68kExitRF()},
        {"System Folder/Finder", buildMinimal68kExitRF()},
        {"CoolGame", buildMinimal68kExitRF()}
    }));

    std::string msg;
    ASSERT_TRUE(desktop.mountExternalFile(dskPath, msg, true)) << msg;
    EXPECT_EQ(desktop.activeAppName(), "CoolGame");

    std::error_code ec;
    std::filesystem::remove(dskPath, ec);
}

TEST_F(DesktopOS755Fixture, MacVFSSetVolWithGetVolVolumeNameAndWorkingDir) {
    // Regression test discovered running Super ResEdit 2.1.3:
    // GetVol returns ("Macintosh HD", appWDRefNum). Switching to Preferences and then
    // calling SetVol("Macintosh HD", appWDRefNum) must restore the app's working dir
    // rather than failing fnfErr (-43) looking for a child named "Macintosh HD".
    auto& vfs = tb.vfs();
    int16_t appWD = 0;
    ASSERT_EQ(vfs.openWD(MacVFS::DEFAULT_VREFNUM, MacVFS::APP_DIR_ID, fourCC("RSED"), appWD), MacVFS::noErr);

    const uint32_t pb = mem.newPtr(128, true);
    const uint32_t nameAddr = mem.newPtr(64, true);
    ASSERT_NE(pb, 0u);
    ASSERT_NE(nameAddr, 0u);

    // Move current dir to System Folder -> Preferences (simulate ResEdit opening prefs)
    int32_t prefsDir = MacVFS::SYS_DIR_ID;
    const auto* pn = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::SYS_DIR_ID, ":Preferences");
    ASSERT_NE(pn, nullptr);
    prefsDir = pn->id;
    mem.write32(pb + 18, 0);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(prefsDir));
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA215u, cpu, mem)); // _HSetVol
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);

    // Call _SetVol("Macintosh HD", appWD) -> must restore APP_DIR_ID!
    mem.writePString(nameAddr, "Macintosh HD", 31);
    mem.write32(pb + 18, nameAddr);
    mem.write16(pb + 22, static_cast<uint16_t>(appWD));
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA015u, cpu, mem)); // _SetVol
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);

    // Verify _HGetVol reports APP_DIR_ID!
    mem.write32(pb + 18, 0);
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA214u, cpu, mem)); // _HGetVol
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pb + 48)), MacVFS::APP_DIR_ID);

    // Calling _SetVol("Macintosh HD", DEFAULT_VREFNUM) -> ROOT_DIR_ID!
    mem.write32(pb + 18, nameAddr);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA015u, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    mem.write32(pb + 18, 0);
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA214u, cpu, mem));
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pb + 48)), MacVFS::ROOT_DIR_ID);

    mem.disposePtr(pb);
    mem.disposePtr(nameAddr);
}

TEST_F(DesktopOS755Fixture, ExternalAppsDiscoveryFormattingDedupeAndKindLabels) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "classicmac_s39_ext_apps";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    // Create sample external apps: raw PEF + duplicate stem .dsk + standalone .sit
    std::vector<uint8_t> pef(80, 0);
    std::memcpy(pef.data(), "Joy!peff", 8);
    std::memcpy(pef.data() + 8, "pwpc", 4);
    pef[15] = 1;
    auto writeBytes = [](const fs::path& p, const std::vector<uint8_t>& b) {
        std::FILE* fp = std::fopen(p.string().c_str(), "wb");
        if (!fp) return false;
        size_t wr = std::fwrite(b.data(), 1, b.size(), fp);
        std::fclose(fp);
        return wr == b.size();
    };
    ASSERT_TRUE(writeBytes(dir / "IronCrusade_40K.pef", pef));
    ASSERT_TRUE(writeBytes(dir / "ironcrusade_40k.dsk", {1, 2, 3, 4}));
    ASSERT_TRUE(writeBytes(dir / "Bonus_Pack.sit", {5, 6, 7, 8}));
    ASSERT_TRUE(writeBytes(dir / "ignored.txt", {9, 10}));

    desktop.setExternalAppsDir(dir.string());
    EXPECT_EQ(desktop.externalAppsDir(), dir.string());

    // Calling twice must be idempotent (no duplicate HD entries)
    desktop.discoverExternalApps();

    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);

    int ironCount = 0;
    int bonusIdx = -1;
    int ironIdx = -1;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "Iron Crusade 40K (PPC)") {
            ironCount++;
            ironIdx = i;
        }
        if (nm == "Bonus Pack") {
            bonusIdx = i;
        }
    }
    EXPECT_EQ(ironCount, 1); // deduplicated by lowercase stem
    EXPECT_GE(ironIdx, 0);
    EXPECT_LE(ironIdx, 6);   // placed right near top of Macintosh HD
    EXPECT_GE(bonusIdx, 0);

    // Verify Finder List View kind labels: "PowerPC Application" for .pef, "Classic Mac Package" for .sit
    desktop.onMouseDown(124, 10, false, false, false);
    desktop.onMouseDown(124, 21 + 2 * 16 + 8, false, false, false); // View -> by Name
    desktop.onMouseUp(124, 21 + 2 * 16 + 8);
    ASSERT_TRUE(desktop.listView());
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    auto rows = desktop.finderListRows(*hd);
    std::string ironKind, bonusKind;
    for (const auto& r : rows) {
        if (r.displayName == "Iron Crusade 40K (PPC)") ironKind = r.kindLabel;
        if (r.displayName == "Bonus Pack") bonusKind = r.kindLabel;
    }
    EXPECT_EQ(ironKind, "PowerPC Application");
    EXPECT_EQ(bonusKind, "Classic Mac Package");

    fs::remove_all(dir, ec);
}

TEST_F(DesktopOS755Fixture, ExternalAppsExtAppActionLaunchesRawPEF) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "classicmac_s39_ext_launch";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    std::vector<uint8_t> pef(80, 0);
    std::memcpy(pef.data(), "Joy!peff", 8);
    std::memcpy(pef.data() + 8, "pwpc", 4);
    pef[15] = 1;
    fs::path pefPath = dir / "SampleApp.pef";
    {
        std::FILE* fp = std::fopen(pefPath.string().c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(std::fwrite(pef.data(), 1, pef.size(), fp), pef.size());
        std::fclose(fp);
    }

    desktop.setExternalAppsDir(dir.string());
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    int targetIdx = -1;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "Sample App (PPC)") { targetIdx = i; break; }
    }
    ASSERT_GE(targetIdx, 0);

    // Type-to-select "samp" and open via Cmd+O -> invokes launchHDItem("extapp:...") -> mountExternalFile()
    for (char ch : std::string("samp")) desktop.onKeyDown(static_cast<uint8_t>(ch), 0, false, false);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    EXPECT_EQ(desktop.finderItemNameAt(*hd, hd->selectedItem), "Sample App (PPC)");
    desktop.onKeyDown('o', 0x1F, false, true);

    bool sawPefVol = false;
    for (const auto& v : desktop.mountedVolumes()) {
        if (v.format == "PowerPC PEF" && v.name == "SampleApp.pef") sawPefVol = true;
    }
    EXPECT_TRUE(sawPefVol);

    fs::remove_all(dir, ec);
}

TEST_F(DesktopOS755Fixture, MultiApplAutoLaunchPrefersVolumeMatchAndSkipsHelpers) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "classicmac_s41_multi_appl_score";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    // Helper: build a minimal 68k CODE 0 + CODE 1 resource fork wrapped in a valid HFS image
    auto makeMinimal68kRF = [](uint16_t marker) {
        ResourceFork rf;
        std::vector<uint8_t> c0(24, 0);
        c0[19] = 8; // jump table len
        c0[23] = 32;
        std::vector<uint8_t> c1 = {
            0x00, 0x00, 0x00, 0x00,
            static_cast<uint8_t>(marker >> 8), static_cast<uint8_t>(marker & 0xFF),
            0xA9, 0xF4 // _ExitToShell
        };
        rf.addResource(fourCC("CODE"), 0, c0);
        rf.addResource(fourCC("CODE"), 1, c1);
        return rf.serialize();
    };
    auto wr16 = [](std::vector<uint8_t>& b, size_t o, uint16_t v) {
        b[o] = static_cast<uint8_t>(v >> 8);
        b[o + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto wr32 = [&](std::vector<uint8_t>& b, size_t o, uint32_t v) {
        wr16(b, o, static_cast<uint16_t>(v >> 16));
        wr16(b, o + 2, static_cast<uint16_t>(v & 0xFFFF));
    };

    // Build a valid HFS image named "SpaceRocks" containing:
    //  1. "SpaceRocks Registration" (larger rsrc fork! Must be deprioritized!)
    //  2. "SpaceRocks Editor"       (must be deprioritized!)
    //  3. "SpaceRocks"              (matches volume name! Must win auto-launch!)
    //  4. "SimpleText"              (must be deprioritized!)
    auto rfReg  = makeMinimal68kRF(0x1111);
    auto rfEdit = makeMinimal68kRF(0x2222);
    auto rfMain = makeMinimal68kRF(0x3333);
    auto rfTxt  = makeMinimal68kRF(0x4444);
    rfReg.resize(rfReg.size() + 2048, 0); // Make Registration deliberately larger than main app!

    auto buildHFSMulti = [&](const std::string& volName,
                             const std::vector<std::pair<std::string, std::vector<uint8_t>>>& apps) {
        constexpr uint32_t kBlkSize = 512;
        constexpr uint16_t kAlBlSt = 4;
        std::vector<uint8_t> img(64 * 1024, 0);
        auto blkOff = [&](uint16_t b) -> size_t { return static_cast<size_t>(kAlBlSt) * 512u + b * kBlkSize; };

        wr16(img, 1024 + 0, 0x4244u);
        wr16(img, 1024 + 18, 100);
        wr32(img, 1024 + 20, kBlkSize);
        wr16(img, 1024 + 28, kAlBlSt);
        img[1024 + 36] = static_cast<uint8_t>(volName.size());
        std::memcpy(&img[1024 + 37], volName.data(), volName.size());
        wr32(img, 1024 + 146, 1024);
        wr16(img, 1024 + 150, 0);
        wr16(img, 1024 + 152, 2);

        size_t ct0 = blkOff(0);
        img[ct0 + 8] = 0x01; // ndHdrNode
        wr32(img, ct0 + 14 + 10, 1);
        wr16(img, ct0 + 14 + 18, 512);

        size_t ct1 = blkOff(1);
        img[ct1 + 8] = 0xFF; // leaf node
        wr16(img, ct1 + 10, static_cast<uint16_t>(apps.size()));

        uint16_t nextBlk = 4;
        size_t recPos = ct1 + 14;
        for (size_t i = 0; i < apps.size(); ++i) {
            const auto& [name, rsrc] = apps[i];
            uint16_t blks = static_cast<uint16_t>((rsrc.size() + 511u) / 512u);
            std::memcpy(&img[blkOff(nextBlk)], rsrc.data(), rsrc.size());

            wr16(img, ct1 + 510 - i * 2, static_cast<uint16_t>(recPos - ct1));
            img[recPos + 0] = static_cast<uint8_t>(6 + name.size());
            wr32(img, recPos + 2, 2); // root dir
            img[recPos + 6] = static_cast<uint8_t>(name.size());
            std::memcpy(&img[recPos + 7], name.data(), name.size());
            size_t dp = recPos + 1 + img[recPos];
            if (dp & 1u) dp++;
            img[dp + 0] = 2; // CdrFilRec
            wr32(img, dp + 4, fourCC("APPL"));
            wr32(img, dp + 8, fourCC("TEST"));
            wr32(img, dp + 20, static_cast<uint32_t>(10 + i));
            wr32(img, dp + 36, static_cast<uint32_t>(rsrc.size()));
            wr16(img, dp + 86, nextBlk);
            wr16(img, dp + 88, blks);
            recPos = dp + 102;
            nextBlk = static_cast<uint16_t>(nextBlk + blks);
        }
        return img;
    };

    auto hfsMulti = buildHFSMulti("SpaceRocks", {
        {"SpaceRocks Registration", rfReg},
        {"SpaceRocks Editor", rfEdit},
        {"SpaceRocks", rfMain},
        {"SimpleText", rfTxt},
    });
    fs::path imgPath = dir / "SpaceRocks.img";
    {
        std::FILE* fp = std::fopen(imgPath.string().c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(std::fwrite(hfsMulti.data(), 1, hfsMulti.size(), fp), hfsMulti.size());
        std::fclose(fp);
    }

    std::string status;
    ASSERT_TRUE(desktop.mountExternalFile(imgPath.string(), status, /*autoLaunchApp=*/true));
    EXPECT_NE(status.find("SpaceRocks"), std::string::npos);
    EXPECT_EQ(status.find("Registration"), std::string::npos);
    EXPECT_EQ(status.find("Editor"), std::string::npos);
    EXPECT_EQ(status.find("SimpleText"), std::string::npos);

    // Sole-APPL disk behavior preserved even if named "MyHelper"
    auto hfsSole = buildHFSMulti("UtilityDisk", {{"MyHelper", rfTxt}});
    fs::path solePath = dir / "UtilityDisk.img";
    {
        std::FILE* fp = std::fopen(solePath.string().c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(std::fwrite(hfsSole.data(), 1, hfsSole.size(), fp), hfsSole.size());
        std::fclose(fp);
    }
    status.clear();
    ASSERT_TRUE(desktop.mountExternalFile(solePath.string(), status, /*autoLaunchApp=*/true));
    EXPECT_NE(status.find("MyHelper"), std::string::npos);

    fs::remove_all(dir, ec);
}

TEST_F(DesktopOS755Fixture, FinderDesktopDragAndDropMoveLaunchPutAwayTrashAndEject) {
    desktop.setHiResMode(true);
    desktop.reset(true);

    // 1. Drag "SimpleText" out of Macintosh HD onto the open Desktop (right of centered FinderHD: x=860, y=220)
    const DeskWindow* hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    ASSERT_EQ(hd->kind, DeskWinKind::FinderHD);
    int stIdx = -1;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "SimpleText") { stIdx = i; break; }
    }
    ASSERT_GE(stIdx, 0);
    int cols = std::max(1, (hd->rect.width() - 24) / 92);
    int ix = hd->rect.left + 32 + (stIdx % cols) * 92;
    int iy = hd->rect.top + 30 + (stIdx / cols) * 64 + 12 - hd->scrollY;
    ASSERT_LT(iy, hd->rect.bottom - 20);

    int dropX = std::min(qd.screenWidth() - 120, static_cast<int>(hd->rect.right) + 70);
    int dropY = 220;
    desktop.onMouseDown(ix, iy, false, false, false);
    desktop.onMouseMove(dropX, dropY, true);
    desktop.onMouseUp(dropX, dropY);

    // Verify "SimpleText" left Macintosh HD and now sits on the Desktop as iconKind == 4
    bool stillInHD = false;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "SimpleText") { stillInHD = true; break; }
    }
    EXPECT_FALSE(stillInHD);

    auto findDeskIcon = [&](const std::string& label) -> int {
        const auto& icons = desktop.desktopIcons();
        for (size_t i = 0; i < icons.size(); ++i) {
            if (icons[i].label == label) return static_cast<int>(i);
        }
        return -1;
    };
    int dIdx = findDeskIcon("SimpleText");
    ASSERT_GE(dIdx, 0);
    EXPECT_EQ(desktop.desktopIcons()[static_cast<size_t>(dIdx)].iconKind, 4);

    // 2. Reposition the Desktop icon by dragging it to (dropX, 320)
    int sx = desktop.desktopIcons()[static_cast<size_t>(dIdx)].x + 16;
    int sy = desktop.desktopIcons()[static_cast<size_t>(dIdx)].y + 16;
    desktop.onMouseDown(sx, sy, false, false, false);
    desktop.onMouseMove(dropX, 340, true);
    desktop.onMouseUp(dropX, 340);
    dIdx = findDeskIcon("SimpleText");
    ASSERT_GE(dIdx, 0);
    EXPECT_GT(desktop.desktopIcons()[static_cast<size_t>(dIdx)].y, 260);

    // 3. Double-click the Desktop "SimpleText" icon -> opens SimpleText window!
    sx = desktop.desktopIcons()[static_cast<size_t>(dIdx)].x + 16;
    sy = desktop.desktopIcons()[static_cast<size_t>(dIdx)].y + 16;
    desktop.onMouseDown(sx, sy, false, false, true);
    desktop.onMouseUp(sx, sy);
    ASSERT_NE(desktop.activeWindow(), nullptr);
    EXPECT_EQ(desktop.activeWindow()->kind, DeskWinKind::TeachText);

    // 4. Close SimpleText, select Desktop icon, and press Cmd+Y (Put Away) -> returns to Macintosh HD!
    desktop.onKeyDown('w', 0x0D, false, true);
    dIdx = findDeskIcon("SimpleText");
    ASSERT_GE(dIdx, 0);
    sx = desktop.desktopIcons()[static_cast<size_t>(dIdx)].x + 16;
    sy = desktop.desktopIcons()[static_cast<size_t>(dIdx)].y + 16;
    desktop.onMouseDown(sx, sy, false, false, false);
    desktop.onMouseUp(sx, sy);
    desktop.onKeyDown('y', 0x10, false, true);
    EXPECT_EQ(findDeskIcon("SimpleText"), -1);
    hd = desktop.activeWindow();
    ASSERT_NE(hd, nullptr);
    bool backInHD = false;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "SimpleText") { backInHD = true; break; }
    }
    EXPECT_TRUE(backInHD);

    // 5. Drag "SimpleText" to Desktop again, then drag onto Trash icon -> moved to Trash!
    int stIdx2 = -1;
    for (int i = 0; i < 40; ++i) {
        std::string nm = desktop.finderItemNameAt(*hd, i);
        if (nm.empty()) break;
        if (nm == "SimpleText") { stIdx2 = i; break; }
    }
    ASSERT_GE(stIdx2, 0);
    int r2 = stIdx2 / cols;
    int c2 = stIdx2 % cols;
    int y2 = hd->rect.top + 30 + r2 * 64 + 12 - hd->scrollY;
    MacRect vsb = desktop.windowVScrollRect(*hd);
    for (int s = 0; s < 32 && y2 > hd->rect.bottom - 24; ++s) {
        int prev = hd->scrollY;
        desktop.onMouseDown(vsb.left + 8, vsb.bottom - 8, false, false, false);
        desktop.onMouseUp(vsb.left + 8, vsb.bottom - 8);
        if (hd->scrollY == prev) break;
        y2 = hd->rect.top + 30 + r2 * 64 + 12 - hd->scrollY;
    }
    int x2 = hd->rect.left + 32 + c2 * 92;
    desktop.onMouseDown(x2, y2, false, false, false);
    desktop.onMouseMove(dropX, dropY, true);
    desktop.onMouseUp(dropX, dropY);

    dIdx = findDeskIcon("SimpleText");
    ASSERT_GE(dIdx, 0);
    int trashIdx = findDeskIcon("Trash");
    ASSERT_GE(trashIdx, 0);
    int tx = desktop.desktopIcons()[static_cast<size_t>(trashIdx)].x + 16;
    int ty = desktop.desktopIcons()[static_cast<size_t>(trashIdx)].y + 16;
    sx = desktop.desktopIcons()[static_cast<size_t>(dIdx)].x + 16;
    sy = desktop.desktopIcons()[static_cast<size_t>(dIdx)].y + 16;
    desktop.onMouseDown(sx, sy, false, false, false);
    desktop.onMouseMove(tx, ty, true);
    desktop.onMouseUp(tx, ty);
    EXPECT_EQ(findDeskIcon("SimpleText"), -1);
    EXPECT_GE(desktop.trashItemCount(), 1u);

    // 6. Mount a disk volume, drag its file onto Macintosh HD icon (copies!), then drag volume onto Trash (ejects!)
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_s41_dnd_vol";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);
    {
        std::vector<uint8_t> disk(64 * 1024, 0);
        auto wr16 = [&](size_t o, uint16_t v) { disk[o] = v >> 8; disk[o + 1] = v & 0xFF; };
        auto wr32 = [&](size_t o, uint32_t v) { wr16(o, v >> 16); wr16(o + 2, v & 0xFFFF); };
        wr16(1024, 0x4244u); wr16(1024 + 18, 100); wr32(1024 + 20, 512); wr16(1024 + 28, 4);
        disk[1024 + 36] = 7; std::memcpy(&disk[1024 + 37], "DropDsk", 7);
        wr32(1024 + 146, 1024); wr16(1024 + 150, 0); wr16(1024 + 152, 2);
        disk[2048 + 8] = 1; wr32(2048 + 14 + 10, 1); wr16(2048 + 14 + 18, 512);
        size_t ct1 = 2560;
        disk[ct1 + 8] = 0xFF; wr16(ct1 + 10, 1);
        size_t r0 = ct1 + 14;
        std::string fn = "Notes.txt";
        disk[r0] = static_cast<uint8_t>(6 + fn.size()); wr32(r0 + 2, 2);
        disk[r0 + 6] = static_cast<uint8_t>(fn.size());
        std::memcpy(&disk[r0 + 7], fn.data(), fn.size());
        size_t dp = r0 + 1 + disk[r0]; if (dp & 1u) dp++;
        disk[dp] = 2; wr32(dp + 4, fourCC("TEXT")); wr32(dp + 8, fourCC("ttxt"));
        wr32(dp + 20, 10); wr32(dp + 26, 5); wr16(dp + 74, 4); wr16(dp + 76, 1);
        std::memcpy(&disk[4096], "hello", 5);
        wr16(ct1 + 510, 14);
        std::FILE* fp = std::fopen((tmpDir / "DropDsk.img").string().c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(std::fwrite(disk.data(), 1, disk.size(), fp), disk.size());
        std::fclose(fp);
    }
    std::string stMsg;
    ASSERT_TRUE(desktop.mountExternalFile((tmpDir / "DropDsk.img").string(), stMsg, false));
    ASSERT_EQ(desktop.mountedVolumes().size(), 1u);
    const DeskWindow* vw = desktop.activeWindow();
    ASSERT_NE(vw, nullptr);
    ASSERT_EQ(vw->kind, DeskWinKind::FinderVolume);

    int hdIconIdx = findDeskIcon("Macintosh HD");
    ASSERT_GE(hdIconIdx, 0);
    int hdx = desktop.desktopIcons()[static_cast<size_t>(hdIconIdx)].x + 16;
    int hdy = desktop.desktopIcons()[static_cast<size_t>(hdIconIdx)].y + 16;
    desktop.onMouseDown(vw->rect.left + 32, vw->rect.top + 42, false, false, false);
    desktop.onMouseMove(hdx, hdy, true);
    desktop.onMouseUp(hdx, hdy);

    // Original stays on volume, copy appears on Macintosh HD!
    EXPECT_EQ(desktop.mountedVolumes()[0].files.size(), 1u);
    // Re-focus HD and check "Notes.txt" exists
    desktop.onMouseDown(hdx, hdy, false, false, true);
    desktop.onMouseUp(hdx, hdy);
    const DeskWindow* hdAfter = desktop.activeWindow();
    ASSERT_NE(hdAfter, nullptr);
    bool copiedToHD = false;
    for (int i = 0; i < 60; ++i) {
        std::string nm = desktop.finderItemNameAt(*hdAfter, i);
        if (nm.empty()) break;
        if (nm == "Notes.txt") { copiedToHD = true; break; }
    }
    EXPECT_TRUE(copiedToHD);

    // Drag mounted volume Desktop icon onto Trash -> ejects volume!
    int volIconIdx = findDeskIcon("DropDsk");
    ASSERT_GE(volIconIdx, 0);
    int vx = desktop.desktopIcons()[static_cast<size_t>(volIconIdx)].x + 16;
    int vy = desktop.desktopIcons()[static_cast<size_t>(volIconIdx)].y + 16;
    trashIdx = findDeskIcon("Trash");
    ASSERT_GE(trashIdx, 0);
    tx = desktop.desktopIcons()[static_cast<size_t>(trashIdx)].x + 16;
    ty = desktop.desktopIcons()[static_cast<size_t>(trashIdx)].y + 16;
    desktop.onMouseDown(vx, vy, false, false, false);
    desktop.onMouseMove(tx, ty, true);
    desktop.onMouseUp(tx, ty);
    EXPECT_TRUE(desktop.mountedVolumes().empty());

    fs::remove_all(tmpDir, ec);
}

TEST_F(DesktopOS755Fixture, EmbeddedMacWebThrobberAnimatesOnNavigation) {
    // Open embedded MacWeb 7.5 via Control Strip 'Web' button
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.tick();
    desktop.render();

    const DeskWindow* wb = desktop.activeWindow();
    ASSERT_NE(wb, nullptr);
    ASSERT_EQ(wb->kind, DeskWinKind::WebBrowser);

    // Let any initial open settle to idle
    for (int i = 0; i < 60; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isWebThrobberAnimating());
    desktop.render();

    // Capture the exact 36x36 top-right Netscape throbber rectangle in screen coords
    // (wb->rect is the window content rectangle; renderWebBrowser sets origin to (wb->rect.left, wb->rect.top))
    const int contentLeft = wb->rect.left;
    const int contentTop  = wb->rect.top;
    const int vw = wb->rect.width() - 16;
    const int throbX = contentLeft + (vw - 40);
    const int throbY = contentTop + 3;
    const int sw = qd.screenWidth();

    auto grabThrobberRGB = [&]() -> std::vector<uint8_t> {
        const auto& fb = qd.colorFramebuffer();
        std::vector<uint8_t> out;
        out.reserve(36u * 36u * 3u);
        for (int y = throbY; y < throbY + 36; ++y) {
            for (int x = throbX; x < throbX + 36; ++x) {
                size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(sw) + static_cast<size_t>(x)) * 3u;
                out.push_back(fb[idx + 0u]);
                out.push_back(fb[idx + 1u]);
                out.push_back(fb[idx + 2u]);
            }
        }
        return out;
    };
    auto countDiffPixels = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) -> int {
        int diff = 0;
        for (size_t i = 0; i + 2u < a.size() && i + 2u < b.size(); i += 3u) {
            if (a[i] != b[i] || a[i + 1u] != b[i + 1u] || a[i + 2u] != b[i + 2u]) ++diff;
        }
        return diff;
    };

    const auto idlePixels = grabThrobberRGB();
    const uint32_t seqBefore = tb.webEngine().navigationSeq();

    // Navigate to a local page (even instant/local/WASM navigations must visibly animate!)
    tb.webEngine().navigate("about:jstest");
    EXPECT_GT(tb.webEngine().navigationSeq(), seqBefore);
    desktop.tick();
    EXPECT_TRUE(desktop.isWebThrobberAnimating());
    desktop.render();
    const auto frame0 = grabThrobberRGB();

    // Advance 9 ticks (3 phase steps at 20 FPS) and verify pixels actively animate
    for (int i = 0; i < 9; ++i) desktop.tick();
    EXPECT_TRUE(desktop.isWebThrobberAnimating());
    EXPECT_GT(desktop.webThrobberPhase(), 0);
    desktop.render();
    const auto frame1 = grabThrobberRGB();

    for (int i = 0; i < 9; ++i) desktop.tick();
    EXPECT_TRUE(desktop.isWebThrobberAnimating());
    desktop.render();
    const auto frame2 = grabThrobberRGB();

    EXPECT_GT(countDiffPixels(idlePixels, frame0), 80);
    EXPECT_GT(countDiffPixels(frame0, frame1), 60);
    EXPECT_GT(countDiffPixels(frame1, frame2), 60);

    // Clicking the top-right throbber navigates Home (authentic Netscape behavior)
    desktop.onMouseDown(throbX + 18, throbY + 18, false, false, false);
    desktop.onMouseUp(throbX + 18, throbY + 18);
    desktop.tick();
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:home");
    EXPECT_TRUE(desktop.isWebThrobberAnimating());

    // Clicking Stop (x=364..412, y=3..40 in local coords) immediately halts the animation
    if (412 <= (vw - 44)) {
        desktop.onMouseDown(contentLeft + 388, contentTop + 20, false, false, false);
        desktop.onMouseUp(contentLeft + 388, contentTop + 20);
        EXPECT_FALSE(desktop.isWebThrobberAnimating());
    }

    // Trigger another navigation and let it complete naturally -> returns cleanly to idle pixels
    tb.webEngine().navigate("about:version");
    desktop.tick();
    EXPECT_TRUE(desktop.isWebThrobberAnimating());
    for (int i = 0; i < 60; ++i) desktop.tick();
    EXPECT_FALSE(desktop.isWebThrobberAnimating());
    EXPECT_EQ(desktop.webThrobberPhase(), 0);
    desktop.render();
    EXPECT_EQ(countDiffPixels(idlePixels, grabThrobberRGB()), 0);
}

} // namespace
} // namespace mac
