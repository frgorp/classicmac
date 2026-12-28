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

mac::RGBColor readRGB(const mac::QuickDraw& qd, int x, int y) {
    const uint8_t* fb = qd.colorFramebuffer();
    const size_t o = static_cast<size_t>((y * qd.screenWidth() + x) * 3);
    return {fb[o], fb[o + 1], fb[o + 2]};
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

TEST_F(BrowserRenderingFixture, DynamicJsHeadLinkAndStyleRevealHiddenBody) {
    // Regression for https://www.macintoshrepository.org/:
    // <body style="visibility:hidden;"> + inline JS creating <link rel="stylesheet"> and <style>
    // via document.createElement + getElementsByTagName('HEAD')[0].appendChild(...)
    mac::WebEngine web(qd);
    const std::string hiddenStyleHtml =
        "<!DOCTYPE html><html><head><title>Dynamic CSS Reveal</title>"
        "<script>"
        "var l = document.createElement('link');"
        "l.rel = 'stylesheet'; l.type = 'text/css';"
        "l.href = 'https://example.invalid/assets/main.css';"
        "document.getElementsByTagName('HEAD')[0].appendChild(l);"
        "var s = document.createElement('style');"
        "s.textContent = 'body { visibility: visible !important; } .hero { width: 160px; height: 80px; background: #1e6091; }';"
        "document.querySelector('head').appendChild(s);"
        "</script>"
        "</head><body style='margin:0;background:#ffffff;visibility:hidden;'>"
        "<div class='hero'>Macintosh Repository</div>"
        "</body></html>";

    web.loadHtml("about:dynhead", hiddenStyleHtml, true);
    web.render(vp, false);
    // Injected <link> must be persisted into <head> and injected <style> must reveal hidden body!
    EXPECT_NE(web.pageHtml().find("https://example.invalid/assets/main.css"), std::string::npos);
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 150, 70, 30, 96, 145, 15));

    // Also test direct document.body.style.visibility = 'visible' writeback
    web.loadHtml("about:bodystyle",
        "<!DOCTYPE html><html><head><script>"
        "document.body.style.visibility = 'visible';"
        "</script></head><body style='margin:0;visibility:hidden;'>"
        "<div style='width:120px;height:60px;background:#2a9d8f;'></div>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 110, 50, 42, 157, 143, 15));

    // Also verify JS:Off gracefully reveals <body style="visibility:hidden;"> instead of blank screen
    web.setJsEnabled(false);
    web.loadHtml("about:jsoffvisible",
        "<!DOCTYPE html><html><head></head>"
        "<body style='margin:0;visibility:hidden;'>"
        "<div style='width:120px;height:60px;background:#e76f51;'></div>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 110, 50, 231, 111, 81, 15));
}

TEST_F(BrowserRenderingFixture, SingleRowTextareaEnterAndSubmitInputClick) {
    mac::WebEngine web(qd);
    const std::string googleStyleForm =
        "<!DOCTYPE html><html><head><title>Search</title><style>"
        "body { margin: 0; padding: 10px; background: #fff; }"
        ".qbox { width: 260px; height: 32px; display: block; margin-bottom: 12px; }"
        ".gNO89b { height: 36px; padding: 0 16px; background: #f8f9fa; border: 1px solid #dadce0; }"
        "</style></head><body>"
        "<form action='about:search' method='GET'>"
        "<input type='hidden' name='source' value='hp'>"
        "<textarea class='qbox' name='q' role='combobox' rows='1'></textarea>"
        "<input type='submit' class='gNO89b' name='btnK' value='Google Search'>"
        "</form>"
        "<form action='about:notes' method='GET'>"
        "<textarea style='width:200px;height:60px;display:block;margin-top:20px;' name='body' rows='4'></textarea>"
        "</form>"
        "</body></html>";

    // 1. Single-row <textarea rows="1" role="combobox"> submits on Enter, inserts newline on Shift+Enter!
    web.loadHtml("about:formtest", googleStyleForm, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 24, vp, false));
    ASSERT_TRUE(web.hasFocusedInput());
    for (char c : std::string("mac")) web.handleKeyDown(static_cast<uint8_t>(c), false, false);
    // Shift+Enter inserts a newline instead of submitting
    EXPECT_TRUE(web.handleKeyDown('\r', true, false));
    EXPECT_EQ(web.currentUrl(), "about:formtest");
    EXPECT_NE(web.copyFocusedInput().find('\n'), std::string::npos);

    // Reload, type "classic", press Enter -> submits form!
    web.loadHtml("about:formtest", googleStyleForm, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 24, vp, false));
    for (char c : std::string("classic")) web.handleKeyDown(static_cast<uint8_t>(c), false, false);
    EXPECT_TRUE(web.handleKeyDown('\r', false, false));
    EXPECT_EQ(web.currentUrl(), "about:search?source=hp&q=classic");

    // 2. Clicking <input type="submit" class="gNO89b" value="Google Search"> submits with typed text + btnK!
    web.loadHtml("about:formtest", googleStyleForm, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 24, vp, false));
    for (char c : std::string("macweb")) web.handleKeyDown(static_cast<uint8_t>(c), false, false);
    EXPECT_TRUE(web.handleClick(60, 68, vp, false));
    EXPECT_EQ(web.currentUrl(), "about:search?source=hp&q=macweb&btnK=Google+Search");

    // 3. Multi-row <textarea rows="4"> still inserts newline on plain Enter (does NOT submit)
    web.loadHtml("about:formtest", googleStyleForm, false);
    web.render(vp, false);
    ASSERT_TRUE(web.handleClick(60, 130, vp, false));
    ASSERT_TRUE(web.hasFocusedInput());
    web.handleKeyDown('a', false, false);
    web.handleKeyDown('\r', false, false);
    web.handleKeyDown('b', false, false);
    EXPECT_EQ(web.currentUrl(), "about:formtest");
    EXPECT_EQ(web.copyFocusedInput(), "a\nb");
}

