#include <gtest/gtest.h>

#include "memory.h"
#include "quickdraw.h"
#include "fonts.h"
#include "http_client.h"
#include "mac_toolbox_ui.h"
#include "ui_widget_adapter.h"
#include "web_engine.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>

namespace {

int countNonWhiteRGB(const mac::QuickDraw& qd, int x0, int y0, int x1, int y1) {
    const uint8_t* fb = qd.colorFramebuffer();
    const int w = qd.screenWidth();
    int n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const size_t o = static_cast<size_t>((y * w + x) * 3);
            if (fb[o] < 245 || fb[o + 1] < 245 || fb[o + 2] < 245) ++n;
        }
    }
    return n;
}

bool hasRGBNear(const mac::QuickDraw& qd, int x0, int y0, int x1, int y1,
                int tr, int tg, int tb, int tol = 25) {
    const uint8_t* fb = qd.colorFramebuffer();
    const int w = qd.screenWidth();
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const size_t o = static_cast<size_t>((y * w + x) * 3);
            if (std::abs(static_cast<int>(fb[o]) - tr) <= tol &&
                std::abs(static_cast<int>(fb[o + 1]) - tg) <= tol &&
                std::abs(static_cast<int>(fb[o + 2]) - tb) <= tol) {
                return true;
            }
        }
    }
    return false;
}

class BrowserRenderingFixture : public ::testing::Test {
protected:
    mac::Memory mem;
    mac::QuickDraw qd{mem};
    mac::MacRect vp{0, 0, 480, 640};

    void SetUp() override {
        qd.setDisplayMode(640, 480, 24);
        qd.setColorMode(true);
    }
};

} // namespace

TEST_F(BrowserRenderingFixture, TrueTypeAndBitmapFontsBackwardCompatible) {
    EXPECT_GT(mac::BitmapFonts::stringWidth(mac::FONT_GENEVA, "Hello ClassicMac"), 0);
    EXPECT_GT(mac::BitmapFonts::stringWidth(mac::FONT_CHICAGO, "MacWeb"), 0);

    auto& tt = mac::TrueTypeFonts::instance();
    if (tt.available()) {
        float w16 = tt.measureText({mac::TTFontFamily::Sans, 16.0f, false, false}, "Macintosh");
        float w32 = tt.measureText({mac::TTFontFamily::Sans, 32.0f, true, false}, "Macintosh");
        EXPECT_GT(w16, 40.0f);
        EXPECT_GT(w32, w16 * 1.7f);
        // Zero-width space should contribute 0 advance
        float wZws = tt.measureText({mac::TTFontFamily::Sans, 16.0f, false, false}, "\xE2\x80\x8B");
        EXPECT_NEAR(wZws, 0.0f, 0.01f);
    }
}

TEST_F(BrowserRenderingFixture, RoundedPillCenterSdfAndInlineSvgRasterizer) {
    mac::WebEngine web(qd);
    web.loadHtml("about:svgtest",
        "<!DOCTYPE html><html><body style='margin:0;background:#ffffff;'>"
        "<div style='width:120px;height:40px;border-radius:20px;background:#0b57d0;'></div>"
        "<svg width='80' height='80' viewBox='0 0 80 80'>"
        "<circle cx='40' cy='40' r='35' fill='#e53935'/>"
        "</svg>"
        "</body></html>", false);
    web.render(vp, false);

    // Center of the pill (60, 20) must be solid #0b57d0 (guards against SDF interior clipping!)
    const uint8_t* fb = qd.colorFramebuffer();
    const size_t cOff = static_cast<size_t>((20 * 640 + 60) * 3);
    EXPECT_NEAR(fb[cOff + 0], 11, 5);
    EXPECT_NEAR(fb[cOff + 1], 87, 5);
    EXPECT_NEAR(fb[cOff + 2], 208, 5);

    // Corner outside pill radius (1, 1) must stay white background
    const size_t cornerOff = static_cast<size_t>((1 * 640 + 1) * 3);
    EXPECT_GT(fb[cornerOff + 0], 240);
    EXPECT_GT(fb[cornerOff + 1], 240);
    EXPECT_GT(fb[cornerOff + 2], 240);

    // Inline SVG red circle must render #e53935
    EXPECT_TRUE(hasRGBNear(qd, 0, 40, 80, 120, 229, 57, 53, 15));
}