TEST_F(BrowserRenderingFixture, EmptyBodyNoscriptFallbackDisplaysHelpfulNotice) {
    mac::WebEngine web(qd);
    const std::string jsGatedHtml =
        "<!DOCTYPE html><html><head><title>Google Search</title></head><body>"
        "<noscript><style>table,div,span,p{display:none}</style>"
        "<meta http-equiv=\"refresh\" content=\"0;url=/httpservice/retry/enablejs?sei=abc\">"
        "<div style=\"display:block\">Please click <a href=\"/httpservice/retry/enablejs?sei=abc\">here</a>.</div>"
        "</noscript>"
        "<div id=\"yvlrue\" style=\"display:none\">If you're having trouble accessing Google Search, click here.</div>"
        "<script>/* js-only gate that produces no static DOM */</script>"
        "</body></html>";

    web.loadHtml("https://www.google.ca/search?q=classic+macintosh", jsGatedHtml, true);
    web.render(vp, false);

    // Must NOT render an empty 16px white page; must reveal <noscript> and fallback search links!
    EXPECT_GT(web.contentHeight(), 100);
    EXPECT_GT(countNonWhiteRGB(qd, 0, 0, 640, 400), 1500);
    EXPECT_NE(web.pageHtml().find("frogfind.com/?q=classic+macintosh"), std::string::npos);
    EXPECT_NE(web.pageHtml().find("macintoshrepository.org/software_search.php?s=classic+macintosh"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, DevToolsConsoleNetworkAndDomTreeSummary) {
    mac::WebEngine web(qd);
    web.loadHtml("about:devtools",
        "<!DOCTYPE html><html><head><title>DevTools Page</title>"
        "<script>"
        "console.log('hello log');"
        "console.warn('watch out');"
        "console.error('oops');"
        "</script></head>"
        "<body><main id='app' class='shell'><h1>Hello</h1><a href='about:home'>Home</a></main></body></html>",
        true);
    web.render(vp, false);

    ASSERT_GE(web.consoleEntries().size(), 3u);
    EXPECT_EQ(web.consoleEntries()[0].level, mac::WebEngine::ConsoleEntry::Level::Log);
    EXPECT_EQ(web.consoleEntries()[0].text, "hello log");
    EXPECT_EQ(web.consoleEntries()[1].level, mac::WebEngine::ConsoleEntry::Level::Warn);
    EXPECT_EQ(web.consoleEntries()[2].level, mac::WebEngine::ConsoleEntry::Level::Error);

    // Live REPL evaluation against page globals & DOM
    EXPECT_EQ(web.evalConsole("1 + 2"), "3");
    EXPECT_EQ(web.evalConsole("document.title"), "DevTools Page");
    EXPECT_EQ(web.evalConsole("document.querySelectorAll('a').length"), "1");

    // DOM tree summary includes key tags, ids, and classes
    std::string tree = web.domTreeSummary(64);
    EXPECT_NE(tree.find("<main id=\"app\" class=\"shell\">"), std::string::npos);
    EXPECT_NE(tree.find("<a href=\"about:home\">"), std::string::npos);

    // Clear APIs work cleanly
    web.clearConsole();
    EXPECT_TRUE(web.consoleEntries().empty());
    web.clearNetworkLog();
    EXPECT_TRUE(web.networkEntries().empty());
}

TEST_F(BrowserRenderingFixture, LiveJsDomEventsTimersStorageAndFetch) {
    mac::WebEngine::clearWebStorage();
    mac::WebEngine web(qd);

    // 1. DOMContentLoaded, load, setTimeout, atob/btoa, performance.now(), per-origin localStorage, fetch(data:), XHR,
    //    AND interactive click listener mutating textContent, classList, style, and dataset live!
    const std::string interactiveHtml =
        "<!DOCTYPE html><html><head><title>Live DOM Test</title><style>"
        "body { margin: 0; background: #ffffff; }"
        ".card { width: 180px; height: 40px; background: #cccccc; color: #000000; }"
        ".card.clicked { background: #1e8e3e; color: #ffffff; }"
        "#btn { width: 120px; height: 32px; display: block; }"
        "</style></head><body>"
        "<button id='btn' type='button'>Increment</button>"
        "<div id='out' class='card' data-count='0'>Initial</div>"
        "<div id='meta'></div>"
        "<script>"
        "var clicks = 0;"
        "localStorage.setItem('theme', 'platinum');"
        "sessionStorage.setItem('sess', btoa('MacOS755'));"
        "var pNow = performance.now();"
        "document.addEventListener('DOMContentLoaded', function() {"
        "  document.getElementById('meta').textContent = 'DCL:' + atob(sessionStorage.getItem('sess')) + ':' + (pNow >= 0);"
        "});"
        "setTimeout(function() { console.log('timer-fired'); }, 5);"
        "fetch('data:text/plain,HelloFetch').then(function(r) { return r.text(); }).then(function(t) { console.log('fetch:' + t); });"
        "var xhr = new XMLHttpRequest(); xhr.open('GET', 'data:text/plain,HelloXHR'); xhr.send();"
        "console.log('xhr:' + xhr.responseText);"
        "document.getElementById('btn').addEventListener('click', function() {"
        "  clicks++;"
        "  var o = document.getElementById('out');"
        "  o.textContent = 'Clicks: ' + clicks;"
        "  o.classList.add('clicked');"
        "  o.dataset.count = String(clicks);"
        "  o.style.borderColor = '#004400';"
        "});"
        "</script></body></html>";

    web.loadHtml("https://classic.example/app", interactiveHtml, true);
    web.render(vp, false);

    // DOMContentLoaded + atob/btoa + setTimeout + fetch + XHR all executed!
    EXPECT_NE(web.pageHtml().find("DCL:MacOS755:true"), std::string::npos);
    bool sawTimer = false, sawFetch = false, sawXhr = false;
    for (const auto& e : web.consoleEntries()) {
        if (e.text == "timer-fired") sawTimer = true;
        if (e.text == "fetch:HelloFetch") sawFetch = true;
        if (e.text == "xhr:HelloXHR") sawXhr = true;
    }
    EXPECT_TRUE(sawTimer);
    EXPECT_TRUE(sawFetch);
    EXPECT_TRUE(sawXhr);

    // Before click: #out is gray (#cccccc), NOT green (#1e8e3e)
    EXPECT_FALSE(hasRGBNear(qd, 10, 42, 160, 72, 30, 142, 62, 15));

    // Click #btn -> live closure increments clicks, adds .clicked class, updates textContent & dataset, and re-renders!
    EXPECT_TRUE(web.handleClick(40, 16, vp, false));
    web.render(vp, false);
    EXPECT_NE(web.pageHtml().find("Clicks: 1"), std::string::npos);
    EXPECT_NE(web.pageHtml().find("data-count=\"1\""), std::string::npos);
    EXPECT_TRUE(hasRGBNear(qd, 10, 42, 160, 72, 30, 142, 62, 15));

    // Second click preserves JS closure state (clicks == 2)!
    EXPECT_TRUE(web.handleClick(40, 16, vp, false));
    EXPECT_NE(web.pageHtml().find("Clicks: 2"), std::string::npos);
    EXPECT_EQ(web.evalConsole("clicks"), "2");

    // Per-origin localStorage persists across page navigations on the same origin, isolated from other origins!
    web.loadHtml("https://classic.example/page2", "<html><body><p>Page 2</p></body></html>", true);
    EXPECT_EQ(web.evalConsole("localStorage.getItem('theme')"), "platinum");
    web.loadHtml("https://other.example/page", "<html><body><p>Other</p></body></html>", true);
    EXPECT_EQ(web.evalConsole("localStorage.getItem('theme')"), "null");
}

TEST_F(BrowserRenderingFixture, Html5DetailsProgressMeterCanvasAndPicture) {
    mac::WebEngine web(qd);
    const std::string html =
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<details id='det'><summary>More Info</summary>"
        "<div style='width:140px;height:40px;background:#d93025;'>Hidden Secret</div>"
        "</details>"
        "<progress value='75' max='100' style='width:160px;height:16px;'></progress><br>"
        "<meter value='0.9' min='0' max='1' low='0.3' high='0.7' optimum='0.9' style='width:120px;height:16px;'></meter><br>"
        "<canvas id='cv' width='120' height='60'></canvas>"
        "<picture>"
        "<source media='(min-width: 400px)' srcset='data:image/svg+xml,%3Csvg%20xmlns=%27http://www.w3.org/2000/svg%27%20width=%2724%27%20height=%2724%27%3E%3Crect%20width=%2724%27%20height=%2724%27%20fill=%27%236a1b9a%27/%3E%3C/svg%3E 1x'>"
        "<img width='24' height='24' src='about:fallback'>"
        "</picture>"
        "<script>"
        "var c = document.getElementById('cv');"
        "var ctx = c.getContext('2d');"
        "ctx.fillStyle = '#0066cc'; ctx.fillRect(0, 0, 120, 60);"
        "ctx.fillStyle = '#ffaa00'; ctx.beginPath(); ctx.arc(60, 30, 20, 0, Math.PI * 2); ctx.fill();"
        "ctx.fillStyle = '#ffffff'; ctx.font = 'bold 14px sans-serif'; ctx.fillText('OK', 48, 35);"
        "</script></body></html>";

    web.loadHtml("about:html5test", html, true);
    web.render(vp, false);

    // 1. <details> starts closed -> red secret box (#d93025) must NOT be visible!
    EXPECT_FALSE(hasRGBNear(qd, 0, 0, 200, 120, 217, 48, 37, 15));
    // 2. <progress> renders blue fill (#1a73e8) and <meter> renders optimal green (#2e9e4f)
    EXPECT_TRUE(hasRGBNear(qd, 0, 16, 200, 120, 26, 115, 232, 20));
    EXPECT_TRUE(hasRGBNear(qd, 0, 24, 200, 140, 46, 158, 79, 20));
    // 3. <canvas> 2D renders blue background (#0066cc) AND orange arc (#ffaa00)!
    EXPECT_TRUE(hasRGBNear(qd, 0, 40, 200, 180, 0, 102, 204, 15));
    EXPECT_TRUE(hasRGBNear(qd, 20, 40, 140, 180, 255, 170, 0, 20));
    // 4. <picture><source> resolved purple SVG into nested <img>!
    EXPECT_TRUE(hasRGBNear(qd, 100, 40, 260, 180, 106, 27, 154, 20));

    // 5. Clicking <summary> toggles <details> open -> red secret box (#d93025) becomes visible!
    EXPECT_TRUE(web.handleClick(30, 14, vp, false));
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 0, 16, 200, 100, 217, 48, 37, 15));

    // Clicking <summary> again closes <details>!
    EXPECT_TRUE(web.handleClick(30, 14, vp, false));
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 0, 16, 200, 100, 217, 48, 37, 15));
}

TEST_F(BrowserRenderingFixture, Css3OutlineTextShadowEllipsisHoverAndAboutConsole) {
    mac::WebEngine web(qd);
    web.loadHtml("https://example.org/dir/page.html",
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 12px; background: #ffffff; }"
        ".outlined { width: 100px; height: 30px; margin: 10px; background: #ffffff; outline: 4px solid #c2185b; outline-offset: 4px; }"
        ".shadowed { font-size: 20px; color: #111111; text-shadow: 4px 4px 3px #1565c0; }"
        ".ellip { width: 80px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }"
        "</style></head><body>"
        "<div class='outlined'>Box</div>"
        "<div class='shadowed'>Shadow</div>"
        "<div class='ellip'>VeryLongUnbrokenMacintoshFilenameForEllipsisTest</div>"
        "<p><a id='lnk' href='../target.html'>Hover Link</a></p>"
        "</body></html>", false);
    web.render(vp, false);

    // CSS outline (#c2185b) paints outside border box!
    EXPECT_TRUE(hasRGBNear(qd, 0, 0, 160, 80, 194, 24, 91, 20));
    // Blurred text-shadow (#1565c0) renders tinted shadow pixels!
    EXPECT_TRUE(hasRGBNear(qd, 0, 50, 220, 120, 21, 101, 192, 90));

    // Hovering over the <a> link populates hoveredUrl() with resolved URL!
    bool foundHover = false;
    for (int y = 90; y < 200 && !foundHover; y += 6) {
        web.handleMouseMove(35, y, vp, false);
        if (web.hoveredUrl() == "https://example.org/target.html") foundHover = true;
    }
    EXPECT_TRUE(foundHover);
    // Moving off the link clears hoveredUrl()
    web.handleMouseMove(600, 400, vp, false);
    EXPECT_TRUE(web.hoveredUrl().empty());

    // Built-in about:console page evaluates JS expressions and renders DevTools output!
    web.navigate("about:console?eval=21*2", true);
    web.render(vp, false);
    EXPECT_EQ(web.pageTitle(), "MacWeb DevTools Console");
    EXPECT_NE(web.pageHtml().find("21*2"), std::string::npos);
    EXPECT_NE(web.pageHtml().find("&lt; 42"), std::string::npos);
}