TEST_F(BrowserRenderingFixture, CssMediaCalcAndQuickJsDomWriteback) {
    mac::WebEngine web(qd);
    web.loadHtml("about:jsdomtest",
        "<!DOCTYPE html><html class='client-nojs'><head>"
        "<link id='dyn_ss' media='print' rel='stylesheet' href='about:none'>"
        "<style>"
        ".box { width: 100px; height: 100px; background: #ff0000; }"
        "@media screen and (max-width: calc(1120px - 1px)) { .client-js .box { background: #00aa44; } }"
        "</style>"
        "<script>"
        "document.documentElement.className = 'client-js';"
        "const l = document.getElementById('dyn_ss'); if (l && l.sheet) l.media = 'all';"
        "</script>"
        "</head><body style='margin:0'><div class='box'></div></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 90, 90, 0, 170, 68, 10));
}

TEST_F(BrowserRenderingFixture, CssMaskImageAlphaMasking) {
    mac::WebEngine web(qd);
    web.loadHtml("about:masktest",
        "<!DOCTYPE html><html><head><style>"
        ".icon { width: 40px; height: 40px; background-color: #112233;"
        " mask-image: url(\"data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='40' height='40'%3E"
        "%3Crect x='15' y='15' width='10' height='10' fill='%23000'/%3E%3C/svg%3E\");"
        " mask-repeat: no-repeat; }"
        "</style></head><body style='margin:0;background:#fff'><div class='icon'></div></body></html>", false);
    web.render(vp, false);

    const uint8_t* fb = qd.colorFramebuffer();
    // Masked-out corner (2, 2) must remain white; masked-in center (20, 20) must be #112233
    const size_t corner = static_cast<size_t>((2 * 640 + 2) * 3);
    const size_t center = static_cast<size_t>((20 * 640 + 20) * 3);
    EXPECT_GT(fb[corner + 0], 250);
    EXPECT_GT(fb[corner + 1], 250);
    EXPECT_GT(fb[corner + 2], 250);
    EXPECT_LT(fb[center + 0], 30);
    EXPECT_LT(fb[center + 1], 50);
    EXPECT_LT(fb[center + 2], 70);
}

TEST_F(BrowserRenderingFixture, CssGeneratedContentAltTextStripped) {
    mac::WebEngine web(qd);
    web.loadHtml("about:contentalt",
        "<!DOCTYPE html><html><head><style>"
        ".ext::after { content: 'FALLBACK_TEXT'; content: '\\200b' / ' (external)'; color: #cc0000; }"
        "</style></head><body style='margin:0;background:#fff;color:#000;'>"
        "<span class='ext'>Hi</span>"
        "</body></html>", false);
    web.render(vp, false);
    // Red fallback text must NOT appear because the Level-3 rule (stripped of `/ ' (external)'`) overrides it!
    EXPECT_FALSE(hasRGBNear(qd, 0, 0, 300, 60, 204, 0, 0, 35));
}

TEST_F(BrowserRenderingFixture, RichStyledButtonUsesNativeCssFlexAndSubmitsForm) {
    mac::WebEngine web(qd);
    web.loadHtml("about:richbtn",
        "<!DOCTYPE html><html><head><style>"
        ".gh-btn { display: inline-flex; align-items: center; gap: 6px; background: #1f883d;"
        " color: #ffffff; border: 0; border-radius: 6px; padding: 6px 14px; }"
        "</style></head><body style='margin:0;background:#fff;'>"
        "<form action='about:submitted' method='get'>"
        "<input type='hidden' name='ok' value='1'>"
        "<button type='submit' class='gh-btn'>"
        "<svg width='14' height='14' viewBox='0 0 14 14'><circle cx='7' cy='7' r='6' fill='#ffffff'/></svg>"
        "<span>Code</span>"
        "</button></form></body></html>", false);
    web.render(vp, false);

    // Rich styled button renders with green #1f883d background AND white SVG/text inside
    EXPECT_TRUE(hasRGBNear(qd, 0, 0, 120, 40, 31, 136, 61, 15));
    EXPECT_TRUE(hasRGBNear(qd, 10, 4, 40, 32, 255, 255, 255, 15));
    // Clicking the rich native CSS <button> still submits its enclosing <form>!
    EXPECT_TRUE(web.handleClick(25, 14, vp, false));
    EXPECT_EQ(web.currentUrl(), "about:submitted?ok=1");
}

TEST_F(BrowserRenderingFixture, Html5VideoElementLayoutAndPlayerChrome) {
    mac::WebEngine web(qd);
    web.loadHtml("about:videotest",
        "<!DOCTYPE html><html><body style='margin:0'>"
        "<video width='320' height='180' controls data-durationhint='33'>"
        "<source src='movie.mp4' type='video/mp4'>"
        "</video></body></html>", false);
    web.render(vp, false);
    EXPECT_EQ(web.mediaElementCount(), 1);
    EXPECT_GT(countNonWhiteRGB(qd, 0, 0, 320, 180), 40000);
}

TEST_F(BrowserRenderingFixture, ScrollbarHitTestAndDragPrecision) {
    mac::WebEngine web(qd);
    std::string longHtml = "<!DOCTYPE html><html><body style='margin:0'>";
    for (int i = 0; i < 80; ++i) {
        longHtml += "<p style='height:30px;margin:0'>Line " + std::to_string(i) + "</p>";
    }
    longHtml += "</body></html>";
    web.loadHtml("about:scrolltest", longHtml, false);

    // Matches MacWeb standalone toolbar (48px top) + status bar (18px bottom) offset
    mac::MacRect sbVp{48, 0, 462, 640};
    web.render(sbVp, true);
    ASSERT_GT(web.contentHeight(), sbVp.height() * 3);
    EXPECT_EQ(web.scrollY(), 0);

    // 1. Hold down-arrow button: initial click (+32), then auto-repeat after 300ms hold!
    EXPECT_TRUE(web.handleClick(632, sbVp.height() - 6, sbVp, true));
    EXPECT_EQ(web.scrollY(), 32);
    EXPECT_TRUE(web.isHoldingScrollbar());
    EXPECT_FALSE(web.tickScrollbarHold(100)); // still inside initial 300ms delay
    EXPECT_TRUE(web.tickScrollbarHold(250));  // crosses 300ms delay + 1 repeat
    const int afterDownHold = web.scrollY();
    EXPECT_GT(afterDownHold, 32);
    EXPECT_TRUE(web.tickScrollbarHold(100));  // 2 more repeats
    EXPECT_GT(web.scrollY(), afterDownHold);
    web.endScrollbarDrag();
    EXPECT_FALSE(web.isHoldingScrollbar());
    EXPECT_FALSE(web.tickScrollbarHold(400)); // release stops repeat

    // 2. Hold up-arrow button back to top
    EXPECT_TRUE(web.handleClick(632, 6, sbVp, true));
    EXPECT_TRUE(web.tickScrollbarHold(400));
    EXPECT_TRUE(web.tickScrollbarHold(300));
    EXPECT_EQ(web.scrollY(), 0);
    web.endScrollbarDrag();

    // 3. Thumb grab + continuous drag down, past bottom, back to midpoint, past top, then release
    const int maxS = web.contentHeight() - sbVp.height();
    mac::MacRect sbLocal{0, 624, static_cast<int16_t>(sbVp.height()), 640};
    auto g = mac::QuickDraw::computeVScrollBar(sbLocal, 0, maxS, sbVp.height());
    const int thumbMidY = (g.thumb.top + g.thumb.bottom) / 2;
    EXPECT_TRUE(web.handleClick(632, thumbMidY, sbVp, true));
    EXPECT_TRUE(web.isDraggingScrollbar());
    EXPECT_TRUE(web.isHoldingScrollbar());

    // Drag to midpoint
    const int globalMid = sbVp.top + thumbMidY + g.thumbRange / 2;
    EXPECT_TRUE(web.handleScrollbarDrag(globalMid));
    EXPECT_NEAR(web.scrollY(), maxS / 2, 4);

    // Drag past bottom of window -> clamps cleanly to maxScroll
    EXPECT_TRUE(web.handleScrollbarDrag(sbVp.bottom + 200));
    EXPECT_EQ(web.scrollY(), maxS);

    // Drag back above top of window -> clamps cleanly to 0
    EXPECT_TRUE(web.handleScrollbarDrag(sbVp.top - 100));
    EXPECT_EQ(web.scrollY(), 0);

    // Release -> subsequent drags are ignored
    web.endScrollbarDrag();
    EXPECT_FALSE(web.isDraggingScrollbar());
    EXPECT_FALSE(web.isHoldingScrollbar());
    EXPECT_FALSE(web.handleScrollbarDrag(globalMid));
    EXPECT_EQ(web.scrollY(), 0);

    // 4. Hold page-down track -> repeats until thumb reaches pointer target, then stops without overshoot
    const int targetLocalY = g.track.top + (g.track.height() * 2) / 3;
    EXPECT_TRUE(web.handleClick(632, targetLocalY, sbVp, true));
    EXPECT_GT(web.scrollY(), 0);
    for (int i = 0; i < 15; ++i) web.tickScrollbarHold(80);
    const int settledScroll = web.scrollY();
    EXPECT_GT(settledScroll, 0);
    EXPECT_LT(settledScroll, maxS);
    // Once thumb has reached targetLocalY, further ticks do NOT overshoot!
    EXPECT_FALSE(web.tickScrollbarHold(200));
    EXPECT_EQ(web.scrollY(), settledScroll);
    web.endScrollbarDrag();
}

TEST(BrowserHttpClientTest, ResolveUrlDotSegmentNormalization) {
    EXPECT_EQ(mac::HttpClient::resolveUrl("https://en.wikipedia.org/wiki/Macintosh", "../w/load.php?x=1"),
              "https://en.wikipedia.org/w/load.php?x=1");
    EXPECT_EQ(mac::HttpClient::resolveUrl("https://a.com/x/y/z.html", "./img.webp"),
              "https://a.com/x/y/img.webp");
    EXPECT_EQ(mac::HttpClient::resolveUrl("https://a.com/x/y/", "../../root.css"),
              "https://a.com/root.css");
}

TEST(BrowserFontTest, MacRomanExtendedGlyphsInBitmapFonts) {
    // Verify iconic MacRoman glyphs render non-empty bitmaps across Chicago, Geneva, and Monaco!
    const uint8_t codes[] = {
        0x8E, // é ("Shufflepuck Café")
        0xAA, // ™ ("Wolfenstein 3D™")
        0xA9, // ©
        0xA8, // ®
        0xA5, // •
        0xC9, // …
        0xD0, // –
        0xD1, // —
        0xA1, // °
        0xC3, // √
        0xB2, // ≤
        0xB3, // ≥
        0xAD, // ≠
        0xB1, // ±
        0xD6, // ÷
        0xDB, // €
        0xF0  //  Apple logo
    };
    const int16_t fonts[] = {mac::FONT_CHICAGO, mac::FONT_GENEVA, mac::FONT_MONACO};
    for (int16_t fid : fonts) {
        for (uint8_t ch : codes) {
            const auto& g = mac::BitmapFonts::getGlyph(fid, ch);
            EXPECT_GT(g.width, 0) << "font=" << fid << " ch=0x" << std::hex << static_cast<int>(ch);
            uint32_t anyBits = 0;
            for (int r = 0; r < g.height && r < 14; ++r) anyBits |= g.rows[r];
            EXPECT_NE(anyBits, 0u) << "blank MacRoman glyph font=" << fid << " ch=0x" << std::hex << static_cast<int>(ch);
        }
        // Check authentic Classic Mac strings measure cleanly with extended glyphs
        int wCafe = mac::BitmapFonts::stringWidth(fid, "Shufflepuck Caf\x8E v1.0");
        int wWolf = mac::BitmapFonts::stringWidth(fid, "Wolfenstein 3D\xAA");
        EXPECT_GT(wCafe, mac::BitmapFonts::stringWidth(fid, "Shufflepuck Caf v1.0"));
        EXPECT_GT(wWolf, mac::BitmapFonts::stringWidth(fid, "Wolfenstein 3D"));
    }
}

TEST_F(BrowserRenderingFixture, CssTransformRotateAndSvgTitlePreservesPageTitle) {
    mac::WebEngine web(qd);
    web.loadHtml("about:xformtest",
        "<!DOCTYPE html><html><head><title>Real Page Title</title><style>"
        ".sep { display: inline-block; width: 4px; height: 24px; margin: 40px 0 0 80px;"
        " border-right: 2px solid #2255aa; transform: rotate(15deg); }"
        "</style></head><body style='margin:0;background:#fff;'>"
        "<span class='sep'></span>"
        "<svg width='16' height='16' viewBox='0 0 16 16'><title>Donate icon</title>"
        "<rect width='16' height='16' fill='#00aa00'/></svg>"
        "</body></html>", false);
    web.render(vp, false);

    // Inline <svg><title> must NOT overwrite <head><title>!
    EXPECT_EQ(web.pageTitle(), "Real Page Title");
    // Rotated border must paint right around (80, 40..64), NOT shifted up out of place by pivot y0!
    EXPECT_TRUE(hasRGBNear(qd, 74, 36, 94, 70, 34, 85, 170, 40));
    EXPECT_FALSE(hasRGBNear(qd, 70, 0, 96, 25, 34, 85, 170, 40));
}

TEST_F(BrowserRenderingFixture, HeavyRoundedCardsAndTypographyScrollsSmoothly) {
    mac::WebEngine web(qd);
    std::string html =
        "<!DOCTYPE html><html><head><title>Perf Regression</title><style>"
        "body{margin:0;padding:12px;background:#f6f8fa;font-family:Arial,sans-serif;font-size:14px;color:#1f2328;}"
        ".pill{width:460px;height:40px;margin:0 auto 14px;border-radius:20px;background:#ffffff;"
        " border:1px solid #d0d7de;box-shadow:0 3px 10px rgba(0,0,0,0.14);padding:8px 16px;}"
        ".card{border:1px solid #d0d7de;border-radius:8px;background:#ffffff;overflow:hidden;"
        " box-shadow:0 2px 6px rgba(31,35,40,0.08);margin-bottom:10px;padding:10px 14px;}"
        ".badge{display:inline-block;padding:2px 8px;border-radius:12px;background:#ddf4ff;color:#0969da;font-weight:bold;}"
        "</style></head><body>"
        "<div class='pill'>Search ClassicMac <b>MacWeb</b> rendering benchmark</div>";
    for (int i = 0; i < 40; ++i) {
        html += "<div class='card'><div style='background:#f6f8fa;padding:4px 8px;margin-bottom:6px;'>"
                "<span class='badge'>Card #" + std::to_string(i) + "</span> "
                "<svg width='14' height='14' viewBox='0 0 14 14'><circle cx='7' cy='7' r='6' fill='#1f883d'/></svg>"
                " <b>Repository Item " + std::to_string(i) + "</b></div>"
                "<p style='margin:0'>Anti-aliased TrueType glyph pages, 3-band rounded rects, convex clip fast-path, "
                "and erfc LUT box-shadows render complex modern pages well above 60 FPS.</p></div>";
    }
    html += "</body></html>";

    web.loadHtml("about:perfscroll", html, false);
    // Warm up font/glyph/SVG caches on frame 0
    web.render(vp, true);
    ASSERT_GT(web.contentHeight(), vp.height() * 4);

    // Verify key pixels on top frame: pill interior white, green badge SVG, blue badge tint
    EXPECT_TRUE(hasRGBNear(qd, 12, 60, 620, 140, 31, 136, 61, 20));
    EXPECT_TRUE(hasRGBNear(qd, 12, 60, 620, 140, 221, 244, 255, 15));

    constexpr int kScrollFrames = 24;
    const int maxS = std::max(1, web.contentHeight() - vp.height());
    auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < kScrollFrames; ++f) {
        web.scrollTo((f * maxS) / kScrollFrames);
        web.render(vp, true);
    }
    auto t1 = std::chrono::steady_clock::now();
    double avgMs = std::chrono::duration<double, std::milli>(t1 - t0).count() / kScrollFrames;

    // Must render far faster than 60 FPS (16.67ms) in optimized builds; generous cap for unoptimized Debug builds.
#ifdef NDEBUG
    EXPECT_LT(avgMs, 16.0) << "Optimized scroll frame exceeded 60 FPS budget: " << avgMs << " ms";
#else
    EXPECT_LT(avgMs, 60.0) << "Debug scroll frame unexpectedly slow: " << avgMs << " ms";
#endif
    // Final scrolled frame must still render visible card content (non-blank)
    EXPECT_GT(countNonWhiteRGB(qd, 0, 0, 624, 480), 5000);
}