TEST(BrowserHttpClientTest, CharsetWindows1252DecodingAndEtagConditional304) {
    // Windows-1252 payload with € (0x80), — (0x97), ™ (0x99), and é (0xE9)
    std::string rawWin1252 = "<html><head><meta charset=\"windows-1252\"></head><body>Caf\xE9 \x80 10\x97Mac\x99</body></html>";
    std::vector<uint8_t> bytes(rawWin1252.begin(), rawWin1252.end());
    std::string utf8 = mac::HttpClient::decodeHtmlToUtf8(bytes, "text/html; charset=ISO-8859-1");
    EXPECT_NE(utf8.find("Caf\xC3\xA9"), std::string::npos);     // é
    EXPECT_NE(utf8.find("\xE2\x82\xAC"), std::string::npos);    // €
    EXPECT_NE(utf8.find("\xE2\x80\x94"), std::string::npos);    // —
    EXPECT_NE(utf8.find("\xE2\x84\xA2"), std::string::npos);    // ™

    // ETag / Last-Modified cache seeding + HTTP 304 Not Modified resolution
    mac::HttpClient::clearCache();
    mac::HttpResponse cached;
    cached.ok = true;
    cached.statusCode = 200;
    cached.finalUrl = "https://example.test/style.css";
    cached.contentType = "text/css";
    cached.etag = "\"v42-abc\"";
    cached.lastModified = "Mon, 28 Dec 2026 07:00:00 GMT";
    const std::string cssBody = "body { color: #123456; }";
    cached.body.assign(cssBody.begin(), cssBody.end());
    mac::HttpClient::seedCacheEntry(cached.finalUrl, cached);

    std::string etag, lm;
    EXPECT_TRUE(mac::HttpClient::lookupCachedValidators(cached.finalUrl, etag, lm));
    EXPECT_EQ(etag, "\"v42-abc\"");
    EXPECT_EQ(lm, "Mon, 28 Dec 2026 07:00:00 GMT");

    mac::HttpResponse r304;
    r304.statusCode = 304;
    r304.etag = "\"v42-abc\"";
    mac::HttpResponse merged = mac::HttpClient::resolveNotModified(cached.finalUrl, r304);
    EXPECT_TRUE(merged.ok);
    EXPECT_TRUE(merged.fromCache);
    EXPECT_EQ(merged.statusCode, 304);
    EXPECT_EQ(merged.bodyAsString(), cssBody);
}

TEST_F(BrowserRenderingFixture, TextSelectionHighlightCopyAndMonochrome) {
    mac::WebEngine web(qd);
    web.loadHtml("about:seltest",
        "<!DOCTYPE html><html><body style='margin:0;padding:12px;background:#ffffff;color:#000000;"
        "font-family:Arial,sans-serif;font-size:16px;line-height:24px;'>"
        "<p style='margin:0 0 8px 0;'>Hello Classic Macintosh</p>"
        "<p style='margin:0 0 8px 0;'>Second Line Copyable</p>"
        "<p style='margin:0;'><a href='about:home'>LinkText</a></p>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Hover over selectable text sets isOverSelectableText() == true; empty corner sets false
    bool sawOverText = false;
    for (int x = 16; x < 160 && !sawOverText; x += 10) {
        web.handleMouseMove(x, 20, vp, false);
        if (web.isOverSelectableText()) sawOverText = true;
    }
    EXPECT_TRUE(sawOverText);
    web.handleMouseMove(580, 420, vp, false);
    EXPECT_FALSE(web.isOverSelectableText());

    // 2. Double-click word selection on "Classic" (middle of line 1)
    bool selectedWord = false;
    for (int x = 56; x <= 110 && !selectedWord; x += 6) {
        if (web.beginTextSelection(x, 20, vp, false, true) && web.selectedText() == "Classic") {
            selectedWord = true;
        }
    }
    EXPECT_TRUE(selectedWord);
    EXPECT_TRUE(web.hasTextSelection());
    EXPECT_EQ(web.selectedText(), "Classic");

    // Soft blue Mac OS 7.5.5 highlight ({176, 210, 255}) must paint over white background!
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 40, 8, 160, 40, 176, 210, 255, 8));

    // 3. 1-bit monochrome mode XOR-inverts the selected region!
    qd.setColorMode(false);
    web.clearTextSelection();
    web.render(vp, false);
    int blackBefore = 0;
    for (int y = 12; y < 32; ++y)
        for (int x = 50; x < 120; ++x)
            if (qd.getPixelGlobal(x, y)) ++blackBefore;
    web.selectAllText();
    web.render(vp, false);
    int blackAfter = 0;
    for (int y = 12; y < 32; ++y)
        for (int x = 50; x < 120; ++x)
            if (qd.getPixelGlobal(x, y)) ++blackAfter;
    EXPECT_GT(blackAfter, blackBefore + 100);

    // 4. Multi-line click-and-drag selection across line 1 -> line 2
    qd.setColorMode(true);
    web.clearTextSelection();
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 10, 8, 220, 72, 176, 210, 255, 8));
    EXPECT_TRUE(web.beginTextSelection(14, 20, vp, false, false));
    EXPECT_TRUE(web.isSelectingText());
    EXPECT_TRUE(web.updateTextSelection(180, 52));
    web.endTextSelection();
    EXPECT_FALSE(web.isSelectingText());
    EXPECT_TRUE(web.hasTextSelection());
    std::string dragged = web.selectedText();
    EXPECT_NE(dragged.find("Hello"), std::string::npos);
    EXPECT_NE(dragged.find('\n'), std::string::npos);
    EXPECT_NE(dragged.find("Second"), std::string::npos);

    // 5. Select All copies entire visible body
    web.selectAllText();
    std::string all = web.selectedText();
    EXPECT_NE(all.find("Hello Classic Macintosh"), std::string::npos);
    EXPECT_NE(all.find("Second Line Copyable"), std::string::npos);
    EXPECT_NE(all.find("LinkText"), std::string::npos);

    web.clearTextSelection();
    EXPECT_FALSE(web.hasTextSelection());
    EXPECT_TRUE(web.selectedText().empty());
}

TEST_F(BrowserRenderingFixture, CssPositionFixedAndStickyScrollBehavior) {
    mac::WebEngine web(qd);
    web.loadHtml("about:posfixedsticky",
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 0; background: #ffffff; height: 1400px; }"
        ".fixed-bar { position: fixed; top: 8px; left: 12px; width: 160px; height: 28px; background: #1565c0; color: #ffffff; }"
        ".top-block { width: 160px; height: 60px; margin-left: 220px; background: #e53935; }"
        ".sticky-wrap { margin-top: 80px; margin-left: 220px; width: 180px; height: 320px; background: #f5f5f5; }"
        ".sticky-hdr { position: sticky; top: 44px; width: 180px; height: 32px; background: #2e7d32; color: #ffffff; }"
        "</style></head><body>"
        "<div class='fixed-bar'>Fixed Header</div>"
        "<div class='top-block'>Top Block</div>"
        "<div class='sticky-wrap'><div class='sticky-hdr'>Sticky Header</div></div>"
        "</body></html>", false);

    // At scrollY = 0: fixed blue at y=8..36, red at y=0..60, sticky green at natural y=140..172
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 8, 170, 36, 21, 101, 192, 12));
    EXPECT_TRUE(hasRGBNear(qd, 220, 4, 380, 56, 229, 57, 53, 12));
    EXPECT_FALSE(hasRGBNear(qd, 220, 44, 400, 76, 46, 125, 50, 12));
    EXPECT_TRUE(hasRGBNear(qd, 220, 130, 400, 190, 46, 125, 50, 12));

    // Scroll to 220px: fixed blue STILL at y=8..36, red scrolled offscreen, sticky green STUCK at y=44..76!
    web.scrollTo(220);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 8, 170, 36, 21, 101, 192, 12));
    EXPECT_FALSE(hasRGBNear(qd, 220, 0, 380, 56, 229, 57, 53, 12));
    EXPECT_TRUE(hasRGBNear(qd, 220, 44, 400, 76, 46, 125, 50, 12));

    // Scroll past sticky parent bottom (scrollY = 560): fixed blue STILL at y=8..36, sticky green scrolled offscreen!
    web.scrollTo(560);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 8, 170, 36, 21, 101, 192, 12));
    EXPECT_FALSE(hasRGBNear(qd, 220, 40, 400, 90, 46, 125, 50, 12));
}

TEST_F(BrowserRenderingFixture, Html5DialogAndRangeColorDateInputs) {
    mac::WebEngine web(qd);
    web.loadHtml("about:dialogforms",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;'>"
        "<form action='about:submitted' method='get'>"
        "<div><input id='rng' type='range' name='vol' min='0' max='100' step='10' value='20' oninput=\"window.lastVol=this.value;\"></div>"
        "<div style='margin-top:6px;'><input id='clr' type='color' name='tint' value='#ff0000'></div>"
        "<div style='margin-top:6px;'><input id='dt' type='date' name='when' value='2026-12-28'></div>"
        "<div style='margin-top:6px;'><input id='sub' type='submit' value='Send'></div>"
        "</form>"
        "<dialog id='dlg' style='top:160px;left:180px;width:240px;height:80px;background:#6a1b9a;color:#ffffff;'>"
        "<p>Modal Dialog Content</p></dialog>"
        "</body></html>", true);
    web.render(vp, false);

    // 1. <dialog> starts closed -> purple (#6a1b9a) must NOT appear!
    EXPECT_FALSE(hasRGBNear(qd, 160, 140, 440, 280, 106, 27, 154, 15));
    // 2. <input type="range"> renders blue fill (#1a73e8) and <input type="color"> renders red swatch (#ff0000)!
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 160, 34, 26, 115, 232, 20));
    EXPECT_TRUE(hasRGBNear(qd, 10, 32, 70, 68, 255, 0, 0, 15));

    // 3. Click right side of range slider (x ~ 130, y ~ 20) -> value updates toward 80..100 & fires oninput!
    EXPECT_TRUE(web.handleClick(130, 20, vp, false));
    std::string volStr = web.evalConsole("window.lastVol");
    EXPECT_TRUE(volStr == "80" || volStr == "90" || volStr == "100") << "lastVol=" << volStr;

    // 4. Click color swatch (x ~ 30, y ~ 48) -> cycles color!
    EXPECT_TRUE(web.handleClick(30, 48, vp, false));

    // 5. Open <dialog> via showModal() -> purple modal dialog appears!
    web.evalConsole("document.getElementById('dlg').showModal()");
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 160, 140, 440, 280, 106, 27, 154, 20));

    // 6. Close <dialog> with returnValue -> hidden again!
    web.evalConsole("document.getElementById('dlg').close('accepted')");
    EXPECT_EQ(web.evalConsole("document.getElementById('dlg').returnValue"), "accepted");
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 160, 140, 440, 280, 106, 27, 154, 20));

    // 7. Submit form via Enter inside <input type="date"> -> query includes vol, tint, when!
    bool focusedDate = false;
    for (int y = 68; y <= 116 && !focusedDate; y += 4) {
        if (web.handleClick(40, y, vp, false) && web.hasFocusedInput()) focusedDate = true;
    }
    EXPECT_TRUE(focusedDate);
    EXPECT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.handleKeyDown('\r', false, false));
    EXPECT_NE(web.currentUrl().find("vol=" + volStr), std::string::npos);
    EXPECT_NE(web.currentUrl().find("when=2026-12-28"), std::string::npos);
    EXPECT_NE(web.currentUrl().find("tint=%23"), std::string::npos);
    EXPECT_EQ(web.currentUrl().find("tint=%23ff0000"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, CssFilterEffectsAndObjectFitCoverContain) {
    mac::WebEngine web(qd);
    // 200x100 3-band SVG: left 50px red (#ff0000), middle 100px green (#00cc00), right 50px blue (#0000ff)
    const std::string svgUri =
        "data:image/svg+xml,"
        "%3Csvg%20xmlns%3D%27http%3A%2F%2Fwww.w3.org%2F2000%2Fsvg%27%20width%3D%27200%27%20height%3D%27100%27%3E"
        "%3Crect%20x%3D%270%27%20y%3D%270%27%20width%3D%2750%27%20height%3D%27100%27%20fill%3D%27%23ff0000%27%2F%3E"
        "%3Crect%20x%3D%2750%27%20y%3D%270%27%20width%3D%27100%27%20height%3D%27100%27%20fill%3D%27%2300cc00%27%2F%3E"
        "%3Crect%20x%3D%27150%27%20y%3D%270%27%20width%3D%2750%27%20height%3D%27100%27%20fill%3D%27%230000ff%27%2F%3E"
        "%3C%2Fsvg%3E";

    const std::string html =
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 10px; background: #ffffff; }"
        ".row { display: flex; gap: 12px; margin-bottom: 12px; }"
        ".box { width: 60px; height: 60px; }"
        ".dim { background: #ff0000; filter: brightness(0.5); }"
        "</style></head><body>"
        "<div class='row'>"
        "<div class='box' style='background:#ff0000; filter:grayscale(1);'></div>"
        "<div class='box' style='background:#0000ff; filter:invert(1);'></div>"
        "<div class='box dim'></div>"
        "</div>"
        "<div class='row'>"
        "<img style='width:100px;height:100px;object-fit:cover;background:#fff59d;' src=\"" + svgUri + "\">"
        "<img style='width:100px;height:100px;object-fit:contain;background:#fff59d;' src=\"" + svgUri + "\">"
        "</div>"
        "</body></html>";

    web.loadHtml("about:filterfit", html, false);
    web.render(vp, false);

    // 1. Grayscale(1) on #ff0000 -> neutral gray (~54,54,54), zero red saturation!
    auto gPix = readRGB(qd, 40, 40);
    EXPECT_LE(std::abs(int(gPix.r) - int(gPix.g)), 3);
    EXPECT_LE(std::abs(int(gPix.g) - int(gPix.b)), 3);
    EXPECT_NEAR(gPix.r, 54, 8);

    // 2. Invert(1) on #0000ff -> pure yellow (#ffff00)!
    auto invPix = readRGB(qd, 112, 40);
    EXPECT_GE(invPix.r, 245);
    EXPECT_GE(invPix.g, 245);
    EXPECT_LE(invPix.b, 10);

    // 3. Stylesheet rule `.dim { filter: brightness(0.5); }` on #ff0000 -> dark red (~128, 0, 0)!
    auto dimPix = readRGB(qd, 184, 40);
    EXPECT_NEAR(dimPix.r, 128, 8);
    EXPECT_LE(dimPix.g, 8);
    EXPECT_LE(dimPix.b, 8);

    // 4. object-fit: cover on 200x100 3-band image in 100x100 box (x=10..110, y=82..182):
    //    center 100px green fills entire 100x100 box; red left & blue right bands cropped off!
    auto covL = readRGB(qd, 20, 132);
    auto covR = readRGB(qd, 100, 132);
    EXPECT_GE(covL.g, 180); EXPECT_LE(covL.r, 20);
    EXPECT_GE(covR.g, 180); EXPECT_LE(covR.b, 20);

    // 5. object-fit: contain on 200x100 image in 100x100 box (x=122..222, y=82..182):
    //    top/bottom 25px letterbox bands show #fff59d yellow, middle shows left-red, center-green, right-blue!
    auto conTop = readRGB(qd, 172, 92);
    auto conL   = readRGB(qd, 134, 132);
    auto conMid = readRGB(qd, 172, 132);
    auto conR   = readRGB(qd, 210, 132);
    EXPECT_NEAR(conTop.r, 255, 10); EXPECT_NEAR(conTop.g, 245, 10); EXPECT_NEAR(conTop.b, 157, 12);
    EXPECT_GE(conL.r, 220); EXPECT_LE(conL.g, 20);
    EXPECT_GE(conMid.g, 180); EXPECT_LE(conMid.r, 20);
    EXPECT_GE(conR.b, 220); EXPECT_LE(conR.r, 20);
}

TEST_F(BrowserRenderingFixture, QuickJsSprint3WebApis) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/start",
        "<!DOCTYPE html><html><body style='margin:0;height:1400px;'>"
        "<div id='target' style='width:220px;height:48px;'>Initial</div>"
        "<script>\n"
        "window.res = {};\n"
        "// 1. TextEncoder / TextDecoder UTF-8 round-trip\n"
        "var enc = new TextEncoder().encode('Mac\\u00e9 \\u20ac');\n"
        "window.res.encLen = enc.length;\n"
        "window.res.decStr = new TextDecoder('utf-8').decode(enc);\n"
        "// 2. AbortController + fetch abort\n"
        "var ac = new AbortController();\n"
        "window.res.abortFired = false;\n"
        "ac.signal.addEventListener('abort', function() { window.res.abortFired = true; });\n"
        "ac.abort('user-cancel');\n"
        "window.res.aborted = ac.signal.aborted;\n"
        "window.res.reason = String(ac.signal.reason);\n"
        "fetch('data:text/plain,ok', { signal: ac.signal }).catch(function(e) { window.res.fetchAborted = String(e); });\n"
        "// 3. crypto.getRandomValues + randomUUID\n"
        "var buf = new Uint8Array(16);\n"
        "crypto.getRandomValues(buf);\n"
        "var sum = 0; for (var i = 0; i < buf.length; i++) sum += buf[i];\n"
        "window.res.randSum = sum;\n"
        "window.res.uuid = crypto.randomUUID();\n"
        "// 4. navigator.clipboard.writeText / readText\n"
        "navigator.clipboard.writeText('MacWeb Clipboard 7.5').then(function() {\n"
        "  return navigator.clipboard.readText();\n"
        "}).then(function(t) { window.res.clip = t; });\n"
        "// 5. MutationObserver + ResizeObserver\n"
        "window.res.muts = [];\n"
        "var tgt = document.getElementById('target');\n"
        "var mo = new MutationObserver(function(recs) {\n"
        "  recs.forEach(function(r) { window.res.muts.push(r.type + ':' + (r.attributeName || '')); });\n"
        "});\n"
        "mo.observe(tgt, { attributes: true, childList: true });\n"
        "tgt.setAttribute('data-state', 'ready');\n"
        "tgt.appendChild(document.createElement('span'));\n"
        "var ro = new ResizeObserver(function(entries) {\n"
        "  if (entries.length) window.res.roSize = entries[0].contentRect.width + 'x' + entries[0].contentRect.height;\n"
        "});\n"
        "ro.observe(tgt);\n"
        "// 6. history.pushState / replaceState\n"
        "history.pushState({ step: 1 }, '', '/app/v2?tab=3');\n"
        "window.res.hist1 = location.pathname + location.search + ':' + history.state.step;\n"
        "history.replaceState({ step: 2 }, '', '/app/v3');\n"
        "window.res.hist2 = location.pathname + ':' + history.state.step;\n"
        "</script></body></html>", true);
    web.render(vp, false);

    EXPECT_EQ(web.currentUrl(), "https://classic.example/app/v3");
    EXPECT_EQ(web.evalConsole("window.res.decStr"), "Mac\xC3\xA9 \xE2\x82\xAC");
    EXPECT_EQ(web.evalConsole("window.res.encLen"), "9");
    EXPECT_EQ(web.evalConsole("window.res.abortFired"), "true");
    EXPECT_EQ(web.evalConsole("window.res.aborted"), "true");
    EXPECT_EQ(web.evalConsole("window.res.reason"), "user-cancel");
    EXPECT_EQ(web.evalConsole("window.res.fetchAborted"), "user-cancel");
    EXPECT_GT(std::atoi(web.evalConsole("window.res.randSum").c_str()), 0);
    std::string uuid = web.evalConsole("window.res.uuid");
    EXPECT_EQ(uuid.size(), 36u);
    EXPECT_EQ(uuid[14], '4');
    EXPECT_EQ(web.evalConsole("window.res.clip"), "MacWeb Clipboard 7.5");
    std::string muts = web.evalConsole("window.res.muts.join(',')");
    EXPECT_NE(muts.find("attributes:data-state"), std::string::npos);
    EXPECT_NE(muts.find("childList:"), std::string::npos);
    EXPECT_EQ(web.evalConsole("window.res.roSize"), "220x48");
    EXPECT_EQ(web.evalConsole("window.res.hist1"), "/app/v2?tab=3:1");
    EXPECT_EQ(web.evalConsole("window.res.hist2"), "/app/v3:2");

    // 7. window.scrollTo / window.scrollBy update WebEngine::scrollY() & window.scrollY!
    web.evalConsole("window.scrollTo(0, 180)");
    EXPECT_EQ(web.scrollY(), 180);
    EXPECT_EQ(web.evalConsole("window.scrollY"), "180");
    web.evalConsole("window.scrollBy({ top: 40 })");
    EXPECT_EQ(web.scrollY(), 220);
    EXPECT_EQ(web.evalConsole("window.pageYOffset"), "220");
}
