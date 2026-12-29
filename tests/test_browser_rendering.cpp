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

TEST_F(BrowserRenderingFixture, FindInPageMultiWordHighlightScrollAndWrap) {
    mac::WebEngine web(qd);
    web.loadHtml("about:findtest",
        "<!DOCTYPE html><html><body style='margin:0;padding:12px;background:#ffffff;color:#111111;font-size:14px;'>"
        "<p style='margin:0 0 16px 0;'>First Classic Mac OS entry here.</p>"
        "<p style='margin:0 0 16px 0;'>Second CLASSIC MAC OS occurrence.</p>"
        "<div style='height:760px;'></div>"
        "<p style='margin:0;'>Third Classic Mac OS far down below.</p>"
        "<div style='height:400px;'></div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Multi-word case-insensitive match finds all 3 occurrences including offscreen!
    int found = web.findInPage("classic mac");
    EXPECT_EQ(found, 3);
    EXPECT_EQ(web.findMatchCount(), 3);
    EXPECT_EQ(web.findCurrentIndex(), 0);
    EXPECT_EQ(web.findQuery(), "classic mac");

    // 2. Render in color mode: active match 0 = orange (#FF9800), inactive match 1 = yellow (#FFF176)!
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 6, 260, 40, 255, 152, 0, 15));
    EXPECT_TRUE(hasRGBNear(qd, 10, 34, 280, 76, 255, 241, 118, 15));

    // 3. findNext() advances to match 1, then match 2 and auto-scrolls to offscreen match!
    EXPECT_TRUE(web.findNext());
    EXPECT_EQ(web.findCurrentIndex(), 1);
    EXPECT_TRUE(web.findNext());
    EXPECT_EQ(web.findCurrentIndex(), 2);
    EXPECT_GT(web.scrollY(), 200);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 80, 300, 320, 255, 152, 0, 15));

    // 4. Wrap-around forward & backward!
    EXPECT_TRUE(web.findNext());
    EXPECT_EQ(web.findCurrentIndex(), 0);
    EXPECT_TRUE(web.findPrev());
    EXPECT_EQ(web.findCurrentIndex(), 2);

    // 5. Monochrome mode cleanly renders inverted match highlight without crashing
    qd.setColorMode(false);
    web.render(vp, false);
    qd.setColorMode(true);

    // 6. clearFind removes highlights and resets counters
    web.clearFind();
    EXPECT_EQ(web.findMatchCount(), 0);
    EXPECT_EQ(web.findCurrentIndex(), -1);
    EXPECT_TRUE(web.findQuery().empty());
    web.scrollTo(0);
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 10, 6, 260, 40, 255, 152, 0, 15));
    EXPECT_FALSE(hasRGBNear(qd, 10, 34, 280, 76, 255, 241, 118, 15));
}

TEST_F(BrowserRenderingFixture, Html5IframeSrcdocDataUrlDepthCapAndSemanticElements) {
    mac::WebEngine web(qd);
    web.loadHtml("about:iframe_sem",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;color:#111111;'>"
        "<div style='display:flex;gap:8px;margin-bottom:8px;'>"
        "<iframe style='width:140px;height:40px;border:1px solid #333;' "
        "srcdoc=\"<!DOCTYPE html><html><body style='margin:0;background:#1565c0;color:#ffffff;'>Srcdoc</body></html>\"></iframe>"
        "<iframe style='width:140px;height:40px;border:1px solid #333;' "
        "src='data:text/html,%3Cbody%20style%3D%22margin%3A0%3Bbackground%3A%232e7d32%3Bcolor%3A%23fff%22%3EData%3C%2Fbody%3E'></iframe>"
        "<iframe style='width:100px;height:40px;' "
        "srcdoc=\"<body style='margin:0;background:#eee;'><iframe srcdoc=&quot;<body style='margin:0;background:#ccc;'><iframe srcdoc='nested3'></iframe></body>&quot;></iframe></body>\"></iframe>"
        "</div>"
        "<fieldset style='border:2px solid #d32f2f;padding:10px;width:240px;margin:0 0 8px 0;'>"
        "<legend style='background:#ffffff;padding:0 8px;'>Mac Spec</legend>"
        "<p style='margin:0;'>Classic Fieldset Body</p>"
        "</fieldset>"
        "<p style='margin:0;'>"
        "<mark>Highlight</mark> <abbr title='Macintosh'>Mac</abbr> <kbd>Cmd+F</kbd> "
        "<samp>OK</samp> <del>Old</del> <ins>New</ins> X<sup>2</sup> H<sub>2</sub>O"
        "</p>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. srcdoc iframe renders blue (#1565c0) and data:text/html iframe renders green (#2e7d32)
    EXPECT_TRUE(hasRGBNear(qd, 8, 8, 152, 52, 21, 101, 192, 15));
    EXPECT_TRUE(hasRGBNear(qd, 150, 8, 304, 52, 46, 125, 50, 15));

    // 2. <fieldset> paints red (#d32f2f) border on sides/bottom and leaves a clean notch behind <legend>
    EXPECT_TRUE(hasRGBNear(qd, 4, 52, 260, 140, 211, 47, 47, 15));
    // <mark> paints soft yellow (#fff176)
    EXPECT_TRUE(hasRGBNear(qd, 8, 110, 180, 200, 255, 241, 118, 20));
    // Semantic content text is present
    web.selectAllText();
    std::string txt = web.selectedText();
    EXPECT_NE(txt.find("Mac Spec"), std::string::npos);
    EXPECT_NE(txt.find("Highlight"), std::string::npos);
    EXPECT_NE(txt.find("Cmd+F"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, Css3BackgroundSizeTilingGradientsClipPathAndCounters) {
    mac::WebEngine web(qd);
    // 200x100 3-band SVG (left red, center green, right blue) + 8x8 Mac OS 8 style checkerboard SVG
    const std::string bandSvg =
        "data:image/svg+xml,"
        "%3Csvg%20xmlns%3D%27http%3A%2F%2Fwww.w3.org%2F2000%2Fsvg%27%20width%3D%27200%27%20height%3D%27100%27%3E"
        "%3Crect%20x%3D%270%27%20y%3D%270%27%20width%3D%2750%27%20height%3D%27100%27%20fill%3D%27%23ff0000%27%2F%3E"
        "%3Crect%20x%3D%2750%27%20y%3D%270%27%20width%3D%27100%27%20height%3D%27100%27%20fill%3D%27%2300cc00%27%2F%3E"
        "%3Crect%20x%3D%27150%27%20y%3D%270%27%20width%3D%2750%27%20height%3D%27100%27%20fill%3D%27%230000ff%27%2F%3E"
        "%3C%2Fsvg%3E";
    const std::string tile8x8Svg =
        "data:image/svg+xml,"
        "%3Csvg%20xmlns%3D%27http%3A%2F%2Fwww.w3.org%2F2000%2Fsvg%27%20width%3D%278%27%20height%3D%278%27%3E"
        "%3Crect%20width%3D%278%27%20height%3D%278%27%20fill%3D%27%23204080%27%2F%3E"
        "%3Crect%20width%3D%274%27%20height%3D%274%27%20fill%3D%27%236090d0%27%2F%3E"
        "%3Crect%20x%3D%274%27%20y%3D%274%27%20width%3D%274%27%20height%3D%274%27%20fill%3D%27%236090d0%27%2F%3E"
        "%3C%2Fsvg%3E";

    const std::string html =
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 8px; background: #ffffff; }"
        ".row { display: flex; gap: 8px; margin-bottom: 8px; }"
        ".bg-cov { width: 80px; height: 80px; background: #fff59d url(\"" + bandSvg + "\") no-repeat center / cover; }"
        ".bg-con { width: 80px; height: 80px; background: #fff59d url(\"" + bandSvg + "\") no-repeat center / contain; }"
        ".bg-pos { width: 80px; height: 80px; background: #eeeeee url(\"" + bandSvg + "\") no-repeat right bottom / 40px 20px; }"
        ".lgrad { width: 80px; height: 80px; background: linear-gradient(135deg, #ff0000 0%, #ffff00 50%, #0000ff 100%); }"
        ".rgrad { width: 80px; height: 80px; background: radial-gradient(circle, #ff0000 0%, #0000ff 100%); }"
        ".c-inset { width: 80px; height: 80px; background: #e53935; clip-path: inset(16px); }"
        ".c-circle { width: 80px; height: 80px; background: #1e88e5; clip-path: circle(24px at 50% 50%); }"
        ".c-ellipse { width: 80px; height: 80px; background: #43a047; clip-path: ellipse(32px 14px at 50% 50%); }"
        ".tile-big { width: 320px; height: 220px; background: #ffffff url(\"" + tile8x8Svg + "\") repeat; }"
        ".cnt-list { counter-reset: item; margin: 0; padding: 0; list-style: none; }"
        ".cnt-list li { counter-increment: item; }"
        ".cnt-list li::before { content: counter(item) '. '; }"
        "</style></head><body>"
        "<div class='row'>"
        "<div class='bg-cov'></div><div class='bg-con'></div><div class='bg-pos'></div>"
        "<div class='lgrad'></div><div class='rgrad'></div>"
        "</div>"
        "<div class='row'>"
        "<div class='c-inset'></div><div class='c-circle'></div><div class='c-ellipse'></div>"
        "<ol class='cnt-list'><li>Alpha</li><li>Beta</li><li>Gamma</li></ol>"
        "</div>"
        "<div class='tile-big'></div>"
        "</body></html>";

    web.loadHtml("about:css3_sprint4", html, false);
    web.render(vp, false);

    // 1. background-size: cover (x=8..88, y=8..88) -> green fills entire box
    auto covPix = readRGB(qd, 16, 48);
    EXPECT_GE(covPix.g, 170); EXPECT_LE(covPix.r, 30);

    // 2. background-size: contain (x=96..176, y=8..88) -> top letterbox yellow #fff59d, left red, center green
    auto conTop = readRGB(qd, 136, 16);
    EXPECT_NEAR(conTop.r, 255, 12); EXPECT_NEAR(conTop.g, 245, 12); EXPECT_NEAR(conTop.b, 157, 14);
    auto conMid = readRGB(qd, 136, 48);
    EXPECT_GE(conMid.g, 170);

    // 3. background-size: 40px 20px; background-position: right bottom (x=184..264, y=8..88):
    //    top-left (196,20) is #eeeeee, bottom-right (258,82) is blue from right band!
    auto posTL = readRGB(qd, 196, 20);
    EXPECT_NEAR(posTL.r, 238, 10); EXPECT_NEAR(posTL.g, 238, 10); EXPECT_NEAR(posTL.b, 238, 10);
    auto posBR = readRGB(qd, 258, 82);
    EXPECT_GE(posBR.b, 200); EXPECT_LE(posBR.r, 40);

    // 4. Angled multi-stop linear-gradient(135deg, red 0%, yellow 50%, blue 100%) (x=272..352, y=8..88)
    auto lgTL = readRGB(qd, 276, 12);
    auto lgMid = readRGB(qd, 312, 48);
    auto lgBR = readRGB(qd, 348, 84);
    EXPECT_GE(lgTL.r, 210); EXPECT_LE(lgTL.b, 40);
    EXPECT_GE(lgMid.r, 200); EXPECT_GE(lgMid.g, 200); EXPECT_LE(lgMid.b, 60);
    EXPECT_GE(lgBR.b, 210); EXPECT_LE(lgBR.r, 40);

    // 5. radial-gradient(circle, red 0%, blue 100%) (x=360..440, y=8..88)
    auto rgC = readRGB(qd, 400, 48);
    auto rgE = readRGB(qd, 364, 12);
    EXPECT_GE(rgC.r, 210); EXPECT_LE(rgC.b, 40);
    EXPECT_GE(rgE.b, 200); EXPECT_LE(rgE.r, 50);

    // 6. clip-path: inset(16px) (x=8..88, y=96..176): corner white, center red!
    auto insCorner = readRGB(qd, 12, 100);
    auto insCenter = readRGB(qd, 48, 136);
    EXPECT_GE(insCorner.r, 245); EXPECT_GE(insCorner.g, 245); EXPECT_GE(insCorner.b, 245);
    EXPECT_NEAR(insCenter.r, 229, 12); EXPECT_NEAR(insCenter.g, 57, 12);

    // 7. clip-path: circle(24px at 50% 50%) (x=96..176, y=96..176): corner white, center blue!
    auto cirCorner = readRGB(qd, 100, 100);
    auto cirCenter = readRGB(qd, 136, 136);
    EXPECT_GE(cirCorner.r, 245); EXPECT_GE(cirCorner.g, 245); EXPECT_GE(cirCorner.b, 245);
    EXPECT_NEAR(cirCenter.b, 229, 12); EXPECT_LE(cirCenter.r, 50);

    // 8. clip-path: ellipse(32px 14px at 50% 50%) (x=184..264, y=96..176): top-center white, center green!
    auto ellTop = readRGB(qd, 224, 102);
    auto ellCenter = readRGB(qd, 224, 136);
    EXPECT_GE(ellTop.r, 245); EXPECT_GE(ellTop.g, 245); EXPECT_GE(ellTop.b, 245);
    EXPECT_GE(ellCenter.g, 140); EXPECT_LE(ellCenter.r, 90);

    // 9. CSS counters generate "1. ", "2. ", "3. "
    EXPECT_GE(web.findInPage("1. Alpha"), 1);
    EXPECT_GE(web.findInPage("2. Beta"), 1);
    EXPECT_GE(web.findInPage("3. Gamma"), 1);
    web.clearFind();

    // 10. P0 Regression: 8x8 repeating Mac OS desktop pattern fills entire 320x220 box (>1100 tiles, zero 512-tile cutoff!)
    EXPECT_TRUE(hasRGBNear(qd, 8, 184, 32, 208, 32, 64, 128, 12));
    EXPECT_TRUE(hasRGBNear(qd, 290, 370, 326, 400, 32, 64, 128, 12));
    EXPECT_TRUE(hasRGBNear(qd, 290, 370, 326, 400, 96, 144, 208, 12));
}

TEST_F(BrowserRenderingFixture, Canvas2DGradientDrawImageToDataUrlAndSvgUpgrades) {
    mac::WebEngine web(qd);
    web.loadHtml("about:canvas_svg_s4",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<div style='display:flex;gap:8px;margin-bottom:8px;'>"
        "<canvas id='c1' width='120' height='60'></canvas>"
        "<canvas id='c2' width='120' height='60'></canvas>"
        "<img id='outImg' width='120' height='60' style='display:block;'>"
        "</div>"
        "<svg width='320' height='100' xmlns='http://www.w3.org/2000/svg'>"
        "<defs>"
        "<radialGradient id='rg' cx='50%' cy='50%' r='50%'>"
        "<stop offset='0%' stop-color='#ff0000'/><stop offset='100%' stop-color='#0000ff'/>"
        "</radialGradient>"
        "<clipPath id='cp'><circle cx='120' cy='40' r='22'/></clipPath>"
        "<rect id='reusable' width='40' height='40' fill='#2e7d32'/>"
        "</defs>"
        "<rect x='0' y='0' width='80' height='80' fill='url(#rg)'/>"
        "<rect x='80' y='0' width='80' height='80' fill='#ff9800' clip-path='url(#cp)'/>"
        "<use href='#reusable' x='176' y='20'/>"
        "<text x='230' y='50' font-size='20' fill='#111111'>MAC</text>"
        "</svg>"
        "<script>\n"
        "var c1 = document.getElementById('c1');\n"
        "var ctx = c1.getContext('2d');\n"
        "var g = ctx.createLinearGradient(0, 0, 120, 0);\n"
        "g.addColorStop(0, '#ff0000');\n"
        "g.addColorStop(1, '#0000ff');\n"
        "ctx.fillStyle = g;\n"
        "ctx.fillRect(0, 0, 120, 60);\n"
        "ctx.save();\n"
        "ctx.globalAlpha = 0.5;\n"
        "ctx.translate(60, 30);\n"
        "ctx.rotate(0.2);\n"
        "ctx.scale(1, 1);\n"
        "ctx.beginPath(); ctx.moveTo(-20, 0); ctx.quadraticCurveTo(0, -20, 20, 0); ctx.bezierCurveTo(10, 15, -10, 15, -20, 0); ctx.closePath();\n"
        "ctx.fillStyle = '#00ff00'; ctx.fill();\n"
        "ctx.restore();\n"
        "var c2 = document.getElementById('c2');\n"
        "c2.getContext('2d').drawImage(c1, 0, 0);\n"
        "window.pngUrl = c1.toDataURL('image/png');\n"
        "document.getElementById('outImg').src = window.pngUrl;\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. toDataURL('image/png') produces a valid PNG data URI
    std::string url = web.evalConsole("window.pngUrl");
    EXPECT_EQ(url.rfind("data:image/png;base64,", 0), 0u);
    EXPECT_GT(url.size(), 80u);

    // 2. Canvas 1 (x=8..128, y=8..68), Canvas 2 via drawImage (x=136..256), and <img> via toDataURL (x=264..384):
    //    all show saturated red on left (not white!) and saturated blue on right (not white!)
    auto c1L = readRGB(qd, 14, 38),  c1R = readRGB(qd, 122, 38);
    auto c2L = readRGB(qd, 142, 38), c2R = readRGB(qd, 250, 38);
    auto imL = readRGB(qd, 270, 38), imR = readRGB(qd, 378, 38);
    EXPECT_GE(c1L.r, 200); EXPECT_LE(c1L.b, 50);
    EXPECT_GE(c1R.b, 200); EXPECT_LE(c1R.r, 50);
    EXPECT_GE(c2L.r, 200); EXPECT_LE(c2L.b, 50);
    EXPECT_GE(c2R.b, 200); EXPECT_LE(c2R.r, 50);
    EXPECT_GE(imL.r, 200); EXPECT_LE(imL.b, 50);
    EXPECT_GE(imR.b, 200); EXPECT_LE(imR.r, 50);

    // 3. SVG <radialGradient> (x=8..88, y=76..156): center red, corner blue!
    auto svgRgC = readRGB(qd, 48, 116);
    auto svgRgE = readRGB(qd, 12, 80);
    EXPECT_GE(svgRgC.r, 200); EXPECT_LE(svgRgC.b, 50);
    EXPECT_GE(svgRgE.b, 200); EXPECT_LE(svgRgE.r, 50);

    // 4. SVG <clipPath> circle at (120,40) -> global (128,116): center orange, corner (92,80) white!
    auto svgCpC = readRGB(qd, 128, 116);
    auto svgCpOut = readRGB(qd, 92, 80);
    EXPECT_NEAR(svgCpC.r, 255, 12); EXPECT_NEAR(svgCpC.g, 152, 15);
    EXPECT_GE(svgCpOut.r, 245); EXPECT_GE(svgCpOut.g, 245); EXPECT_GE(svgCpOut.b, 245);

    // 5. SVG <use href="#reusable" x="176" y="20"> -> global (184..224, 96..136) green #2e7d32!
    auto svgUse = readRGB(qd, 204, 116);
    EXPECT_NEAR(svgUse.r, 46, 12); EXPECT_NEAR(svgUse.g, 125, 12); EXPECT_NEAR(svgUse.b, 50, 12);

    // 6. SVG <text> renders dark glyphs inside (236..305, 96..140)!
    EXPECT_GT(countNonWhiteRGB(qd, 236, 96, 305, 140), 10);
}

TEST_F(BrowserRenderingFixture, Rfc6265CookiesMultipartFormFetchHeadersAndClassicMacUA) {
    // 1. P0 Regression: Default User-Agent identifies MacWeb as a Classic Macintosh unconditionally!
    const std::string& ua = mac::HttpClient::userAgent();
    EXPECT_NE(ua.find("MacWeb/"), std::string::npos);
    EXPECT_NE(ua.find("Macintosh"), std::string::npos);

    // 2. RFC 6265 Cookie compliance: Domain, Path + longest-path ordering, Secure, Expires, Max-Age=0 deletion
    mac::HttpClient::clearCookies();
    mac::HttpClient::storeSetCookie("https://sub.example.com/app/sub/page",
                                    "root=1; Domain=example.com; Path=/; Max-Age=3600");
    mac::HttpClient::storeSetCookie("https://sub.example.com/app/sub/page",
                                    "deep=2; Path=/app/sub; Expires=Wed, 21 Oct 2037 07:28:00 GMT");
    mac::HttpClient::storeSetCookie("https://sub.example.com/app/sub/page",
                                    "sec=secret; Path=/; Secure");
    mac::HttpClient::storeSetCookie("https://sub.example.com/app/sub/page",
                                    "expired=no; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT");
    // Cross-domain & bare TLD Domain attributes must be rejected!
    mac::HttpClient::storeSetCookie("https://evil.org/", "hijack=bad; Domain=example.com; Path=/");
    mac::HttpClient::storeSetCookie("https://sub.example.com/", "tld=bad; Domain=com; Path=/");

    std::string httpsHdr = mac::HttpClient::cookieHeaderForUrl("https://sub.example.com/app/sub/item");
    EXPECT_NE(httpsHdr.find("deep=2"), std::string::npos);
    EXPECT_NE(httpsHdr.find("root=1"), std::string::npos);
    EXPECT_NE(httpsHdr.find("sec=secret"), std::string::npos);
    EXPECT_EQ(httpsHdr.find("expired="), std::string::npos);
    EXPECT_EQ(httpsHdr.find("hijack="), std::string::npos);
    EXPECT_EQ(httpsHdr.find("tld="), std::string::npos);
    // RFC 6265 §5.4: longer Path (/app/sub) serialized before shorter Path (/)
    EXPECT_LT(httpsHdr.find("deep=2"), httpsHdr.find("root=1"));

    // Secure cookie withheld on http://
    std::string httpHdr = mac::HttpClient::cookieHeaderForUrl("http://sub.example.com/app/sub/item");
    EXPECT_EQ(httpHdr.find("sec=secret"), std::string::npos);
    EXPECT_NE(httpHdr.find("root=1"), std::string::npos);

    // Path scoping: /other must not receive /app/sub cookie
    std::string otherPath = mac::HttpClient::cookieHeaderForUrl("https://sub.example.com/other");
    EXPECT_EQ(otherPath.find("deep=2"), std::string::npos);
    EXPECT_NE(otherPath.find("root=1"), std::string::npos);

    // Max-Age=0 deletes existing cookie immediately (and overrides future Expires!)
    mac::HttpClient::storeSetCookie("https://sub.example.com/app/sub/page",
                                    "root=gone; Domain=example.com; Path=/; Expires=Wed, 21 Oct 2037 07:28:00 GMT; Max-Age=0");
    std::string afterDel = mac::HttpClient::cookieHeaderForUrl("https://sub.example.com/app/sub/item");
    EXPECT_EQ(afterDel.find("root="), std::string::npos);
    mac::HttpClient::clearCookies();

    // 3. multipart/form-data form encoding + Fetch API Headers/FormData/JSON
    mac::WebEngine web(qd);
    web.loadHtml("about:mpform",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;'>"
        "<form action='about:mp_target' method='post' enctype='multipart/form-data'>"
        "<input id='f1' type='text' name='title' value='Classic Mac'>"
        "<input type='hidden' name='mode' value='sprint4'>"
        "<input type='submit' value='Upload'>"
        "</form>"
        "<script>\n"
        "var h = new Headers({ 'X-MacWeb': '7.5.5', 'Accept': 'application/json' });\n"
        "window.hdrTest = h.get('x-macweb') + '|' + h.has('accept');\n"
        "var fd = new FormData(); fd.append('k1', 'v1'); fd.append('k1', 'v1b'); fd.append('k2', 'hello world');\n"
        "window.fdTest = fd.get('k1') + '|' + fd.get('k2') + '|' + fd.getAll('k1').join(',') + '|' + fd.has('k2');\n"
        "fetch('data:application/json,%7B%22ok%22%3Atrue%2C%22ver%22%3A755%7D').then(function(r) {\n"
        "  window.fetchCt = r.headers.get('content-type');\n"
        "  return r.json();\n"
        "}).then(function(j) { window.fetchJson = j.ok + ':' + j.ver; });\n"
        "</script></body></html>", true);
    web.render(vp, false);

    EXPECT_EQ(web.evalConsole("window.hdrTest"), "7.5.5|true");
    EXPECT_EQ(web.evalConsole("window.fdTest"), "v1|hello world|v1,v1b|true");
    EXPECT_EQ(web.evalConsole("window.fetchCt"), "application/json");
    EXPECT_EQ(web.evalConsole("window.fetchJson"), "true:755");

    // Focus input & press Enter to submit multipart/form-data form!
    EXPECT_TRUE(web.handleClick(40, 20, vp, false));
    EXPECT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.handleKeyDown('\r', false, false));
    EXPECT_EQ(web.lastPostContentType().rfind("multipart/form-data; boundary=", 0), 0u);
    EXPECT_NE(web.lastPostBody().find("Content-Disposition: form-data; name=\"title\""), std::string::npos);
    EXPECT_NE(web.lastPostBody().find("Classic Mac"), std::string::npos);
    EXPECT_NE(web.lastPostBody().find("Content-Disposition: form-data; name=\"mode\""), std::string::npos);
    EXPECT_NE(web.lastPostBody().find("sprint4"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, Css3MathMinMaxClampAspectRatioAndInsetBoxShadow) {
    mac::WebEngine web(qd);
    // Viewport is 640x480:
    //   min(90%, 240px)          -> 240px
    //   max(80px, 10vw)          -> max(80, 64) = 80px
    //   clamp(40px, 50vw, 180px) -> clamp(40, 320, 180) = 180px
    //   aspect-ratio: 16 / 9 on width 160px -> height 90px
    //   aspect-ratio: 1 / 1  on width 64px <img> -> height 64px
    const std::string svgSq =
        "data:image/svg+xml,%3Csvg%20xmlns%3D%27http%3A%2F%2Fwww.w3.org%2F2000%2Fsvg%27%20width%3D%27200%27%20height%3D%27100%27%20preserveAspectRatio%3D%27none%27%3E"
        "%3Crect%20width%3D%27200%27%20height%3D%27100%27%20fill%3D%27%2300897b%27%2F%3E%3C%2Fsvg%3E";

    web.loadHtml("about:css3_s5_math",
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 8px; background: #ffffff; }"
        ".b1 { width: min(90%, 240px); height: 24px; background: #1e88e5; margin-bottom: 6px; }"
        ".b2 { width: max(80px, 10vw); height: 24px; background: #43a047; margin-bottom: 6px; }"
        ".b3 { width: clamp(40px, 50vw, 180px); height: 24px; background: #fb8c00; margin-bottom: 10px; }"
        ".ar-row { display: flex; gap: 12px; align-items: flex-start; }"
        ".ar-box { width: 160px; aspect-ratio: 16 / 9; background: #6a1b9a; }"
        ".ar-img { width: 64px; aspect-ratio: 1 / 1; display: block; background: #00897b; }"
        ".in-sh { width: 100px; height: 80px; background: #ffffff; box-shadow: inset 10px 10px 0px #d32f2f; }"
        "</style></head><body>"
        "<div class='b1'></div>"
        "<div class='b2'></div>"
        "<div class='b3'></div>"
        "<div class='ar-row'>"
        "<div class='ar-box'></div>"
        "<img class='ar-img' src=\"" + svgSq + "\">"
        "<div class='in-sh'></div>"
        "</div></body></html>", false);
    web.render(vp, false);

    // 1. min(90%, 240px) = 240px at x=8..248, y=8..32
    EXPECT_NEAR(readRGB(qd, 240, 20).b, 229, 15);
    EXPECT_GE(readRGB(qd, 260, 20).r, 245); // white past 248px!

    // 2. max(80px, 10vw) = 80px at x=8..88, y=38..62
    EXPECT_NEAR(readRGB(qd, 80, 50).g, 160, 15);
    EXPECT_GE(readRGB(qd, 100, 50).r, 245); // white past 88px!

    // 3. clamp(40px, 50vw, 180px) = 180px at x=8..188, y=68..92
    EXPECT_NEAR(readRGB(qd, 180, 80).r, 251, 15);
    EXPECT_GE(readRGB(qd, 200, 80).r, 245);
    EXPECT_GE(readRGB(qd, 200, 80).b, 245);

    // 4. aspect-ratio: 16 / 9 on 160px box -> 90px tall (y=102..192)
    EXPECT_NEAR(readRGB(qd, 80, 184).r, 106, 15);
    EXPECT_NEAR(readRGB(qd, 80, 184).b, 154, 15);
    EXPECT_GE(readRGB(qd, 80, 202).r, 245); // white below 192px!

    // 5. aspect-ratio: 1 / 1 on 64px <img> -> 64px tall (x=180..244, y=102..166)
    EXPECT_NEAR(readRGB(qd, 212, 160).g, 137, 15);
    EXPECT_GE(readRGB(qd, 212, 174).r, 245); // white below 166px!

    // 6. box-shadow: inset 10px 10px 0px #d32f2f (x=256..356, y=102..182):
    //    inner top-left (260, 106) is red, center (306, 142) is white, outside top-left (252, 106) is white!
    auto inEdge = readRGB(qd, 260, 106);
    auto inMid  = readRGB(qd, 306, 142);
    auto outSh  = readRGB(qd, 252, 106);
    EXPECT_NEAR(inEdge.r, 211, 15); EXPECT_LE(inEdge.g, 70);
    EXPECT_GE(inMid.r, 245); EXPECT_GE(inMid.g, 245); EXPECT_GE(inMid.b, 245);
    EXPECT_GE(outSh.r, 245); EXPECT_GE(outSh.g, 245); EXPECT_GE(outSh.b, 245);
}

TEST_F(BrowserRenderingFixture, Css3TextTransformLetterSpacingAndDecorationStyles) {
    mac::WebEngine web(qd);
    web.loadHtml("about:css3_s5_typo",
        "<!DOCTYPE html><html><head><style>"
        "body { margin: 0; padding: 10px; background: #ffffff; color: #111111; font-size: 16px; line-height: 28px; }"
        ".up { text-transform: uppercase; }"
        ".lo { text-transform: lowercase; }"
        ".cap { text-transform: capitalize; }"
        ".ls-norm { letter-spacing: 0px; }"
        ".ls-wide { letter-spacing: 8px; }"
        ".dec-wavy { text-decoration: underline wavy #e53935; }"
        ".dec-dash { text-decoration: underline dashed #1e88e5; }"
        ".dec-dot  { text-decoration: underline dotted #2e7d32; }"
        ".dec-dbl  { text-decoration: underline double #8e24aa; }"
        "</style></head><body>"
        "<div class='up'>classic mac</div>"
        "<div class='lo'>POWERPC</div>"
        "<div class='cap'>mac os seven</div>"
        "<div class='ls-norm'>MMMMMM</div>"
        "<div class='ls-wide'>MMMMMM</div>"
        "<div><span class='dec-wavy'>WavyRed</span> <span class='dec-dash'>DashBlue</span> "
        "<span class='dec-dot'>DotGreen</span> <span class='dec-dbl'>DoublePurp</span></div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. text-transform: uppercase / lowercase / capitalize
    web.selectAllText();
    std::string allTxt = web.selectedText();
    EXPECT_NE(allTxt.find("CLASSIC MAC"), std::string::npos);
    EXPECT_NE(allTxt.find("powerpc"), std::string::npos);
    EXPECT_NE(allTxt.find("Mac Os Seven"), std::string::npos);
    web.clearTextSelection();

    // 2. letter-spacing: 8px spreads "MMMMMM" at least 30px wider than letter-spacing: 0px!
    auto rightmostDarkX = [&](int y0, int y1) -> int {
        const uint8_t* fb = qd.colorFramebuffer();
        int w = qd.screenWidth();
        int maxX = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = 0; x < w; ++x) {
                size_t o = static_cast<size_t>((y * w + x) * 3);
                if (fb[o] < 180 || fb[o + 1] < 180 || fb[o + 2] < 180) {
                    if (x > maxX) maxX = x;
                }
            }
        }
        return maxX;
    };
    int normMaxX = rightmostDarkX(94, 122);
    int wideMaxX = rightmostDarkX(122, 150);
    EXPECT_GT(normMaxX, 40);
    EXPECT_GT(wideMaxX, normMaxX + 30) << "normMaxX=" << normMaxX << " wideMaxX=" << wideMaxX;

    // 3. text-decoration-color + wavy / dashed / dotted / double all paint their distinct colors!
    EXPECT_TRUE(hasRGBNear(qd, 8, 150, 500, 190, 229, 57, 53, 35));   // wavy red
    EXPECT_TRUE(hasRGBNear(qd, 8, 150, 500, 190, 30, 136, 229, 35));  // dashed blue
    EXPECT_TRUE(hasRGBNear(qd, 8, 150, 500, 190, 46, 125, 50, 35));   // dotted green
    EXPECT_TRUE(hasRGBNear(qd, 8, 150, 500, 190, 142, 36, 170, 35));  // double purple
}

TEST_F(BrowserRenderingFixture, Html5DatalistAutocompleteContentEditableAndSemantics) {
    mac::WebEngine web(qd);
    web.loadHtml("about:html5_s5",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;color:#111111;'>"
        "<form action='about:dl_done' method='get'>"
        "<input id='macIn' name='model' list='macList' type='text' style='width:180px;'>"
        "<datalist id='macList'>"
        "<option value='Macintosh 128K'>"
        "<option value='PowerBook G3'>"
        "<option value='iMac G3'>"
        "</datalist>"
        "</form>"
        "<div id='edBox' contenteditable='true' style='margin-top:8px;padding:6px;border:1px solid #999;width:240px;height:36px;'>Hello</div>"
        "<figure><figcaption>System 7.5.5 Caption</figcaption></figure>"
        "<blockquote>Classic Macintosh Quote</blockquote>"
        "<dl><dt>CPU</dt><dd>PowerPC 604</dd></dl>"
        "<p>Result: <output id='outVal'>42</output> on <time datetime='1996'>1996</time></p>"
        "<script>document.getElementById('outVal').value = '99';</script>"
        "</body></html>", true);
    web.render(vp, false);

    // 1. Focus <input list="macList">, type "g3", navigate with Down + Enter to pick "PowerBook G3"!
    EXPECT_TRUE(web.handleClick(60, 20, vp, false));
    EXPECT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.handleKeyDown('g', false, false));
    EXPECT_TRUE(web.handleKeyDown('3', false, false));
    web.render(vp, false); // opens & renders filtered <datalist> popup!
    EXPECT_TRUE(web.handleKeyDown(31, false, false)); // Down arrow highlights first match ("PowerBook G3")
    web.render(vp, false);
    // Highlighted dropdown row paints Mac blue (#2C5CC4)
    EXPECT_TRUE(hasRGBNear(qd, 10, 30, 220, 100, 44, 92, 196, 15));
    EXPECT_TRUE(web.handleKeyDown('\r', false, false)); // Enter selects "PowerBook G3" (does NOT submit yet!)
    EXPECT_EQ(web.copyFocusedInput(), "PowerBook G3");
    EXPECT_EQ(web.currentUrl(), "about:html5_s5");

    // 2. Click contenteditable="true" box, type " Mac", backspace, type "OS" -> live inline editing!
    bool clickedEd = false;
    for (int y = 46; y <= 96 && !clickedEd; y += 6) {
        web.blurFocusedInput();
        if (web.handleClick(60, y, vp, false) && web.hasFocusedInput() && web.copyFocusedInput() == "Hello") {
            clickedEd = true;
        }
    }
    EXPECT_TRUE(clickedEd);
    web.handleKeyDown(' ', false, false);
    web.handleKeyDown('M', false, false);
    web.handleKeyDown('a', false, false);
    web.handleKeyDown('c', false, false);
    web.handleKeyDown(8, false, false); // Backspace deletes 'c'
    web.handleKeyDown('O', false, false);
    web.handleKeyDown('S', false, false);
    EXPECT_EQ(web.copyFocusedInput(), "Hello MaOS");
    EXPECT_EQ(web.evalConsole("document.getElementById('edBox').textContent"), "Hello MaOS");
    web.render(vp, false);
    // Blue focus outline (#1a73e8) painted around active contenteditable box
    EXPECT_TRUE(hasRGBNear(qd, 4, 36, 270, 110, 26, 115, 232, 15));

    // 3. Semantic elements (<figure>/<figcaption>, <blockquote> left border, <dl>/<dt>/<dd>, <output> value, <time>)
    web.blurFocusedInput();
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 90, 60, 260, 107, 127, 163, 20)); // blockquote left border #6b7fa3
    web.selectAllText();
    std::string bodyTxt = web.selectedText();
    EXPECT_NE(bodyTxt.find("System 7.5.5 Caption"), std::string::npos);
    EXPECT_NE(bodyTxt.find("Classic Macintosh Quote"), std::string::npos);
    EXPECT_NE(bodyTxt.find("PowerPC 604"), std::string::npos);
    EXPECT_NE(bodyTxt.find("99"), std::string::npos);
    EXPECT_NE(bodyTxt.find("1996"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, QuickJsSprint5UrlDomParserEventsClosestCloneMicrotaskPerf) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/app/start",
        "<!DOCTYPE html><html><body>"
        "<section id='outer' class='card hero' data-role='main'>"
        "  <div id='mid'><button id='btn' class='act'>Go</button></div>"
        "</section>"
        "<script>\n"
        "window.s5 = {};\n"
        "// 1. Spec-compliant URL & live-synced URLSearchParams\n"
        "var u = new URL('../docs/guide.html?a=1&b=2#intro', 'https://classic.example:8080/apps/macweb/index.html');\n"
        "u.searchParams.set('b', '99');\n"
        "u.searchParams.append('tag', 'ppc');\n"
        "u.searchParams.delete('a');\n"
        "u.hash = '#top';\n"
        "window.s5.urlHref = u.href;\n"
        "window.s5.urlParts = [u.protocol, u.hostname, u.port, u.pathname, u.search, u.hash, u.searchParams.get('b'), u.searchParams.get('tag')].join('|');\n"
        "// 2. DOMParser parseFromString('text/html')\n"
        "var pdoc = new DOMParser().parseFromString('<article id=\"art\"><h2 class=\"ttl\">Mac OS</h2><p data-v=\"755\">Hello &amp; World</p></article>', 'text/html');\n"
        "window.s5.dpTitle = pdoc.querySelector('article > h2.ttl').textContent;\n"
        "window.s5.dpBody = pdoc.querySelector('p[data-v=\"755\"]').textContent;\n"
        "window.s5.dpCount = pdoc.querySelectorAll('.ttl, p').length;\n"
        "// 3. Event / CustomEvent bubbling + closest() + matches() + insertAdjacentHTML()\n"
        "var btn = document.getElementById('btn');\n"
        "var mid = document.getElementById('mid');\n"
        "var outer = document.getElementById('outer');\n"
        "window.s5.matchesOk = btn.matches('button#btn.act') && !btn.matches('.missing');\n"
        "window.s5.closestId = btn.closest('.card[data-role=\"main\"]').id;\n"
        "var log = [];\n"
        "btn.addEventListener('ping', function(e) { log.push('btn:' + e.detail.n + ':' + e.eventPhase); });\n"
        "mid.addEventListener('ping', function(e) { log.push('mid:' + e.target.id + ':' + e.eventPhase); });\n"
        "outer.addEventListener('ping', function(e) { log.push('outer'); e.stopPropagation(); });\n"
        "document.addEventListener('ping', function() { log.push('doc-should-not-run'); });\n"
        "btn.dispatchEvent(new CustomEvent('ping', { bubbles: true, cancelable: true, detail: { n: 755 } }));\n"
        "window.s5.bubbleLog = log.join(',');\n"
        "mid.insertAdjacentHTML('beforeend', '<span id=\"added\">Extra</span>');\n"
        "window.s5.adjHtml = mid.innerHTML;\n"
        "// 4. atob / btoa\n"
        "window.s5.b64 = btoa('MacWeb 7.5.5') + '|' + atob('TWFjV2ViIDcuNS41');\n"
        "// 5. structuredClone with Date, Uint8Array, Map, Set & circular reference\n"
        "var orig = { d: new Date(1700000000000), bytes: new Uint8Array([1, 2, 3]), m: new Map([['k', 7]]), s: new Set([9]) };\n"
        "orig.self = orig;\n"
        "var copy = structuredClone(orig);\n"
        "copy.bytes[0] = 99; copy.m.set('k', 42);\n"
        "window.s5.cloneOk = (copy !== orig) && (copy.self === copy) && (copy.d.getTime() === 1700000000000) && (orig.bytes[0] === 1) && (orig.m.get('k') === 7) && copy.s.has(9);\n"
        "// 6. queueMicrotask ordering before setTimeout(0) + performance.now()\n"
        "window.s5.order = [];\n"
        "setTimeout(function() { window.s5.order.push('timeout'); }, 0);\n"
        "queueMicrotask(function() { window.s5.order.push('microtask'); });\n"
        "window.s5.order.push('sync');\n"
        "var t0 = performance.now(); var t1 = performance.now();\n"
        "window.s5.perfOk = (typeof t0 === 'number' && t0 >= 0 && t1 >= t0);\n"
        "</script></body></html>", true);
    web.render(vp, false);

    EXPECT_EQ(web.evalConsole("window.s5.urlHref"), "https://classic.example:8080/apps/docs/guide.html?b=99&tag=ppc#top");
    EXPECT_EQ(web.evalConsole("window.s5.urlParts"), "https:|classic.example|8080|/apps/docs/guide.html|?b=99&tag=ppc|#top|99|ppc");
    EXPECT_EQ(web.evalConsole("window.s5.dpTitle"), "Mac OS");
    EXPECT_EQ(web.evalConsole("window.s5.dpBody"), "Hello & World");
    EXPECT_EQ(web.evalConsole("window.s5.dpCount"), "2");
    EXPECT_EQ(web.evalConsole("window.s5.matchesOk"), "true");
    EXPECT_EQ(web.evalConsole("window.s5.closestId"), "outer");
    EXPECT_EQ(web.evalConsole("window.s5.bubbleLog"), "btn:755:2,mid:btn:3,outer");
    EXPECT_NE(web.evalConsole("window.s5.adjHtml").find("Extra"), std::string::npos);
    EXPECT_EQ(web.evalConsole("window.s5.b64"), "TWFjV2ViIDcuNS41|MacWeb 7.5.5");
    EXPECT_EQ(web.evalConsole("window.s5.cloneOk"), "true");
    EXPECT_EQ(web.evalConsole("window.s5.order.join(',')"), "sync,microtask,timeout");
    EXPECT_EQ(web.evalConsole("window.s5.perfOk"), "true");
}

namespace {

std::string b64EncodeBytes(const std::vector<uint8_t>& in) {
    static const char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    int val = 0, valb = -6;
    for (uint8_t c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kTab[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kTab[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

void pushLE16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}
void pushLE32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
}
void pushFourCC(std::vector<uint8_t>& v, const char s[4]) {
    v.insert(v.end(), s, s + 4);
}

// Solid-color 24-bit BMP image decoded natively by stb_image inside AVI 00dc frames
std::vector<uint8_t> makeSolidBmp(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    int rowBytes = ((w * 3) + 3) & ~3;
    int imgSize = rowBytes * h;
    std::vector<uint8_t> out;
    out.reserve(54 + static_cast<size_t>(imgSize));
    out.push_back('B'); out.push_back('M');
    pushLE32(out, static_cast<uint32_t>(54 + imgSize));
    pushLE32(out, 0);
    pushLE32(out, 54);
    pushLE32(out, 40);
    pushLE32(out, static_cast<uint32_t>(w));
    pushLE32(out, static_cast<uint32_t>(h));
    pushLE16(out, 1);
    pushLE16(out, 24);
    pushLE32(out, 0);
    pushLE32(out, static_cast<uint32_t>(imgSize));
    pushLE32(out, 2835); pushLE32(out, 2835); pushLE32(out, 0); pushLE32(out, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            out.push_back(b); out.push_back(g); out.push_back(r);
        }
        for (int p = w * 3; p < rowBytes; ++p) out.push_back(0);
    }
    return out;
}

std::vector<uint8_t> makeTestWav(int sampleRate, int durationMs) {
    int numSamples = (sampleRate * durationMs) / 1000;
    std::vector<uint8_t> pcm;
    pcm.reserve(static_cast<size_t>(numSamples) * 2u);
    for (int i = 0; i < numSamples; ++i) {
        double t = static_cast<double>(i) / static_cast<double>(sampleRate);
        int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.14159265 * 440.0 * t) * 16000.0);
        pushLE16(pcm, static_cast<uint16_t>(s));
    }
    std::vector<uint8_t> wav;
    pushFourCC(wav, "RIFF");
    pushLE32(wav, static_cast<uint32_t>(36 + pcm.size()));
    pushFourCC(wav, "WAVE");
    pushFourCC(wav, "fmt ");
    pushLE32(wav, 16);
    pushLE16(wav, 1); // PCM
    pushLE16(wav, 1); // Mono
    pushLE32(wav, static_cast<uint32_t>(sampleRate));
    pushLE32(wav, static_cast<uint32_t>(sampleRate * 2));
    pushLE16(wav, 2);
    pushLE16(wav, 16);
    pushFourCC(wav, "data");
    pushLE32(wav, static_cast<uint32_t>(pcm.size()));
    wav.insert(wav.end(), pcm.begin(), pcm.end());
    return wav;
}

std::vector<uint8_t> makeTestAviWithAudio() {
    auto f0 = makeSolidBmp(32, 24, 229, 57, 53);   // Frame 0: Red
    auto f1 = makeSolidBmp(32, 24, 46, 125, 50);   // Frame 1: Green
    auto f2 = makeSolidBmp(32, 24, 30, 136, 229);  // Frame 2: Blue
    std::vector<uint8_t> audPcm;
    for (int i = 0; i < 4410; ++i) {
        double t = static_cast<double>(i) / 22050.0;
        int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.14159265 * 523.25 * t) * 18000.0);
        pushLE16(audPcm, static_cast<uint16_t>(s));
    }
    auto makeChunk = [](const char id[4], const std::vector<uint8_t>& payload) {
        std::vector<uint8_t> c;
        pushFourCC(c, id);
        pushLE32(c, static_cast<uint32_t>(payload.size()));
        c.insert(c.end(), payload.begin(), payload.end());
        if (payload.size() & 1u) c.push_back(0);
        return c;
    };
    auto makeList = [](const char listType[4], const std::vector<uint8_t>& body) {
        std::vector<uint8_t> l;
        pushFourCC(l, "LIST");
        pushLE32(l, static_cast<uint32_t>(4 + body.size()));
        pushFourCC(l, listType);
        l.insert(l.end(), body.begin(), body.end());
        return l;
    };

    // avih (56 bytes): 40000 us/frame = 25 fps (40ms per frame)
    std::vector<uint8_t> avih(56, 0);
    avih[0] = 0x40; avih[1] = 0x9C; // 40000 LE
    avih[16] = 3; // 3 frames
    avih[24] = 2; // 2 streams

    // Video strl (strh)
    std::vector<uint8_t> vstrh(56, 0);
    std::memcpy(vstrh.data(), "vids", 4);
    vstrh[20] = 1; // scale=1
    vstrh[24] = 25; // rate=25 fps
    auto vstrl = makeList("strl", makeChunk("strh", vstrh));

    // Audio strl (strh + strf WAVEFORMATEX 16-bit 22050Hz mono)
    std::vector<uint8_t> astrh(56, 0);
    std::memcpy(astrh.data(), "auds", 4);
    std::vector<uint8_t> astrf;
    pushLE16(astrf, 1); pushLE16(astrf, 1); pushLE32(astrf, 22050); pushLE32(astrf, 44100);
    pushLE16(astrf, 2); pushLE16(astrf, 16);
    std::vector<uint8_t> astrlBody = makeChunk("strh", astrh);
    auto astrfChunk = makeChunk("strf", astrf);
    astrlBody.insert(astrlBody.end(), astrfChunk.begin(), astrfChunk.end());
    auto astrl = makeList("strl", astrlBody);

    std::vector<uint8_t> hdrlBody = makeChunk("avih", avih);
    hdrlBody.insert(hdrlBody.end(), vstrl.begin(), vstrl.end());
    hdrlBody.insert(hdrlBody.end(), astrl.begin(), astrl.end());
    auto hdrl = makeList("hdrl", hdrlBody);

    std::vector<uint8_t> moviBody;
    for (const auto& ch : {makeChunk("00dc", f0), makeChunk("01wb", audPcm),
                           makeChunk("00dc", f1), makeChunk("00dc", f2)}) {
        moviBody.insert(moviBody.end(), ch.begin(), ch.end());
    }
    auto movi = makeList("movi", moviBody);

    std::vector<uint8_t> avi;
    pushFourCC(avi, "RIFF");
    pushLE32(avi, static_cast<uint32_t>(4 + hdrl.size() + movi.size()));
    pushFourCC(avi, "AVI ");
    avi.insert(avi.end(), hdrl.begin(), hdrl.end());
    avi.insert(avi.end(), movi.begin(), movi.end());
    return avi;
}

// Genuine 2-frame GIF89a (Frame 0: pure Red 30ms, Frame 1: pure Blue 30ms) with valid 3-bit LZW stream
std::vector<uint8_t> makeTwoFrameAnimatedGif(int w, int h) {
    std::vector<uint8_t> g;
    const char hdr[] = "GIF89a";
    g.insert(g.end(), hdr, hdr + 6);
    pushLE16(g, static_cast<uint16_t>(w));
    pushLE16(g, static_cast<uint16_t>(h));
    g.push_back(0x91); // GCT flag=1, 4 colors (2^(1+1))
    g.push_back(0); g.push_back(0);
    // Global Color Table: 0=Red, 1=Blue, 2=Green, 3=White
    const uint8_t gct[12] = {255,0,0,  0,0,255,  0,255,0,  255,255,255};
    g.insert(g.end(), gct, gct + 12);
    // NETSCAPE2.0 infinite loop extension
    const uint8_t loopExt[] = {0x21,0xFF,0x0B,'N','E','T','S','C','A','P','E','2','.','0',0x03,0x01,0x00,0x00,0x00};
    g.insert(g.end(), loopExt, loopExt + sizeof(loopExt));

    auto appendFrame = [&](uint8_t colorIdx, uint16_t delayCs) {
        // Graphic Control Extension (delay in centiseconds)
        g.push_back(0x21); g.push_back(0xF9); g.push_back(0x04);
        g.push_back(0x04); // dispose=none
        pushLE16(g, delayCs);
        g.push_back(0x00); g.push_back(0x00);
        // Image Descriptor
        g.push_back(0x2C);
        pushLE16(g, 0); pushLE16(g, 0);
        pushLE16(g, static_cast<uint16_t>(w)); pushLE16(g, static_cast<uint16_t>(h));
        g.push_back(0x00);
        // LZW stream (minCodeSize=2, Clear=4, EOI=5; emit Clear + 2 pixels repeatedly so code width stays strictly 3 bits)
        g.push_back(0x02);
        std::vector<uint8_t> bits;
        uint32_t acc = 0; int nbits = 0;
        auto push3 = [&](uint32_t code) {
            acc |= (code << nbits);
            nbits += 3;
            while (nbits >= 8) { bits.push_back(static_cast<uint8_t>(acc & 0xFF)); acc >>= 8; nbits -= 8; }
        };
        int rem = w * h;
        while (rem > 0) {
            push3(4); // Clear
            int take = std::min(2, rem);
            for (int k = 0; k < take; ++k) push3(colorIdx);
            rem -= take;
        }
        push3(5); // EOI
        if (nbits > 0) bits.push_back(static_cast<uint8_t>(acc & 0xFF));
        size_t off = 0;
        while (off < bits.size()) {
            size_t blk = std::min<size_t>(255u, bits.size() - off);
            g.push_back(static_cast<uint8_t>(blk));
            g.insert(g.end(), bits.begin() + static_cast<ptrdiff_t>(off),
                     bits.begin() + static_cast<ptrdiff_t>(off + blk));
            off += blk;
        }
        g.push_back(0x00); // block terminator
    };
    appendFrame(0, 3); // Frame 0: Red, 30ms
    appendFrame(1, 3); // Frame 1: Blue, 30ms
    g.push_back(0x3B); // GIF trailer
    return g;
}

} // namespace

TEST_F(BrowserRenderingFixture, ZeroBloatBuiltinAviMjpegVideoAndPcmAudioPlayback) {
    auto avi = makeTestAviWithAudio();
    std::string uri = "data:video/x-msvideo;base64," + b64EncodeBytes(avi);

    mac::WebEngine web(qd);
    size_t pcmSamplesReceived = 0;
    int64_t pcmAbsEnergy = 0;
    int pcmRate = 0, pcmCh = 0;
    web.onAudioPcm = [&](const int16_t* samples, size_t count, int rate, int ch) {
        pcmSamplesReceived += count;
        pcmRate = rate;
        pcmCh = ch;
        for (size_t i = 0; i < count; ++i) pcmAbsEnergy += std::abs(samples[i]);
    };

    web.loadHtml("about:avi_test",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<video width='160' height='120' src=\"" + uri + "\"></video>"
        "</body></html>", false);
    web.render(vp, false);
    EXPECT_EQ(web.mediaElementCount(), 1);

    // 1. Start playback -> frame 0 (Red #e53935) decodes immediately with zero ffmpeg dependency!
    EXPECT_TRUE(web.playFirstVideo(500));
    web.render(vp, false);
    auto f0Pix = readRGB(qd, 88, 44);
    EXPECT_NEAR(f0Pix.r, 229, 18);
    EXPECT_LE(f0Pix.g, 90);
    EXPECT_LE(f0Pix.b, 90);

    // 2. Advance wall-clock past frame 0 (40ms) -> WebEngine::poll() advances to Green/Blue frame AND emits PCM audio!
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    EXPECT_TRUE(web.poll());
    web.render(vp, false);
    auto f1Pix = readRGB(qd, 88, 44);
    EXPECT_TRUE(f1Pix.g > f1Pix.r || f1Pix.b > f1Pix.r)
        << "Expected frame advance off Red, got rgb=(" << int(f1Pix.r) << "," << int(f1Pix.g) << "," << int(f1Pix.b) << ")";

    // 3. Synchronized stereo 44100 Hz PCM audio emitted via onAudioPcm!
    EXPECT_GT(pcmSamplesReceived, 0u);
    EXPECT_GT(pcmAbsEnergy, 0);
    EXPECT_EQ(pcmRate, 44100);
    EXPECT_EQ(pcmCh, 2);

    web.stopAllMedia();
}

TEST_F(BrowserRenderingFixture, ZeroBloatBuiltinWavAudioPlayerAndAnimatedGifPlayback) {
    auto wav = makeTestWav(22050, 250);
    auto gif = makeTwoFrameAnimatedGif(16, 16);
    std::string wavUri = "data:audio/wav;base64," + b64EncodeBytes(wav);
    std::string gifUri = "data:image/gif;base64," + b64EncodeBytes(gif);

    mac::WebEngine web(qd);
    size_t audioSamples = 0;
    int64_t audioEnergy = 0;
    web.onAudioPcm = [&](const int16_t* samples, size_t count, int, int) {
        audioSamples += count;
        for (size_t i = 0; i < count; ++i) audioEnergy += std::abs(samples[i]);
    };

    web.loadHtml("about:wav_gif_test",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;'>"
        "<div style='margin-bottom:10px;'><audio src=\"" + wavUri + "\"></audio></div>"
        "<img width='64' height='64' style='display:block;' src=\"" + gifUri + "\">"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Animated GIF starts on Frame 0 (Red: x=10..74, y=64..128)
    auto gifF0 = readRGB(qd, 42, 92);
    EXPECT_GE(gifF0.r, 220); EXPECT_LE(gifF0.b, 30);

    // 2. Click <audio> Play button -> decodes WAV & emits stereo PCM samples!
    EXPECT_TRUE(web.handleClick(28, 30, vp, false));
    std::this_thread::sleep_for(std::chrono::milliseconds(45));
    EXPECT_TRUE(web.poll());
    EXPECT_GT(audioSamples, 0u);
    EXPECT_GT(audioEnergy, 0);

    // 3. Re-render after >=30ms GIF frame delay -> Frame 1 (Blue) now displayed!
    web.render(vp, false);
    auto gifF1 = readRGB(qd, 42, 92);
    EXPECT_GE(gifF1.b, 220); EXPECT_LE(gifF1.r, 30);

    web.stopAllMedia();
}

TEST_F(BrowserRenderingFixture, CssCustomPropertiesVarFallbackLiveSetPropertyAndGridAreasPlaceItems) {
    mac::WebEngine web(qd);
    web.loadHtml("about:css_vars_grid",
        "<!DOCTYPE html><html><head><style>"
        ":root { --brand: #1e88e5; }"
        "body { margin: 0; padding: 8px; background: #ffffff; }"
        ".theme-box { width: 120px; height: 40px; background: var(--brand); margin-bottom: 8px; }"
        ".fallback-box { width: 120px; height: 40px; background: var(--unset-var, #fb8c00); margin-bottom: 8px; }"
        ".grid-demo {"
        "  display: grid;"
        "  width: 240px;"
        "  grid-template-columns: 100px 120px;"
        "  grid-template-rows: 40px 80px;"
        "  grid-template-areas: 'hdr hdr' 'nav main';"
        "  row-gap: 10px; column-gap: 20px;"
        "  place-items: center;"
        "  background: #f0f0f0;"
        "}"
        ".g-hdr { grid-area: hdr; width: 200px; height: 30px; background: #2e7d32; }"
        ".g-nav { grid-area: nav; width: 40px; height: 30px; background: #8e24aa; }"
        ".g-main { grid-area: main; width: 50px; height: 30px; background: #d32f2f; }"
        "</style></head><body>"
        "<div id='tbox' class='theme-box'></div>"
        "<div class='fallback-box'></div>"
        "<div class='grid-demo'><div class='g-hdr'></div><div class='g-nav'></div><div class='g-main'></div></div>"
        "</body></html>", true);
    web.render(vp, false);

    // 1. :root --brand resolves to blue (#1e88e5), fallback resolves to orange (#fb8c00)
    auto tBlue = readRGB(qd, 60, 28);
    EXPECT_NEAR(tBlue.b, 229, 15); EXPECT_LE(tBlue.r, 60);
    auto fOrg = readRGB(qd, 60, 76);
    EXPECT_NEAR(fOrg.r, 251, 15); EXPECT_NEAR(fOrg.g, 140, 15);
    EXPECT_EQ(web.evalConsole("getComputedStyle(document.getElementById('tbox')).getPropertyValue('--brand')"), "#1e88e5");

    // 2. Live JS setProperty('--brand', '#d32f2f') updates :root and re-renders .theme-box RED!
    web.evalConsole("document.documentElement.style.setProperty('--brand', '#d32f2f')");
    EXPECT_EQ(web.evalConsole("getComputedStyle(document.getElementById('tbox')).getPropertyValue('--brand')"), "#d32f2f");
    web.render(vp, false);
    auto tRed = readRGB(qd, 60, 28);
    EXPECT_NEAR(tRed.r, 211, 15); EXPECT_LE(tRed.b, 70);

    // 3. CSS Grid grid-template-areas + row-gap(10px) + column-gap(20px) + place-items: center!
    // Grid starts at (8, 104):
    //   hdr centered in row 0 (y=104..144) -> center (128, 124) is green (#2e7d32)
    //   row-gap (y=144..154) is #f0f0f0 gray
    //   nav (40x30) centered inside 100x80 cell (x=8..108, y=154..234) -> center (58, 194) is purple (#8e24aa), corner (14, 160) is #f0f0f0!
    //   column-gap (x=108..128) is #f0f0f0 gray
    //   main (50x30) centered inside 120x80 cell (x=128..248, y=154..234) -> center (188, 194) is red (#d32f2f)!
    EXPECT_NEAR(readRGB(qd, 128, 124).g, 125, 15);
    EXPECT_NEAR(readRGB(qd, 58, 194).r, 142, 15); EXPECT_NEAR(readRGB(qd, 58, 194).b, 170, 15);
    EXPECT_NEAR(readRGB(qd, 14, 160).r, 240, 10); // centered away from cell corner!
    EXPECT_NEAR(readRGB(qd, 118, 194).r, 240, 10); // column-gap!
    EXPECT_NEAR(readRGB(qd, 188, 194).r, 211, 15); EXPECT_LE(readRGB(qd, 188, 194).g, 70);
}

TEST_F(BrowserRenderingFixture, QuickJsLiveRequestAnimationFrameCancelAndIntersectionObserver) {
    mac::WebEngine web(qd);
    web.loadHtml("about:raf_io_s6",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<div id='visBox' style='width:120px;height:40px;background:#1e88e5;'>Visible</div>"
        "<div id='hidBox' style='display:none;width:120px;height:40px;'>Hidden</div>"
        "<div id='rafCounter'>0</div>"
        "<script>\n"
        "window.rafFrames = 0;\n"
        "window.cancelledRan = false;\n"
        "var badId = requestAnimationFrame(function() { window.cancelledRan = true; });\n"
        "cancelAnimationFrame(badId);\n"
        "function tick(ts) {\n"
        "  window.rafFrames++;\n"
        "  window.lastRafTs = ts;\n"
        "  document.getElementById('rafCounter').textContent = 'Frame ' + window.rafFrames;\n"
        "  if (window.rafFrames < 3) requestAnimationFrame(tick);\n"
        "}\n"
        "requestAnimationFrame(tick);\n"
        "window.ioLog = {};\n"
        "var io = new IntersectionObserver(function(entries) {\n"
        "  entries.forEach(function(e) {\n"
        "    window.ioLog[e.target.id] = e.isIntersecting + ':' + (e.intersectionRatio > 0) + ':' + e.boundingClientRect.width;\n"
        "  });\n"
        "});\n"
        "io.observe(document.getElementById('visBox'));\n"
        "io.observe(document.getElementById('hidBox'));\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Frame 1 ran on initial lifecycle pump and cancelled rAF never executed
    EXPECT_EQ(web.evalConsole("window.cancelledRan"), "false");
    EXPECT_EQ(web.evalConsole("window.rafFrames"), "1");

    // 2. WebEngine::poll() advances live requestAnimationFrame loop to Frame 2!
    std::this_thread::sleep_for(std::chrono::milliseconds(22));
    EXPECT_TRUE(web.poll());
    EXPECT_EQ(web.evalConsole("window.rafFrames"), "2");
    EXPECT_EQ(web.evalConsole("document.getElementById('rafCounter').textContent"), "Frame 2");

    // 3. IntersectionObserver delivered real visibility & ratio entries!
    EXPECT_EQ(web.evalConsole("window.ioLog.visBox"), "true:true:120");
    EXPECT_EQ(web.evalConsole("window.ioLog.hidBox"), "false:false:120");
}

TEST_F(BrowserRenderingFixture, TextInputHighlightingToolboxHtmlInputTextareaAndContentEditable) {
    // 1. mac_toolbox_ui::TERec single-line & multi-line highlighting (drag, double-click, Shift+Arrows, Cut/Copy/Paste, soft-blue pixels)
    {
        using namespace mac::toolbox_ui;
        qd.clearScreen(false);
        mac::MacRect r{10, 10, 32, 260};
        auto te = TENew(r, r, false, false);
        TESetText(te, "Hello Classic MacWeb");
        TEActivate(te);

        // Double-click inside "Classic" selects the word!
        int classicX = r.left + 5 + mac::BitmapFonts::stringWidth(mac::FONT_GENEVA, "Hello Cla");
        TEDoubleClick(te, static_cast<int16_t>(classicX), 20);
        EXPECT_EQ(TEGetSelectedText(te), "Classic");
        EXPECT_EQ(TECopy(te), "Classic");

        TEUpdate(qd, te);
        // Soft-blue Mac OS 7.5.5 selection fill {176, 210, 255} painted inside TERec!
        EXPECT_TRUE(hasRGBNear(qd, 14, 12, 256, 30, 176, 210, 255, 10));

        // Drag-select from start to after "Hello"
        TEClick(te, static_cast<int16_t>(r.left + 5), 20);
        int helloEndX = r.left + 5 + mac::BitmapFonts::stringWidth(mac::FONT_GENEVA, "Hello");
        TEDragSelect(te, static_cast<int16_t>(helloEndX), 20);
        EXPECT_EQ(TEGetSelectedText(te), "Hello");

        // Shift+Right extends selection by 1 char (' '), then TECut cuts ONLY the selected substring!
        EXPECT_TRUE(TEKey(te, 29, true));
        EXPECT_EQ(TEGetSelectedText(te), "Hello ");
        EXPECT_EQ(TECut(te), "Hello ");
        EXPECT_EQ(TEGetText(te), "Classic MacWeb");

        // Shift+End selects rest, TEPaste replaces selection!
        EXPECT_TRUE(TEKey(te, 4, true));
        EXPECT_EQ(TEGetSelectedText(te), "Classic MacWeb");
        EXPECT_TRUE(TEPaste(te, "System 7.5.5"));
        EXPECT_EQ(TEGetText(te), "System 7.5.5");

        // Multiline TERec Shift+Left + highlight fill
        qd.clearScreen(false);
        mac::MacRect mr{40, 10, 100, 220};
        auto mte = TENew(mr, mr, true, false);
        TESetText(mte, "Line1\nLine2");
        TEActivate(mte);
        EXPECT_TRUE(TEKey(mte, 28, true));
        EXPECT_TRUE(TEKey(mte, 28, true));
        EXPECT_EQ(TEGetSelectedText(mte), "e2");
        TEUpdate(qd, mte);
        EXPECT_TRUE(hasRGBNear(qd, 14, 42, 216, 98, 176, 210, 255, 10));
    }

    // 2. HTML <input> (author CSS styled!), <textarea>, and contenteditable="true" in WebEngine
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/inputs",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;color:#111111;'>"
        "<input id='q' type='text' value='Hello Classic Mac' style='width:260px;height:28px;border:1px solid #888;border-radius:6px;background:#fff;color:#111;font-size:14px;'><br>"
        "<textarea id='ta' rows='3' cols='30' style='margin-top:8px;width:260px;height:68px;'>Alpha Beta\nGamma Delta</textarea><br>"
        "<div id='ce' contenteditable='true' style='margin-top:8px;padding:4px;border:1px solid #999;width:260px;height:30px;'>Editable Note</div>"
        "<p>Static Paragraph Outside Inputs</p>"
        "</body></html>", true);
    web.render(vp, false);

    // 2a. Drag-select inside styled <input>, verify soft-blue highlight pixels + selectedText() + copyFocusedInput()!
    EXPECT_TRUE(web.beginTextSelection(16, 24, vp, false, false));
    EXPECT_TRUE(web.isSelectingText());
    EXPECT_TRUE(web.updateTextSelection(62, 24));
    web.endTextSelection();
    EXPECT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.hasTextSelection());
    std::string dragged = web.selectedText();
    EXPECT_FALSE(dragged.empty());
    EXPECT_EQ(web.copyFocusedInput(), dragged);
    EXPECT_LT(dragged.size(), std::string("Hello Classic Mac").size());
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 12, 266, 36, 176, 210, 255, 10));

    // 2b. Double-click word selection inside <input> selects a single word!
    EXPECT_TRUE(web.beginTextSelection(24, 24, vp, false, true));
    EXPECT_EQ(web.selectedText(), "Hello");
    EXPECT_EQ(web.copyFocusedInput(), "Hello");

    // 2c. Cmd+A (selectAllText) selects ONLY the focused <input>, NOT the static paragraph!
    web.selectAllText();
    EXPECT_EQ(web.selectedText(), "Hello Classic Mac");
    EXPECT_EQ(web.copyFocusedInput(), "Hello Classic Mac");
    // Cut selected word via Shift+Left + cutFocusedInput()
    EXPECT_TRUE(web.handleKeyDown(29, false, false)); // Right collapses to end
    EXPECT_FALSE(web.hasTextSelection());
    EXPECT_TRUE(web.handleKeyDown(28, true, false)); // Shift+Left -> 'c'
    EXPECT_TRUE(web.handleKeyDown(28, true, false)); // Shift+Left -> 'a'
    EXPECT_TRUE(web.handleKeyDown(28, true, false)); // Shift+Left -> 'M'
    EXPECT_EQ(web.selectedText(), "Mac");
    EXPECT_EQ(web.cutFocusedInput(), "Mac");
    EXPECT_EQ(web.copyFocusedInput(), "Hello Classic ");
    // Cmd+A via handleKeyDown + paste replaces entire input cleanly
    EXPECT_TRUE(web.handleKeyDown('a', false, true));
    EXPECT_EQ(web.selectedText(), "Hello Classic ");
    EXPECT_TRUE(web.pasteIntoFocusedInput("Quadra 840AV"));
    EXPECT_EQ(web.copyFocusedInput(), "Quadra 840AV");

    // 2d. Multi-line <textarea>: click + Shift+Home + highlight pixels + typing replaces selection!
    EXPECT_TRUE(web.handleClick(140, 62, vp, false));
    web.endTextSelection();
    EXPECT_TRUE(web.hasFocusedInput());
    EXPECT_TRUE(web.handleKeyDown(1, true, false)); // Shift+Home selects line prefix
    EXPECT_TRUE(web.hasTextSelection());
    EXPECT_FALSE(web.selectedText().empty());
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 46, 268, 114, 176, 210, 255, 10));

    // 2e. contenteditable="true": Cmd+A selects editable text & paints soft-blue highlight!
    bool focusedCe = false;
    for (int y = 122; y <= 154 && !focusedCe; y += 6) {
        web.blurFocusedInput();
        if (web.handleClick(80, y, vp, false) && web.hasFocusedInput() && web.copyFocusedInput() == "Editable Note") {
            focusedCe = true;
        }
    }
    EXPECT_TRUE(focusedCe);
    web.endTextSelection();
    web.selectAllText();
    EXPECT_EQ(web.selectedText(), "Editable Note");
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 116, 272, 160, 176, 210, 255, 10));
    EXPECT_TRUE(web.handleKeyDown('X', false, false)); // typing replaces entire selection!
    EXPECT_EQ(web.copyFocusedInput(), "X");
}

TEST_F(BrowserRenderingFixture, HtmlMediaElementJsApiAndBlobFileFileReaderObjectUrl) {
    // Build a short 180ms 440Hz WAV payload in memory so ended event completes rapidly!
    std::vector<uint8_t> wavBytes = makeTestWav(22050, 180);
    std::string wavB64 = b64EncodeBytes(wavBytes);

    int pcmCallbacks = 0;
    int maxAbsPcmFull = 0;
    int maxAbsPcmQuiet = 0;
    bool quietPhase = false;

    mac::WebEngine web(qd);
    web.onAudioPcm = [&](const int16_t* samples, size_t count, int, int) {
        ++pcmCallbacks;
        for (size_t i = 0; i < count; ++i) {
            int a = std::abs(static_cast<int>(samples[i]));
            if (quietPhase) maxAbsPcmQuiet = std::max(maxAbsPcmQuiet, a);
            else maxAbsPcmFull = std::max(maxAbsPcmFull, a);
        }
    };

    std::string html =
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<img id='blobImg' width='48' height='48' style='display:block;'><br>"
        "<audio id='aud'></audio><br>"
        "<a id='blobLink' href='#'>Open Blob Page</a>"
        "<script>\n"
        "// 1. Blob, File, FileReader (readAsText, readAsDataURL, readAsArrayBuffer)\n"
        "var b1 = new Blob(['Hello ', new Uint8Array([77, 97, 99])], { type: 'text/plain' });\n"
        "window.blobSize = b1.size; window.blobType = b1.type;\n"
        "var f1 = new File(['System 7.5.5'], 'readme.txt', { type: 'text/plain', lastModified: 123456 });\n"
        "window.fileInfo = f1.name + ':' + f1.size + ':' + f1.lastModified;\n"
        "var frTxt = new FileReader(); frTxt.onload = function(e) { window.frTextRes = e.target.result; }; frTxt.readAsText(b1);\n"
        "var frUrl = new FileReader(); frUrl.readAsDataURL(b1); window.frDataUrlRes = frUrl.result;\n"
        "var frBuf = new FileReader(); frBuf.readAsArrayBuffer(b1); window.frBufLen = frBuf.result.byteLength;\n"
        "// 2. URL.createObjectURL + fetch('blob:...') + revokeObjectURL\n"
        "var txtUrl = URL.createObjectURL(b1);\n"
        "window.txtBlobUrl = txtUrl;\n"
        "fetch(txtUrl).then(function(r) { window.fetchBlobStatus = r.status; return r.text(); }).then(function(t) { window.fetchBlobText = t; });\n"
        "var revUrl = URL.createObjectURL(new Blob(['temp'], { type: 'text/plain' }));\n"
        "URL.revokeObjectURL(revUrl);\n"
        "fetch(revUrl).then(function(r) { window.revokedStatus = r.status; });\n"
        "// 3. <img src='blob:...'> with inline green SVG Blob!\n"
        "var svgBlob = new Blob(['<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"48\" height=\"48\"><rect width=\"48\" height=\"48\" fill=\"#2e7d32\"/></svg>'], { type: 'image/svg+xml' });\n"
        "document.getElementById('blobImg').src = URL.createObjectURL(svgBlob);\n"
        "// 4. <a href='blob:...'> navigable HTML Blob!\n"
        "var pageBlob = new Blob(['<!DOCTYPE html><html><head><title>Blob Page OK</title></head><body><h1>Hello From Blob!</h1></body></html>'], { type: 'text/html' });\n"
        "document.getElementById('blobLink').href = URL.createObjectURL(pageBlob);\n"
        "// 5. <audio src='blob:...'> from decoded WAV bytes!\n"
        "var rawStr = atob('" + wavB64 + "');\n"
        "var wavU8 = new Uint8Array(rawStr.length);\n"
        "for (var i = 0; i < rawStr.length; i++) wavU8[i] = rawStr.charCodeAt(i);\n"
        "var wavUrl = URL.createObjectURL(new Blob([wavU8], { type: 'audio/wav' }));\n"
        "document.getElementById('aud').src = wavUrl;\n"
        "window.evLog = [];\n"
        "var a = document.getElementById('aud');\n"
        "a.addEventListener('play', function() { window.evLog.push('play'); });\n"
        "a.addEventListener('pause', function() { window.evLog.push('pause'); });\n"
        "a.addEventListener('timeupdate', function() { if (window.evLog.indexOf('timeupdate') < 0) window.evLog.push('timeupdate'); });\n"
        "a.addEventListener('ended', function() { window.evLog.push('ended'); });\n"
        "</script></body></html>";

    web.loadHtml("https://classic.example/media-blob", html, true);
    web.render(vp, false);

    // Verify Blob / File / FileReader / fetch('blob:...') / revokeObjectURL
    EXPECT_EQ(web.evalConsole("window.blobSize"), "9");
    EXPECT_EQ(web.evalConsole("window.blobType"), "text/plain");
    EXPECT_EQ(web.evalConsole("window.fileInfo"), "readme.txt:12:123456");
    EXPECT_EQ(web.evalConsole("window.frTextRes"), "Hello Mac");
    EXPECT_EQ(web.evalConsole("window.frDataUrlRes"), "data:text/plain;base64,SGVsbG8gTWFj");
    EXPECT_EQ(web.evalConsole("window.frBufLen"), "9");
    EXPECT_EQ(web.evalConsole("window.fetchBlobStatus"), "200");
    EXPECT_EQ(web.evalConsole("window.fetchBlobText"), "Hello Mac");
    EXPECT_EQ(web.evalConsole("window.revokedStatus"), "404");

    // Verify <img src="blob:..."> painted green (#2e7d32)!
    auto imgPx = readRGB(qd, 24, 24);
    EXPECT_NEAR(imgPx.g, 125, 18);
    EXPECT_LE(imgPx.r, 70);

    // Verify HTMLMediaElement JS API: play(), pause(), muted, volume, currentTime, duration, ended + events!
    EXPECT_EQ(web.evalConsole("document.getElementById('aud').paused"), "true");
    web.evalConsole("document.getElementById('aud').play()");
    EXPECT_EQ(web.evalConsole("document.getElementById('aud').paused"), "false");
    EXPECT_GT(std::atof(web.evalConsole("document.getElementById('aud').duration").c_str()), 0.10);
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    web.poll();
    EXPECT_GT(pcmCallbacks, 0);
    EXPECT_GT(maxAbsPcmFull, 4000);

    // Pause, adjust volume to 0.25, seek to 0.0, resume and let it finish cleanly -> ended === true!
    web.evalConsole("var a = document.getElementById('aud'); a.pause(); a.volume = 0.25; a.currentTime = 0;");
    EXPECT_EQ(web.evalConsole("document.getElementById('aud').paused"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('aud').volume"), "0.25");
    quietPhase = true;
    web.evalConsole("document.getElementById('aud').play()");
    for (int i = 0; i < 12; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        web.poll();
        if (web.evalConsole("document.getElementById('aud').ended") == "true") break;
    }
    EXPECT_GT(maxAbsPcmQuiet, 200);
    EXPECT_LT(maxAbsPcmQuiet, maxAbsPcmFull / 2);
    EXPECT_EQ(web.evalConsole("document.getElementById('aud').ended"), "true");
    std::string evs = web.evalConsole("window.evLog.join(',')");
    EXPECT_NE(evs.find("play"), std::string::npos);
    EXPECT_NE(evs.find("pause"), std::string::npos);
    EXPECT_NE(evs.find("timeupdate"), std::string::npos);
    EXPECT_NE(evs.find("ended"), std::string::npos);

    // Verify navigating to <a href="blob:..."> renders the Blob HTML document!
    std::string linkBlobUrl = web.evalConsole("document.getElementById('blobLink').href");
    EXPECT_EQ(linkBlobUrl.rfind("blob:", 0), 0u);
    web.navigate(linkBlobUrl, true);
    web.render(vp, false);
    EXPECT_EQ(web.pageTitle(), "Blob Page OK");
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("Hello From Blob!"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, Css3BackdropFilterBlurMixBlendModeSmallCapsAndWordBreak) {
    mac::WebEngine web(qd);
    web.loadHtml("about:css3_s7",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".glass { position:absolute; left:30px; top:10px; width:80px; height:60px; "
        "  backdrop-filter:blur(6px); background:rgba(255,255,255,0.12); }"
        ".bm-mul  { position:absolute; left:150px; top:10px; width:40px; height:40px; background:#ff0000; mix-blend-mode:multiply; }"
        ".bm-scr  { position:absolute; left:210px; top:10px; width:40px; height:40px; background:#ff0000; mix-blend-mode:screen; }"
        ".bm-diff { position:absolute; left:270px; top:10px; width:40px; height:40px; background:#ffffff; mix-blend-mode:difference; }"
        ".bm-ovl  { position:absolute; left:330px; top:10px; width:40px; height:40px; background:#808080; mix-blend-mode:overlay; }"
        ".sc { position:absolute; left:10px; top:90px; font-size:24px; font-variant:small-caps; color:#111; }"
        ".norm { position:absolute; left:160px; top:90px; font-size:24px; color:#111; }"
        ".wb { position:absolute; left:10px; top:140px; width:56px; font-size:12px; word-break:break-all; border:1px solid #888; background:#fff; }"
        ".ow { position:absolute; left:90px; top:140px; width:56px; font-size:12px; overflow-wrap:break-word; border:1px solid #888; background:#fff; }"
        "</style></head><body>"
        // Sharp red | blue vertical split at x=70 under the glass panel!
        "<div style='position:absolute;left:10px;top:0;width:60px;height:80px;background:#ff0000;'></div>"
        "<div style='position:absolute;left:70px;top:0;width:60px;height:80px;background:#0000ff;'></div>"
        "<div class='glass'></div>"
        // Backdrops for mix-blend-mode
        "<div style='position:absolute;left:150px;top:10px;width:40px;height:40px;background:#00ffff;'></div>"
        "<div class='bm-mul'></div>"
        "<div style='position:absolute;left:210px;top:10px;width:40px;height:40px;background:#0000ff;'></div>"
        "<div class='bm-scr'></div>"
        "<div style='position:absolute;left:270px;top:10px;width:40px;height:40px;background:#ff0000;'></div>"
        "<div class='bm-diff'></div>"
        "<div style='position:absolute;left:330px;top:10px;width:40px;height:40px;background:#4080c0;'></div>"
        "<div class='bm-ovl'></div>"
        // font-variant: small-caps vs normal
        "<div class='sc'>Macweb</div><div class='norm'>Macweb</div>"
        // word-break: break-all & overflow-wrap: break-word
        "<div id='wbBox' class='wb'>Supercalifragilisticexpialidocious</div>"
        "<div id='owBox' class='ow'>Supercalifragilisticexpialidocious</div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. backdrop-filter: blur(6px) softens the sharp x=70 red/blue split into blended purple inside glass (y=40),
    // while outside glass (y=4) x=68 stays pure red and x=72 stays pure blue!
    auto outRed = readRGB(qd, 68, 4);
    auto outBlue = readRGB(qd, 72, 4);
    auto inBlur = readRGB(qd, 70, 40);
    EXPECT_GT(outRed.r, 230); EXPECT_LT(outRed.b, 20);
    EXPECT_GT(outBlue.b, 230); EXPECT_LT(outBlue.r, 20);
    EXPECT_GT(inBlur.r, 60); EXPECT_GT(inBlur.b, 60); // blurred mix of red + blue!

    // 2. mix-blend-mode: multiply (#ff0000 * #00ffff -> #000000), screen (#ff0000 + #0000ff -> #ff00ff),
    //    difference (|#ffffff - #ff0000| -> #00ffff), overlay (#808080 over #4080c0 -> ~(64,128,192))!
    auto pxMul = readRGB(qd, 170, 30);
    EXPECT_LE(pxMul.r, 10); EXPECT_LE(pxMul.g, 10); EXPECT_LE(pxMul.b, 10);
    auto pxScr = readRGB(qd, 230, 30);
    EXPECT_GE(pxScr.r, 245); EXPECT_LE(pxScr.g, 10); EXPECT_GE(pxScr.b, 245);
    auto pxDiff = readRGB(qd, 290, 30);
    EXPECT_LE(pxDiff.r, 10); EXPECT_GE(pxDiff.g, 245); EXPECT_GE(pxDiff.b, 245);
    auto pxOvl = readRGB(qd, 350, 30);
    EXPECT_NEAR(pxOvl.r, 64, 10); EXPECT_NEAR(pxOvl.g, 128, 10); EXPECT_NEAR(pxOvl.b, 192, 10);

    // 3. font-variant: small-caps renders distinct glyphs from normal lowercase!
    int diffSmallCaps = 0;
    for (int y = 90; y < 126; ++y) {
        for (int x = 0; x < 100; ++x) {
            auto a = readRGB(qd, 10 + x, y);
            auto b = readRGB(qd, 160 + x, y);
            if (std::abs(int(a.r) - int(b.r)) > 25) ++diffSmallCaps;
        }
    }
    EXPECT_GT(diffSmallCaps, 25);

    // 4. word-break: break-all & overflow-wrap: break-word wrap long strings into multi-line boxes (>= 36px tall)!
    int wbInkBot = countNonWhiteRGB(qd, 12, 170, 66, 220);
    int owInkBot = countNonWhiteRGB(qd, 92, 170, 146, 220);
    EXPECT_GT(wbInkBot, 10);
    EXPECT_GT(owInkBot, 10);
}

TEST_F(BrowserRenderingFixture, LiveJsProgressMeterWritebackAndDetailsToggleEvents) {
    mac::WebEngine web(qd);
    web.loadHtml("about:pm_det_s7",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;color:#111111;'>"
        "<progress id='p1' value='15' max='100' style='width:200px;height:16px;'></progress><br>"
        "<meter id='m1' value='0.2' min='0' max='1' low='0.3' high='0.8' optimum='0.9' style='width:200px;height:16px;margin-top:8px;'></meter><br>"
        "<details id='d1' style='margin-top:10px;'><summary>Release Notes</summary><p>MacWeb Sprint 7 Secret</p></details>"
        "<script>\n"
        "window.toggleCount = 0;\n"
        "window.lastOpenState = false;\n"
        "document.getElementById('d1').addEventListener('toggle', function() {\n"
        "  window.toggleCount++;\n"
        "  window.lastOpenState = this.open;\n"
        "});\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Initial <progress value="15"> is NOT filled at x=160; mutating p1.value = 95 fills x=160 with blue!
    auto pBefore = readRGB(qd, 160, 18);
    EXPECT_GT(pBefore.r, 180); // unfilled light track
    web.evalConsole("document.getElementById('p1').value = 95; document.getElementById('m1').value = 0.92;");
    web.render(vp, false);
    auto pAfter = readRGB(qd, 160, 18);
    EXPECT_LT(pAfter.r, 90);
    EXPECT_GT(pAfter.b, 170); // blue progress fill!
    // <meter value="0.92"> filled green at x=160!
    EXPECT_TRUE(hasRGBNear(qd, 140, 26, 180, 56, 46, 160, 67, 45));

    // 2. Click <summary> -> opens <details>, dispatches 'toggle' event, reveals body text!
    web.selectAllText();
    EXPECT_EQ(web.selectedText().find("MacWeb Sprint 7 Secret"), std::string::npos);
    bool toggled = false;
    for (int y = 52; y <= 96 && !toggled; y += 6) {
        if (web.handleClick(40, y, vp, false) && web.evalConsole("window.toggleCount") == "1") {
            toggled = true;
        }
    }
    EXPECT_TRUE(toggled);
    EXPECT_EQ(web.evalConsole("window.lastOpenState"), "true");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("MacWeb Sprint 7 Secret"), std::string::npos);

    // 3. Mutate d1.open = false via JS -> fires 'toggle' again and collapses body text!
    web.evalConsole("document.getElementById('d1').open = false;");
    EXPECT_EQ(web.evalConsole("window.toggleCount"), "2");
    EXPECT_EQ(web.evalConsole("window.lastOpenState"), "false");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_EQ(web.selectedText().find("MacWeb Sprint 7 Secret"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, VideoScrubbingPastBufferAndOutOfBoundsDragClampsCleanlyWithoutCodecError) {
    std::vector<uint8_t> aviBytes = makeTestAviWithAudio();
    std::string aviUri = "data:video/x-msvideo;base64," + b64EncodeBytes(aviBytes);

    mac::WebEngine web(qd);
    web.loadHtml("about:scrub_clamp_s7",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<video id='vscrub' width='240' height='150' src='" + aviUri + "'></video>"
        "</body></html>", true);
    web.render(vp, false);

    // 1. Start playback & confirm live frames decode cleanly
    EXPECT_TRUE(web.playFirstVideo(1500));
    EXPECT_TRUE(web.hasPlayingMedia());
    double dur = std::atof(web.evalConsole("document.getElementById('vscrub').duration").c_str());
    EXPECT_GT(dur, 0.15);

    // 2. Scrub via JS far beyond durationSec (5x past EOF) -> clamps safely & stays playing!
    web.evalConsole("document.getElementById('vscrub').currentTime = " + std::to_string(dur * 5.0));
    double curAfterHigh = std::atof(web.evalConsole("document.getElementById('vscrub').currentTime").c_str());
    EXPECT_GE(curAfterHigh, 0.0);
    EXPECT_LE(curAfterHigh, dur + 0.01);
    EXPECT_TRUE(web.hasPlayingMedia());

    // 3. Interactive scrub-bar click & drag FAR past right edge (vx = 9999) -> clamps cleanly without wedging!
    // Video box is at (8, 8) size 240x150 -> scrub bar is at y = 8 + 150 - 28 = 130, x = 20..236
    EXPECT_TRUE(web.handleClick(120, 130, vp, false));
    EXPECT_TRUE(web.isSelectingText());
    web.updateTextSelection(9999, 130);
    web.endTextSelection();
    EXPECT_FALSE(web.isSelectingText());
    double curAfterRightDrag = std::atof(web.evalConsole("document.getElementById('vscrub').currentTime").c_str());
    EXPECT_LE(curAfterRightDrag, dur);
    EXPECT_TRUE(web.hasPlayingMedia());

    // 4. Interactive scrub-bar drag FAR past left edge (vx = -500) -> clamps to 0.0 and resumes cleanly!
    EXPECT_TRUE(web.handleClick(120, 130, vp, false));
    web.updateTextSelection(-500, 130);
    web.endTextSelection();
    double curAfterLeftDrag = std::atof(web.evalConsole("document.getElementById('vscrub').currentTime").c_str());
    EXPECT_GE(curAfterLeftDrag, 0.0);
    EXPECT_LT(curAfterLeftDrag, 0.25);
    EXPECT_TRUE(web.hasPlayingMedia());

    // 5. Render after aggressive scrubbing & confirm video frame still paints cleanly (no error banner!)
    web.poll();
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 12, 244, 120, 220, 20, 20, 45) ||
                hasRGBNear(qd, 12, 12, 244, 120, 20, 200, 40, 45));
    web.stopAllMedia();
}

TEST_F(BrowserRenderingFixture, CssSupportsFeatureQueriesAndAnimatedTransitions) {
    mac::WebEngine web(qd);
    web.loadHtml("about:supports_trans_s8",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        "#s1 { position:absolute; left:10px; top:10px; width:30px; height:30px; background:#cc0000; }"
        "#s2 { position:absolute; left:50px; top:10px; width:30px; height:30px; background:#cc0000; }"
        "#s3 { position:absolute; left:90px; top:10px; width:30px; height:30px; background:#cc0000; }"
        "#s4 { position:absolute; left:130px; top:10px; width:30px; height:30px; background:#cc0000; }"
        "@supports (display: grid) { #s1 { background:#00aa00; } }"
        "@supports (display: bogus-layout) { #s2 { background:#00aa00; } }"
        "@supports not (not-a-real-prop: 1) { #s3 { background:#0044dd; } }"
        "@supports ((display: flex) and (backdrop-filter: blur(4px))) { #s4 { background:#8800cc; } }"
        "#tbox { position:absolute; left:10px; top:60px; width:60px; height:40px; opacity:1; "
        "  background-color:#ff0000; transition: opacity 70ms linear, background-color 70ms linear, width 70ms linear; }"
        "</style></head><body>"
        "<div id='s1'></div><div id='s2'></div><div id='s3'></div><div id='s4'></div>"
        "<div id='tbox'></div>"
        "<script>\n"
        "window.teProps = [];\n"
        "window.teTimes = [];\n"
        "document.getElementById('tbox').addEventListener('transitionend', function(ev) {\n"
        "  window.teProps.push(ev.propertyName);\n"
        "  window.teTimes.push(ev.elapsedTime);\n"
        "});\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Verify @supports rules evaluated accurately!
    auto p1 = readRGB(qd, 25, 25); // @supports (display: grid) -> green
    auto p2 = readRGB(qd, 65, 25); // @supports (display: bogus-layout) -> stays red
    auto p3 = readRGB(qd, 105, 25); // @supports not (not-a-real-prop: 1) -> blue
    auto p4 = readRGB(qd, 145, 25); // @supports (flex and backdrop-filter) -> purple
    EXPECT_GT(p1.g, 140); EXPECT_LT(p1.r, 40);
    EXPECT_GT(p2.r, 170); EXPECT_LT(p2.g, 40);
    EXPECT_GT(p3.b, 180); EXPECT_LT(p3.r, 40);
    EXPECT_GT(p4.r, 110); EXPECT_GT(p4.b, 160); EXPECT_LT(p4.g, 40);

    // 2. Verify JS CSS.supports() 2-arg and 1-arg forms!
    EXPECT_EQ(web.evalConsole("CSS.supports('display', 'grid')"), "true");
    EXPECT_EQ(web.evalConsole("CSS.supports('display', 'bogus-layout')"), "false");
    EXPECT_EQ(web.evalConsole("CSS.supports('--brand-accent', '#1e88e5')"), "true");
    EXPECT_EQ(web.evalConsole("CSS.supports('(display: flex) and (not (fake-prop: 1))')"), "true");
    EXPECT_EQ(web.evalConsole("CSS.supports('(display: bogus) or (mix-blend-mode: multiply)')"), "true");
    EXPECT_EQ(web.evalConsole("CSS.supports('not (display: flex)')"), "false");

    // 3. Trigger animated CSS transition on #tbox and confirm smooth mid-transition + final transitionend!
    auto tBefore = readRGB(qd, 30, 80);
    EXPECT_GT(tBefore.r, 220); EXPECT_LT(tBefore.b, 30);

    web.evalConsole("var b = document.getElementById('tbox'); b.style.backgroundColor = '#0000ff'; b.style.width = '180px'; b.style.opacity = '0.5';");
    // Mid-transition (~32ms into 70ms linear transition): should have started moving toward blue/wider without jumping straight to final!
    std::this_thread::sleep_for(std::chrono::milliseconds(32));
    web.poll();
    web.render(vp, false);
    auto tMid = readRGB(qd, 30, 80);
    EXPECT_GT(tMid.b, 60); // already blending blue!

    // Wait past completion (70ms) and pump poll() -> finishes transition & dispatches 'transitionend'!
    for (int i = 0; i < 8; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        web.poll();
        if (web.evalConsole("window.teProps.length") == "3") break;
    }
    web.render(vp, false);
    auto tEnd = readRGB(qd, 150, 80); // x=150 is inside expanded 180px box (10..190)!
    EXPECT_GT(tEnd.b, 180); // blue at 50% opacity over white -> ~(128, 128, 255)!
    EXPECT_LT(tEnd.r, 170);
    std::string endedProps = web.evalConsole("window.teProps.join(',')");
    EXPECT_NE(endedProps.find("opacity"), std::string::npos);
    EXPECT_NE(endedProps.find("background-color"), std::string::npos);
    EXPECT_NE(endedProps.find("width"), std::string::npos);
    EXPECT_GT(std::atof(web.evalConsole("window.teTimes[0]").c_str()), 0.05);
}

TEST_F(BrowserRenderingFixture, Html5FormValidationAndNumberSpinner) {
    mac::WebEngine web(qd);
    web.loadHtml("about:form_val_s8",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<form id='f1' action='about:submitted'>"
        "<input id='qty' name='qty' type='number' min='2' max='10' step='2' value='4' required style='width:96px;height:22px;'><br>"
        "<input id='em' name='em' type='email' required value='bad-email'><br>"
        "<input id='site' name='site' type='url' value='not-a-url'><br>"
        "<input id='tel' name='tel' type='tel' pattern='[0-9]{3}-[0-9]{4}' value='123-4567'><br>"
        "<input id='tm' name='tm' type='time' value='09:30'><br>"
        "<input id='bio' name='bio' type='text' minlength='3' maxlength='5' value='hi'>"
        "</form>"
        "<script>\n"
        "window.invalidCount = 0;\n"
        "document.getElementById('em').addEventListener('invalid', function() { window.invalidCount++; });\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Check initial Constraint Validation states!
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').checkValidity()"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('em').validity.typeMismatch"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('em').checkValidity()"), "false");
    EXPECT_EQ(web.evalConsole("window.invalidCount"), "1");
    EXPECT_EQ(web.evalConsole("document.getElementById('site').validity.typeMismatch"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('tel').checkValidity()"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('tm').checkValidity()"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('bio').validity.tooShort"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('f1').checkValidity()"), "false");

    // 2. Test rangeUnderflow / rangeOverflow / patternMismatch / valueMissing / setCustomValidity / form.checkValidity()!
    web.evalConsole("document.getElementById('qty').value = '1';");
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').validity.rangeUnderflow"), "true");
    web.evalConsole("document.getElementById('qty').value = '14';");
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').validity.rangeOverflow"), "true");
    web.evalConsole("document.getElementById('qty').value = '';");
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').validity.valueMissing"), "true");
    web.evalConsole("document.getElementById('tel').value = 'abc';");
    EXPECT_EQ(web.evalConsole("document.getElementById('tel').validity.patternMismatch"), "true");
    web.evalConsole("document.getElementById('bio').value = '1234567';");
    EXPECT_EQ(web.evalConsole("document.getElementById('bio').validity.tooLong"), "true");

    // Fix all fields -> form.checkValidity() becomes true; then setCustomValidity() makes it false!
    web.evalConsole(
        "document.getElementById('qty').value='6';"
        "document.getElementById('em').value='user@mac.org';"
        "document.getElementById('site').value='https://macweb.org';"
        "document.getElementById('tel').value='555-1234';"
        "document.getElementById('bio').value='hello';"
    );
    EXPECT_EQ(web.evalConsole("document.getElementById('f1').checkValidity()"), "true");
    web.evalConsole("document.getElementById('em').setCustomValidity('Email already taken');");
    EXPECT_EQ(web.evalConsole("document.getElementById('em').validity.customError"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('em').validationMessage"), "Email already taken");
    EXPECT_EQ(web.evalConsole("document.getElementById('f1').checkValidity()"), "false");
    web.evalConsole("document.getElementById('em').setCustomValidity('');");
    EXPECT_EQ(web.evalConsole("document.getElementById('f1').checkValidity()"), "true");

    // 3. Test interactive <input type="number"> right-hand spinner click & Up/Down arrow stepping!
    // Reload clean page so native FormControlElement has value='4'
    web.loadHtml("about:num_spin_s8",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<input id='qty' name='qty' type='number' min='2' max='10' step='2' value='4' style='width:96px;height:24px;'>"
        "<input id='lim' type='text' maxlength='4' style='width:96px;height:22px;'>"
        "</body></html>", true);
    web.render(vp, false);
    // Right spinner column of #qty (x=8..104, y=8..32): up button is near (96, 14), down button near (96, 26)
    EXPECT_TRUE(web.handleClick(96, 14, vp, false));
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').value"), "6");
    EXPECT_TRUE(web.handleKeyDown(30)); // Up arrow -> 8
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').value"), "8");
    EXPECT_TRUE(web.handleKeyDown(30)); // Up arrow -> 10 (clamped at max)
    EXPECT_TRUE(web.handleKeyDown(30)); // stays 10
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').value"), "10");
    EXPECT_TRUE(web.handleClick(96, 26, vp, false)); // Down spinner -> 8
    EXPECT_EQ(web.evalConsole("document.getElementById('qty').value"), "8");

    // Verify maxlength='4' enforces length cap on typing & paste!
    EXPECT_TRUE(web.handleClick(130, 18, vp, false));
    web.pasteIntoFocusedInput("ABCDEFGH");
    EXPECT_EQ(web.evalConsole("document.getElementById('lim').value"), "ABCD");
}

TEST_F(BrowserRenderingFixture, Canvas2DTextCurvesImageDataAndDashedStrokes) {
    mac::WebEngine web(qd);
    web.loadHtml("about:canvas_s8",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<canvas id='cv' width='260' height='140'></canvas>"
        "<script>\n"
        "var c = document.getElementById('cv');\n"
        "var ctx = c.getContext('2d');\n"
        "ctx.fillStyle = '#ffffff'; ctx.fillRect(0, 0, 260, 140);\n"
        // 1. Dashed line at y=16 (x=10..130, dash 12px on / 12px off)
        "ctx.setLineDash([12, 12]);\n"
        "window.dashCheck = ctx.getLineDash().join(',');\n"
        "ctx.strokeStyle = '#0000ee'; ctx.lineWidth = 4;\n"
        "ctx.beginPath(); ctx.moveTo(10, 16); ctx.lineTo(130, 16); ctx.stroke();\n"
        "ctx.setLineDash([]);\n"
        // 2. ellipse() at (45, 65) + arcTo() rounded corner at (120, 45)
        "ctx.fillStyle = '#22aa44';\n"
        "ctx.beginPath(); ctx.ellipse(45, 65, 28, 16, 0, 0, Math.PI * 2); ctx.fill();\n"
        "ctx.strokeStyle = '#dd5500'; ctx.lineWidth = 3;\n"
        "ctx.beginPath(); ctx.moveTo(95, 45); ctx.arcTo(145, 45, 145, 95, 20); ctx.lineTo(145, 95); ctx.stroke();\n"
        // 3. fillText + strokeText + measureText
        "ctx.font = 'bold 16px sans-serif'; ctx.textAlign = 'left'; ctx.textBaseline = 'top';\n"
        "window.textW = ctx.measureText('MacWeb 2D').width;\n"
        "ctx.fillStyle = '#111111'; ctx.fillText('MacWeb 2D', 10, 102);\n"
        "ctx.strokeStyle = '#aa00aa'; ctx.strokeText('HI', 155, 102);\n"
        // 4. createImageData + putImageData + getImageData round-trip at (190, 20)
        "var img = ctx.createImageData(24, 24);\n"
        "for (var i = 0; i < img.data.length; i += 4) {\n"
        "  img.data[i] = 255; img.data[i+1] = 0; img.data[i+2] = 200; img.data[i+3] = 255;\n"
        "}\n"
        "ctx.putImageData(img, 190, 20);\n"
        "var readBack = ctx.getImageData(195, 25, 2, 2);\n"
        "window.rbPx = [readBack.width, readBack.height, readBack.data[0], readBack.data[1], readBack.data[2], readBack.data[3]].join(',');\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Dashed stroke: dash (x=15) is blue, gap (x=28) is white, next dash (x=39) is blue!
    EXPECT_EQ(web.evalConsole("window.dashCheck"), "12,12");
    auto d1 = readRGB(qd, 15, 16);
    auto g1 = readRGB(qd, 28, 16);
    auto d2 = readRGB(qd, 39, 16);
    EXPECT_GT(d1.b, 180); EXPECT_LT(d1.r, 40);
    EXPECT_GT(g1.r, 230); EXPECT_GT(g1.g, 230); EXPECT_GT(g1.b, 230);
    EXPECT_GT(d2.b, 180); EXPECT_LT(d2.r, 40);

    // 2. Filled ellipse (green at center 45,65) + arcTo orange curve!
    auto elPx = readRGB(qd, 45, 65);
    EXPECT_GT(elPx.g, 140); EXPECT_LT(elPx.r, 70);
    EXPECT_TRUE(hasRGBNear(qd, 120, 42, 152, 92, 221, 85, 0, 45));

    // 3. measureText + fillText + strokeText painted crisp text!
    EXPECT_GT(std::atof(web.evalConsole("window.textW").c_str()), 40.0);
    EXPECT_GT(countNonWhiteRGB(qd, 10, 100, 120, 126), 40);
    EXPECT_TRUE(hasRGBNear(qd, 152, 100, 195, 126, 170, 0, 170, 65));

    // 4. createImageData -> putImageData -> getImageData exact RGBA round-trip + rendered magenta block!
    EXPECT_EQ(web.evalConsole("window.rbPx"), "2,2,255,0,200,255");
    auto imPx = readRGB(qd, 200, 30);
    EXPECT_GE(imPx.r, 240); EXPECT_LE(imPx.g, 15); EXPECT_NEAR(imPx.b, 200, 15);
}

TEST_F(BrowserRenderingFixture, SvgStrokeDasharrayEvenOddFillRuleAndFilters) {
    mac::WebEngine web(qd);
    web.loadHtml("about:svg_s8",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<svg width='320' height='140' viewBox='0 0 320 140'>"
        "<defs>"
        "  <filter id='blurF'><feGaussianBlur stdDeviation='4'/></filter>"
        "  <filter id='dsF'><feDropShadow dx='10' dy='10' stdDeviation='2' flood-color='#000000' flood-opacity='0.8'/></filter>"
        "</defs>"
        // 1. Dashed line (x=10..110, y=20, dash 14 on / 12 off)
        "<line x1='10' y1='20' x2='110' y2='20' stroke='#cc0000' stroke-width='6' stroke-dasharray='14 12'/>"
        // 2. fill-rule='evenodd' concentric CW squares -> hollow white center at (50, 85)!
        "<path fill='#1a73e8' fill-rule='evenodd' d='M 20 55 L 80 55 L 80 115 L 20 115 Z M 38 73 L 62 73 L 62 97 L 38 97 Z'/>"
        // 3. <feGaussianBlur> on red square (135..175, 55..95) -> soft reddish glow outside at x=131, y=75!
        "<rect x='135' y='55' width='40' height='40' fill='#ff0000' filter='url(#blurF)'/>"
        // 4. <feDropShadow> on green square (220..260, 45..85) -> dark offset shadow at (266, 91)!
        "<rect x='220' y='45' width='40' height='40' fill='#22aa44' filter='url(#dsF)'/>"
        "</svg></body></html>", false);
    web.render(vp, false);

    // 1. SVG stroke-dasharray: dash at x=16 is red, gap at x=30 is white, next dash at x=42 is red!
    auto sd1 = readRGB(qd, 16, 20);
    auto sg1 = readRGB(qd, 30, 20);
    auto sd2 = readRGB(qd, 42, 20);
    EXPECT_GT(sd1.r, 170); EXPECT_LT(sd1.g, 40);
    EXPECT_GT(sg1.r, 235); EXPECT_GT(sg1.g, 235); EXPECT_GT(sg1.b, 235);
    EXPECT_GT(sd2.r, 170); EXPECT_LT(sd2.g, 40);

    // 2. SVG fill-rule="evenodd": ring at (28, 85) is blue, hollow center at (50, 85) is white!
    auto ringPx = readRGB(qd, 28, 85);
    auto holePx = readRGB(qd, 50, 85);
    EXPECT_GT(ringPx.b, 180); EXPECT_LT(ringPx.r, 60);
    EXPECT_GT(holePx.r, 235); EXPECT_GT(holePx.g, 235); EXPECT_GT(holePx.b, 235);

    // 3. SVG <feGaussianBlur>: center is red AND blurred halo extends smoothly 4px outside the rect edge (x=131, y=75)!
    auto blurCenter = readRGB(qd, 155, 75);
    auto blurHalo = readRGB(qd, 131, 75);
    EXPECT_GT(blurCenter.r, 200);
    EXPECT_LT(blurHalo.g, 240); // tinted pink/red by Gaussian halo!
    EXPECT_GT(blurHalo.r, blurHalo.g + 15);

    // 4. SVG <feDropShadow>: green rect at (240, 65) + dark shadow offset at (266, 91)!
    auto dsMain = readRGB(qd, 240, 65);
    auto dsShad = readRGB(qd, 266, 91);
    EXPECT_GT(dsMain.g, 140); EXPECT_LT(dsMain.r, 70);
    EXPECT_LT(dsShad.r, 180); EXPECT_LT(dsShad.g, 180); EXPECT_LT(dsShad.b, 180);
}

TEST_F(BrowserRenderingFixture, FullXmlHttpRequestAndIntlFormatters) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/xhr-intl",
        "<!DOCTYPE html><html><body>"
        "<script>\n"
        "// 1. Full XMLHttpRequest over blob: URL (readyStates, headers, responseURL, responseType='json', events)\n"
        "var blobUrl = URL.createObjectURL(new Blob([JSON.stringify({ ok: true, ver: 8 })], { type: 'application/json' }));\n"
        "var xhr = new XMLHttpRequest();\n"
        "window.xhrStates = [];\n"
        "window.xhrEvents = [];\n"
        "xhr.onreadystatechange = function() { window.xhrStates.push(xhr.readyState); };\n"
        "xhr.addEventListener('load', function() { window.xhrEvents.push('load'); });\n"
        "xhr.onloadend = function() { window.xhrEvents.push('loadend'); };\n"
        "xhr.open('GET', blobUrl, true);\n"
        "xhr.setRequestHeader('X-MacWeb-Test', 'Sprint8');\n"
        "xhr.responseType = 'json';\n"
        "xhr.send();\n"
        "window.xhrStatus = xhr.status;\n"
        "window.xhrText = xhr.responseText;\n"
        "window.xhrJsonVer = xhr.response ? xhr.response.ver : -1;\n"
        "window.xhrCt = xhr.getResponseHeader('Content-Type');\n"
        "window.xhrAllHdrs = xhr.getAllResponseHeaders();\n"
        "window.xhrUrlOk = (xhr.responseURL === blobUrl);\n"
        "// Abort test\n"
        "var x2 = new XMLHttpRequest();\n"
        "window.abortedEvt = false;\n"
        "x2.onabort = function() { window.abortedEvt = true; };\n"
        "x2.open('GET', blobUrl);\n"
        "x2.abort();\n"
        "window.x2State = x2.readyState;\n"
        "// 2. Intl.NumberFormat & Intl.DateTimeFormat\n"
        "window.nfUs  = new Intl.NumberFormat('en-US').format(1234567.89);\n"
        "window.nfUsd = new Intl.NumberFormat('en-US', { style: 'currency', currency: 'USD' }).format(-42.5);\n"
        "window.nfPct = new Intl.NumberFormat('en-US', { style: 'percent', minimumFractionDigits: 1 }).format(0.875);\n"
        "window.nfDe  = new Intl.NumberFormat('de-DE', { minimumFractionDigits: 2, maximumFractionDigits: 2 }).format(1234.5);\n"
        "var dt = new Date(Date.UTC(1996, 4, 15, 14, 5, 9));\n"
        "window.dtLong = new Intl.DateTimeFormat('en-US', { timeZone: 'UTC', year: 'numeric', month: 'long', day: 'numeric' }).format(dt);\n"
        "window.dtDe   = new Intl.DateTimeFormat('de-DE', { timeZone: 'UTC', year: 'numeric', month: '2-digit', day: '2-digit' }).format(dt);\n"
        "window.dtTime = new Intl.DateTimeFormat('en-US', { timeZone: 'UTC', hour: '2-digit', minute: '2-digit', hour12: false }).format(dt);\n"
        "window.dtParts = new Intl.DateTimeFormat('en-US', { timeZone: 'UTC', year: 'numeric', month: 'short', day: 'numeric' }).formatToParts(dt).map(function(p){ return p.type; }).join(',');\n"
        "</script></body></html>", true);

    EXPECT_EQ(web.evalConsole("window.xhrStatus"), "200");
    EXPECT_EQ(web.evalConsole("window.xhrJsonVer"), "8");
    EXPECT_EQ(web.evalConsole("window.xhrCt"), "application/json");
    EXPECT_NE(web.evalConsole("window.xhrAllHdrs").find("content-type: application/json"), std::string::npos);
    EXPECT_EQ(web.evalConsole("window.xhrUrlOk"), "true");
    EXPECT_EQ(web.evalConsole("window.xhrStates.join(',')"), "1,2,3,4");
    EXPECT_EQ(web.evalConsole("window.xhrEvents.join(',')"), "load,loadend");
    EXPECT_EQ(web.evalConsole("window.abortedEvt"), "true");
    EXPECT_EQ(web.evalConsole("window.x2State"), "0");

    EXPECT_EQ(web.evalConsole("window.nfUs"), "1,234,567.89");
    EXPECT_EQ(web.evalConsole("window.nfUsd"), "-$42.50");
    EXPECT_EQ(web.evalConsole("window.nfPct"), "87.5%");
    EXPECT_EQ(web.evalConsole("window.nfDe"), "1.234,50");
    EXPECT_EQ(web.evalConsole("window.dtLong"), "May 15, 1996");
    EXPECT_EQ(web.evalConsole("window.dtDe"), "15.05.1996");
    EXPECT_EQ(web.evalConsole("window.dtTime"), "14:05");
    EXPECT_EQ(web.evalConsole("window.dtParts"), "month,literal,day,literal,year");
}

TEST_F(BrowserRenderingFixture, CssKeyframesAnimationsDirectionsFillModeAndEvents) {
    mac::WebEngine web(qd);
    web.loadHtml("about:keyframes_s9",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        "@keyframes pulseBar {"
        "  from { width: 40px; background-color: #ff0000; opacity: 1; }"
        "  50%  { width: 120px; background-color: #00cc00; opacity: 0.9; }"
        "  to   { width: 200px; background-color: #0000ff; opacity: 1; }"
        "}"
        "@keyframes revSlide {"
        "  0%   { width: 50px; background-color: #00aa00; }"
        "  100% { width: 180px; background-color: #cc00cc; }"
        "}"
        "#kbox { position:absolute; left:10px; top:10px; height:36px; width:40px; background-color:#ff0000;"
        "  animation: pulseBar 55ms linear 2 normal forwards; }"
        "#rbox { position:absolute; left:10px; top:60px; height:36px; width:180px; background-color:#cc00cc;"
        "  animation-name: revSlide; animation-duration: 50ms; animation-timing-function: linear;"
        "  animation-direction: reverse; animation-fill-mode: forwards; }"
        "</style></head><body>"
        "<div id='kbox'></div>"
        "<div id='rbox'></div>"
        "<script>\n"
        "window.aEvs = [];\n"
        "window.aNames = [];\n"
        "var kb = document.getElementById('kbox');\n"
        "kb.addEventListener('animationstart', function(e){ window.aEvs.push('start'); window.aNames.push(e.animationName); });\n"
        "kb.addEventListener('animationiteration', function(e){ window.aEvs.push('iter'); });\n"
        "kb.addEventListener('animationend', function(e){ window.aEvs.push('end'); window.endTime = e.elapsedTime; });\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // Pump at ~60Hz through 2 iterations of 55ms (~110ms total) + safety margin
    bool sawMidGreen = false;
    for (int i = 0; i < 16; ++i) {
        web.poll();
        web.render(vp, false);
        auto midPx = readRGB(qd, 30, 28);
        if (midPx.g > 90 && midPx.g > midPx.r) sawMidGreen = true;
        if (web.evalConsole("window.aEvs.indexOf('end') >= 0") == "true") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    web.poll();
    web.render(vp, false);

    // 1. Dispatched animationstart, animationiteration, animationend with correct animationName & elapsedTime!
    std::string evs = web.evalConsole("window.aEvs.join(',')");
    EXPECT_NE(evs.find("start"), std::string::npos) << "evs=" << evs;
    EXPECT_NE(evs.find("iter"), std::string::npos) << "evs=" << evs;
    EXPECT_NE(evs.find("end"), std::string::npos) << "evs=" << evs;
    EXPECT_EQ(web.evalConsole("window.aNames[0]"), "pulseBar");
    EXPECT_GT(std::atof(web.evalConsole("window.endTime").c_str()), 0.08);
    EXPECT_TRUE(sawMidGreen);

    // 2. fill-mode: forwards holds final 100% state on #kbox (width=200px blue at x=180, y=28)!
    auto endK = readRGB(qd, 180, 28);
    EXPECT_GT(endK.b, 200); EXPECT_LT(endK.r, 40);

    // 3. animation-direction: reverse + fill-mode: forwards finishes at 0% keyframe on #rbox (width=50px green at x=30, white past x=75)!
    auto endRIn = readRGB(qd, 30, 78);
    auto endROut = readRGB(qd, 120, 78);
    EXPECT_GT(endRIn.g, 130); EXPECT_LT(endRIn.r, 40);
    EXPECT_GT(endROut.r, 235); EXPECT_GT(endROut.g, 235); EXPECT_GT(endROut.b, 235);
}

TEST_F(BrowserRenderingFixture, CssLogicalPropertiesColorMixAndIsWhereSelectors) {
    mac::WebEngine web(qd);
    web.loadHtml("about:css_s9",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".logbox { position:absolute; inset-block-start:12px; inset-inline-start:16px;"
        "  inline-size:90px; block-size:44px; padding-inline:10px; padding-block:6px;"
        "  border-inline-start:6px solid #00aa00; border-block-end:6px solid #0000ee;"
        "  background: color-mix(in srgb, #ff0000 50%, #0000ff); }"
        ".mix2 { position:absolute; inset: 12px 0 0 130px; inline-size:60px; block-size:44px;"
        "  background: color-mix(in srgb, #00ff00 25%, #0000ff); }"
        ".card :is(.alpha, .beta) { background:#2e7d32; color:#ffffff; }"
        ":where(section, article) .note { background:#6a1b9a; color:#ffffff; }"
        "</style></head><body>"
        "<div class='logbox'></div>"
        "<div class='mix2'></div>"
        "<div class='card' style='position:absolute;inset-block-start:80px;inset-inline-start:16px;'>"
        "  <div class='alpha' style='inline-size:60px;block-size:28px;'>A</div>"
        "  <div class='beta' style='margin-block-start:6px;inline-size:60px;block-size:28px;'>B</div>"
        "</div>"
        "<article style='position:absolute;inset-block-start:80px;inset-inline-start:110px;'>"
        "  <div class='note' style='inline-size:80px;block-size:28px;'>Note</div>"
        "</article>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Logical positioning + sizing + border-inline-start (left green) + border-block-end (bottom blue) + color-mix 50/50 purple!
    auto bLeft = readRGB(qd, 18, 34);
    auto bMix  = readRGB(qd, 60, 34);
    auto bBot  = readRGB(qd, 60, 68);
    EXPECT_GT(bLeft.g, 140); EXPECT_LT(bLeft.r, 40);
    EXPECT_NEAR(bMix.r, 128, 12); EXPECT_LE(bMix.g, 12); EXPECT_NEAR(bMix.b, 128, 12);
    EXPECT_GT(bBot.b, 180); EXPECT_LT(bBot.r, 40);

    // 2. color-mix(in srgb, #00ff00 25%, #0000ff) -> (0, 64, 191) at (155, 34)!
    auto m2 = readRGB(qd, 155, 34);
    EXPECT_LE(m2.r, 12); EXPECT_NEAR(m2.g, 64, 12); EXPECT_NEAR(m2.b, 191, 12);

    // 3. :is(.alpha, .beta) painted both green (#2e7d32) AND :where(section, article) .note painted purple (#6a1b9a)!
    auto pAlpha = readRGB(qd, 40, 94);
    auto pBeta  = readRGB(qd, 40, 128);
    auto pNote  = readRGB(qd, 150, 94);
    EXPECT_NEAR(pAlpha.g, 125, 18); EXPECT_LT(pAlpha.r, 70);
    EXPECT_NEAR(pBeta.g, 125, 18); EXPECT_LT(pBeta.r, 70);
    EXPECT_NEAR(pNote.r, 106, 18); EXPECT_NEAR(pNote.b, 154, 18);
}

TEST_F(BrowserRenderingFixture, Html5TemplateAndShadowDomSlotProjection) {
    mac::WebEngine web(qd);
    web.loadHtml("about:tpl_shadow_s9",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;color:#111111;'>"
        "<template id='cardTpl'><div class='item' style='background:#e3f2fd;padding:6px;'><b class='ttl'>Inert Title</b>: <span class='val'>0</span></div></template>"
        "<div id='mount'></div>"
        "<div id='host'><span slot='hdr'>Projected Header</span>Main Slotted Content</div>"
        "<div id='closedHost'>Hidden Shadow</div>"
        "<script>\n"
        "// 1. Verify <template> content query + deep clone + append into live DOM\n"
        "var tpl = document.getElementById('cardTpl');\n"
        "window.tplInitial = tpl.content.querySelector('.ttl').textContent;\n"
        "var frag = tpl.content.cloneNode(true);\n"
        "frag.querySelector('.ttl').textContent = 'PowerPC 604e';\n"
        "frag.querySelector('.val').textContent = '200 MHz';\n"
        "document.getElementById('mount').appendChild(frag);\n"
        "// 2. Attach open Shadow DOM with named <slot>, default <slot>, fallback <slot>, and :host styling!\n"
        "var host = document.getElementById('host');\n"
        "var sr = host.attachShadow({ mode: 'open' });\n"
        "window.openRefMatch = (host.shadowRoot === sr);\n"
        "sr.innerHTML = '<style>:host { background:#fff3e0; padding:6px; }</style>'\n"
        "             + '<div class=\"sh-h\"><slot name=\"hdr\">FallbackHdr</slot></div>'\n"
        "             + '<div class=\"sh-b\"><slot>FallbackBody</slot></div>'\n"
        "             + '<div class=\"sh-f\"><slot name=\"missing\">DefaultFallback</slot></div>';\n"
        "window.srQueryOk = !!sr.querySelector('.sh-h');\n"
        "// 3. Closed shadow root keeps host.shadowRoot === null\n"
        "var ch = document.getElementById('closedHost');\n"
        "var csr = ch.attachShadow({ mode: 'closed' });\n"
        "window.closedIsNull = (ch.shadowRoot === null && csr !== null);\n"
        "</script></body></html>", true);
    web.render(vp, false);

    EXPECT_EQ(web.evalConsole("window.tplInitial"), "Inert Title");
    EXPECT_EQ(web.evalConsole("window.openRefMatch"), "true");
    EXPECT_EQ(web.evalConsole("window.srQueryOk"), "true");
    EXPECT_EQ(web.evalConsole("window.closedIsNull"), "true");

    web.selectAllText();
    std::string txt = web.selectedText();
    // Inert template text was NOT rendered, cloned/mutated text WAS rendered!
    EXPECT_EQ(txt.find("Inert Title"), std::string::npos);
    EXPECT_NE(txt.find("PowerPC 604e"), std::string::npos);
    EXPECT_NE(txt.find("200 MHz"), std::string::npos);
    // Shadow DOM projected named slot, default slot, and fallback slot cleanly!
    EXPECT_NE(txt.find("Projected Header"), std::string::npos);
    EXPECT_NE(txt.find("Main Slotted Content"), std::string::npos);
    EXPECT_NE(txt.find("DefaultFallback"), std::string::npos);
    // Template light blue background (#e3f2fd) and :host warm cream (#fff3e0) both painted!
    EXPECT_TRUE(hasRGBNear(qd, 8, 8, 300, 120, 227, 242, 253, 18));
    EXPECT_TRUE(hasRGBNear(qd, 8, 20, 300, 180, 255, 243, 224, 18));
}

TEST_F(BrowserRenderingFixture, SessionStorageBroadcastChannelAndFetchHeadersRequestResponse) {
    mac::WebEngine::clearWebStorage();
    mac::WebEngine web(qd);
    web.loadHtml("https://alpha.example/s9-apis",
        "<!DOCTYPE html><html><body><script>\n"
        "// 1. sessionStorage full CRUD\n"
        "sessionStorage.setItem('theme', 'platinum');\n"
        "sessionStorage.setItem('tab', '3');\n"
        "window.ssLen = sessionStorage.length;\n"
        "window.ssTheme = sessionStorage.getItem('theme');\n"
        "sessionStorage.removeItem('tab');\n"
        "window.ssAfterRem = sessionStorage.length;\n"
        "// 2. BroadcastChannel pub/sub (delivers to peers, never self, respects channel name & close())\n"
        "var bc1 = new BroadcastChannel('mac-sync');\n"
        "var bc2 = new BroadcastChannel('mac-sync');\n"
        "var bcOther = new BroadcastChannel('other-chan');\n"
        "window.bcLog = [];\n"
        "bc1.onmessage = function(e) { window.bcLog.push('self:' + e.data.v); };\n"
        "bc2.addEventListener('message', function(e) { window.bcLog.push('peer:' + e.data.v); });\n"
        "bcOther.onmessage = function(e) { window.bcLog.push('other:' + e.data.v); };\n"
        "bc1.postMessage({ v: 42 });\n"
        "bc2.close();\n"
        "bc1.postMessage({ v: 99 });\n"
        "// 3. Fetch Headers, Request, Response & fetch(Request)\n"
        "var h = new Headers([['X-One', '1']]);\n"
        "h.append('X-One', '2');\n"
        "h.set('Accept', 'application/json');\n"
        "window.hdrCheck = h.get('x-one') + '|' + h.has('accept') + '|' + h.keys().sort().join(',');\n"
        "var rJson = Response.json({ milestone: 13 }, { status: 201 });\n"
        "window.rJsonMeta = (rJson instanceof Response) + ':' + rJson.status + ':' + rJson.ok + ':' + rJson.headers.get('content-type');\n"
        "rJson.clone().json().then(function(o){ window.rJsonVal = o.milestone; });\n"
        "var rRedir = Response.redirect('https://macweb.org/', 301);\n"
        "window.rRedirMeta = rRedir.status + ':' + rRedir.headers.get('location');\n"
        "var bUrl = URL.createObjectURL(new Blob([JSON.stringify({ ok: 'yes' })], { type: 'application/json' }));\n"
        "var req = new Request(bUrl, { method: 'GET', headers: { 'X-Req': 'ok' } });\n"
        "window.reqInfo = (req instanceof Request) + ':' + req.method + ':' + req.clone().headers.get('x-req');\n"
        "fetch(req).then(function(resp) {\n"
        "  window.fetchIsResp = (resp instanceof Response);\n"
        "  return resp.json();\n"
        "}).then(function(d) { window.fetchJsonOk = d.ok; });\n"
        "</script></body></html>", true);

    EXPECT_EQ(web.evalConsole("window.ssLen"), "2");
    EXPECT_EQ(web.evalConsole("window.ssTheme"), "platinum");
    EXPECT_EQ(web.evalConsole("window.ssAfterRem"), "1");
    EXPECT_EQ(web.evalConsole("window.bcLog.join(',')"), "peer:42");
    EXPECT_EQ(web.evalConsole("window.hdrCheck"), "1, 2|true|accept,x-one");
    EXPECT_EQ(web.evalConsole("window.rJsonMeta"), "true:201:true:application/json");
    EXPECT_EQ(web.evalConsole("window.rJsonVal"), "13");
    EXPECT_EQ(web.evalConsole("window.rRedirMeta"), "301:https://macweb.org/");
    EXPECT_EQ(web.evalConsole("window.reqInfo"), "true:GET:ok");
    EXPECT_EQ(web.evalConsole("window.fetchIsResp"), "true");
    EXPECT_EQ(web.evalConsole("window.fetchJsonOk"), "yes");

    // Verify per-origin isolation on sessionStorage!
    web.loadHtml("https://beta.example/other", "<!DOCTYPE html><html><body></body></html>", true);
    EXPECT_EQ(web.evalConsole("sessionStorage.getItem('theme')"), "null");
    web.loadHtml("https://alpha.example/back", "<!DOCTYPE html><html><body></body></html>", true);
    EXPECT_EQ(web.evalConsole("sessionStorage.getItem('theme')"), "platinum");
}

TEST_F(BrowserRenderingFixture, ReaderModeExtractsArticleStripsChromeAndTogglesCleanly) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/post",
        "<!DOCTYPE html><html><head><title>PowerPC 604 History</title></head>"
        "<body style='margin:0;background:#101010;color:#eeeeee;'>"
        "<nav>NOISY_NAV_MENU_LINKS</nav>"
        "<aside>SIDEBAR_AD_BANNER</aside>"
        "<article>"
        "  <h2>Inside the PowerPC 604</h2>"
        "  <p>The PowerPC 604 brought superscalar execution to Classic Macintosh desktops.</p>"
        "  <blockquote>Speed and elegance in System 7.5.5.</blockquote>"
        "</article>"
        "<footer>COPYRIGHT_NOISE_FOOTER</footer>"
        "</body></html>", false);
    web.render(vp, false);
    EXPECT_FALSE(web.isReaderMode());
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("NOISY_NAV_MENU_LINKS"), std::string::npos);

    // Toggle Reader Mode ON -> extracts <article>, strips <nav>/<aside>/<footer>, renders warm paper background!
    EXPECT_TRUE(web.toggleReaderMode());
    EXPECT_TRUE(web.isReaderMode());
    web.render(vp, false);
    auto bgPx = readRGB(qd, 4, 4);
    EXPECT_NEAR(bgPx.r, 253, 8); EXPECT_NEAR(bgPx.g, 251, 8); EXPECT_NEAR(bgPx.b, 245, 8);
    web.selectAllText();
    std::string rTxt = web.selectedText();
    EXPECT_NE(rTxt.find("Reader Mode"), std::string::npos);
    EXPECT_NE(rTxt.find("PowerPC 604 History"), std::string::npos);
    EXPECT_NE(rTxt.find("superscalar execution"), std::string::npos);
    EXPECT_EQ(rTxt.find("NOISY_NAV_MENU_LINKS"), std::string::npos);
    EXPECT_EQ(rTxt.find("SIDEBAR_AD_BANNER"), std::string::npos);
    EXPECT_EQ(rTxt.find("COPYRIGHT_NOISE_FOOTER"), std::string::npos);

    // Toggle Reader Mode OFF -> restores exact original dark page!
    EXPECT_TRUE(web.toggleReaderMode());
    EXPECT_FALSE(web.isReaderMode());
    web.render(vp, false);
    auto origBg = readRGB(qd, 4, 4);
    EXPECT_LE(origBg.r, 30); EXPECT_LE(origBg.g, 30); EXPECT_LE(origBg.b, 30);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("NOISY_NAV_MENU_LINKS"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, CssNestingAndContainerQueriesResponsiveComponents) {
    mac::WebEngine web(qd);
    web.loadHtml("about:nest_cq_s10",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".parent {"
        "  position:absolute; left:10px; top:10px; width:140px; height:40px; background:#eeeeee;"
        "  & .child { width:60px; height:30px; background:#1565c0; }"
        "  &.active { border-left:8px solid #d32f2f; }"
        "  .sub { position:absolute; left:70px; top:0; width:60px; height:30px; background:#00897b; }"
        "}"
        ".wide-box { position:absolute; left:10px; top:70px; width:420px; container-type:inline-size; }"
        ".narrow-box { position:absolute; left:10px; top:120px; width:180px; container-name:sidebar; container-type:inline-size; }"
        ".card { width:100px; height:36px; background:#cc0000; }"
        "@container (min-width: 350px) { .card { background:#2e7d32; } }"
        "@container sidebar (width <= 200px) { .card { background:#6a1b9a; } }"
        "</style></head><body>"
        "<div class='parent active'><div class='child'></div><div class='sub'></div></div>"
        "<div class='wide-box'><div class='card'></div></div>"
        "<div class='narrow-box'><div class='card'></div></div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. CSS Nesting: &.active red left border (x=13, y=25), & .child blue (x=35, y=25), .sub teal (x=100, y=25)!
    auto pBorder = readRGB(qd, 13, 25);
    auto pChild  = readRGB(qd, 35, 25);
    auto pSub    = readRGB(qd, 100, 25);
    EXPECT_GT(pBorder.r, 180); EXPECT_LT(pBorder.g, 70);
    EXPECT_GT(pChild.b, 160); EXPECT_LT(pChild.r, 60);
    EXPECT_GT(pSub.g, 110); EXPECT_GT(pSub.b, 100); EXPECT_LT(pSub.r, 40);

    // 2. @container queries: .wide-box (420px) card matches (min-width: 350px) -> green;
    //    .narrow-box (180px, named sidebar) matches `sidebar (width <= 200px)` -> purple!
    auto pWide   = readRGB(qd, 50, 88);
    auto pNarrow = readRGB(qd, 50, 138);
    EXPECT_NEAR(pWide.g, 125, 18); EXPECT_LT(pWide.r, 70);
    EXPECT_NEAR(pNarrow.r, 106, 18); EXPECT_NEAR(pNarrow.b, 154, 18);
}

TEST_F(BrowserRenderingFixture, ConicGradientAndRepeatingLinearRadialGradients) {
    mac::WebEngine web(qd);
    web.loadHtml("about:grads_s10",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".pie { position:absolute; left:10px; top:10px; width:100px; height:100px; clip-path:circle(50% at 50% 50%);"
        "  background: conic-gradient(from 0deg, #ff0000 0deg 120deg, #00cc00 120deg 240deg, #0000ff 240deg 360deg); }"
        ".rlg { position:absolute; left:130px; top:10px; width:128px; height:50px;"
        "  background: repeating-linear-gradient(90deg, #dd0000 0px 16px, #ffffff 16px 32px); }"
        ".rrg { position:absolute; left:130px; top:72px; width:96px; height:96px;"
        "  background: repeating-radial-gradient(circle, #0044dd 0px 12px, #ffee00 12px 24px); }"
        "</style></head><body>"
        "<div class='pie'></div><div class='rlg'></div><div class='rrg'></div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Conic gradient pie chart centered at (60, 60):
    //    60deg (upper-right: 85, 45) -> red, 180deg (bottom: 60, 90) -> green, 300deg (upper-left: 35, 45) -> blue!
    //    Corner (12, 12) outside circle(50%) stays clipped white!
    auto pieRed   = readRGB(qd, 85, 45);
    auto pieGreen = readRGB(qd, 60, 90);
    auto pieBlue  = readRGB(qd, 35, 45);
    auto pieClip  = readRGB(qd, 12, 12);
    EXPECT_GT(pieRed.r, 220); EXPECT_LT(pieRed.g, 30);
    EXPECT_GT(pieGreen.g, 180); EXPECT_LT(pieGreen.r, 30);
    EXPECT_GT(pieBlue.b, 220); EXPECT_LT(pieBlue.r, 30);
    EXPECT_GT(pieClip.r, 240); EXPECT_GT(pieClip.g, 240); EXPECT_GT(pieClip.b, 240);

    // 2. repeating-linear-gradient: x=138 red, x=154 white, x=170 red, x=186 white!
    auto r1 = readRGB(qd, 138, 35);
    auto w1 = readRGB(qd, 154, 35);
    auto r2 = readRGB(qd, 170, 35);
    auto w2 = readRGB(qd, 186, 35);
    EXPECT_GT(r1.r, 190); EXPECT_LT(r1.g, 40);
    EXPECT_GT(w1.r, 235); EXPECT_GT(w1.g, 235); EXPECT_GT(w1.b, 235);
    EXPECT_GT(r2.r, 190); EXPECT_LT(r2.g, 40);
    EXPECT_GT(w2.r, 235); EXPECT_GT(w2.g, 235); EXPECT_GT(w2.b, 235);

    // 3. repeating-radial-gradient centered at (178, 120): r=4 blue, r=18 yellow, r=30 blue!
    auto rad0 = readRGB(qd, 182, 120);
    auto rad1 = readRGB(qd, 196, 120);
    auto rad2 = readRGB(qd, 208, 120);
    EXPECT_GT(rad0.b, 170); EXPECT_LT(rad0.r, 50);
    EXPECT_GT(rad1.r, 200); EXPECT_GT(rad1.g, 190); EXPECT_LT(rad1.b, 60);
    EXPECT_GT(rad2.b, 170); EXPECT_LT(rad2.r, 50);
}

TEST_F(BrowserRenderingFixture, ExclusiveDetailsNameAccordionAndHtmlPopoverApi) {
    mac::WebEngine web(qd);
    web.loadHtml("about:acc_pop_s10",
        "<!DOCTYPE html><html><body style='margin:0;padding:10px;background:#ffffff;color:#111111;position:relative;'>"
        "<details id='d1' name='faq' open><summary>FAQ One</summary><p>FIRST_ACCORDION_BODY</p></details>"
        "<details id='d2' name='faq'><summary>FAQ Two</summary><p>SECOND_ACCORDION_BODY</p></details>"
        "<details id='d3' name='other' open><summary>Other Group</summary><p>OTHER_GROUP_BODY</p></details>"
        "<button id='popBtn' type='button' popovertarget='pop1' style='position:absolute;left:260px;top:12px;width:120px;height:26px;'>Toggle Popover</button>"
        "<div id='pop1' popover style='background:#e8f5e9;'><p>POPOVER_ONE_VISIBLE</p></div>"
        "<div id='pop2' popover style='background:#fff3e0;'><p>POPOVER_TWO_VISIBLE</p></div>"
        "<script>\n"
        "window.popEvs = [];\n"
        "var p1 = document.getElementById('pop1');\n"
        "p1.addEventListener('beforetoggle', function(e){ window.popEvs.push('bt:' + e.oldState + '->' + e.newState); });\n"
        "p1.addEventListener('toggle', function(e){ window.popEvs.push('tg:' + e.oldState + '->' + e.newState); });\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Initial state: d1 & d3 open, d2 closed, pop1 hidden!
    web.selectAllText();
    std::string initTxt = web.selectedText();
    EXPECT_NE(initTxt.find("FIRST_ACCORDION_BODY"), std::string::npos);
    EXPECT_EQ(initTxt.find("SECOND_ACCORDION_BODY"), std::string::npos);
    EXPECT_NE(initTxt.find("OTHER_GROUP_BODY"), std::string::npos);
    EXPECT_EQ(initTxt.find("POPOVER_ONE_VISIBLE"), std::string::npos);

    // 2. Open d2 via JS -> automatically closes d1 (same name='faq'), while d3 (name='other') stays open!
    web.evalConsole("document.getElementById('d2').open = true;");
    EXPECT_EQ(web.evalConsole("document.getElementById('d1').open"), "false");
    EXPECT_EQ(web.evalConsole("document.getElementById('d2').open"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('d3').open"), "true");
    web.render(vp, false);
    web.selectAllText();
    std::string accTxt = web.selectedText();
    EXPECT_EQ(accTxt.find("FIRST_ACCORDION_BODY"), std::string::npos);
    EXPECT_NE(accTxt.find("SECOND_ACCORDION_BODY"), std::string::npos);
    EXPECT_NE(accTxt.find("OTHER_GROUP_BODY"), std::string::npos);

    // 3. Click <button popovertarget="pop1"> at (300, 24) -> shows pop1, fires beforetoggle + toggle, paints visible!
    EXPECT_TRUE(web.handleClick(300, 24, vp, false));
    EXPECT_EQ(web.evalConsole("window.popEvs.join(',')"), "bt:closed->open,tg:closed->open");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("POPOVER_ONE_VISIBLE"), std::string::npos);

    // 4. showPopover() on pop2 auto-closes pop1 (both popover='auto') & togglePopover(false) hides pop2!
    web.evalConsole("document.getElementById('pop2').showPopover();");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_EQ(web.selectedText().find("POPOVER_ONE_VISIBLE"), std::string::npos);
    EXPECT_NE(web.selectedText().find("POPOVER_TWO_VISIBLE"), std::string::npos);
    EXPECT_EQ(web.evalConsole("document.getElementById('pop2').togglePopover(false)"), "false");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_EQ(web.selectedText().find("POPOVER_TWO_VISIBLE"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, FormDataStyleSheetsQueueMicrotaskAndNavigatorClipboard) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s10-apis",
        "<!DOCTYPE html><html><head><style id='st0'>"
        "#dynBox { width: 80px; height: 40px; background-color: #cc0000; }"
        "</style></head><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<div id='dynBox'></div>"
        "<form id='fdForm'>"
        "  <input name='user' value='macfan'>"
        "  <input type='checkbox' name='agree' value='yes' checked>"
        "  <input type='checkbox' name='skipme' value='no'>"
        "  <button type='submit' name='sub'>Send</button>"
        "</form>"
        "<script>\n"
        "// 1. FormData(formEl) + CRUD + fetch({body: fd})\n"
        "var fd = new FormData(document.getElementById('fdForm'));\n"
        "fd.append('tag', 'ppc');\n"
        "fd.append('tag', '68k');\n"
        "window.fdUser = fd.get('user');\n"
        "window.fdAgree = fd.get('agree');\n"
        "window.fdSkip = fd.has('skipme');\n"
        "window.fdTags = fd.getAll('tag').join(',');\n"
        "fd.set('user', 'classicmac');\n"
        "window.fdUpdated = fd.get('user') + '|' + fd.keys().join(',');\n"
        "// 2. queueMicrotask ordering\n"
        "window.qmOrder = ['sync1'];\n"
        "queueMicrotask(function(){ window.qmOrder.push('micro1'); });\n"
        "window.qmOrder.push('sync2');\n"
        "// 3. navigator.clipboard writeText / readText\n"
        "navigator.clipboard.writeText('Mac OS 7.5.5 Clipboard').then(function() {\n"
        "  return navigator.clipboard.readText();\n"
        "}).then(function(t) { window.clipRead = t; });\n"
        "// 4. document.styleSheets cssRules + insertRule\n"
        "window.sheetCount = document.styleSheets.length;\n"
        "window.initRules = document.styleSheets[0].cssRules.length;\n"
        "document.styleSheets[0].insertRule('#dynBox { background-color: #00aa44; }', 1);\n"
        "window.afterInsertRules = document.styleSheets[0].cssRules.length;\n"
        "</script></body></html>", true);
    web.render(vp, false);

    EXPECT_EQ(web.evalConsole("window.fdUser"), "macfan");
    EXPECT_EQ(web.evalConsole("window.fdAgree"), "yes");
    EXPECT_EQ(web.evalConsole("window.fdSkip"), "false");
    EXPECT_EQ(web.evalConsole("window.fdTags"), "ppc,68k");
    EXPECT_EQ(web.evalConsole("window.fdUpdated"), "classicmac|agree,tag,tag,user");
    EXPECT_EQ(web.evalConsole("window.qmOrder.join(',')"), "sync1,sync2,micro1");
    EXPECT_EQ(web.evalConsole("window.clipRead"), "Mac OS 7.5.5 Clipboard");
    EXPECT_EQ(web.evalConsole("window.sheetCount"), "1");
    EXPECT_EQ(web.evalConsole("window.initRules"), "1");
    EXPECT_EQ(web.evalConsole("window.afterInsertRules"), "2");

    // insertRule painted #dynBox green (#00aa44); deleteRule(1) reverts #dynBox back to red (#cc0000)!
    auto greenPx = readRGB(qd, 30, 25);
    EXPECT_GT(greenPx.g, 140); EXPECT_LT(greenPx.r, 40);
    web.evalConsole("document.styleSheets[0].deleteRule(1);");
    web.render(vp, false);
    auto redPx = readRGB(qd, 30, 25);
    EXPECT_GT(redPx.r, 170); EXPECT_LT(redPx.g, 40);
}

TEST_F(BrowserRenderingFixture, ViewPageSourceSyntaxHighlightingAndPageInfoReport) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/hello",
        "<!DOCTYPE html>\n<html><head><title>MacWeb Info Test</title></head>\n"
        "<body><!-- Classic Comment -->\n"
        "<h1 id=\"hdr\">Hello &amp; Welcome</h1>\n"
        "<a href=\"https://example.org\">Link</a>\n"
        "<form><input name=\"q\"></form>\n"
        "</body></html>", false);
    web.render(vp, false);

    std::string vsHtml = web.buildViewSourceHtml();
    EXPECT_NE(vsHtml.find("View Page Source"), std::string::npos);
    EXPECT_NE(vsHtml.find("class='hl-tag'"), std::string::npos);
    EXPECT_NE(vsHtml.find("class='hl-attr'"), std::string::npos);
    EXPECT_NE(vsHtml.find("class='hl-val'"), std::string::npos);
    EXPECT_NE(vsHtml.find("class='hl-com'"), std::string::npos);
    EXPECT_NE(vsHtml.find("class='hl-ent'"), std::string::npos);
    EXPECT_NE(vsHtml.find("vs-ln'>4<"), std::string::npos);

    std::string piHtml = web.buildPageInfoHtml();
    EXPECT_NE(piHtml.find("MacWeb Info Test"), std::string::npos);
    EXPECT_NE(piHtml.find("https://classic.example/hello"), std::string::npos);
    EXPECT_NE(piHtml.find("HTTPS / TLS Encrypted"), std::string::npos);
    EXPECT_NE(piHtml.find("1 links"), std::string::npos);
    EXPECT_NE(piHtml.find("1 forms"), std::string::npos);

    // Render both views cleanly without crashing!
    web.loadHtml("view-source:https://classic.example/hello", vsHtml, false);
    web.render(vp, false);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("Classic Comment"), std::string::npos);

    web.loadHtml("about:page-info", piHtml, false);
    web.render(vp, false);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("HTTPS / TLS Encrypted"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, CssTextShadowMultiLayerAndTextOverflowEllipsis) {
    mac::WebEngine web(qd);
    web.loadHtml("about:ts_ellipsis_s11",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".ts { position:absolute; left:10px; top:6px; font-size:34px; font-weight:bold; color:#0000ff;"
        "  text-shadow: 6px 6px 0 #ff0000, -4px -4px 0 #00c000; }"
        ".el { position:absolute; left:10px; top:80px; width:150px; white-space:nowrap; overflow:hidden;"
        "  text-overflow:ellipsis; font-size:16px; color:#111111; }"
        "</style></head><body>"
        "<div class='ts'>MacWeb</div>"
        "<div class='el'>ClassicMacintoshPowerPCSystemSevenFiveFiveTruncatedWithEllipsis</div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. Multi-layer text-shadow: blue main glyphs + red (+6,+6) shadow + green (-4,-4) shadow all painted,
    //    with the main blue text layered ON TOP of both shadows!
    int blue = 0, red = 0, green = 0;
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 200; ++x) {
            auto p = readRGB(qd, x, y);
            if (p.b > 200 && p.r < 60 && p.g < 60) ++blue;
            else if (p.r > 200 && p.g < 60 && p.b < 60) ++red;
            else if (p.g > 150 && p.r < 60 && p.b < 60) ++green;
        }
    }
    EXPECT_GT(blue, 120);
    EXPECT_GT(red, 40);
    EXPECT_GT(green, 40);
    EXPECT_GT(blue, red);

    // 2. text-overflow: ellipsis truncates inside the 150px box (zero ink past x=161) and paints an ellipsis!
    EXPECT_EQ(countNonWhiteRGB(qd, 162, 78, 400, 102), 0);
    EXPECT_GT(countNonWhiteRGB(qd, 130, 78, 161, 102), 3);
    // Like Chrome/Firefox, selecting & copying ellipsized text still yields the FULL underlying DOM text!
    web.selectAllText();
    std::string sel = web.selectedText();
    EXPECT_NE(sel.find("ClassicMacintoshPowerPCSystemSevenFiveFiveTruncatedWithEllipsis"), std::string::npos) << sel;
}

TEST_F(BrowserRenderingFixture, CssOutlineOffsetAccentColorAndMaskImageGradients) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s11-visual",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; position:relative; }"
        ".ol { position:absolute; left:40px; top:20px; width:80px; height:30px; background:#dddddd;"
        "  outline:3px solid #d00000; outline-offset:6px; }"
        ".acc { accent-color:#d81b60; }"
        ".cb { position:absolute; left:20px; top:84px; width:16px; height:16px; }"
        ".rd { position:absolute; left:50px; top:84px; width:16px; height:16px; }"
        ".rg { position:absolute; left:90px; top:82px; width:120px; height:20px; }"
        ".pg { position:absolute; left:230px; top:85px; width:100px; height:14px; }"
        ".mk { position:absolute; left:20px; top:130px; width:200px; height:40px; background:#0000ff;"
        "  mask-image:linear-gradient(to right, #000000, transparent);"
        "  -webkit-mask-image:linear-gradient(to right, #000000, transparent); }"
        "</style></head><body>"
        "<div class='ol'></div>"
        "<div class='acc'>"
        "  <input class='cb' type='checkbox' checked>"
        "  <input class='rd' type='radio' checked>"
        "  <input class='rg' type='range' min='0' max='100' value='90'>"
        "  <progress class='pg' value='80' max='100'></progress>"
        "</div>"
        "<div class='mk'></div>"
        "</body></html>", false);
    web.render(vp, false);

    // 1. outline + outline-offset: red ring 6px outside the box (x=31..33), untouched white gap (x=36), gray box (x=60)!
    auto olRing = readRGB(qd, 32, 35);
    auto olGap  = readRGB(qd, 36, 35);
    auto olBox  = readRGB(qd, 60, 35);
    EXPECT_GT(olRing.r, 180); EXPECT_LT(olRing.g, 50);
    EXPECT_GT(olGap.r, 240); EXPECT_GT(olGap.g, 240); EXPECT_GT(olGap.b, 240);
    EXPECT_NEAR(olBox.r, 221, 10); EXPECT_NEAR(olBox.g, 221, 10);

    // 2. accent-color: #d81b60 (216, 27, 96) inherited into checkbox, radio, range fill, and <progress> bar!
    EXPECT_TRUE(hasRGBNear(qd, 18, 82, 40, 104, 216, 27, 96, 30));
    EXPECT_TRUE(hasRGBNear(qd, 48, 82, 70, 104, 216, 27, 96, 30));
    EXPECT_TRUE(hasRGBNear(qd, 90, 82, 200, 102, 216, 27, 96, 30));
    EXPECT_TRUE(hasRGBNear(qd, 230, 85, 300, 99, 216, 27, 96, 30));
    EXPECT_FALSE(hasRGBNear(qd, 18, 82, 330, 104, 26, 115, 232, 20)); // default blue fully replaced!

    // 3. mask-image: linear-gradient(to right, black, transparent) fades the blue box from opaque to invisible!
    auto mkLeft  = readRGB(qd, 24, 150);
    auto mkMid   = readRGB(qd, 120, 150);
    auto mkRight = readRGB(qd, 216, 150);
    EXPECT_GT(mkLeft.b, 220); EXPECT_LT(mkLeft.r, 50);
    EXPECT_GT(mkMid.r, 60); EXPECT_LT(mkMid.r, 200); EXPECT_GT(mkMid.b, 220);
    EXPECT_GT(mkRight.r, 225); EXPECT_GT(mkRight.g, 225);
}

TEST_F(BrowserRenderingFixture, CustomElementsLifecycleShadowDomAndAttributeCallbacks) {
    mac::WebEngine web(qd);
    web.loadHtml("about:custom_elements_s11",
        "<!DOCTYPE html><html><body style='margin:0;padding:8px;background:#ffffff;color:#111111;'>"
        "<mac-badge id='b1' label='Quadra 840AV' tone='green'></mac-badge>"
        "<div id='host2' style='margin-top:10px;'></div>"
        "<script>\n"
        "window.ceLog = [];\n"
        "class MacBadge extends HTMLElement {\n"
        "  static get observedAttributes() { return ['label', 'tone']; }\n"
        "  constructor() { super(); this.renders = 0; ceLog.push('ctor'); }\n"
        "  connectedCallback() { ceLog.push('connected:' + this.getAttribute('label')); this.render(); }\n"
        "  disconnectedCallback() { ceLog.push('disconnected:' + this.getAttribute('label')); }\n"
        "  attributeChangedCallback(n, o, v) { ceLog.push('attr:' + n + ':' + o + '->' + v); if (this.shadowRoot) this.render(); }\n"
        "  render() {\n"
        "    if (!this.shadowRoot) this.attachShadow({ mode: 'open' });\n"
        "    var bg = (this.getAttribute('tone') === 'green') ? '#2e7d32' : '#c62828';\n"
        "    this.shadowRoot.innerHTML = '<span style=\"display:inline-block;padding:6px 10px;background:' + bg + ';color:#ffffff;\">BADGE:' + this.getAttribute('label') + '</span>';\n"
        "    this.renders++;\n"
        "  }\n"
        "}\n"
        "window.wd = 'pending';\n"
        "customElements.whenDefined('mac-badge').then(function(c) { window.wd = (c === MacBadge) ? 'resolved' : 'bad'; });\n"
        "customElements.define('mac-badge', MacBadge);\n"
        "window.getOk = (customElements.get('mac-badge') === MacBadge) && (customElements.getName(MacBadge) === 'mac-badge');\n"
        "window.instOk = document.getElementById('b1') instanceof MacBadge;\n"
        "try { customElements.define('nodash', class extends HTMLElement {}); } catch (e) { window.badName = e.name; }\n"
        "try { customElements.define('mac-badge', class extends HTMLElement {}); } catch (e) { window.dupName = e.name; }\n"
        "var b2 = document.createElement('mac-badge');\n"
        "b2.setAttribute('label', 'PowerBook 3400');\n"
        "b2.setAttribute('tone', 'red');\n"
        "document.getElementById('host2').appendChild(b2);\n"
        "</script></body></html>", true);
    web.render(vp, false);

    // 1. Lifecycle ordering: upgrade (ctor + initial observed attrs + connected), createElement, attrs, connected!
    EXPECT_EQ(web.evalConsole("window.ceLog.join(',')"),
              "ctor,attr:label:null->Quadra 840AV,attr:tone:null->green,connected:Quadra 840AV,"
              "ctor,attr:label:null->PowerBook 3400,attr:tone:null->red,connected:PowerBook 3400");
    EXPECT_EQ(web.evalConsole("window.wd"), "resolved");
    EXPECT_EQ(web.evalConsole("window.getOk"), "true");
    EXPECT_EQ(web.evalConsole("window.instOk"), "true");
    EXPECT_EQ(web.evalConsole("window.badName"), "SyntaxError");
    EXPECT_EQ(web.evalConsole("window.dupName"), "NotSupportedError");
    // View Page Source shows the ORIGINAL source with inline <script> intact (like real browsers)!
    std::string vsHtml = web.buildViewSourceHtml();
    EXPECT_NE(vsHtml.find("customElements.define("), std::string::npos);
    EXPECT_EQ(vsHtml.find("__mw_ce_"), std::string::npos);

    // 2. Shadow DOM rendered for BOTH the upgraded page element (green) and the created element (red)!
    web.selectAllText();
    std::string txt = web.selectedText();
    EXPECT_NE(txt.find("BADGE:Quadra 840AV"), std::string::npos);
    EXPECT_NE(txt.find("BADGE:PowerBook 3400"), std::string::npos);
    EXPECT_TRUE(hasRGBNear(qd, 0, 0, 400, 90, 46, 125, 50, 20));
    EXPECT_TRUE(hasRGBNear(qd, 0, 0, 400, 90, 198, 40, 40, 20));

    // 3. attributeChangedCallback re-render: flip b1 tone -> red (green badge disappears)!
    web.evalConsole("document.getElementById('b1').setAttribute('tone', 'red');");
    EXPECT_NE(web.evalConsole("window.ceLog.join(',')").find("attr:tone:green->red"), std::string::npos);
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 0, 0, 400, 90, 46, 125, 50, 20));

    // 4. Re-label the dynamically created badge via setAttribute -> parent HTML re-renders new label!
    web.evalConsole("document.getElementById('host2').firstElementChild.setAttribute('label', 'iMac G3');");
    web.render(vp, false);
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("BADGE:iMac G3"), std::string::npos);
    EXPECT_EQ(web.selectedText().find("BADGE:PowerBook 3400"), std::string::npos);

    // 5. removeChild -> disconnectedCallback + badge removed from rendered page!
    web.evalConsole("var h = document.getElementById('host2'); h.removeChild(h.firstElementChild);");
    EXPECT_NE(web.evalConsole("window.ceLog.join(',')").find("disconnected:iMac G3"), std::string::npos);
    web.render(vp, false);
    web.selectAllText();
    EXPECT_EQ(web.selectedText().find("BADGE:iMac G3"), std::string::npos);
    EXPECT_NE(web.selectedText().find("BADGE:Quadra 840AV"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, UserTimingAbortSignalTimeoutAnyAndUrlPattern) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s11-apis",
        "<!DOCTYPE html><html><body><script>\n"
        "performance.mark('boot-start');\n"
        "for (var i = 0; i < 20000; i++) {}\n"
        "performance.mark('boot-end', { detail: { phase: 'init' } });\n"
        "var m = performance.measure('boot', 'boot-start', 'boot-end');\n"
        "window.ut1 = (m.entryType === 'measure') + ':' + (m.duration >= 0) + ':' +\n"
        "  performance.getEntriesByType('mark').length + ':' + performance.getEntriesByName('boot').length;\n"
        "window.utDetail = performance.getEntriesByName('boot-end')[0].detail.phase;\n"
        "var m2 = performance.measure('fixed', { start: 10, duration: 25 });\n"
        "window.utFixed = m2.startTime + ':' + m2.duration;\n"
        "try { performance.measure('bad', 'no-such-mark'); } catch (e) { window.utErr = e.name; }\n"
        "performance.clearMarks('boot-start');\n"
        "window.utAfterClear = performance.getEntriesByType('mark').length;\n"
        "performance.clearMeasures();\n"
        "window.utMeasuresLeft = performance.getEntriesByType('measure').length;\n"
        "window.ts = AbortSignal.timeout(5);\n"
        "window.tsInitial = window.ts.aborted;\n"
        "var ac = new AbortController();\n"
        "var anyS = AbortSignal.any([ac.signal, AbortSignal.timeout(100000)]);\n"
        "window.anyLog = [];\n"
        "anyS.addEventListener('abort', function() { window.anyLog.push('abort:' + anyS.reason); });\n"
        "ac.abort('user-cancel');\n"
        "window.anyState = anyS.aborted + ':' + anyS.reason;\n"
        "var pre = AbortSignal.any([AbortSignal.abort('early')]);\n"
        "window.preState = pre.aborted + ':' + pre.reason;\n"
        "var p = new URLPattern({ pathname: '/books/:id' });\n"
        "window.up1 = p.test('https://example.com/books/123') + ':' + p.test('https://example.com/authors/9');\n"
        "window.up2 = p.exec('https://example.com/books/42').pathname.groups.id;\n"
        "var p2 = new URLPattern('https://:sub.macweb.org/files/*');\n"
        "var r2 = p2.exec('https://ppc.macweb.org/files/sys/7.5.5.img');\n"
        "window.up3 = r2.hostname.groups.sub + '|' + r2.pathname.groups['0'] + '|' + p2.test('https://ppc.example.org/files/x');\n"
        "var p3 = new URLPattern({ pathname: '/docs/:section?' });\n"
        "window.up4 = p3.test({ pathname: '/docs' }) + ':' + p3.test({ pathname: '/docs/intro' }) + ':' + p3.test({ pathname: '/docs/a/b' });\n"
        "var p4 = new URLPattern({ pathname: '/item/:num(\\\\d+)' });\n"
        "window.up5 = p4.test({ pathname: '/item/77' }) + ':' + p4.test({ pathname: '/item/abc' });\n"
        "</script></body></html>", true);

    EXPECT_EQ(web.evalConsole("window.ut1"), "true:true:2:1");
    EXPECT_EQ(web.evalConsole("window.utDetail"), "init");
    EXPECT_EQ(web.evalConsole("window.utFixed"), "10:25");
    EXPECT_EQ(web.evalConsole("window.utErr"), "SyntaxError");
    EXPECT_EQ(web.evalConsole("window.utAfterClear"), "1");
    EXPECT_EQ(web.evalConsole("window.utMeasuresLeft"), "0");

    EXPECT_EQ(web.evalConsole("window.tsInitial"), "false");
    std::this_thread::sleep_for(std::chrono::milliseconds(12));
    EXPECT_EQ(web.evalConsole("window.ts.aborted"), "true");
    EXPECT_EQ(web.evalConsole("window.ts.reason.name"), "TimeoutError");
    EXPECT_EQ(web.evalConsole("window.anyState"), "true:user-cancel");
    EXPECT_EQ(web.evalConsole("window.anyLog.join(',')"), "abort:user-cancel");
    EXPECT_EQ(web.evalConsole("window.preState"), "true:early");

    EXPECT_EQ(web.evalConsole("window.up1"), "true:false");
    EXPECT_EQ(web.evalConsole("window.up2"), "42");
    EXPECT_EQ(web.evalConsole("window.up3"), "ppc|sys/7.5.5.img|false");
    EXPECT_EQ(web.evalConsole("window.up4"), "true:true:false");
    EXPECT_EQ(web.evalConsole("window.up5"), "true:false");
}

TEST_F(BrowserRenderingFixture, LiveRealSiteSmokeTestsWikipediaAndMacintoshRepository) {
    // Live network smoke test: skipped cleanly when the build machine is offline / sandboxed.
    struct LiveSite { const char* url; const char* titleNeedle; int minContentH; };
    const LiveSite sites[] = {
        {"https://en.wikipedia.org/wiki/Macintosh", "Mac", 3000},
        {"https://www.macintoshrepository.org/", "Macintosh Repository", 2000},
    };
    int loadedCount = 0;
    for (const auto& site : sites) {
        mac::WebEngine web(qd);
        web.navigate(site.url, true);
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (web.isLoading() && std::chrono::steady_clock::now() < deadline) {
            web.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        web.poll();
        if (web.isLoading() || web.pageTitle().find(site.titleNeedle) == std::string::npos) {
            continue; // offline / blocked network -> counted as not loaded
        }
        ++loadedCount;
        web.render(vp, false);
        EXPECT_GE(web.contentHeight(), site.minContentH) << site.url;
        EXPECT_GT(countNonWhiteRGB(qd, 0, 0, 640, 480), 2000) << site.url;
        web.selectAllText();
        EXPECT_GT(web.selectedText().size(), 500u) << site.url;
    }
    if (loadedCount == 0) {
        GTEST_SKIP() << "Live network unavailable; skipping real-site smoke test.";
    }
}

// =========================================================================
// Sprint 12: CSS @layer, prefers-color-scheme / light-dark(), Canvas Path2D + clip + shadows +
// globalCompositeOperation, WHATWG Streams + Response.body + EventSource
// =========================================================================
TEST_F(BrowserRenderingFixture, CssCascadeLayersOrderingBeatsSpecificityAndUnlayeredWins) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s12-layers",
        "<!DOCTYPE html><html><head><style>"
        "@layer reset, theme;"
        "@layer theme { #a { background:#00a000; } .b { background:#0000d0; } }"
        "@layer reset { #a { background:#d00000; } div.b.b2#bx { background:#d00000; } }"
        ".c { background:#ff8800; }"
        "@layer theme { #c { background:#d00000; } }"
        "@layer theme.sub { .d { background:#d00000; } }"
        "@layer theme { .d { background:#8000a0; } }"
        "@layer { .e { background:#d00000; } }"
        "@layer { .e { background:#008080; } }"
        "body { margin:0; padding:0; background:#ffffff; }"
        "div { position:absolute; top:10px; width:40px; height:30px; }"
        "</style></head><body>"
        "<div id='a' style='left:10px'></div>"
        "<div id='bx' class='b b2' style='left:60px'></div>"
        "<div id='c' class='c' style='left:110px'></div>"
        "<div class='d' style='left:160px'></div>"
        "<div class='e' style='left:210px'></div>"
        "</body></html>", false);
    web.render(vp, false);
    // later layer (theme) beats earlier layer (reset)
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 30, 30, 0x00, 0xa0, 0x00, 24));
    // layer order beats specificity: theme `.b` (0,1,0) wins over reset `div.b.b2#bx` (1,2,1)
    EXPECT_TRUE(hasRGBNear(qd, 70, 20, 80, 30, 0x00, 0x00, 0xd0, 24));
    // unlayered `.c` beats the layered ID selector `#c`
    EXPECT_TRUE(hasRGBNear(qd, 120, 20, 130, 30, 0xff, 0x88, 0x00, 24));
    // a layer's own rules come after its sub-layers (theme > theme.sub)
    EXPECT_TRUE(hasRGBNear(qd, 170, 20, 180, 30, 0x80, 0x00, 0xa0, 24));
    // anonymous layers are ordered by appearance
    EXPECT_TRUE(hasRGBNear(qd, 220, 20, 230, 30, 0x00, 0x80, 0x80, 24));
    EXPECT_FALSE(hasRGBNear(qd, 0, 0, 260, 50, 0xd0, 0x00, 0x00, 10));
}

TEST_F(BrowserRenderingFixture, PrefersColorSchemeMediaMatchMediaListenersAndLightDark) {
    mac::WebEngine web(qd);
    EXPECT_FALSE(web.prefersDarkMode());
    web.loadHtml("https://classic.example/s12-scheme",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "#p { position:absolute; left:10px; top:10px; width:60px; height:30px; background:#ffffff; }"
        "@media (prefers-color-scheme: dark) { #p { background:#202020; } }"
        "@media screen and (prefers-color-scheme: light) { #p { background:#f0e000; } }"
        "#q { position:absolute; left:100px; top:10px; width:60px; height:30px;"
        "  background:light-dark(#00c000, #c000c0); }"
        "@media (prefers-reduced-motion: reduce) { #q { background:#ff0000; } }"
        "</style></head><body>"
        "<div id='p'></div><div id='q'></div>"
        "<div id='s' style='position:absolute; left:190px; top:10px; width:60px; height:30px;"
        " background:light-dark(#0000c0, #c0c000)'></div>"
        "<script>\n"
        "var mq = matchMedia('(prefers-color-scheme: dark)');\n"
        "window.mqInitial = mq.matches + ':' + matchMedia('(prefers-color-scheme: light)').matches;\n"
        "window.mqLog = [];\n"
        "mq.addEventListener('change', function(e) { window.mqLog.push('L:' + e.matches); });\n"
        "mq.onchange = function(e) { window.mqLog.push('O:' + e.matches); };\n"
        "window.mqWidth = matchMedia('(min-width: 200px)').matches + ':' + matchMedia('(max-width: 100px)').matches + ':' +\n"
        "  matchMedia('screen and (min-width: 300px) and (orientation: landscape)').matches + ':' +\n"
        "  matchMedia('print').matches + ':' + matchMedia('(width >= 320px)').matches + ':' +\n"
        "  matchMedia('not all and (prefers-color-scheme: dark)').matches + ':' + matchMedia('(prefers-reduced-motion: no-preference)').matches;\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.mqInitial"), "false:true");
    EXPECT_EQ(web.evalConsole("window.mqWidth"), "true:false:true:false:true:true:true");
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 30, 30, 0xf0, 0xe0, 0x00, 20));
    EXPECT_TRUE(hasRGBNear(qd, 110, 20, 120, 30, 0x00, 0xc0, 0x00, 20));
    EXPECT_TRUE(hasRGBNear(qd, 200, 20, 210, 30, 0x00, 0x00, 0xc0, 20));

    web.setPrefersDarkMode(true);
    EXPECT_TRUE(web.prefersDarkMode());
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 30, 30, 0x20, 0x20, 0x20, 12));
    EXPECT_TRUE(hasRGBNear(qd, 110, 20, 120, 30, 0xc0, 0x00, 0xc0, 20));
    EXPECT_TRUE(hasRGBNear(qd, 200, 20, 210, 30, 0xc0, 0xc0, 0x00, 20));
    EXPECT_EQ(web.evalConsole("window.mqLog.join(',')"), "O:true,L:true");
    EXPECT_EQ(web.evalConsole("matchMedia('(prefers-color-scheme: dark)').matches"), "true");

    web.setPrefersDarkMode(false);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 30, 30, 0xf0, 0xe0, 0x00, 20));
    EXPECT_TRUE(hasRGBNear(qd, 110, 20, 120, 30, 0x00, 0xc0, 0x00, 20));
    EXPECT_EQ(web.evalConsole("window.mqLog.join(',')"), "O:true,L:true,O:false,L:false");
}

TEST_F(BrowserRenderingFixture, Canvas2DPath2DClipShadowBlurAndCompositeOps) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s12-canvas",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#00ffff; } canvas { display:block; }"
        "</style></head><body>"
        "<canvas id='cv' width='300' height='150'></canvas>"
        "<script>\n"
        "var ctx = document.getElementById('cv').getContext('2d');\n"
        "ctx.fillStyle = '#ffffff'; ctx.fillRect(0, 0, 300, 150);\n"
        "var tri = new Path2D('M10 10 L70 10 L40 60 Z');\n"
        "ctx.fillStyle = '#ff0000'; ctx.fill(tri);\n"
        "var rr = new Path2D(); rr.roundRect(80, 10, 50, 40, 10);\n"
        "var moved = new Path2D(); moved.addPath(rr, { a: 1, b: 0, c: 0, d: 1, e: 0, f: 60 });\n"
        "ctx.fillStyle = '#0000ff'; ctx.fill(rr); ctx.fill(moved);\n"
        "ctx.save(); ctx.beginPath(); ctx.arc(180, 40, 25, 0, Math.PI * 2); ctx.clip();\n"
        "ctx.fillStyle = '#00a000'; ctx.fillRect(140, 0, 80, 80); ctx.restore();\n"
        "ctx.fillStyle = '#000000'; ctx.fillRect(220, 10, 10, 10);\n"
        "var ring = new Path2D(); ring.rect(260, 10, 40, 40); ring.rect(270, 20, 20, 20);\n"
        "ctx.fillStyle = '#000080'; ctx.fill(ring, 'evenodd');\n"
        "ctx.save(); ctx.shadowColor = 'rgba(0,0,0,0.8)'; ctx.shadowBlur = 6; ctx.shadowOffsetX = 8; ctx.shadowOffsetY = 8;\n"
        "ctx.fillStyle = '#ffcc00'; ctx.fillRect(10, 75, 40, 30); ctx.restore();\n"
        "ctx.fillStyle = '#ff0000'; ctx.fillRect(150, 90, 40, 40); ctx.fillRect(220, 60, 30, 30);\n"
        "ctx.globalCompositeOperation = 'multiply'; ctx.fillStyle = '#808080'; ctx.fillRect(170, 90, 40, 40);\n"
        "ctx.globalCompositeOperation = 'lighter'; ctx.fillStyle = '#0000ff'; ctx.fillRect(220, 60, 30, 30);\n"
        "ctx.globalCompositeOperation = 'destination-out'; ctx.fillRect(250, 100, 20, 20);\n"
        "ctx.globalCompositeOperation = 'screen'; ctx.fillStyle = '#0000ff'; ctx.fillRect(60, 120, 20, 20);\n"
        "ctx.globalCompositeOperation = 'source-over';\n"
        "function px(x, y) { var d = ctx.getImageData(x, y, 1, 1).data; return d[0] + ',' + d[1] + ',' + d[2] + ',' + d[3]; }\n"
        "window.px = px;\n"
        "window.pip = ctx.isPointInPath(tri, 40, 20) + ':' + ctx.isPointInPath(tri, 5, 50) + ':' +\n"
        "  ctx.isPointInPath(ring, 280, 30, 'evenodd') + ':' + ctx.isPointInPath(ring, 265, 15, 'evenodd');\n"
        "window.p2dType = (typeof Path2D) + ':' + (tri instanceof Path2D);\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.p2dType"), "function:true");
    EXPECT_EQ(web.evalConsole("window.pip"), "true:false:false:true");
    EXPECT_EQ(web.evalConsole("px(40, 25)"), "255,0,0,255");        // SVG-path triangle
    EXPECT_EQ(web.evalConsole("px(12, 55)"), "255,255,255,255");
    EXPECT_EQ(web.evalConsole("px(105, 30)"), "0,0,255,255");       // roundRect
    EXPECT_EQ(web.evalConsole("px(81, 11)"), "255,255,255,255");    // outside rounded corner
    EXPECT_EQ(web.evalConsole("px(105, 90)"), "0,0,255,255");       // addPath with translate matrix
    EXPECT_EQ(web.evalConsole("px(180, 40)"), "0,160,0,255");       // inside clip circle
    EXPECT_EQ(web.evalConsole("px(145, 5)"), "255,255,255,255");    // clipped away
    EXPECT_EQ(web.evalConsole("px(225, 15)"), "0,0,0,255");         // clip removed by restore()
    EXPECT_EQ(web.evalConsole("px(265, 15)"), "0,0,128,255");       // evenodd ring
    EXPECT_EQ(web.evalConsole("px(280, 30)"), "255,255,255,255");   // evenodd hole
    EXPECT_EQ(web.evalConsole("px(30, 90)"), "255,204,0,255");      // shadowed shape itself
    // blurred, offset shadow below-right of the shape; nothing up-left
    std::string sh = web.evalConsole("px(54, 100)");
    int sr = 255, sg = 255, sb = 255, sa = 0;
    ASSERT_EQ(std::sscanf(sh.c_str(), "%d,%d,%d,%d", &sr, &sg, &sb, &sa), 4) << sh;
    EXPECT_LT(sr, 170) << sh;
    EXPECT_EQ(web.evalConsole("px(5, 70)"), "255,255,255,255");
    EXPECT_EQ(web.evalConsole("px(180, 110)"), "128,0,0,255");      // multiply over red
    EXPECT_EQ(web.evalConsole("px(200, 110)"), "128,128,128,255");  // multiply over white
    EXPECT_EQ(web.evalConsole("px(235, 75)"), "255,0,255,255");     // lighter (additive)
    EXPECT_EQ(web.evalConsole("px(260, 110)"), "0,0,0,0");          // destination-out hole
    EXPECT_EQ(web.evalConsole("px(70, 130)"), "255,255,255,255");   // screen blue over white = white
    // On screen: the destination-out hole reveals the cyan page background beneath the canvas
    EXPECT_TRUE(hasRGBNear(qd, 255, 105, 265, 115, 0x00, 0xff, 0xff, 12));
    EXPECT_TRUE(hasRGBNear(qd, 175, 35, 185, 45, 0x00, 0xa0, 0x00, 12));
}

TEST_F(BrowserRenderingFixture, WebStreamsResponseBodyTransformStreamAndEventSource) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s12-streams",
        "<!DOCTYPE html><html><body><script>\n"
        "var rs = new ReadableStream({ start: function(c) { c.enqueue('a'); c.enqueue('b'); c.close(); } });\n"
        "var reader = rs.getReader();\n"
        "window.locked = rs.locked;\n"
        "reader.read().then(function(r1) { return reader.read().then(function(r2) {\n"
        "  return reader.read().then(function(r3) { window.rs1 = r1.value + r2.value + ':' + r3.done; }); }); });\n"
        "var n = 0;\n"
        "var src = new ReadableStream({ pull: function(c) { n++; if (n > 3) c.close(); else c.enqueue(n); } });\n"
        "var times10 = new TransformStream({ transform: function(ch, c) { c.enqueue(ch * 10); }, flush: function(c) { c.enqueue('end'); } });\n"
        "var sink = [];\n"
        "src.pipeThrough(times10).pipeTo(new WritableStream({ write: function(ch) { sink.push(ch); },\n"
        "  close: function() { window.pipeRes = sink.join(','); } }));\n"
        "var t = new ReadableStream({ start: function(c) { c.enqueue('x'); c.enqueue('y'); c.close(); } }).tee();\n"
        "Promise.all([new Response(t[0]).text(), new Response(t[1]).text()]).then(function(v) { window.teeRes = v.join('|'); });\n"
        "var resp = new Response('Hello Streams');\n"
        "var br = resp.body.getReader(), chunks = [];\n"
        "(function pump() { return br.read().then(function(r) {\n"
        "  if (r.done) { window.bodyRes = new TextDecoder().decode(chunks[0]) + ':' + (chunks[0] instanceof Uint8Array) + ':' + resp.bodyUsed; return; }\n"
        "  chunks.push(r.value); return pump(); }); })();\n"
        "var w = new WritableStream({ write: function(ch) { window.wLast = ch; } });\n"
        "var wr = w.getWriter(); wr.write('w1').then(function() { return wr.close(); }).then(function() { window.wState = window.wLast + ':closed'; });\n"
        "var blobUrl = URL.createObjectURL(new Blob(['fetched-body'], { type: 'text/plain' }));\n"
        "fetch(blobUrl).then(function(r) { return r.body.pipeThrough(new TextDecoderStream()).getReader().read(); })\n"
        "  .then(function(x) { window.fetchBody = x.value; });\n"
        "(async function() { var out = []; for await (const ch of ReadableStream.from(['p', 'q', 'r'])) out.push(ch); window.asyncIter = out.join(''); })();\n"
        "var sse = 'retry: 1000\\n: comment\\nid: 7\\ndata: hello\\n\\nevent: ping\\ndata: line1\\ndata: line2\\n\\ndata: {\"n\":3}\\n\\n';\n"
        "var esUrl = URL.createObjectURL(new Blob([sse], { type: 'text/event-stream' }));\n"
        "var es = new EventSource(esUrl);\n"
        "window.esLog = ['state:' + es.readyState];\n"
        "es.onopen = function() { window.esLog.push('open:' + es.readyState); };\n"
        "es.onmessage = function(e) { window.esLog.push('msg:' + e.data + '#' + e.lastEventId); };\n"
        "es.addEventListener('ping', function(e) { window.esLog.push('ping:' + e.data.replace('\\n', '+')); });\n"
        "es.onerror = function() { window.esLog.push('err:' + es.readyState); };\n"
        "</script></body></html>", true);
    for (int i = 0; i < 10 && web.evalConsole("window.esLog.length >= 6") != "true"; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        web.poll();
    }
    EXPECT_EQ(web.evalConsole("window.locked"), "true");
    EXPECT_EQ(web.evalConsole("window.rs1"), "ab:true");
    EXPECT_EQ(web.evalConsole("window.pipeRes"), "10,20,30,end");
    EXPECT_EQ(web.evalConsole("window.teeRes"), "xy|xy");
    EXPECT_EQ(web.evalConsole("window.bodyRes"), "Hello Streams:true:true");
    EXPECT_EQ(web.evalConsole("window.wState"), "w1:closed");
    EXPECT_EQ(web.evalConsole("window.fetchBody"), "fetched-body");
    EXPECT_EQ(web.evalConsole("window.asyncIter"), "pqr");
    EXPECT_EQ(web.evalConsole("window.esLog.join(',')"),
              "state:0,open:1,msg:hello#7,ping:line1+line2,msg:{\"n\":3}#7,err:2");
    EXPECT_EQ(web.evalConsole("typeof TextEncoderStream + ':' + typeof WritableStreamDefaultWriter"), "function:function");
}

TEST_F(BrowserRenderingFixture, LiveRealSiteSmokeTestsSprint12DarkModeToggle) {
    // Live network smoke test: skipped cleanly when the build machine is offline / sandboxed.
    struct LiveSite { const char* url; const char* titleNeedle; int minContentH; };
    const LiveSite sites[] = {
        {"https://en.wikipedia.org/wiki/Macintosh", "Mac", 3000},
        {"https://www.google.ca/", "Google", 200},
    };
    int loadedCount = 0;
    for (const auto& site : sites) {
        mac::WebEngine web(qd);
        web.navigate(site.url, true);
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
        while (web.isLoading() && std::chrono::steady_clock::now() < deadline) {
            web.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        web.poll();
        if (web.isLoading() || web.pageTitle().find(site.titleNeedle) == std::string::npos) {
            continue; // offline / blocked network -> counted as not loaded
        }
        ++loadedCount;
        web.render(vp, false);
        int lightH = web.contentHeight();
        EXPECT_GE(lightH, site.minContentH) << site.url;
        EXPECT_GT(countNonWhiteRGB(qd, 0, 0, 640, 480), 500) << site.url;
        // Toggling the color-scheme preference re-lays out the live page without losing content
        web.setPrefersDarkMode(true);
        web.render(vp, false);
        EXPECT_GE(web.contentHeight(), site.minContentH) << site.url;
        EXPECT_EQ(web.evalConsole("matchMedia('(prefers-color-scheme: dark)').matches"), "true") << site.url;
        web.setPrefersDarkMode(false);
        web.render(vp, false);
        EXPECT_GE(web.contentHeight(), site.minContentH) << site.url;
    }
    if (loadedCount == 0) {
        GTEST_SKIP() << "Live network unavailable; skipping real-site smoke test.";
    }
}

// =========================================================================
// Sprint 13: HTML5 Drag & Drop, IndexedDB, crypto.subtle.digest, CSS lists/underline, writing-mode & columns
// =========================================================================
TEST_F(BrowserRenderingFixture, Html5DragAndDropDataTransferKanbanPointerDrag) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s13-dnd",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        ".col { position:absolute; top:10px; width:200px; height:300px; background:#eeeeee; }"
        "#todo { left:10px; } #done { left:260px; background:#ddeedd; }"
        ".card { display:block; margin:8px; height:40px; background:#3366cc; color:#ffffff; }"
        "</style></head><body>"
        "<div id='todo' class='col'><div class='card' draggable='true' id='c1'>Task 1</div>"
        "<div class='card' draggable='true' id='c2'>Task 2</div></div>"
        "<div id='done' class='col'></div>"
        "<script>\n"
        "window.log = [];\n"
        "var c1 = document.getElementById('c1');\n"
        "c1.addEventListener('dragstart', function(e) { e.dataTransfer.setData('text/plain', this.id); e.dataTransfer.effectAllowed = 'move'; window.log.push('start:' + this.id); });\n"
        "c1.addEventListener('dragend', function(e) { window.log.push('end:' + e.dataTransfer.dropEffect); });\n"
        "document.getElementById('c2').addEventListener('dragstart', function(e) { e.preventDefault(); window.log.push('blocked'); });\n"
        "var done = document.getElementById('done');\n"
        "done.addEventListener('dragenter', function(e) { e.preventDefault(); window.log.push('enter:' + e.dataTransfer.types.join('|') + ':' + e.dataTransfer.getData('text/plain')); });\n"
        "done.addEventListener('dragover', function(e) { e.preventDefault(); e.dataTransfer.dropEffect = 'move'; window.overCount = (window.overCount || 0) + 1; });\n"
        "done.addEventListener('dragleave', function() { window.log.push('leave'); });\n"
        "done.addEventListener('drop', function(e) { e.preventDefault(); var id = e.dataTransfer.getData('text'); window.log.push('drop:' + id);\n"
        "  done.appendChild(document.getElementById(id)); });\n"
        "var dt = new DataTransfer(); dt.setData('URL', 'https://macweb.example/'); dt.setData('text', 'hi');\n"
        "window.dtTest = dt.types.join(',') + '|' + dt.getData('url') + '|' + dt.getData('text/plain');\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.dtTest"), "text/uri-list,text/plain|https://macweb.example/|hi");
    EXPECT_FALSE(hasRGBNear(qd, 270, 20, 450, 60, 0x33, 0x66, 0xcc, 10));

    // Press on card 1, drag it across into the "done" column and release
    web.handleClick(100, 38, vp, false);
    EXPECT_TRUE(web.isSelectingText());   // drag armed: GUI keeps routing pointer moves to the engine
    web.updateTextSelection(110, 45);
    EXPECT_TRUE(web.isDragging());
    web.updateTextSelection(200, 120);
    web.updateTextSelection(300, 100);
    web.updateTextSelection(350, 100);
    web.endTextSelection();
    EXPECT_FALSE(web.isDragging());
    EXPECT_EQ(web.evalConsole("window.log.join(',')"), "start:c1,enter:text/plain:,drop:c1,end:move");
    EXPECT_EQ(web.evalConsole("window.overCount >= 2"), "true");
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 270, 20, 450, 60, 0x33, 0x66, 0xcc, 10));   // card now in the done column

    // dragstart canceled with preventDefault(): no drag session
    web.evalConsole("window.log = []");
    web.handleClick(100, 38, vp, false);   // card 2 moved up into the first slot
    web.updateTextSelection(150, 60);
    web.updateTextSelection(350, 100);
    web.endTextSelection();
    EXPECT_EQ(web.evalConsole("window.log.join(',')"), "blocked");
}

TEST_F(BrowserRenderingFixture, IndexedDbCrudIndexesCursorsAndSessionPersistence) {
    const char* kPage =
        "<!DOCTYPE html><html><body><script>\n"
        "window.idbLog = [];\n"
        "var req = indexedDB.open('macweb-test', 1);\n"
        "req.onupgradeneeded = function(e) {\n"
        "  var db = e.target.result;\n"
        "  window.idbLog.push('upgrade:' + e.oldVersion + '->' + e.newVersion);\n"
        "  var st = db.createObjectStore('apps', { keyPath: 'id', autoIncrement: true });\n"
        "  st.createIndex('by_cat', 'cat', { unique: false });\n"
        "  st.createIndex('by_name', 'name', { unique: true });\n"
        "  st.add({ name: 'MacPaint', cat: 'graphics', year: 1984 });\n"
        "  st.add({ name: 'HyperCard', cat: 'dev', year: 1987 });\n"
        "  st.add({ name: 'MacDraw', cat: 'graphics', year: 1984 });\n"
        "};\n"
        "req.onsuccess = function(e) {\n"
        "  var db = e.target.result;\n"
        "  window.idbLog.push('open:v' + db.version + ':' + db.objectStoreNames.contains('apps'));\n"
        "  if (window.secondVisit) {\n"
        "    var t = db.transaction('apps');\n"
        "    t.objectStore('apps').getAll().onsuccess = function(ev) { window.idbLog.push('persisted:' + ev.target.result.map(function(a) { return a.name; }).join('+')); };\n"
        "    return;\n"
        "  }\n"
        "  var tx = db.transaction('apps', 'readwrite');\n"
        "  var st = tx.objectStore('apps');\n"
        "  st.put({ id: 2, name: 'HyperCard', cat: 'dev', year: 1990 });\n"
        "  st.get(2).onsuccess = function(ev) { window.idbLog.push('get2:' + ev.target.result.year); };\n"
        "  st.count().onsuccess = function(ev) { window.idbLog.push('count:' + ev.target.result); };\n"
        "  st.index('by_cat').getAll('graphics').onsuccess = function(ev) {\n"
        "    window.idbLog.push('graphics:' + ev.target.result.map(function(a) { return a.name; }).join('+')); };\n"
        "  var dup = st.add({ name: 'MacPaint', cat: 'x' });\n"
        "  dup.onerror = function(ev) { ev.preventDefault(); window.idbLog.push('dup:' + dup.error.name); };\n"
        "  var names = [];\n"
        "  st.openCursor(IDBKeyRange.lowerBound(1), 'prev').onsuccess = function(ev) {\n"
        "    var c = ev.target.result;\n"
        "    if (c) { names.push(c.key + '=' + c.value.name); c.continue(); } else window.idbLog.push('cursor:' + names.join(','));\n"
        "  };\n"
        "  st.delete(3);\n"
        "  tx.oncomplete = function() {\n"
        "    window.idbLog.push('complete');\n"
        "    var tx2 = db.transaction(['apps']);\n"
        "    tx2.objectStore('apps').getAll().onsuccess = function(ev) { window.idbLog.push('after:' + ev.target.result.length); };\n"
        "    tx2.objectStore('apps').index('by_name').get('HyperCard').onsuccess = function(ev) { window.idbLog.push('byname:' + ev.target.result.id); };\n"
        "    tx2.objectStore('apps').getAllKeys(IDBKeyRange.bound(1, 2)).onsuccess = function(ev) { window.idbLog.push('keys:' + ev.target.result.join('|')); };\n"
        "    try { tx2.objectStore('apps').put({ name: 'x' }); } catch (err) { window.idbLog.push('ro:' + err.name); }\n"
        "  };\n"
        "};\n"
        "window.cmp = indexedDB.cmp(1, 'a') + ':' + indexedDB.cmp([1, 2], [1, 2]) + ':' + indexedDB.cmp('b', 'a');\n"
        "</script></body></html>";
    mac::WebEngine web(qd);
    web.loadHtml("https://idb.classic.example/app", kPage, true);
    for (int i = 0; i < 5 && web.evalConsole("window.idbLog.length >= 11") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.idbLog.join(',')"),
              "upgrade:0->1,open:v1:true,get2:1990,count:3,graphics:MacPaint+MacDraw,dup:ConstraintError,"
              "cursor:3=MacDraw,2=HyperCard,1=MacPaint,complete,ro:ReadOnlyError,after:2,byname:2,keys:1|2");
    EXPECT_EQ(web.evalConsole("window.cmp"), "-1:0:1");

    // Same origin, new page: the database persists for the session (no upgrade, data intact)
    std::string second = kPage;
    second.replace(second.find("window.idbLog = [];"), 19, "window.idbLog = []; window.secondVisit = true;");
    web.loadHtml("https://idb.classic.example/other", second, true);
    for (int i = 0; i < 5 && web.evalConsole("window.idbLog.length >= 2") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.idbLog.join(',')"), "open:v1:true,persisted:MacPaint+HyperCard");

    web.evalConsole("window.delDone = ''; var d = indexedDB.deleteDatabase('macweb-test'); d.onsuccess = function(e) { window.delDone = 'deleted:' + e.oldVersion; };");
    EXPECT_EQ(web.evalConsole("window.delDone"), "deleted:1");
}

TEST_F(BrowserRenderingFixture, CryptoSubtleDigestSha1Sha256Sha384Sha512NistVectors) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s13-crypto",
        "<!DOCTYPE html><html><body><script>\n"
        "function hex(buf) { return Array.prototype.map.call(new Uint8Array(buf), function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join(''); }\n"
        "var enc = new TextEncoder(); window.h = {};\n"
        "function run(key, alg, text) { crypto.subtle.digest(alg, enc.encode(text)).then(function(b) { window.h[key] = hex(b); }); }\n"
        "run('sha1_abc', 'SHA-1', 'abc');\n"
        "run('sha1_448', 'SHA-1', 'abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq');\n"
        "run('sha256_abc', 'SHA-256', 'abc');\n"
        "run('sha256_empty', { name: 'SHA-256' }, '');\n"
        "run('sha256_448', 'SHA-256', 'abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq');\n"
        "run('sha384_abc', 'SHA-384', 'abc');\n"
        "run('sha512_abc', 'SHA-512', 'abc');\n"
        "run('sha512_896', 'SHA-512', 'abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu');\n"
        "var million = new Uint8Array(1000000); million.fill(97);\n"
        "crypto.subtle.digest('SHA-256', million).then(function(b) { window.h.sha256_million = hex(b); });\n"
        "crypto.subtle.digest('MD5', new Uint8Array(1)).catch(function(e) { window.h.md5 = e.name; });\n"
        "crypto.subtle.digest('SHA-256', 'not-a-buffer').catch(function(e) { window.h.str = e.name; });\n"
        "crypto.subtle.digest('SHA-256', new Uint8Array([97, 98, 99]).buffer).then(function(b) { window.h.ab = (b instanceof ArrayBuffer) + ':' + b.byteLength; });\n"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("h.sha1_abc"), "a9993e364706816aba3e25717850c26c9cd0d89d");
    EXPECT_EQ(web.evalConsole("h.sha1_448"), "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    EXPECT_EQ(web.evalConsole("h.sha256_abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(web.evalConsole("h.sha256_empty"), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(web.evalConsole("h.sha256_448"), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    EXPECT_EQ(web.evalConsole("h.sha384_abc"),
              "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7");
    EXPECT_EQ(web.evalConsole("h.sha512_abc"),
              "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    EXPECT_EQ(web.evalConsole("h.sha512_896"),
              "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");
    EXPECT_EQ(web.evalConsole("h.sha256_million"), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    EXPECT_EQ(web.evalConsole("h.md5"), "NotSupportedError");
    EXPECT_EQ(web.evalConsole("h.str"), "TypeError");
    EXPECT_EQ(web.evalConsole("h.ab"), "true:32");
}

TEST_F(BrowserRenderingFixture, CssListsReversedRomanAlphaCustomMarkersAndUnderlineOffsetThickness) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s13-lists",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0 0 0 40px; background:#ffffff; font-size:16px; }"
        ".arrows { list-style-type: '=> '; }"
        ".lz { list-style-type: decimal-leading-zero; }"
        ".u { position:absolute; top:400px; font-size:24px; color:#cc0000; text-decoration:underline; }"
        "#u1 { left:20px; } #u2 { left:300px; text-underline-offset:8px; text-decoration-thickness:4px; }"
        "</style></head><body>"
        "<ol start='5' reversed style='list-style-type: upper-roman'><li>Alpha</li><li>Beta</li><li>Gamma</li></ol>"
        "<ol reversed><li>Ten</li><li>Nine</li><li>Eight</li></ol>"
        "<ol style='list-style-type: lower-alpha'><li>Apple</li><li value='10'>Jay</li><li>Kay</li></ol>"
        "<ol class='lz'><li>Zero-led</li></ol>"
        "<ul class='arrows'><li>Arrow item</li></ul>"
        "<span class='u' id='u1'>MacWeb</span><span class='u' id='u2'>MacWeb</span>"
        "</body></html>", false);
    web.render(vp, false);
    // List numbering: <ol start=5 reversed> counts down, <ol reversed> starts at the item count,
    // <li value> restarts the counter; markers appear in the DevTools DOM tree as ::marker
    std::string dom = web.domTreeSummary(400);
    size_t at = 0;
    for (const char* want : {"::marker \"V.\"", "::marker \"IV.\"", "::marker \"III.\"",
                             "::marker \"3.\"", "::marker \"2.\"", "::marker \"1.\"",
                             "::marker \"a.\"", "::marker \"j.\"", "::marker \"k.\"", "::marker \"01.\""}) {
        size_t f = dom.find(want, at);
        EXPECT_NE(f, std::string::npos) << want << " missing/out of order in: " << dom;
        if (f != std::string::npos) at = f + 1;
    }
    EXPECT_EQ(dom.find("::marker \"VI.\""), std::string::npos) << dom;
    // Custom string marker renders as real text before the item
    web.selectAllText();
    std::string sel = web.selectedText();
    EXPECT_NE(sel.find("=> Arrow item"), std::string::npos) << sel;

    // Underline geometry: find the red underline rows below each word
    auto underlineRows = [&](int x0, int x1, int& lowest) {
        int rows = 0;
        lowest = -1;
        for (int y = 400; y < 450; ++y) {
            int run = 0, best = 0;
            for (int x = x0; x < x1; ++x) {
                auto p = readRGB(qd, x, y);
                if (p.r > 150 && p.g < 90 && p.b < 90) { ++run; best = std::max(best, run); } else run = 0;
            }
            if (best >= 50) { ++rows; lowest = y; }
        }
        return rows;
    };
    int low1 = -1, low2 = -1;
    int rows1 = underlineRows(20, 200, low1);
    int rows2 = underlineRows(300, 480, low2);
    EXPECT_GE(rows1, 1);
    EXPECT_GE(rows2, 4);           // text-decoration-thickness: 4px
    EXPECT_GT(rows2, rows1);
    EXPECT_GE(low2 - low1, 4);     // text-underline-offset: 8px pushes the line further below the baseline
}

TEST_F(BrowserRenderingFixture, CssWritingModeVerticalAndMultiColumnCountGapRule) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s13-columns",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:10px 0 0 100px; background:#ffffff; }"
        "#v { position:absolute; left:10px; top:10px; writing-mode:vertical-rl; font-size:16px; background:#ffcc66; }"
        ".cols { width:420px; column-count:3; column-gap:20px; column-rule:2px solid #ff0000; font-size:14px; color:#000000; }"
        ".span { column-span:all; height:20px; background:#00aa00; margin-bottom:6px; }"
        ".cols p { margin:0; }"
        "</style></head><body>"
        "<div id='v'>MACWEB</div>"
        "<div class='cols'><div class='span'></div><p>The Macintosh Repository preserves classic software for the"
        " Motorola 68k and PowerPC Macintosh. System 7.5.5 brought faster virtual memory, better networking and"
        " improved stability. MacWeb renders modern pages on vintage hardware with litehtml and QuickJS, now with"
        " multi-column layout, drag and drop, IndexedDB and Web Crypto digests for everyone to enjoy today.</p></div>"
        "</body></html>", false);
    web.render(vp, false);
    // vertical-rl: a narrow, tall box with one glyph per line
    EXPECT_TRUE(hasRGBNear(qd, 12, 80, 22, 90, 0xff, 0xcc, 0x66, 12));
    EXPECT_FALSE(hasRGBNear(qd, 50, 12, 60, 20, 0xff, 0xcc, 0x66, 12));
    web.selectAllText();
    EXPECT_NE(web.selectedText().find("MACWEB"), std::string::npos) << web.selectedText();  // copies as logical text
    // column-span: all spans the full multicol width above the columns
    EXPECT_TRUE(hasRGBNear(qd, 105, 15, 115, 25, 0x00, 0xaa, 0x00, 10));
    EXPECT_TRUE(hasRGBNear(qd, 505, 15, 515, 25, 0x00, 0xaa, 0x00, 10));
    // column-count: 3 -> text flows into three side-by-side columns (balanced)
    EXPECT_GT(countNonWhiteRGB(qd, 100, 40, 226, 110), 60);
    EXPECT_GT(countNonWhiteRGB(qd, 247, 40, 373, 110), 60);
    EXPECT_GT(countNonWhiteRGB(qd, 394, 40, 520, 110), 60);
    EXPECT_EQ(countNonWhiteRGB(qd, 530, 40, 630, 200), 0);
    // column-rule painted in both gaps
    EXPECT_TRUE(hasRGBNear(qd, 227, 45, 246, 90, 0xff, 0x00, 0x00, 10));
    EXPECT_TRUE(hasRGBNear(qd, 374, 45, 393, 90, 0xff, 0x00, 0x00, 10));
}

// =========================================================================
// Sprint 14: clip-path shapes, expanded filter / mix-blend-mode, object-position, Web Crypto HMAC & PBKDF2,
// HTMLTableElement API, Intl.RelativeTimeFormat / ListFormat, URL.canParse, Text-Only mode & bookmarks export
// =========================================================================
TEST_F(BrowserRenderingFixture, ClipPathPathPolygonFiltersBlendModesAndObjectPosition) {
    const std::string kRedGreen = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAIAAAB7QOjdAAAAD0lEQVR4nGP4z8DAsIoBAAdVAarS6oXuAAAAAElFTkSuQmCC";
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s14-visual",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; } .a { position:absolute; }"
        "</style></head><body>"
        "<div class='a' style=\"left:10px; top:10px; width:100px; height:100px; background:#0000ff; clip-path:path('M 0 0 L 100 0 L 0 100 Z')\"></div>"
        "<div class='a' style='left:130px; top:10px; width:100px; height:100px; background:#00aa00; clip-path:polygon(50% 0%, 100% 100%, 0% 100%)'></div>"
        "<div class='a' style='left:250px; top:10px; width:60px; height:30px; background:#0000ff; filter:sepia(1)'></div>"
        "<div class='a' style='left:250px; top:50px; width:60px; height:30px; background:#ff0000; filter:hue-rotate(180deg)'></div>"
        "<div class='a' style='left:250px; top:90px; width:60px; height:30px; background:#ff0000; filter:saturate(0)'></div>"
        "<div class='a' style='left:250px; top:130px; width:60px; height:30px; background:#ff0000; filter:contrast(0)'></div>"
        "<div class='a' style='left:340px; top:10px; width:40px; height:40px; background:#000000; filter:blur(4px)'></div>"
        "<div class='a' style='left:400px; top:10px; width:40px; height:40px; background:#ff0000; filter:drop-shadow(10px 10px 0 #0000ff)'></div>"
        "<div class='a' style='left:340px; top:90px; width:120px; height:40px; background:#ffff00'>"
        "  <div style='margin:5px; width:50px; height:30px; background:#0000ff; mix-blend-mode:darken'></div></div>"
        "<img class='a' style='left:10px; top:150px; width:50px; height:50px; object-fit:cover; object-position:left' src='" + kRedGreen + "'>"
        "<img class='a' style='left:80px; top:150px; width:50px; height:50px; object-fit:cover; object-position:right' src='" + kRedGreen + "'>"
        "</body></html>", false);
    web.render(vp, false);
    // clip-path: path() keeps the top-left triangle only
    EXPECT_TRUE(hasRGBNear(qd, 18, 18, 24, 24, 0x00, 0x00, 0xff, 10));
    EXPECT_FALSE(hasRGBNear(qd, 90, 90, 105, 105, 0x00, 0x00, 0xff, 10));
    // clip-path: polygon() triangle with percentages
    EXPECT_TRUE(hasRGBNear(qd, 178, 22, 182, 26, 0x00, 0xaa, 0x00, 10));
    EXPECT_FALSE(hasRGBNear(qd, 132, 12, 140, 20, 0x00, 0xaa, 0x00, 10));
    EXPECT_TRUE(hasRGBNear(qd, 135, 100, 225, 105, 0x00, 0xaa, 0x00, 10));
    // sepia / hue-rotate / saturate / contrast color matrices (CSS Filter Effects formulas)
    EXPECT_TRUE(hasRGBNear(qd, 270, 20, 280, 30, 48, 43, 33, 8));
    EXPECT_TRUE(hasRGBNear(qd, 270, 60, 280, 70, 0, 109, 109, 8));
    EXPECT_TRUE(hasRGBNear(qd, 270, 100, 280, 110, 54, 54, 54, 8));
    EXPECT_TRUE(hasRGBNear(qd, 270, 140, 280, 150, 128, 128, 128, 8));
    // blur(): soft edge spreads outside the box; centre stays dark
    auto blurEdge = readRGB(qd, 337, 30);
    EXPECT_LT(blurEdge.r, 245);
    EXPECT_GT(blurEdge.r, 20);
    EXPECT_LT(readRGB(qd, 360, 30).r, 40);
    // drop-shadow(): blue offset copy below-right, element itself stays red
    EXPECT_TRUE(hasRGBNear(qd, 443, 52, 447, 57, 0x00, 0x00, 0xff, 12));
    EXPECT_TRUE(hasRGBNear(qd, 415, 25, 425, 35, 0xff, 0x00, 0x00, 12));
    // mix-blend-mode: darken (yellow vs blue -> black)
    EXPECT_TRUE(hasRGBNear(qd, 360, 100, 380, 115, 0x00, 0x00, 0x00, 12));
    // object-fit: cover + object-position picks which half of a 2:1 image is visible
    EXPECT_TRUE(hasRGBNear(qd, 30, 170, 40, 180, 0xff, 0x00, 0x00, 12));
    EXPECT_FALSE(hasRGBNear(qd, 12, 152, 58, 198, 0x00, 0xaa, 0x00, 12));
    EXPECT_TRUE(hasRGBNear(qd, 100, 170, 110, 180, 0x00, 0xaa, 0x00, 12));
    EXPECT_FALSE(hasRGBNear(qd, 82, 152, 128, 198, 0xff, 0x00, 0x00, 12));
}

TEST_F(BrowserRenderingFixture, CryptoSubtleHmacRfc4231AndPbkdf2Vectors) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s14-crypto",
        "<!DOCTYPE html><html><body><script>\n"
        "function hex(buf) { return Array.prototype.map.call(new Uint8Array(buf), function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join(''); }\n"
        "var enc = new TextEncoder(); window.r = {};\n"
        "var k1 = new Uint8Array(20); k1.fill(0x0b);\n"
        "function hmac(tag, keyBytes, hash, msg) {\n"
        "  return crypto.subtle.importKey('raw', keyBytes, { name: 'HMAC', hash: hash }, false, ['sign', 'verify'])\n"
        "    .then(function(k) { return crypto.subtle.sign('HMAC', k, enc.encode(msg)).then(function(sig) {\n"
        "      window.r[tag] = hex(sig);\n"
        "      return Promise.all([crypto.subtle.verify('HMAC', k, sig, enc.encode(msg)), crypto.subtle.verify('HMAC', k, sig, enc.encode(msg + '!'))]);\n"
        "    }).then(function(v) { window.r[tag + '_verify'] = v.join(':'); }); });\n"
        "}\n"
        "hmac('tc1_256', k1, 'SHA-256', 'Hi There');\n"
        "hmac('tc1_512', k1, { name: 'SHA-512' }, 'Hi There');\n"
        "hmac('tc2_256', enc.encode('Jefe'), 'SHA-256', 'what do ya want for nothing?');\n"
        "hmac('tc2_512', enc.encode('Jefe'), 'SHA-512', 'what do ya want for nothing?');\n"
        "function pbkdf2(tag, hash, iters, bits) {\n"
        "  return crypto.subtle.importKey('raw', enc.encode('password'), 'PBKDF2', false, ['deriveBits', 'deriveKey'])\n"
        "    .then(function(k) { return crypto.subtle.deriveBits({ name: 'PBKDF2', hash: hash, salt: enc.encode('salt'), iterations: iters }, k, bits); })\n"
        "    .then(function(b) { window.r[tag] = hex(b); });\n"
        "}\n"
        "pbkdf2('p256_1', 'SHA-256', 1, 256); pbkdf2('p256_2', 'SHA-256', 2, 256); pbkdf2('p256_4096', 'SHA-256', 4096, 256);\n"
        "pbkdf2('p1_1', 'SHA-1', 1, 160); pbkdf2('p1_2', 'SHA-1', 2, 160); pbkdf2('p1_4096', 'SHA-1', 4096, 160);\n"
        "crypto.subtle.importKey('raw', enc.encode('password'), 'PBKDF2', false, ['deriveKey']).then(function(base) {\n"
        "  return crypto.subtle.deriveKey({ name: 'PBKDF2', hash: 'SHA-256', salt: enc.encode('salt'), iterations: 2 }, base,\n"
        "                                 { name: 'HMAC', hash: 'SHA-256', length: 256 }, true, ['sign']);\n"
        "}).then(function(dk) { window.r.dkType = dk.type + ':' + dk.algorithm.name + ':' + dk.algorithm.length;\n"
        "  return crypto.subtle.exportKey('raw', dk); }).then(function(raw) { window.r.dkRaw = hex(raw); });\n"
        "crypto.subtle.importKey('raw', k1, { name: 'HMAC', hash: 'SHA-256' }, false, ['verify'])\n"
        "  .then(function(k) { return crypto.subtle.sign('HMAC', k, enc.encode('x')); }).catch(function(e) { window.r.usage = e.name; });\n"
        "</script></body></html>", true);
    for (int i = 0; i < 5 && web.evalConsole("window.r.dkRaw !== undefined") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("r.tc1_256"), "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    EXPECT_EQ(web.evalConsole("r.tc1_512"),
              "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cdedaa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854");
    EXPECT_EQ(web.evalConsole("r.tc2_256"), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    EXPECT_EQ(web.evalConsole("r.tc2_512"),
              "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea2505549758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737");
    EXPECT_EQ(web.evalConsole("r.tc1_256_verify"), "true:false");
    EXPECT_EQ(web.evalConsole("r.tc2_512_verify"), "true:false");
    EXPECT_EQ(web.evalConsole("r.p256_1"), "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    EXPECT_EQ(web.evalConsole("r.p256_2"), "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    EXPECT_EQ(web.evalConsole("r.p256_4096"), "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
    EXPECT_EQ(web.evalConsole("r.p1_1"), "0c60c80f961f0e71f3a9b524af6012062fe037a6");
    EXPECT_EQ(web.evalConsole("r.p1_2"), "ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957");
    EXPECT_EQ(web.evalConsole("r.p1_4096"), "4b007901b765489abead49d926f721d065a429c1");
    EXPECT_EQ(web.evalConsole("r.dkType"), "secret:HMAC:256");
    EXPECT_EQ(web.evalConsole("r.dkRaw"), "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    EXPECT_EQ(web.evalConsole("r.usage"), "InvalidAccessError");
}

TEST_F(BrowserRenderingFixture, HtmlTableElementInsertRowCellDeleteRowAndRendering) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s14-table",
        "<!DOCTYPE html><html><body>"
        "<div id='host'></div>"
        "<table id='pt' border='1'><tr><td>A1</td><td>B1</td></tr><tr><td>A2</td><td>B2</td></tr></table>"
        "<script>\n"
        "var t = document.createElement('table'); t.id = 'jt';\n"
        "var r0 = t.insertRow(); r0.insertCell().textContent = 'X1'; r0.insertCell().textContent = 'Y1';\n"
        "var r1 = t.insertRow(0); r1.insertCell().textContent = 'Head';\n"
        "document.getElementById('host').appendChild(t);\n"
        "var r2 = t.insertRow(); r2.insertCell().textContent = 'AfterInsert';\n"
        "window.jt = t.rows.length + ':' + t.tBodies.length + ':' + t.rows[0].cells[0].textContent + ':' + r2.rowIndex + ':' + r0.cells.length + ':' + r0.cells[1].cellIndex;\n"
        "var pt = document.getElementById('pt');\n"
        "window.pt0 = pt.rows.length + ':' + pt.rows[1].cells[1].textContent;\n"
        "var nr = pt.insertRow(1); nr.insertCell().textContent = 'NEWROW'; nr.insertCell(0).textContent = 'FIRST';\n"
        "pt.deleteRow(0);\n"
        "window.pt1 = pt.rows.length + ':' + pt.rows[0].cells[0].textContent + ':' + pt.rows[0].cells[1].textContent;\n"
        "try { pt.deleteRow(10); } catch (e) { window.idxErr = e.name; }\n"
        "var th = t.createTHead(); th.insertRow().insertCell().textContent = 'Caption Row';\n"
        "window.jt2 = t.rows.length + ':' + t.rows[0].cells[0].textContent + ':' + (t.tHead === th);\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.jt"), "3:1:Head:2:2:1");
    EXPECT_EQ(web.evalConsole("window.pt0"), "2:B2");
    EXPECT_EQ(web.evalConsole("window.pt1"), "2:FIRST:NEWROW");
    EXPECT_EQ(web.evalConsole("window.idxErr"), "IndexSizeError");
    EXPECT_EQ(web.evalConsole("window.jt2"), "4:Caption Row:true");
    web.selectAllText();
    std::string sel = web.selectedText();
    for (const char* want : {"Caption Row", "Head", "X1", "Y1", "AfterInsert", "FIRST", "NEWROW", "A2", "B2"}) {
        EXPECT_NE(sel.find(want), std::string::npos) << want << " missing in: " << sel;
    }
    EXPECT_EQ(sel.find("A1"), std::string::npos) << sel;
    EXPECT_EQ(sel.find("B1"), std::string::npos) << sel;
}

TEST_F(BrowserRenderingFixture, IntlRelativeTimeFormatListFormatAndUrlCanParse) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s14-intl",
        "<!DOCTYPE html><html><body><script>\n"
        "var rtf = new Intl.RelativeTimeFormat('en', { numeric: 'auto' });\n"
        "window.r1 = [rtf.format(-1, 'day'), rtf.format(1, 'day'), rtf.format(0, 'day'), rtf.format(-3, 'month'),\n"
        "  rtf.format(2, 'years'), rtf.format(-1, 'week'), rtf.format(0, 'second')].join('|');\n"
        "var rtf2 = new Intl.RelativeTimeFormat('en', { style: 'short' });\n"
        "window.r2 = rtf2.format(5, 'hour') + '|' + rtf2.format(-1, 'day') + '|' + rtf2.format(1500, 'second');\n"
        "var rtf3 = new Intl.RelativeTimeFormat('en');\n"
        "window.r3 = rtf3.format(-1, 'day') + '|' + rtf3.formatToParts(10, 'seconds').map(function(p) { return p.type + '=' + p.value; }).join(',');\n"
        "try { rtf3.format(1, 'fortnight'); } catch (e) { window.r4 = e.name; }\n"
        "var lf = new Intl.ListFormat('en', { style: 'long', type: 'conjunction' });\n"
        "window.l1 = [lf.format(['Mac']), lf.format(['Mac', 'Lisa']), lf.format(['Mac', 'Lisa', 'Newton'])].join('|');\n"
        "window.l2 = new Intl.ListFormat('en', { type: 'disjunction' }).format(['68k', 'PPC', 'x86']) + '|' +\n"
        "  new Intl.ListFormat('en', { style: 'short' }).format(['a', 'b', 'c']) + '|' +\n"
        "  new Intl.ListFormat('en', { style: 'narrow', type: 'unit' }).format(['5 lb', '12 oz']);\n"
        "window.l3 = new Intl.ListFormat('en').formatToParts(['x', 'y']).map(function(p) { return p.type; }).join(',');\n"
        "window.u1 = [URL.canParse('https://macweb.example/a'), URL.canParse('not a url'), URL.canParse('/path', 'https://example.com'),\n"
        "  URL.canParse('https://'), URL.canParse('mailto:x@y.z')].join('|');\n"
        "window.u2 = (URL.parse('https://a.example/b?c=1').searchParams.get('c')) + '|' + URL.parse('::nope');\n"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.r1"), "yesterday|tomorrow|today|3 months ago|in 2 years|last week|now");
    EXPECT_EQ(web.evalConsole("window.r2"), "in 5 hr.|1 day ago|in 1,500 sec.");
    EXPECT_EQ(web.evalConsole("window.r3"), "1 day ago|literal=in ,integer=10,literal= seconds");
    EXPECT_EQ(web.evalConsole("window.r4"), "RangeError");
    EXPECT_EQ(web.evalConsole("window.l1"), "Mac|Mac and Lisa|Mac, Lisa, and Newton");
    EXPECT_EQ(web.evalConsole("window.l2"), "68k, PPC, or x86|a, b, & c|5 lb 12 oz");
    EXPECT_EQ(web.evalConsole("window.l3"), "element,literal,element");
    EXPECT_EQ(web.evalConsole("window.u1"), "true|false|true|false|true");
    EXPECT_EQ(web.evalConsole("window.u2"), "1|null");
}

TEST_F(BrowserRenderingFixture, TextOnlyModeAltBoxesAndBookmarksHtmlExport) {
    const std::string kRed = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC";
    const std::string page =
        "<!DOCTYPE html><html><body style='margin:0; padding:10px; background:#ffffff'>"
        "<img src='" + kRed + "' alt='Logo' width='80' height='30'> "
        "<img src='http://127.0.0.1:9/remote.png' alt='Remote Photo' width='60' height='20'> "
        "<img src='" + kRed + "' alt='' width='10' height='10'>"
        "<p>Body text</p></body></html>";
    mac::WebEngine web(qd);
    EXPECT_TRUE(web.loadImages());
    web.loadHtml("https://classic.example/s14-textonly", page, false);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 15, 60, 35, 0xff, 0x00, 0x00, 10));   // real image painted

    web.setLoadImages(false);
    EXPECT_FALSE(web.loadImages());
    web.render(vp, false);
    EXPECT_FALSE(hasRGBNear(qd, 0, 0, 300, 60, 0xff, 0x00, 0x00, 10));   // no image pixels at all
    EXPECT_TRUE(hasRGBNear(qd, 10, 10, 95, 45, 0x9a, 0x9a, 0x9a, 12));   // bordered alt box
    web.selectAllText();
    std::string sel = web.selectedText();
    EXPECT_NE(sel.find("[Logo]"), std::string::npos) << sel;
    EXPECT_NE(sel.find("[Remote Photo]"), std::string::npos) << sel;
    EXPECT_EQ(sel.find("[]"), std::string::npos) << sel;                // decorative alt="" stays hidden
    EXPECT_NE(sel.find("Body text"), std::string::npos) << sel;

    web.setLoadImages(true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 15, 60, 35, 0xff, 0x00, 0x00, 10));

    std::string bm = mac::WebEngine::buildBookmarksHtml({
        {"Mac & Lisa <History>", "https://example.com/?a=1&b=2"},
        {"", "https://www.macintoshrepository.org/"},
    });
    EXPECT_EQ(bm.rfind("<!DOCTYPE NETSCAPE-Bookmark-file-1>", 0), 0u);
    EXPECT_NE(bm.find("<A HREF=\"https://example.com/?a=1&amp;b=2\" ADD_DATE=\"0\">Mac &amp; Lisa &lt;History&gt;</A>"), std::string::npos) << bm;
    EXPECT_NE(bm.find(">https://www.macintoshrepository.org/</A>"), std::string::npos) << bm;
    EXPECT_NE(bm.find("<DL><p>"), std::string::npos);
}

// =========================================================================
// Sprint 15: CSS Color 4 + border-image + calc(var()), AES-GCM, Worker, DOM Range/Selection, storage inspector
// =========================================================================
TEST_F(BrowserRenderingFixture, CssColor4OklchOklabModernRgbHslBorderImageAndCalcVar) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s15-color",
        "<!DOCTYPE html><html><head><style>"
        ":root { --gap: 7px; }"
        "body { margin:0; padding:0; background:#ffffff; } .a { position:absolute; top:10px; width:40px; height:30px; }"
        ".c1 { left:10px; background: oklch(62.8% 0.2577 29.23); }"
        ".c2 { left:60px; background: oklab(0.5198 -0.1403 0.1077); }"
        ".c3 { left:110px; background: rgb(0 0 255 / 50%); }"
        ".c4 { left:160px; background: hsl(120deg 100% 25%); }"
        ".c5 { left:210px; background: lab(54.29 80.81 69.89); }"
        ".c6 { left:260px; background: oklch(70% 0.1 200 / 1); }"
        ".cv { position:absolute; left:10px; top:60px; height:20px; background:#000000; width: calc(var(--gap) * 2 + 10px); }"
        ".bi { position:absolute; left:10px; top:100px; width:100px; height:40px; border:10px solid;"
        "  border-image: linear-gradient(to right, #ff0000, #0000ff) 1; }"
        "</style></head><body>"
        "<div class='a c1'></div><div class='a c2'></div><div class='a c3'></div><div class='a c4'></div>"
        "<div class='a c5'></div><div class='a c6'></div><div class='cv'></div><div class='bi'></div>"
        "<div id='inl' style='position:absolute; left:310px; top:10px; width:40px; height:30px; background: hsl(240 100% 50%)'></div>"
        "</body></html>", false);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 30, 30, 255, 0, 0, 8));       // oklch red
    EXPECT_TRUE(hasRGBNear(qd, 70, 20, 80, 30, 0, 128, 0, 8));       // oklab green
    EXPECT_TRUE(hasRGBNear(qd, 120, 20, 130, 30, 127, 127, 255, 10)); // rgb(... / 50%) over white
    EXPECT_TRUE(hasRGBNear(qd, 170, 20, 180, 30, 0, 128, 0, 4));     // space-separated hsl
    EXPECT_TRUE(hasRGBNear(qd, 220, 20, 230, 30, 255, 0, 0, 12));    // CIE lab red
    EXPECT_TRUE(hasRGBNear(qd, 270, 20, 280, 30, 64, 177, 183, 8));  // oklch teal
    EXPECT_TRUE(hasRGBNear(qd, 320, 20, 340, 30, 0, 0, 255, 4));     // inline hsl(240 100% 50%)
    // calc(var(--gap) * 2 + 10px) = 24px
    EXPECT_LT(readRGB(qd, 32, 70).r, 30);
    EXPECT_GT(readRGB(qd, 36, 70).r, 220);
    // border-image gradient ring: red on the left edge, blue on the right edge, interior untouched
    EXPECT_TRUE(hasRGBNear(qd, 11, 110, 18, 130, 0xff, 0x00, 0x00, 40));
    EXPECT_TRUE(hasRGBNear(qd, 122, 110, 129, 130, 0x00, 0x00, 0xff, 40));
    auto topMid = readRGB(qd, 70, 104);
    EXPECT_GT(topMid.r, 60);
    EXPECT_GT(topMid.b, 60);
    EXPECT_LT(topMid.g, 40);
    EXPECT_FALSE(hasRGBNear(qd, 25, 115, 115, 135, 0xfd, 0x01, 0x00, 30));
    EXPECT_EQ(countNonWhiteRGB(qd, 25, 115, 115, 135), 0);
}

TEST_F(BrowserRenderingFixture, CryptoSubtleAesGcmNistVectorsAndTamperRejection) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s15-aes",
        "<!DOCTYPE html><html><body><script>\n"
        "function hex(buf) { return Array.prototype.map.call(new Uint8Array(buf), function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join(''); }\n"
        "function fromHex(h) { var u = new Uint8Array(h.length / 2); for (var i = 0; i < u.length; i++) u[i] = parseInt(h.substr(i * 2, 2), 16); return u; }\n"
        "window.r = {};\n"
        "var P = fromHex('d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39');\n"
        "var A = fromHex('feedfacedeadbeeffeedfacedeadbeefabaddad2'), IV = fromHex('cafebabefacedbaddecaf888');\n"
        "function enc(tag, keyHex, iv, pt, aad) {\n"
        "  return crypto.subtle.importKey('raw', fromHex(keyHex), 'AES-GCM', false, ['encrypt', 'decrypt']).then(function(k) {\n"
        "    var alg = { name: 'AES-GCM', iv: iv }; if (aad) alg.additionalData = aad;\n"
        "    return crypto.subtle.encrypt(alg, k, pt).then(function(ct) {\n"
        "      window.r[tag] = hex(ct);\n"
        "      return crypto.subtle.decrypt(alg, k, ct).then(function(back) { window.r[tag + '_rt'] = (hex(back) === hex(pt));\n"
        "        var bad = new Uint8Array(ct); bad[0] ^= 1;\n"
        "        return crypto.subtle.decrypt(alg, k, bad).then(function() { window.r[tag + '_tamper'] = 'accepted'; }, function(e) { window.r[tag + '_tamper'] = e.name; });\n"
        "      });\n"
        "    });\n"
        "  });\n"
        "}\n"
        "enc('tc2', '00000000000000000000000000000000', new Uint8Array(12), new Uint8Array(16));\n"
        "enc('tc4', 'feffe9928665731c6d6a8f9467308308', IV, P, A);\n"
        "enc('tc14', '0000000000000000000000000000000000000000000000000000000000000000', new Uint8Array(12), new Uint8Array(16));\n"
        "enc('tc16', 'feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308', IV, P, A);\n"
        "crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, true, ['encrypt', 'decrypt']).then(function(k) {\n"
        "  var iv = crypto.getRandomValues(new Uint8Array(12)), msg = new TextEncoder().encode('System 7.5.5');\n"
        "  return crypto.subtle.encrypt({ name: 'AES-GCM', iv: iv, tagLength: 96 }, k, msg).then(function(ct) {\n"
        "    window.r.genLen = ct.byteLength;\n"
        "    return crypto.subtle.decrypt({ name: 'AES-GCM', iv: iv, tagLength: 96 }, k, ct);\n"
        "  }).then(function(pt) { window.r.gen = new TextDecoder().decode(pt);\n"
        "    return crypto.subtle.exportKey('raw', k); }).then(function(raw) { window.r.genKeyLen = raw.byteLength; });\n"
        "});\n"
        "crypto.subtle.importKey('raw', new Uint8Array(15), 'AES-GCM', false, ['encrypt']).catch(function(e) { window.r.badKey = e.name; });\n"
        "</script></body></html>", true);
    for (int i = 0; i < 5 && web.evalConsole("window.r.genKeyLen !== undefined && window.r.tc16_tamper !== undefined") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("r.tc2"), "0388dace60b6a392f328c2b971b2fe78ab6e47d42cec13bdf53a67b21257bddf");
    EXPECT_EQ(web.evalConsole("r.tc4"),
              "42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e21d514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091"
              "5bc94fbc3221a5db94fae95ae7121a47");
    EXPECT_EQ(web.evalConsole("r.tc14"), "cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919");
    EXPECT_EQ(web.evalConsole("r.tc16"),
              "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662"
              "76fc6ece0f4e1768cddf8853bb2d551b");
    for (const char* tc : {"tc2", "tc4", "tc14", "tc16"}) {
        EXPECT_EQ(web.evalConsole(std::string("r.") + tc + "_rt"), "true") << tc;
        EXPECT_EQ(web.evalConsole(std::string("r.") + tc + "_tamper"), "OperationError") << tc;
    }
    EXPECT_EQ(web.evalConsole("r.gen"), "System 7.5.5");
    EXPECT_EQ(web.evalConsole("r.genLen"), "24");
    EXPECT_EQ(web.evalConsole("r.genKeyLen"), "32");
    EXPECT_EQ(web.evalConsole("r.badKey"), "DataError");
}

TEST_F(BrowserRenderingFixture, WorkerBlobAndDataUrlPostMessageErrorsAndTerminate) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s15-worker",
        "<!DOCTYPE html><html><body><script>\n"
        "var code = \"var count = 0; self.onmessage = function(e) { count++;\" +\n"
        "  \" if (e.data.cmd === 'square') postMessage({ result: e.data.n * e.data.n, count: count });\" +\n"
        "  \" else if (e.data.cmd === 'boom') { throw new Error('kaboom'); } };\" +\n"
        "  \" postMessage({ ready: true, name: self.name });\";\n"
        "var url = URL.createObjectURL(new Blob([code], { type: 'text/javascript' }));\n"
        "var w = new Worker(url, { name: 'calc' });\n"
        "window.wlog = [];\n"
        "w.onmessage = function(e) { window.wlog.push(JSON.stringify(e.data)); };\n"
        "w.onerror = function(e) { window.wlog.push('error:' + e.message); };\n"
        "w.postMessage({ cmd: 'square', n: 7 });\n"
        "w.postMessage({ cmd: 'boom' });\n"
        "w.postMessage({ cmd: 'square', n: 9 });\n"
        "var w2 = new Worker('data:text/javascript,' + encodeURIComponent(\"onmessage = function(e) { postMessage(e.data.toUpperCase()); };\"));\n"
        "window.w2log = [];\n"
        "w2.onmessage = function(e) { window.w2log.push(e.data); w2.terminate(); w2.postMessage('again'); };\n"
        "w2.postMessage('classic mac');\n"
        "var w3 = new Worker('data:text/javascript,' + encodeURIComponent(\"importScripts('data:text/javascript,' + encodeURIComponent('var helper = function(x) { return x + 1; };')); onmessage = function(e) { postMessage(helper(e.data)); };\"));\n"
        "w3.onmessage = function(e) { window.w3 = e.data; };\n"
        "w3.postMessage(41);\n"
        "window.typeOk = (typeof Worker) + ':' + (typeof w.terminate);\n"
        "</script></body></html>", true);
    for (int i = 0; i < 5 && web.evalConsole("window.wlog.length >= 4") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.wlog.join('|')"),
              "{\"ready\":true,\"name\":\"calc\"}|{\"result\":49,\"count\":1}|error:Uncaught Error: kaboom|{\"result\":81,\"count\":3}");
    EXPECT_EQ(web.evalConsole("window.w2log.join('|')"), "CLASSIC MAC");
    EXPECT_EQ(web.evalConsole("window.w3"), "42");
    EXPECT_NE(web.evalConsole("typeof window.onmessage"), "function");
    EXPECT_EQ(web.evalConsole("window.typeOk"), "function:function");
}

TEST_F(BrowserRenderingFixture, DomRangeCloneExtractAndWindowSelection) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s15-range",
        "<!DOCTYPE html><html><body><div id='host'></div><p>Page text for native selection.</p><script>\n"
        "var host = document.getElementById('host');\n"
        "var p = document.createElement('p');\n"
        "var t1 = document.createTextNode('Hello ');\n"
        "var b = document.createElement('b'); var t2 = document.createTextNode('brave'); b.appendChild(t2);\n"
        "var t3 = document.createTextNode(' new world');\n"
        "p.appendChild(t1); p.appendChild(b); p.appendChild(t3);\n"
        "host.appendChild(p);\n"
        "var r = document.createRange();\n"
        "r.setStart(t1, 2); r.setEnd(t3, 4);\n"
        "window.rs = r.toString() + '|' + r.collapsed + '|' + (r.commonAncestorContainer === p);\n"
        "var d = document.createElement('div'); d.appendChild(r.cloneContents());\n"
        "window.rc = d.childNodes.length + ':' + d.childNodes[1].tagName + ':' + d.innerHTML;\n"
        "var r2 = document.createRange(); r2.selectNodeContents(b);\n"
        "window.r2 = r2.toString() + '|' + r2.startOffset + '-' + r2.endOffset + '|' + r.compareBoundaryPoints(Range.START_TO_START, r2);\n"
        "var sel = window.getSelection(); sel.removeAllRanges(); sel.addRange(r);\n"
        "window.sel = sel.rangeCount + '|' + sel.toString() + '|' + sel.type + '|' + (sel.anchorNode === t1) + '|' + sel.containsNode(b, false) + '|' + (document.getSelection() === sel);\n"
        "var frag = r.extractContents();\n"
        "window.after = p.innerHTML + '|' + r.collapsed + '|' + frag.childNodes.length;\n"
        "var r3 = document.createRange(); r3.setStart(t1, 2); r3.collapse(true); var em = document.createElement('em'); em.textContent = '!'; r3.insertNode(em);\n"
        "window.ins = p.innerHTML;\n"
        "sel.removeAllRanges();\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.rs"), "llo brave new|false|true");
    EXPECT_EQ(web.evalConsole("window.rc"), "3:B:llo <b>brave</b> new");
    EXPECT_EQ(web.evalConsole("window.r2"), "brave|0-1|-1");
    EXPECT_EQ(web.evalConsole("window.sel"), "1|llo brave new|Range|true|true|true");
    EXPECT_EQ(web.evalConsole("window.after"), "He world|true|3");
    EXPECT_EQ(web.evalConsole("window.ins"), "He<em>!</em> world");
    web.render(vp, false);
    web.selectAllText();
    std::string all = web.selectedText();
    EXPECT_NE(all.find("He! world"), std::string::npos) << all;   // DOM edits re-rendered
    EXPECT_EQ(all.find("brave"), std::string::npos) << all;
    // With no JS ranges, getSelection() reflects the user's native text selection
    EXPECT_EQ(web.evalConsole("getSelection().toString().indexOf('Page text for native selection') >= 0"), "true");
    EXPECT_EQ(web.evalConsole("getSelection().type"), "Range");
}

TEST_F(BrowserRenderingFixture, StorageInspectorCookiesLocalSessionAndIndexedDb) {
    mac::WebEngine web(qd);
    web.loadHtml("https://store.classic.example/page",
        "<!DOCTYPE html><html><body><script>\n"
        "localStorage.setItem('theme', 'platinum'); localStorage.setItem('fontSize', '12');\n"
        "sessionStorage.setItem('tab', 'three');\n"
        "document.cookie = 'sid=abc123; path=/';\n"
        "indexedDB.open('inspect-db', 1).onupgradeneeded = function(e) { e.target.result.createObjectStore('notes'); };\n"
        "</script></body></html>", true);
    web.poll();
    std::string html = web.buildStorageInspectorHtml();
    for (const char* want : {"Cookies &amp; Storage", "https://store.classic.example", "Local Storage (2)", "theme", "platinum",
                             "fontSize", "Session Storage (1)", "three", "sid", "abc123", "IndexedDB (1)", "inspect-db"}) {
        EXPECT_NE(html.find(want), std::string::npos) << want << " missing in inspector";
    }
    // about:storage renders the inspector for the page that was open
    web.navigate("about:storage", true);
    for (int i = 0; i < 20 && web.isLoading(); ++i) web.poll();
    EXPECT_EQ(web.pageTitle(), "Cookies & Storage");
    web.render(vp, false);
    web.selectAllText();
    std::string sel = web.selectedText();
    EXPECT_NE(sel.find("platinum"), std::string::npos) << sel;
    EXPECT_NE(sel.find("abc123"), std::string::npos) << sel;
}

// =========================================================================
// Sprint 16: #fragment jumps + scrollIntoView/scrollTo, CSS cursor/::first-letter/word-spacing,
// HTMLDialogElement modal backdrop/Esc cancel, EventTarget subclassing/structuredClone, RFC 5869 HKDF
// =========================================================================
TEST_F(BrowserRenderingFixture, FragmentAnchorJumpScrollIntoViewAndWindowScrollTo) {
    mac::WebEngine web(qd);
    std::string html =
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; font-size:14px; }"
        ".spacer { height:320px; }"
        "h2 { margin:0; height:30px; }"
        "</style></head><body>"
        "<a id='toc' href='#section-two'>Jump to Section Two</a>"
        "<div class='spacer'>Top area</div>"
        "<a name='legacy-anchor'>Legacy</a>"
        "<div class='spacer'>Middle area</div>"
        "<h2 id='section-two'>Section Two</h2>"
        "<div class='spacer'>Bottom area</div>"
        "<div id='tail'>Tail</div>"
        "<script>"
        "window.scrollEvents = 0;"
        "window.addEventListener('scroll', function() { window.scrollEvents++; });"
        "</script>"
        "</body></html>";

    // Initial load with #fragment scrolls right to the target element
    web.loadHtml("https://classic.example/wiki#section-two", html, true);
    web.render(vp, false);
    int sec2Y = web.findFragmentY("section-two");
    EXPECT_GT(sec2Y, 600);
    // Note: loadHtml runs rebuildDocument before viewport height is updated if default; re-check after navigate!
    web.navigate("https://classic.example/wiki#legacy-anchor", true);
    int legY = web.findFragmentY("legacy-anchor");
    EXPECT_GT(legY, 300);
    EXPECT_LT(legY, sec2Y);
    EXPECT_EQ(web.scrollY(), std::min(legY, std::max(0, web.contentHeight() - vp.height())));
    EXPECT_EQ(web.currentUrl(), "https://classic.example/wiki#legacy-anchor");

    // Clicking a same-page #section-two link jumps directly without refetching
    web.scrollTo(0);
    EXPECT_EQ(web.scrollY(), 0);
    EXPECT_TRUE(web.handleClick(20, 6, vp, false));
    EXPECT_EQ(web.currentUrl(), "https://classic.example/wiki#section-two");
    EXPECT_EQ(web.scrollY(), std::min(sec2Y, std::max(0, web.contentHeight() - vp.height())));

    // window.scrollTo(x, y), window.scrollTo({top}), window.scrollBy(), and el.scrollIntoView()
    web.evalConsole("window.scrollTo(0, 120);");
    EXPECT_EQ(web.scrollY(), 120);
    web.evalConsole("window.scrollTo({ top: 240 });");
    EXPECT_EQ(web.scrollY(), 240);
    web.evalConsole("window.scrollBy(0, 60);");
    EXPECT_EQ(web.scrollY(), 300);
    web.evalConsole("document.getElementById('section-two').scrollIntoView();");
    EXPECT_EQ(web.scrollY(), std::min(sec2Y, std::max(0, web.contentHeight() - vp.height())));
    EXPECT_EQ(web.evalConsole("window.scrollY"), std::to_string(web.scrollY()));
    EXPECT_GE(std::stoi(web.evalConsole("window.scrollEvents")), 4);
}

TEST_F(BrowserRenderingFixture, CssCursorHitTestingFirstLetterDropCapAndWordSpacing) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s16-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; font-size:14px; }"
        ".box { position:absolute; top:10px; width:40px; height:30px; }"
        ".drop { position:absolute; left:10px; top:60px; width:360px; margin:0; font-size:14px; color:#111111; }"
        ".drop::first-letter { font-size:42px; color:#cc0000; float:left; margin-right:6px; }"
        ".ws0 { position:absolute; left:10px; top:150px; margin:0; font-size:14px; white-space:nowrap; }"
        ".ws1 { position:absolute; left:10px; top:180px; margin:0; font-size:14px; word-spacing:24px; white-space:nowrap; }"
        "</style></head><body>"
        "<div class='box' style='left:10px; cursor:pointer;'></div>"
        "<div class='box' style='left:60px; cursor:crosshair;'></div>"
        "<div class='box' style='left:110px; cursor:move;'></div>"
        "<div class='box' style='left:160px; cursor:not-allowed;'></div>"
        "<div class='box' style='left:210px; cursor:wait;'></div>"
        "<div class='box' style='left:260px; cursor:grab;'></div>"
        "<div class='box' style='left:310px; cursor:text;'></div>"
        "<a href='https://example.com' style='position:absolute; left:360px; top:10px;'>Link</a>"
        "<p class='drop'>Hello drop cap editorial paragraph text for classic Mac web typography.</p>"
        "<p class='ws0'>One Two Three</p>"
        "<p class='ws1'>One Two Three</p>"
        "</body></html>", false);
    web.render(vp, false);
    EXPECT_EQ(web.cursorAt(25, 25), "pointer");
    EXPECT_EQ(web.cursorAt(75, 25), "crosshair");
    EXPECT_EQ(web.cursorAt(125, 25), "move");
    EXPECT_EQ(web.cursorAt(175, 25), "not-allowed");
    EXPECT_EQ(web.cursorAt(225, 25), "wait");
    EXPECT_EQ(web.cursorAt(275, 25), "grab");
    EXPECT_EQ(web.cursorAt(325, 25), "text");
    EXPECT_EQ(web.cursorAt(372, 16), "pointer");
    EXPECT_EQ(web.cursorAt(580, 380), "default");

    // ::first-letter drop-cap rendered in red and tall enough near (10..45, 60..110)
    EXPECT_TRUE(hasRGBNear(qd, 10, 60, 48, 108, 0xcc, 0x00, 0x00, 30));

    // word-spacing: 24px stretches "One Two Three" markedly wider than normal spacing
    auto rightmostInk = [&](int y0, int y1) {
        int maxX = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = 10; x < 400; ++x) {
                auto p = readRGB(qd, x, y);
                if (p.r < 200 || p.g < 200 || p.b < 200) maxX = std::max(maxX, x);
            }
        }
        return maxX;
    };
    int wNorm = rightmostInk(148, 172);
    int wWide = rightmostInk(178, 202);
    EXPECT_GT(wNorm, 60);
    EXPECT_GE(wWide - wNorm, 36);
}

TEST_F(BrowserRenderingFixture, HtmlDialogShowModalBackdropReturnValueAndEscapeCancel) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s16-dialog",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "dialog::backdrop { background: rgba(160, 0, 0, 0.5); }"
        "</style></head><body>"
        "<div style='width:60px; height:60px; background:#ffffff;'></div>"
        "<dialog id='dlg'><p>Confirm action?</p></dialog>"
        "<script>"
        "window.evlog = [];"
        "window.blockCancel = true;"
        "var d = document.getElementById('dlg');"
        "d.addEventListener('cancel', function(e) { window.evlog.push('cancel'); if (window.blockCancel) e.preventDefault(); });"
        "d.addEventListener('close', function() { window.evlog.push('close:' + d.returnValue); });"
        "d.showModal();"
        "window.isModal = d.matches(':modal');"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("document.getElementById('dlg').open"), "true");
    EXPECT_EQ(web.evalConsole("window.isModal"), "true");
    // Custom ::backdrop rgba(160,0,0,0.5) over white => ~(207, 127, 127) outside dialog box
    auto bg = readRGB(qd, 5, 5);
    EXPECT_GT(bg.r, 185);
    EXPECT_LT(bg.g, 150);
    EXPECT_LT(bg.b, 150);

    // First Esc fires 'cancel', prevented by listener => dialog stays open, no 'close'
    EXPECT_TRUE(web.handleKeyDown(27, false, false));
    EXPECT_EQ(web.evalConsole("document.getElementById('dlg').open"), "true");
    EXPECT_EQ(web.evalConsole("window.evlog.join(',')"), "cancel");

    // Second Esc (unblocked) fires 'cancel' then closes & fires 'close'
    web.evalConsole("window.blockCancel = false;");
    EXPECT_TRUE(web.handleKeyDown(27, false, false));
    EXPECT_EQ(web.evalConsole("document.getElementById('dlg').open"), "false");
    EXPECT_EQ(web.evalConsole("window.evlog.join(',')"), "cancel,cancel,close:");

    // showModal() + close('accepted') records returnValue and clears backdrop
    web.evalConsole("var d = document.getElementById('dlg'); d.showModal(); d.close('accepted');");
    EXPECT_EQ(web.evalConsole("document.getElementById('dlg').returnValue"), "accepted");
    web.render(vp, false);
    auto bgAfter = readRGB(qd, 5, 5);
    EXPECT_GT(bgAfter.g, 240);
    EXPECT_GT(bgAfter.b, 240);
}

TEST_F(BrowserRenderingFixture, EventTargetSubclassingAbortSignalAndStructuredClone) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s16-et",
        "<!DOCTYPE html><html><body><script>\n"
        "class MyTarget extends EventTarget {\n"
        "  constructor(name) { super(); this.name = name; }\n"
        "  ping(v) { this.dispatchEvent(new CustomEvent('ping', { detail: v })); }\n"
        "}\n"
        "var t = new MyTarget('mac');\n"
        "var hits = [];\n"
        "t.addEventListener('ping', function(e) { hits.push(this.name + ':' + e.detail); });\n"
        "t.addEventListener('ping', function(e) { hits.push('once:' + e.detail); }, { once: true });\n"
        "t.ping(1); t.ping(2);\n"
        "window.et = (t instanceof EventTarget) + '|' + hits.join(',');\n"
        "var ac = new AbortController();\n"
        "ac.signal.throwIfAborted();\n"
        "var sigIsET = (ac.signal instanceof EventTarget);\n"
        "ac.abort(new Error('stopped'));\n"
        "var abortMsg = ''; try { ac.signal.throwIfAborted(); } catch (e) { abortMsg = e.message; }\n"
        "window.ab = sigIsET + '|' + abortMsg;\n"
        // structuredClone: circular refs, TypedArray, DataView, ArrayBuffer aliasing, Date, RegExp, Map, Set
        "var shared = new ArrayBuffer(8);\n"
        "var u8 = new Uint8Array(shared); u8[0] = 0xAB; u8[7] = 0xCD;\n"
        "var dv = new DataView(shared, 2, 4); dv.setUint16(0, 0x1234);\n"
        "var orig = {\n"
        "  d: new Date(1700000000000),\n"
        "  r: /mac(web)?/gi,\n"
        "  ab: shared, u8: u8, dv: dv,\n"
        "  m: new Map([['k', new Set([1, 2, 3])]]),\n"
        "  arr: [10, 20]\n"
        "};\n"
        "orig.self = orig;\n"
        "orig.m.set('loop', orig);\n"
        "var cl = structuredClone(orig);\n"
        "u8[0] = 0x00;\n"
        "var fnErr = ''; try { structuredClone(function() {}); } catch (e) { fnErr = e.name; }\n"
        "window.sc = [\n"
        "  cl !== orig, cl.self === cl, cl.m.get('loop') === cl,\n"
        "  cl.d instanceof Date && cl.d.getTime() === 1700000000000 && cl.d !== orig.d,\n"
        "  cl.r instanceof RegExp && cl.r.source === 'mac(web)?' && cl.r.flags === 'gi',\n"
        "  cl.u8[0] === 0xAB && cl.u8[7] === 0xCD && cl.u8.buffer === cl.ab && cl.dv.buffer === cl.ab,\n"
        "  cl.dv.byteOffset === 2 && cl.dv.byteLength === 4 && cl.dv.getUint16(0) === 0x1234,\n"
        "  cl.m.get('k') instanceof Set && cl.m.get('k').has(3) && cl.m.get('k') !== orig.m.get('k'),\n"
        "  fnErr === 'DataCloneError'\n"
        "].join('|');\n"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.et"), "true|mac:1,once:1,mac:2");
    EXPECT_EQ(web.evalConsole("window.ab"), "true|stopped");
    EXPECT_EQ(web.evalConsole("window.sc"), "true|true|true|true|true|true|true|true|true");
}

TEST_F(BrowserRenderingFixture, CryptoSubtleHkdfRfc5869TestCasesAndDeriveKey) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s16-hkdf",
        "<!DOCTYPE html><html><body><script>\n"
        "function hex(buf) { return Array.prototype.map.call(new Uint8Array(buf), function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join(''); }\n"
        "function seq(start, end) { var u = new Uint8Array(end - start); for (var i = 0; i < u.length; i++) u[i] = start + i; return u; }\n"
        "function fill(n, v) { var u = new Uint8Array(n); u.fill(v); return u; }\n"
        "window.r = {};\n"
        "function run(tag, ikm, salt, info, bytes) {\n"
        "  return crypto.subtle.importKey('raw', ikm, 'HKDF', false, ['deriveBits', 'deriveKey']).then(function(k) {\n"
        "    return crypto.subtle.deriveBits({ name: 'HKDF', hash: 'SHA-256', salt: salt, info: info }, k, bytes * 8);\n"
        "  }).then(function(okm) { window.r[tag] = hex(okm); });\n"
        "}\n"
        "run('tc1', fill(22, 0x0b), seq(0x00, 0x0d), seq(0xf0, 0xfa), 42);\n"
        "run('tc2', seq(0x00, 0x50), seq(0x60, 0xb0), seq(0xb0, 0x100), 82);\n"
        "run('tc3', fill(22, 0x0b), new Uint8Array(0), new Uint8Array(0), 42);\n"
        "crypto.subtle.importKey('raw', fill(22, 0x0b), 'HKDF', false, ['deriveKey']).then(function(k) {\n"
        "  return crypto.subtle.deriveKey({ name: 'HKDF', hash: 'SHA-256', salt: seq(0x00, 0x0d), info: seq(0xf0, 0xfa) },\n"
        "                                 k, { name: 'AES-GCM', length: 256 }, true, ['encrypt', 'decrypt']);\n"
        "}).then(function(ak) {\n"
        "  window.r.dk = ak.algorithm.name + ':' + ak.algorithm.length;\n"
        "  return crypto.subtle.exportKey('raw', ak);\n"
        "}).then(function(raw) { window.r.dkHex = hex(raw); });\n"
        "crypto.subtle.importKey('raw', fill(16, 1), 'HKDF', true, ['deriveBits']).catch(function(e) { window.r.extErr = e.name; });\n"
        "</script></body></html>", true);
    for (int i = 0; i < 5 && web.evalConsole("window.r.dkHex !== undefined && window.r.tc3 !== undefined") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("r.tc1"),
              "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
    EXPECT_EQ(web.evalConsole("r.tc2"),
              "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c59045a99cac7827271cb41c65e590e09"
              "da3275600c2f09b8367793a9aca3db71cc30c58179ec3e87c14c01d5c1f3434f1d87");
    EXPECT_EQ(web.evalConsole("r.tc3"),
              "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
    EXPECT_EQ(web.evalConsole("r.dk"), "AES-GCM:256");
    EXPECT_EQ(web.evalConsole("r.dkHex"), "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf");
    EXPECT_EQ(web.evalConsole("r.extErr"), "SyntaxError");
}

// =========================================================================
// Sprint 17: ::selection, scroll-margin-top/scroll-padding-top, @property, AES-CBC & AES-CTR
// (NIST SP 800-38A), HTMLSelectElement / Option, ResizeObserver / MutationObserver oldValue, cursorAt
// =========================================================================
TEST_F(BrowserRenderingFixture, CssSelectionColorsScrollMarginTopAndAtPropertyFallback) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s17-css#target",
        "<!DOCTYPE html><html><head><style>"
        "@property --accent { syntax: '<color>'; inherits: true; initial-value: #d946ef; }"
        "@property --box-w { syntax: '<length>'; inherits: true; initial-value: 90px; }"
        "html { scroll-padding-top: 40px; }"
        "body { margin:0; padding:0; background:#ffffff; font-size:16px; }"
        "::selection { background-color: #1d4ed8; color: #ffffff; }"
        "#swatch { position:absolute; left:10px; top:10px; height:24px; width: var(--box-w); background: var(--accent); }"
        "#over { position:absolute; left:120px; top:10px; height:24px; width:40px; --accent: #16a34a; background: var(--accent); }"
        ".sp { height:400px; }"
        "#target { scroll-margin-top: 60px; margin:0; height:30px; }"
        "#selp { position:absolute; left:10px; top:60px; margin:0; color:#111111; }"
        "</style></head><body>"
        "<div id='swatch'></div><div id='over'></div>"
        "<p id='selp'>Select me</p>"
        "<div class='sp'>Spacer</div>"
        "<h2 id='target'>Target Heading</h2>"
        "<div class='sp'>Bottom</div>"
        "</body></html>", false);
    web.render(vp, false);
    // scroll-margin-top (60px) + scroll-padding-top (40px) shifts jump target 100px above raw element Y
    int targetRawY = 400; // .sp height
    EXPECT_EQ(web.findFragmentY("target"), targetRawY - 60 - 40);
    EXPECT_EQ(web.scrollY(), targetRawY - 60 - 40);

    // Scroll back to top to inspect @property swatches and ::selection highlight
    web.scrollTo(0);
    web.render(vp, false);
    // @property initial-value resolves when unset (#d946ef, width 90px), while local override wins (#16a34a)
    EXPECT_TRUE(hasRGBNear(qd, 20, 20, 95, 28, 0xd9, 0x46, 0xef, 8));
    EXPECT_FALSE(hasRGBNear(qd, 102, 20, 112, 28, 0xd9, 0x46, 0xef, 8));
    EXPECT_TRUE(hasRGBNear(qd, 130, 20, 150, 28, 0x16, 0xa3, 0x4a, 8));

    // ::selection background (#1d4ed8) and foreground (#ffffff) paint cleanly over selected text
    web.selectAllText();
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 12, 62, 70, 78, 0x1d, 0x4e, 0xd8, 12));
    EXPECT_TRUE(hasRGBNear(qd, 12, 62, 70, 78, 0xff, 0xff, 0xff, 20));
}

TEST_F(BrowserRenderingFixture, CryptoSubtleAesCbcAndAesCtrNistVectorsAndPaddingReject) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s17-crypto",
        "<!DOCTYPE html><html><body><script>\n"
        "function hex(buf) { return Array.prototype.map.call(new Uint8Array(buf), function(b) { return (b < 16 ? '0' : '') + b.toString(16); }).join(''); }\n"
        "function fh(h) { var u = new Uint8Array(h.length / 2); for (var i = 0; i < u.length; i++) u[i] = parseInt(h.substr(i * 2, 2), 16); return u; }\n"
        "var PT = fh('6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710');\n"
        "var IV = fh('000102030405060708090a0b0c0d0e0f');\n"
        "var CTR = fh('f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff');\n"
        "var K128 = fh('2b7e151628aed2a6abf7158809cf4f3c');\n"
        "var K192 = fh('8e73b0f7da0e6452c810f32b809079e562f8ead2522c6b7b');\n"
        "var K256 = fh('603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4');\n"
        "window.r = {};\n"
        "function testCbc(tag, k) {\n"
        "  return crypto.subtle.importKey('raw', k, 'AES-CBC', false, ['encrypt', 'decrypt']).then(function(ck) {\n"
        "    return crypto.subtle.encrypt({ name: 'AES-CBC', iv: IV }, ck, PT).then(function(ct) {\n"
        "      window.r[tag] = hex(ct);\n"
        "      return crypto.subtle.decrypt({ name: 'AES-CBC', iv: IV }, ck, ct).then(function(back) {\n"
        "        window.r[tag + '_rt'] = (hex(back) === hex(PT));\n"
        "        var bad = new Uint8Array(ct); bad[bad.length - 1] ^= 0x55;\n"
        "        return crypto.subtle.decrypt({ name: 'AES-CBC', iv: IV }, ck, bad).then(\n"
        "          function() { window.r[tag + '_bad'] = 'accepted'; },\n"
        "          function(e) { window.r[tag + '_bad'] = e.name; });\n"
        "      });\n"
        "    });\n"
        "  });\n"
        "}\n"
        "function testCtr(tag, k) {\n"
        "  return crypto.subtle.importKey('raw', k, 'AES-CTR', false, ['encrypt', 'decrypt']).then(function(ck) {\n"
        "    return crypto.subtle.encrypt({ name: 'AES-CTR', counter: CTR, length: 64 }, ck, PT).then(function(ct) {\n"
        "      window.r[tag] = hex(ct);\n"
        "      return crypto.subtle.decrypt({ name: 'AES-CTR', counter: CTR, length: 64 }, ck, ct).then(function(back) {\n"
        "        window.r[tag + '_rt'] = (hex(back) === hex(PT));\n"
        "      });\n"
        "    });\n"
        "  });\n"
        "}\n"
        "testCbc('cbc128', K128); testCbc('cbc192', K192); testCbc('cbc256', K256);\n"
        "testCtr('ctr128', K128); testCtr('ctr192', K192); testCtr('ctr256', K256);\n"
        "crypto.subtle.importKey('raw', new Uint8Array(22).fill(0x0b), 'HKDF', false, ['deriveKey']).then(function(hk) {\n"
        "  return crypto.subtle.deriveKey({ name: 'HKDF', hash: 'SHA-256', salt: new Uint8Array(0), info: new Uint8Array(0) },\n"
        "                                 hk, { name: 'AES-CBC', length: 128 }, false, ['encrypt', 'decrypt']);\n"
        "}).then(function(dk) { window.r.hkdfCbc = dk.algorithm.name + ':' + dk.algorithm.length; });\n"
        "</script></body></html>", true);
    for (int i = 0; i < 6 && web.evalConsole("window.r.hkdfCbc !== undefined && window.r.cbc256_bad !== undefined && window.r.ctr256_rt !== undefined") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("r.cbc128"),
              "7649abac8119b246cee98e9b12e9197d5086cb9b507219ee95db113a917678b273bed6b8e3c1743b7116e69e22229516"
              "3ff1caa1681fac09120eca307586e1a78cb82807230e1321d3fae00d18cc2012");
    EXPECT_EQ(web.evalConsole("r.cbc192"),
              "4f021db243bc633d7178183a9fa071e8b4d9ada9ad7dedf4e5e738763f69145a571b242012fb7ae07fa9baac3df102e0"
              "08b0e27988598881d920a9e64f5615cd612ccd79224b350935d45dd6a98f8176");
    EXPECT_EQ(web.evalConsole("r.cbc256"),
              "f58c4c04d6e5f1ba779eabfb5f7bfbd69cfc4e967edb808d679f777bc6702c7d39f23369a9d9bacfa530e26304231461"
              "b2eb05e2c39be9fcda6c19078c6a9d1b3f461796d6b0d6b2e0c2a72b4d80e644");
    EXPECT_EQ(web.evalConsole("r.ctr128"),
              "874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff5ae4df3edbd5d35e5b4f09020db03eab"
              "1e031dda2fbe03d1792170a0f3009cee");
    EXPECT_EQ(web.evalConsole("r.ctr192"),
              "1abc932417521ca24f2b0459fe7e6e0b090339ec0aa6faefd5ccc2c6f4ce8e941e36b26bd1ebc670d1bd1d665620abf7"
              "4f78a7f6d29809585a97daec58c6b050");
    EXPECT_EQ(web.evalConsole("r.ctr256"),
              "601ec313775789a5b7a7f504bbf3d228f443e3ca4d62b59aca84e990cacaf5c52b0930daa23de94ce87017ba2d84988d"
              "dfc9c58db67aada613c2dd08457941a6");
    for (const char* t : {"cbc128", "cbc192", "cbc256"}) {
        EXPECT_EQ(web.evalConsole(std::string("r.") + t + "_rt"), "true") << t;
        EXPECT_EQ(web.evalConsole(std::string("r.") + t + "_bad"), "OperationError") << t;
    }
    for (const char* t : {"ctr128", "ctr192", "ctr256"}) {
        EXPECT_EQ(web.evalConsole(std::string("r.") + t + "_rt"), "true") << t;
    }
    EXPECT_EQ(web.evalConsole("r.hkdfCbc"), "AES-CBC:128");
}

TEST_F(BrowserRenderingFixture, HtmlSelectElementOptionConstructorAndEvents) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s17-select",
        "<!DOCTYPE html><html><body>"
        "<select id='arch'><option value='68k'>68040</option><option value='ppc' selected>PowerPC</option></select>"
        "<script>"
        "var s = document.getElementById('arch');"
        "window.s0 = s.options.length + ':' + s.selectedIndex + ':' + s.value + ':' + s.selectedOptions[0].text;\n"
        "var opt = new Option('x86_64', 'x64', false, true);\n"
        "s.add(opt, 1);\n"
        "window.s1 = s.options.length + ':' + s.selectedIndex + ':' + s.value + ':' + s.options[1].text;\n"
        "s.remove(0);\n"
        "window.s2 = s.options.length + ':' + s.selectedIndex + ':' + s.options[0].value;\n"
        "s.selectedIndex = 1;\n"
        "window.s3 = s.value + ':' + s.selectedOptions[0].value;\n"
        "window.ev = [];\n"
        "s.addEventListener('input', function() { window.ev.push('input:' + this.value); });\n"
        "s.addEventListener('change', function() { window.ev.push('change:' + this.value); });\n"
        "s.dispatchEvent(new Event('input')); s.dispatchEvent(new Event('change'));\n"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.s0"), "2:1:ppc:PowerPC");
    EXPECT_EQ(web.evalConsole("window.s1"), "3:1:x64:x86_64");
    EXPECT_EQ(web.evalConsole("window.s2"), "2:0:x64");
    EXPECT_EQ(web.evalConsole("window.s3"), "ppc:ppc");
    EXPECT_EQ(web.evalConsole("window.ev.join(',')"), "input:ppc,change:ppc");
}

TEST_F(BrowserRenderingFixture, ResizeObserverBoxSizesAndMutationObserverAttributeOldValue) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s17-obs",
        "<!DOCTYPE html><html><body>"
        "<div id='box' data-mode='init' style='width:120px; height:40px; padding-left:10px; padding-right:10px;'></div>"
        "<script>"
        "var box = document.getElementById('box');\n"
        "window.roLog = [];\n"
        "var ro = new ResizeObserver(function(entries) {\n"
        "  entries.forEach(function(e) {\n"
        "    window.roLog.push(e.contentRect.width + 'x' + e.contentRect.height + '|' + e.contentBoxSize[0].inlineSize + '|' + e.borderBoxSize[0].inlineSize);\n"
        "  });\n"
        "});\n"
        "ro.observe(box);\n"
        "window.moOld = [];\n"
        "var moNoOld = new MutationObserver(function(recs) { window.moNoOld = recs.map(function(r) { return r.attributeName + ':' + String(r.oldValue); }); });\n"
        "moNoOld.observe(box, { attributes: true });\n"
        "var moWithOld = new MutationObserver(function(recs) { window.moOld = recs.map(function(r) { return r.attributeName + ':' + r.oldValue; }); });\n"
        "moWithOld.observe(box, { attributeOldValue: true });\n"
        "box.setAttribute('data-mode', 'dark');\n"
        "box.setAttribute('data-mode', 'classic');\n"
        "</script></body></html>", true);
    for (int i = 0; i < 4 && web.evalConsole("window.roLog.length >= 1 && window.moOld.length >= 2") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.roLog[0]"), "120x40|120|140");
    EXPECT_EQ(web.evalConsole("window.moNoOld.join(',')"), "data-mode:null,data-mode:null");
    EXPECT_EQ(web.evalConsole("window.moOld.join(',')"), "data-mode:init,data-mode:dark");
    // Resizing the box triggers ResizeObserver with updated contentBoxSize & borderBoxSize
    web.evalConsole("document.getElementById('box').style.width = '200px'; document.__checkResizeObservers();");
    EXPECT_EQ(web.evalConsole("window.roLog.length"), "2");
    EXPECT_EQ(web.evalConsole("window.roLog[1]"), "200x40|200|220");
    // Viewport resize triggers __checkResizeObservers automatically during render()
    web.render({0, 0, 480, 720}, false);
    EXPECT_EQ(web.evalConsole("window.innerWidth"), "720");
}

TEST_F(BrowserRenderingFixture, LiveCssCursorIntegrationForRealMacAndDesktop) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s17-cur",
        "<!DOCTYPE html><html><body style='margin:0; padding:0;'>"
        "<a href='https://example.com' style='position:absolute; left:10px; top:10px;'>Link</a>"
        "<input type='text' style='position:absolute; left:10px; top:40px; width:120px; height:22px;' value='Hello'>"
        "<div style='position:absolute; left:10px; top:80px; width:40px; height:30px; cursor:crosshair;'></div>"
        "<div style='position:absolute; left:60px; top:80px; width:40px; height:30px; cursor:wait;'></div>"
        "<div style='position:absolute; left:110px; top:80px; width:40px; height:30px; cursor:not-allowed;'></div>"
        "</body></html>", false);
    web.render(vp, false);
    EXPECT_EQ(web.cursorAt(20, 16), "pointer");
    EXPECT_EQ(web.cursorAt(40, 50), "text");
    EXPECT_EQ(web.cursorAt(25, 95), "crosshair");
    EXPECT_EQ(web.cursorAt(75, 95), "wait");
    EXPECT_EQ(web.cursorAt(125, 95), "not-allowed");
    EXPECT_EQ(web.cursorAt(500, 350), "default");
}

// =========================================================================
// Sprint 18: Dark color-scheme form controls, nested CSS counters(), el.scrollTop,
// pure-C++ CompressionStream/DecompressionStream, Canvas 2D radial/conic/pattern & toBlob
// =========================================================================
TEST_F(BrowserRenderingFixture, DarkColorSchemeFormControlsNestedCssCountersAndOverflowScrollTop) {
    mac::WebEngine web(qd);
    web.setPrefersDarkMode(true);
    web.loadHtml("https://classic.example/s18-dark",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:10px; background:#141820; color:#e5e7eb; font-size:14px; }"
        "ol.outline { counter-reset: item; list-style:none; padding-left:16px; margin:4px 0; }"
        "ol.outline li { counter-increment: item; margin:2px 0; }"
        "ol.outline li::before { content: counters(item, \".\") \". \"; color:#60a5fa; }"
        "</style></head><body>"
        "<input id='inp' type='text' value='Dark Input' style='width:140px; height:24px;'><br>"
        "<button id='btn' style='margin-top:6px; width:100px; height:26px;'>Dark Btn</button><br>"
        "<progress id='pg' value='60' max='100' style='margin-top:6px; width:140px; height:12px;'></progress>"
        "<ol class='outline'>"
        "  <li>Root A<ol class='outline'><li>Child A1</li><li>Child A2</li></ol></li>"
        "  <li>Root B<ol class='outline'><li>Child B1</li></ol></li>"
        "</ol>"
        "<div id='sc' style='width:200px; height:60px; overflow:auto;'>"
        "  <p style='margin:0;height:30px;'>Row 1</p><p style='margin:0;height:30px;'>Row 2</p>"
        "  <p style='margin:0;height:30px;'>Row 3</p><p style='margin:0;height:30px;'>Row 4</p>"
        "  <p style='margin:0;height:30px;'>Row 5</p>"
        "</div>"
        "</body></html>", true);
    web.render(vp, false);
    // Dark theme paints dark input surface (far below white 255)
    auto inpBg = readRGB(qd, 120, 22);
    EXPECT_LT(inpBg.r, 90);
    EXPECT_LT(inpBg.g, 95);
    EXPECT_LT(inpBg.b, 105);

    // Nested CSS counters(item, ".") render 1., 1.1., 1.2., 2., 2.1.
    web.selectAllText();
    std::string sel = web.selectedText();
    for (const char* want : {"1. Root A", "1.1. Child A1", "1.2. Child A2", "2. Root B", "2.1. Child B1"}) {
        EXPECT_NE(sel.find(want), std::string::npos) << want << " missing in:\n" << sel;
    }

    // Scrollable overflow sub-container exposes real clientHeight, scrollHeight, scrollTop clamping & 'scroll' event
    EXPECT_EQ(web.evalConsole("var s = document.getElementById('sc'); window.scEvt = 0; s.addEventListener('scroll', function(){ window.scEvt++; }); s.clientHeight + ':' + (s.scrollHeight > s.clientHeight)"), "60:true");
    EXPECT_EQ(web.evalConsole("var s = document.getElementById('sc'); s.scrollTop = 45; s.scrollTop + ':' + window.scEvt"), "45:1");
    EXPECT_EQ(web.evalConsole("var s = document.getElementById('sc'); s.scrollTop = 9999; s.scrollTop === (s.scrollHeight - s.clientHeight)"), "true");
}

TEST_F(BrowserRenderingFixture, CompressionStreamDecompressionStreamGzipDeflateRawAndBadCrc) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s18-zip",
        "<!DOCTYPE html><html><body><script>\n"
        "var sample = '';\n"
        "for (var i = 0; i < 40; i++) sample += 'Classic Mac OS 7.5.5 + MacWeb CompressionStream! ';\n"
        "var src = new TextEncoder().encode(sample);\n"
        "window.r = {};\n"
        "function roundTrip(fmt) {\n"
        "  var cs = new CompressionStream(fmt);\n"
        "  var rs = new ReadableStream({ start: function(c) { c.enqueue(src.subarray(0, 500)); c.enqueue(src.subarray(500)); c.close(); } });\n"
        "  return new Response(rs.pipeThrough(cs)).arrayBuffer().then(function(comp) {\n"
        "    window.r[fmt + '_smaller'] = (comp.byteLength < src.byteLength);\n"
        "    var ds = new DecompressionStream(fmt);\n"
        "    var crs = new ReadableStream({ start: function(c) { c.enqueue(new Uint8Array(comp)); c.close(); } });\n"
        "    return new Response(crs.pipeThrough(ds)).arrayBuffer().then(function(back) {\n"
        "      window.r[fmt + '_ok'] = (new TextDecoder().decode(back) === sample);\n"
        "      if (fmt === 'gzip' || fmt === 'deflate') {\n"
        "        var bad = new Uint8Array(comp.slice(0)); bad[bad.length - 1] ^= 0xFF;\n"
        "        var ds2 = new DecompressionStream(fmt);\n"
        "        var brs = new ReadableStream({ start: function(c) { c.enqueue(bad); c.close(); } });\n"
        "        return new Response(brs.pipeThrough(ds2)).arrayBuffer().then(\n"
        "          function() { window.r[fmt + '_bad'] = 'accepted'; },\n"
        "          function() { window.r[fmt + '_bad'] = 'rejected'; });\n"
        "      }\n"
        "    });\n"
        "  });\n"
        "}\n"
        "roundTrip('gzip'); roundTrip('deflate'); roundTrip('deflate-raw');\n"
        "try { new CompressionStream('brotli'); } catch (e) { window.r.badFmt = e.name; }\n"
        "</script></body></html>", true);
    for (int i = 0; i < 8 && web.evalConsole("window.r.gzip_bad !== undefined && window.r.deflate_bad !== undefined && window.r['deflate-raw_ok'] !== undefined") != "true"; ++i) {
        web.poll();
    }
    for (const char* fmt : {"gzip", "deflate", "deflate-raw"}) {
        EXPECT_EQ(web.evalConsole(std::string("window.r['") + fmt + "_smaller']"), "true") << fmt;
        EXPECT_EQ(web.evalConsole(std::string("window.r['") + fmt + "_ok']"), "true") << fmt;
    }
    EXPECT_EQ(web.evalConsole("window.r.gzip_bad"), "rejected");
    EXPECT_EQ(web.evalConsole("window.r.deflate_bad"), "rejected");
    EXPECT_EQ(web.evalConsole("window.r.badFmt"), "TypeError");
}

TEST_F(BrowserRenderingFixture, Canvas2DRadialConicGradientsAndCreatePattern) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s18-canvas",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<canvas id='tile' width='16' height='16' style='display:none;'></canvas>"
        "<canvas id='cv' width='360' height='120' style='display:block;'></canvas>"
        "<script>"
        "var t = document.getElementById('tile').getContext('2d');"
        "t.fillStyle = '#ff0000'; t.fillRect(0, 0, 8, 8); t.fillRect(8, 8, 8, 8);"
        "t.fillStyle = '#0000ff'; t.fillRect(8, 0, 8, 8); t.fillRect(0, 8, 8, 8);"
        "var ctx = document.getElementById('cv').getContext('2d');"
        "var rg = ctx.createRadialGradient(60, 60, 4, 60, 60, 50);"
        "rg.addColorStop(0, '#ffffff'); rg.addColorStop(1, '#0000ff');"
        "ctx.fillStyle = rg; ctx.fillRect(10, 10, 100, 100);"
        "var cg = ctx.createConicGradient(0, 180, 60);"
        "cg.addColorStop(0, '#ff0000'); cg.addColorStop(0.5, '#00ff00'); cg.addColorStop(1, '#ff0000');"
        "ctx.fillStyle = cg; ctx.fillRect(130, 10, 100, 100);"
        "var pat = ctx.createPattern(document.getElementById('tile'), 'repeat');"
        "ctx.fillStyle = pat; ctx.fillRect(250, 10, 96, 96);"
        "</script></body></html>", true);
    web.render(vp, false);
    // Radial gradient: bright center, blue outer edge
    auto rCenter = readRGB(qd, 60, 60);
    auto rEdge = readRGB(qd, 15, 60);
    EXPECT_GT(rCenter.r, 220);
    EXPECT_GT(rCenter.g, 220);
    EXPECT_GT(rEdge.b, 200);
    EXPECT_LT(rEdge.r, 60);
    // Conic gradient: red on right (+x, angle 0), green on left (-x, angle pi)
    auto cRight = readRGB(qd, 215, 60);
    auto cLeft = readRGB(qd, 145, 60);
    EXPECT_GT(cRight.r, 200);
    EXPECT_LT(cRight.g, 50);
    EXPECT_GT(cLeft.g, 200);
    EXPECT_LT(cLeft.r, 50);
    // Tiled checkerboard pattern repeats at offset (+32, +32)
    auto pA = readRGB(qd, 252, 12);
    auto pB = readRGB(qd, 260, 12);
    auto pA2 = readRGB(qd, 284, 44);
    EXPECT_GT(pA.r, 220);
    EXPECT_GT(pB.b, 220);
    EXPECT_GT(pA2.r, 220);
}

TEST_F(BrowserRenderingFixture, CanvasToBlobObjectUrlImgRoundTrip) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s18-blob",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<canvas id='src' width='64' height='48' style='display:none;'></canvas>"
        "<img id='out' width='64' height='48' style='position:absolute;left:10px;top:10px;'>"
        "<script>"
        "var c = document.getElementById('src'), ctx = c.getContext('2d');"
        "ctx.fillStyle = '#00aa55'; ctx.fillRect(0, 0, 64, 48);"
        "ctx.fillStyle = '#ffcc00'; ctx.fillRect(16, 12, 32, 24);"
        "c.toBlob(function(blob) {"
        "  window.bType = blob.type; window.bSize = blob.size;"
        "  var url = URL.createObjectURL(blob);"
        "  window.bUrl = url;"
        "  document.getElementById('out').src = url;"
        "}, 'image/png');"
        "</script></body></html>", true);
    for (int i = 0; i < 6 && web.evalConsole("window.bUrl !== undefined") != "true"; ++i) web.poll();
    web.waitForImages(2000);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.bType"), "image/png");
    EXPECT_GT(std::stoi(web.evalConsole("window.bSize")), 100);
    EXPECT_TRUE(web.evalConsole("window.bUrl.indexOf('blob:') === 0") == "true");
    // Decoded blob PNG renders green outer frame and yellow center inside <img id='out'>
    EXPECT_TRUE(hasRGBNear(qd, 14, 14, 22, 22, 0x00, 0xaa, 0x55, 16));
    EXPECT_TRUE(hasRGBNear(qd, 36, 28, 48, 40, 0xff, 0xcc, 0x00, 16));
}

TEST_F(BrowserRenderingFixture, RealSiteSmokeStylesheetVisibilityFormsAndCursors) {
    mac::WebEngine web(qd);
    // Smoke-checks the combined patterns of Macintosh Repository (dynamic CSS reveals hidden body),
    // Google (single-row textarea rows="1" form), and Wikipedia (#fragment + scroll-margin-top + cursorAt).
    web.loadHtml("https://smoke.classic.example/page",
        "<!DOCTYPE html><html><head><style>"
        "h2 { scroll-margin-top: 20px; margin:0; }"
        ".sp { height: 520px; }"
        "</style></head><body style='visibility:hidden;'>"
        "<form action='/search'><textarea id='q' rows='1' name='q' role='combobox'>Mac</textarea></form>"
        "<div class='sp'></div>"
        "<h2 id='hist'>History</h2>"
        "<a id='lnk' href='#hist' style='position:absolute;left:10px;top:60px;'>Jump</a>"
        "<script>"
        "var s = document.createElement('style');"
        "s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.cursorAt(20, 66), "pointer");
    EXPECT_GT(web.findFragmentY("hist"), 200);
    EXPECT_TRUE(web.handleClick(20, 66, vp, false));
    EXPECT_EQ(web.currentUrl(), "https://smoke.classic.example/page#hist");
    EXPECT_GT(web.scrollY(), 0);
}

// =========================================================================
// Sprint 19: HTML5 <track> WebVTT + live caption overlay, OffscreenCanvas + ctx.filter,
// resetTransform/getTransform/isPointInPath/isPointInStroke, place-items/break-spaces/getComputedStyle
// =========================================================================
TEST_F(BrowserRenderingFixture, WebVttTrackParsingLiveCaptionOverlayAndTextTrackApi) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s19-vtt",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<video id='vid' width='320' height='180' controls style='display:block;'>"
        "  <track kind='subtitles' label='English' srclang='en' default "
        "    src='data:text/vtt,WEBVTT%0A%0ANOTE%20comment%0A%0A1%0A00:00:00.000%20--%3E%2000:00:05.000%0AHello%20%3Ci%3EMacWeb%3C/i%3E%20Captions%0A%0A00:05.000%20--%3E%2000:10.000%0ASecond%20Cue%20Line'> "
        "</video>"
        "<script>"
        "var v = document.getElementById('vid');"
        "var tr = v.textTracks[0];"
        "window.tInfo = v.textTracks.length + ':' + tr.kind + ':' + tr.language + ':' + tr.mode + ':' + tr.cues.length;"
        "window.c0 = tr.cues[0].id + '|' + tr.cues[0].startTime + '|' + tr.cues[0].endTime + '|' + tr.cues[0].text;"
        "window.c1 = tr.cues[1].startTime + '|' + tr.cues[1].endTime + '|' + tr.cues[1].text;"
        "window.act0 = tr.activeCues.length + ':' + (tr.activeCues[0] ? tr.activeCues[0].text : '');"
        "tr.addCue(new VTTCue(10, 15, 'Added Cue'));"
        "window.cCnt = tr.cues.length;"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.tInfo"), "1:subtitles:en:showing:2");
    EXPECT_EQ(web.evalConsole("window.c0"), "1|0|5|Hello MacWeb Captions");
    EXPECT_EQ(web.evalConsole("window.c1"), "5|10|Second Cue Line");
    EXPECT_EQ(web.evalConsole("window.act0"), "1:Hello MacWeb Captions");
    EXPECT_EQ(web.evalConsole("window.cCnt"), "3");
    // Live caption pill renders bright white text near the lower video area above control bar
    int brightCapPx = 0;
    for (int y = 110; y < 145; ++y) {
        for (int x = 40; x < 280; ++x) {
            auto p = readRGB(qd, x, y);
            if (p.r >= 220 && p.g >= 220 && p.b >= 220) ++brightCapPx;
        }
    }
    EXPECT_GT(brightCapPx, 20);
    // Switching track mode to 'disabled' hides active subtitle overlay
    web.evalConsole("document.getElementById('vid').textTracks[0].mode = 'disabled';");
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("document.getElementById('vid').textTracks[0].mode"), "disabled");
}

TEST_F(BrowserRenderingFixture, OffscreenCanvasCtxFilterDrawImageAndConvertToBlob) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s19-osc",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#ffffff;'>"
        "<canvas id='main' width='300' height='80' style='display:block;'></canvas>"
        "<script>"
        "var osc = new OffscreenCanvas(60, 60);"
        "var octx = osc.getContext('2d');"
        "octx.fillStyle = '#ff0000'; octx.fillRect(0, 0, 60, 60);"
        "var bm = osc.transferToImageBitmap();"
        "var mc = document.getElementById('main').getContext('2d');"
        "mc.filter = 'none'; mc.drawImage(bm, 10, 10);"
        "mc.filter = 'grayscale(1)'; mc.drawImage(osc, 80, 10);"
        "mc.filter = 'invert(1)'; mc.drawImage(osc, 150, 10);"
        "mc.filter = 'blur(2px)'; mc.drawImage(osc, 220, 10);"
        "window.bSize = 0;"
        "osc.convertToBlob({ type: 'image/png' }).then(function(b) { window.bType = b.type; window.bSize = b.size; });"
        "</script></body></html>", true);
    for (int i = 0; i < 4 && web.evalConsole("window.bSize > 0") != "true"; ++i) web.poll();
    web.render(vp, false);
    // Unfiltered red
    EXPECT_TRUE(hasRGBNear(qd, 30, 30, 50, 50, 255, 0, 0, 8));
    // Grayscale red -> ~54,54,54
    auto gr = readRGB(qd, 110, 40);
    EXPECT_NEAR(gr.r, gr.g, 6);
    EXPECT_NEAR(gr.g, gr.b, 6);
    EXPECT_LT(gr.r, 120);
    // Inverted red -> cyan (0, 255, 255)
    EXPECT_TRUE(hasRGBNear(qd, 170, 30, 190, 50, 0, 255, 255, 10));
    // Blur spreads red outside the source box edge (220 -> 219)
    auto blurOut = readRGB(qd, 219, 40);
    EXPECT_LT(blurOut.g, 248);
    EXPECT_EQ(web.evalConsole("window.bType"), "image/png");
    EXPECT_GT(std::stoi(web.evalConsole("window.bSize")), 100);
}

TEST_F(BrowserRenderingFixture, Canvas2DResetGetTransformIsPointInPathAndIsPointInStroke) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s19-geom",
        "<!DOCTYPE html><html><body><canvas id='c' width='200' height='150'></canvas><script>"
        "var ctx = document.getElementById('c').getContext('2d');"
        "ctx.translate(20, 10); ctx.scale(2, 2);"
        "var m1 = ctx.getTransform();"
        "ctx.resetTransform();"
        "var m2 = ctx.getTransform();"
        "ctx.beginPath(); ctx.lineWidth = 10; ctx.rect(20, 20, 80, 60);"
        "window.res = ["
        "  m1.a + ',' + m1.d + ',' + m1.e + ',' + m1.f,"
        "  m2.a + ',' + m2.d + ',' + m2.e + ',' + m2.f,"
        "  ctx.isPointInPath(50, 50),"
        "  ctx.isPointInPath(5, 5),"
        "  ctx.isPointInStroke(20, 50),"
        "  ctx.isPointInStroke(24, 50),"
        "  ctx.isPointInStroke(60, 50)"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.res"), "2,2,20,10|1,1,0,0|true|false|true|true|false");
}

TEST_F(BrowserRenderingFixture, CssPlaceItemsBreakSpacesGetComputedStyleClosestMatches) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s19-css",
        "<!DOCTYPE html><html><head><style>"
        ":root { --brand: #2563eb; }"
        ".grid { display: grid; place-items: center; width: 200px; height: 80px; background: #e2e8f0; }"
        ".cell { width: 40px; height: 20px; background: #dc2626; color: #ffffff; white-space: break-spaces; overflow-wrap: anywhere; }"
        "</style></head><body style='margin:0;padding:0;background:#ffffff;'>"
        "<div class='grid' id='g'><div class='cell' id='c'>Hi</div></div>"
        "<script>"
        "var c = document.getElementById('c'), g = document.getElementById('g');"
        "var cs = getComputedStyle(c);"
        "window.out = ["
        "  c.matches('.cell'), c.closest('.grid') === g, String(c.closest('#missing')),"
        "  cs.getPropertyValue('--brand').trim(),"
        "  cs.display, cs.visibility,"
        "  getComputedStyle(g).getPropertyValue('display')"
        "].join('|');"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.out"), "true|true|null|#2563eb|block|visible|grid");
    // place-items: center puts the 40x20 red cell right around the center of the 200x80 grid (100, 40)
    EXPECT_TRUE(hasRGBNear(qd, 90, 35, 110, 45, 0xdc, 0x26, 0x26, 12));
    EXPECT_FALSE(hasRGBNear(qd, 2, 2, 16, 16, 0xdc, 0x26, 0x26, 12));
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint19) {
    mac::WebEngine web(qd);
    // Regression smoke covering MacRepo dynamic CSS + Google single-row textarea + Wikipedia #frag/cursorAt
    web.loadHtml("https://smoke19.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".box { display: grid; place-content: center; width: 120px; height: 40px; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='box'><a href='#dest' style='cursor:pointer;'>Go</a></div>"
        "<div style='height:480px;'></div>"
        "<h2 id='dest' style='scroll-margin-top:24px;'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke19.classic.example/#dest", true);
    EXPECT_EQ(web.currentUrl(), "https://smoke19.classic.example/#dest");
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, CssHasRelationalPseudoClassLiveCheckedAndNthChildOf) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s20-has",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        ".card { width:100px; height:24px; background:#e2e8f0; }"
        ".card:has(img) { background:#22c55e; }"
        ".wrap { width:100px; height:20px; background:#e2e8f0; }"
        ".wrap:has(> p) { background:#2563eb; }"
        ".wrap:has(+ .note) { background:#f59e0b; }"
        "tr { height:18px; background:#e2e8f0; }"
        "tr:has(.badge) { background:#d946ef; }"
        ".pick { width:80px; height:14px; background:#e2e8f0; }"
        ".pick:nth-child(2n of .pick) { background:#dc2626; }"
        "label.opt { display:block; width:160px; height:28px; padding:4px; background:#cbd5e1; }"
        "label.opt:has(input:checked) { background:#16a34a; }"
        "</style></head><body>"
        "<div class='card'><img src='data:image/gif;base64,R0lGODlhAQABAAAAACw=' width='8' height='8'></div>"
        "<div class='card'>Plain</div>"
        "<div class='wrap'><p style='margin:0;height:4px;'></p></div>"
        "<div class='wrap'>NoDirectP</div>"
        "<div class='note' style='height:4px;'></div>"
        "<table cellspacing='0' cellpadding='0' style='width:100px;border-collapse:collapse;'>"
        "<tr><td><span class='badge'>B</span></td></tr>"
        "<tr><td>Plain</td></tr>"
        "</table>"
        "<div id='list'>"
        "<div class='skip' style='height:6px;'></div>"
        "<div class='pick'>1</div>"
        "<div class='skip' style='height:6px;'></div>"
        "<div class='pick'>2</div>"
        "<div class='pick'>3</div>"
        "<div class='pick'>4</div>"
        "</div>"
        "<label class='opt'><input type='checkbox' id='chk'> Toggle</label>"
        "</body></html>", true);
    web.render(vp, false);
    // .card:has(img) green vs plain gray
    EXPECT_TRUE(hasRGBNear(qd, 50, 12, 95, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_TRUE(hasRGBNear(qd, 50, 32, 95, 42, 0xe2, 0xe8, 0xf0, 14));
    // .wrap:has(> p) blue vs .wrap:has(+ .note) amber
    EXPECT_TRUE(hasRGBNear(qd, 50, 52, 95, 64, 0x25, 0x63, 0xeb, 14));
    EXPECT_TRUE(hasRGBNear(qd, 50, 72, 95, 84, 0xf5, 0x9e, 0x0b, 14));
    // tr:has(.badge) magenta vs plain row gray
    EXPECT_TRUE(hasRGBNear(qd, 50, 94, 95, 102, 0xd9, 0x46, 0xef, 18));
    EXPECT_TRUE(hasRGBNear(qd, 50, 112, 95, 120, 0xe2, 0xe8, 0xf0, 18));
    // :nth-child(2n of .pick) highlights 2nd and 4th .pick in red, 1st and 3rd stay gray
    EXPECT_TRUE(hasRGBNear(qd, 50, 134, 75, 142, 0xe2, 0xe8, 0xf0, 14)); // 1st pick
    EXPECT_TRUE(hasRGBNear(qd, 50, 154, 75, 162, 0xdc, 0x26, 0x26, 14)); // 2nd pick
    EXPECT_TRUE(hasRGBNear(qd, 50, 168, 75, 176, 0xe2, 0xe8, 0xf0, 14)); // 3rd pick
    EXPECT_TRUE(hasRGBNear(qd, 50, 182, 75, 190, 0xdc, 0x26, 0x26, 14)); // 4th pick
    // Label starts gray, then clicking checkbox toggles label:has(input:checked) green live!
    EXPECT_TRUE(hasRGBNear(qd, 110, 200, 150, 215, 0xcb, 0xd5, 0xe1, 16));
    EXPECT_FALSE(hasRGBNear(qd, 110, 200, 150, 215, 0x16, 0xa3, 0x4a, 16));
    // Checkbox sits near left inside label (around y=205..218, x=6..20)
    bool clicked = false;
    for (int cy = 198; cy <= 220 && !clicked; cy += 3) {
        for (int cx = 6; cx <= 20 && !clicked; cx += 3) {
            if (web.handleClick(cx, cy, vp)) {
                web.render(vp, false);
                if (hasRGBNear(qd, 110, 200, 150, 215, 0x16, 0xa3, 0x4a, 16)) clicked = true;
            }
        }
    }
    EXPECT_TRUE(clicked);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 110, 200, 150, 215, 0x16, 0xa3, 0x4a, 16));
}

TEST_F(BrowserRenderingFixture, MeterProgressVisualGaugesDomPropertiesAndCssTabSize) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s20-meter",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "meter, progress { display:block; width:160px; height:16px; margin:0 0 8px 0; }"
        "pre { margin:0; height:24px; line-height:24px; font-family:monospace; font-size:12px; color:#000000; }"
        ".t2 { tab-size: 2; } .t4 { tab-size: 4; }"
        "</style></head><body>"
        "<meter id='mOpt' value='0.9' min='0' max='1' low='0.3' high='0.7' optimum='0.9'></meter>"
        "<meter id='mSub' value='0.5' min='0' max='1' low='0.3' high='0.7' optimum='0.9'></meter>"
        "<meter id='mCrit' value='0.15' min='0' max='1' low='0.3' high='0.7' optimum='0.9'></meter>"
        "<progress id='pDet' value='60' max='100'></progress>"
        "<progress id='pInd'></progress>"
        "<pre class='t2'>A\tB</pre>"
        "<pre class='t4'>A\tB</pre>"
        "<script>"
        "var m = document.getElementById('mOpt');"
        "var pd = document.getElementById('pDet'), pi = document.getElementById('pInd');"
        "window.dom = [m.min, m.max, m.low, m.high, m.optimum, m.value, m.position, pd.position, pi.position].join('|');"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.dom"), "0|1|0.3|0.7|0.9|0.9|0.9|0.6|-1");
    // Optimal green, suboptimal amber, critical red, progress blue
    EXPECT_TRUE(hasRGBNear(qd, 10, 4, 40, 12, 46, 158, 79, 10));
    EXPECT_TRUE(hasRGBNear(qd, 10, 28, 40, 36, 224, 159, 31, 10));
    EXPECT_TRUE(hasRGBNear(qd, 10, 52, 22, 60, 217, 48, 37, 10));
    EXPECT_TRUE(hasRGBNear(qd, 10, 76, 60, 84, 26, 115, 232, 10));
    // Mutate mCrit.value -> 0.95 via JS and confirm gauge repaints green!
    web.evalConsole("document.getElementById('mCrit').value = 0.95;");
    web.poll();
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 10, 52, 60, 60, 46, 158, 79, 10));
    // Verify tab-size: 4 renders the trailing 'B' further right than tab-size: 2
    auto findRightmostDarkX = [&](int y0, int y1) {
        int maxX = -1;
        for (int y = y0; y <= y1; ++y) {
            for (int x = 0; x < 200; ++x) {
                auto c = readRGB(qd, x, y);
                if (c.r < 100 && c.g < 100 && c.b < 100) maxX = std::max(maxX, x);
            }
        }
        return maxX;
    };
    int rx2 = findRightmostDarkX(124, 140);
    int rx4 = findRightmostDarkX(148, 164);
    EXPECT_GT(rx4, rx2 + 4);
}

TEST_F(BrowserRenderingFixture, CssSupportsAndCssEscapeStandardsCompliance) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s20-css-api",
        "<!DOCTYPE html><html><body><script>"
        "window.res = ["
        "  CSS.supports('display', 'grid'),"
        "  CSS.supports('tab-size', '4'),"
        "  CSS.supports('(display: flex) and (position: sticky)'),"
        "  CSS.supports('not (display: bogus)'),"
        "  CSS.supports('selector(:has(img))'),"
        "  CSS.supports('selector(:nth-child(2n of .x))'),"
        "  CSS.supports('selector(:not-a-real-pseudo)'),"
        "  CSS.supports('fake-prop', '123'),"
        "  CSS.escape('123'),"
        "  CSS.escape('-9x'),"
        "  CSS.escape('-'),"
        "  CSS.escape('a.b:c#d'),"
        "  CSS.escape('plain_ok-1')"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.res"),
              "true|true|true|true|true|true|false|false|\\31 23|-\\39 x|\\-|a\\.b\\:c\\#d|plain_ok-1");
}

TEST_F(BrowserRenderingFixture, DomMatrixDomPointDomRectAndEs2024PromiseGroupBy) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s20-geom-es2024",
        "<!DOCTYPE html><html><body><canvas id='c' width='64' height='64'></canvas><script>"
        "var ctx = document.getElementById('c').getContext('2d');"
        "ctx.translate(12, 34);"
        "var cm = ctx.getTransform();"
        "var m = new DOMMatrix().translate(10, 5).rotate(90).scale(2, 3);"
        "var p = m.transformPoint(new DOMPoint(1, 0));"
        "var inv = m.multiply(m.inverse());"
        "var ms = new DOMMatrix('matrix(1, 0, 0, 1, 7, 9)');"
        "var rc = DOMRect.fromRect({ x: 10, y: 20, width: -30, height: 40 });"
        "var gObj = Object.groupBy([1, 2, 3, 4], function(n) { return n % 2 ? 'odd' : 'even'; });"
        "var kOdd = { k: 1 }, kEven = { k: 2 };"
        "var gMap = Map.groupBy([1, 2, 3, 4], function(n) { return n % 2 ? kOdd : kEven; });"
        "var wr1 = Promise.withResolvers(), wr2 = Promise.withResolvers();"
        "window.pRes = ''; window.pRej = '';"
        "wr1.promise.then(function(v) { window.pRes = v; });"
        "wr2.promise.catch(function(e) { window.pRej = e; });"
        "wr1.resolve('ok'); wr2.reject('boom');"
        "window.out = ["
        "  cm instanceof DOMMatrix, cm.e, cm.f,"
        "  Math.round(p.x), Math.round(p.y),"
        "  Math.abs(inv.a - 1) < 1e-9 && Math.abs(inv.d - 1) < 1e-9 && Math.abs(inv.e) < 1e-9,"
        "  ms.e, ms.f,"
        "  rc.left, rc.right, rc.top, rc.bottom,"
        "  Object.getPrototypeOf(gObj) === null, gObj.odd.join(','), gMap.get(kEven).join(',')"
        "].join('|');"
        "</script></body></html>", true);
    for (int i = 0; i < 4 && web.evalConsole("window.pRes") != "ok"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.out"),
              "true|12|34|10|7|true|7|9|-20|10|20|60|true|1,3|2,4");
    EXPECT_EQ(web.evalConsole("window.pRes"), "ok");
    EXPECT_EQ(web.evalConsole("window.pRej"), "boom");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint20) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke20.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".panel { width:160px; height:32px; background:#e2e8f0; }"
        ".panel:has(.flag) { background:#22c55e; }"
        "pre { margin:0; tab-size:4; font-family:monospace; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='panel'><span class='flag'>OK</span></div>"
        "<pre>1\t2</pre>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div>"
        "<h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 120, 12, 150, 24, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke20.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, RangeSliderDragColorPickerAndOutputElement) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s21-forms",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "input[type=range] { display:block; width:200px; height:20px; margin:4px 0; accent-color:#dc2626; }"
        "input[type=color] { display:block; width:44px; height:24px; margin:4px 0; }"
        "</style></head><body>"
        "<input type='range' id='rng' min='0' max='100' step='10' value='20' oninput=\"window.inLog.push(this.value);document.getElementById('out').value=this.value;\" onchange=\"window.chLog.push(this.value);\">"
        "<input type='color' id='clr' value='#e53935' oninput=\"window.clrLog.push(this.value);\">"
        "<output id='out'>20</output>"
        "<script>"
        "window.inLog = []; window.chLog = []; window.clrLog = [];"
        "var o = document.getElementById('out');"
        "window.outInit = o.defaultValue + '|' + o.value;"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.outInit"), "20|20");
    // Drag slider from ~50% to ~90% (row around y=10..18, width=200)
    bool began = false;
    for (int ry = 6; ry <= 22 && !began; ry += 4) {
        if (web.beginTextSelection(100, ry, vp, true, false)) began = true;
    }
    EXPECT_TRUE(began);
    web.updateTextSelection(180, 14);
    web.endTextSelection();
    web.poll();
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("Number(document.getElementById('out').value) > 50"), "true");
    EXPECT_EQ(web.evalConsole("document.getElementById('out').defaultValue"), "20");
    EXPECT_EQ(web.evalConsole("window.inLog.length >= 2 && window.chLog.length === 1 && window.chLog[0] === document.getElementById('out').value"), "true");
    // Accent-color red fill on range track
    EXPECT_TRUE(hasRGBNear(qd, 20, 4, 100, 24, 0xdc, 0x26, 0x26, 20));
    // Click color swatch picker -> advances #e53935 -> #fb8c00 and fires input/change
    bool clickedClr = false;
    for (int cy = 26; cy <= 50 && !clickedClr; cy += 4) {
        if (web.handleClick(20, cy, vp)) {
            if (web.evalConsole("window.clrLog.length") == "1") clickedClr = true;
        }
    }
    EXPECT_TRUE(clickedClr);
    EXPECT_EQ(web.evalConsole("window.clrLog[0]"), "#fb8c00");
}

TEST_F(BrowserRenderingFixture, CssMarkerStylingScrollSnapAndScrollToBy) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s21-marker-snap",
        "<!DOCTYPE html><html><head><style>"
        "html, body { margin:0; padding:0; background:#ffffff; scroll-snap-type: y mandatory; }"
        "ul { margin:0; padding:0 0 0 24px; }"
        "li::marker { color:#dc2626; font-weight:bold; content:'>> '; }"
        ".sec { height:320px; scroll-snap-align: start; background:#f1f5f9; }"
        "</style></head><body>"
        "<div class='sec'><ul><li>Alpha</li><li>Beta</li></ul></div>"
        "<div class='sec'>Section 2</div>"
        "<div class='sec'>Section 3</div>"
        "</body></html>", true);
    web.render(vp, false);
    // Styled ::marker renders red pixels near the left edge of the list item
    EXPECT_TRUE(hasRGBNear(qd, 16, 0, 56, 24, 0xdc, 0x26, 0x26, 20));
    // scroll-snap-type: y mandatory snaps scrollBy(200) cleanly to section 2 (y=320)
    web.scrollBy(200);
    EXPECT_EQ(web.scrollY(), 320);
    // Small scrollBy(50) snaps back to section 2 (y=320)
    web.scrollBy(50);
    EXPECT_EQ(web.scrollY(), 320);
    // Direct window.scrollTo lands at 100; window.scrollBy(0, 40) hits mandatory snap (140 -> 0), scrollBy(0, 200) -> 320
    web.evalConsole("window.scrollTo({ top: 100 });");
    web.poll();
    EXPECT_EQ(web.scrollY(), 100);
    web.evalConsole("window.scrollBy(0, 40);");
    web.poll();
    EXPECT_EQ(web.scrollY(), 0);
    web.evalConsole("window.scrollBy(0, 200);");
    web.poll();
    EXPECT_EQ(web.scrollY(), 320);
}

TEST_F(BrowserRenderingFixture, IntlCollatorPluralRulesAndSegmenter) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s21-intl",
        "<!DOCTYPE html><html><body><script>"
        "var colNum = new Intl.Collator('en', { numeric: true });"
        "var sorted = ['file10', 'file2', 'file1'].sort(colNum.compare).join(',');"
        "var colBase = new Intl.Collator('en', { sensitivity: 'base' });"
        "var eqBase = colBase.compare('Caf\\u00e9', 'cafe') === 0;"
        "var prC = new Intl.PluralRules('en-US');"
        "var prO = new Intl.PluralRules('en-US', { type: 'ordinal' });"
        "var segW = new Intl.Segmenter('en', { granularity: 'word' });"
        "var words = Array.from(segW.segment('Hi, Mac!')).filter(function(s){ return s.isWordLike; }).map(function(s){ return s.segment; }).join(',');"
        "var segG = new Intl.Segmenter('en', { granularity: 'grapheme' });"
        "var gCount = Array.from(segG.segment('A\\uD83D\\uDE00B')).length;"
        "window.res = ["
        "  sorted, eqBase,"
        "  prC.select(0), prC.select(1), prC.select(5),"
        "  prO.select(1), prO.select(2), prO.select(3), prO.select(11), prO.select(22),"
        "  words, gCount, segW.segment('Hi, Mac!').containing(4).segment"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.res"),
              "file1,file2,file10|true|other|one|other|one|two|few|other|two|Hi,Mac|3|Mac");
}

TEST_F(BrowserRenderingFixture, TextEncoderEncodeIntoUint8Base64HexAndEs2025Set) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s21-es2025",
        "<!DOCTYPE html><html><body><script>"
        "var te = new TextEncoder();"
        "var buf = new Uint8Array(5);"
        "var r1 = te.encodeInto('A\\uD83D\\uDE00B', buf);"
        "var raw = new Uint8Array([0, 255, 16, 171]);"
        "var b64 = raw.toBase64();"
        "var b64u = raw.toBase64({ alphabet: 'base64url', omitPadding: true });"
        "var rtB64 = Array.from(Uint8Array.fromBase64(b64)).join(',');"
        "var hx = raw.toHex();"
        "var rtHx = Array.from(Uint8Array.fromHex(hx)).join(',');"
        "var a = new Set([1, 2, 3]), b = new Set([2, 3, 4]);"
        "var c = new Set([1, 2]), d = new Set([9]);"
        "window.out = ["
        "  r1.read, r1.written, buf[0],"
        "  b64, b64u, rtB64, hx, rtHx,"
        "  Array.from(a.union(b)).join(','),"
        "  Array.from(a.intersection(b)).join(','),"
        "  Array.from(a.difference(b)).join(','),"
        "  Array.from(a.symmetricDifference(b)).join(','),"
        "  c.isSubsetOf(a), a.isSupersetOf(c), a.isDisjointFrom(d), a.isDisjointFrom(b)"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"),
              "3|5|65|AP8Qqw==|AP8Qqw|0,255,16,171|00ff10ab|0,255,16,171|1,2,3,4|2,3|1|1,4|true|true|true|false");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint21) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke21.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".box { width:120px; height:24px; background:#e2e8f0; }"
        ".box:has(.ok) { background:#22c55e; }"
        "li::marker { color:#2563eb; content:'* '; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='box'><span class='ok'>OK</span></div>"
        "<ul><li>Item</li></ul>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 80, 8, 115, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke21.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, CssCounterStyleAllSixSystemsAndPrefixSuffix) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s22-cs",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; font-family:monospace; font-size:12px; }"
        "@counter-style cyc { system: cyclic; symbols: '*' '#' '+'; suffix: ' '; }"
        "@counter-style fxd { system: fixed 2; symbols: 'II' 'III'; suffix: ': '; fallback: decimal; }"
        "@counter-style sym { system: symbolic; symbols: 'A' 'B'; prefix: '['; suffix: '] '; }"
        "@counter-style alp { system: alphabetic; symbols: 'x' 'y'; suffix: ') '; }"
        "@counter-style num { system: numeric; symbols: '0' '1'; pad: 3 '0'; suffix: ' '; }"
        "@counter-style add { system: additive; additive-symbols: 10 'X', 5 'V', 1 'I'; suffix: '. '; }"
        ".cyc { list-style-type: cyc; } .fxd { list-style-type: fxd; }"
        ".sym { list-style-type: sym; } .alp { list-style-type: alp; }"
        ".num { list-style-type: num; } .add { list-style-type: add; }"
        "</style></head><body>"
        "<ol class='cyc'><li>1</li><li>2</li><li>3</li><li>4</li></ol>"
        "<ol class='fxd'><li>a</li><li>b</li><li>c</li></ol>"
        "<ol class='sym'><li>a</li><li>b</li><li>c</li></ol>"
        "<ol class='alp'><li>a</li><li>b</li><li>c</li></ol>"
        "<ol class='num'><li>a</li><li>b</li><li>c</li></ol>"
        "<ol class='add' start='16'><li>a</li></ol>"
        "</body></html>", true);
    web.render(vp, false);
    // Select all rendered text and verify all 6 @counter-style outputs!
    web.selectAllText();
    std::string txt = web.selectedText();
    EXPECT_NE(txt.find("* 1"), std::string::npos);
    EXPECT_NE(txt.find("* 4"), std::string::npos);
    EXPECT_NE(txt.find("[A] a"), std::string::npos);
    EXPECT_NE(txt.find("[AA]"), std::string::npos);
    EXPECT_NE(txt.find("xx)"), std::string::npos);
    EXPECT_NE(txt.find("001"), std::string::npos);
    EXPECT_NE(txt.find("011"), std::string::npos);
    EXPECT_NE(txt.find("XVI."), std::string::npos);
}

TEST_F(BrowserRenderingFixture, HoverTooltipCaretColorAndTextEmphasis) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s22-tip",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; }"
        ".tipbox { display:block; width:140px; height:32px; background:#e2e8f0; }"
        "input.cc { display:block; width:140px; height:24px; caret-color:#dc2626; }"
        ".emph { font-size:18px; text-emphasis: filled dot #dc2626; padding-top:8px; display:inline-block; }"
        "</style></head><body>"
        "<abbr class='tipbox' title='Classic Mac OS Tooltip'>CMO</abbr>"
        "<input class='cc' id='inp' type='text' value=''>"
        "<div style='margin-top:8px;'><span class='emph'>ABCD</span></div>"
        "</body></html>", true);
    web.render(vp, false);
    // text-emphasis: filled dot #dc2626 paints red dots above ABCD
    EXPECT_TRUE(hasRGBNear(qd, 0, 56, 100, 82, 0xdc, 0x26, 0x26, 20));
    // Hover over <abbr title="..."> updates tooltipAt() and renders cream-yellow pill (255,250,205)
    EXPECT_EQ(web.tooltipAt(20, 12), "Classic Mac OS Tooltip");
    EXPECT_TRUE(web.handleMouseMove(20, 12, vp, false));
    EXPECT_EQ(web.hoveredTitle(), "Classic Mac OS Tooltip");
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 34, 32, 120, 48, 255, 250, 205, 8));
    // Focus input with caret-color:#dc2626 and verify red caret stroke
    EXPECT_TRUE(web.handleMouseMove(300, 300, vp, false));
    EXPECT_TRUE(web.handleClick(20, 44, vp, false));
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 2, 34, 24, 56, 0xdc, 0x26, 0x26, 20));
}

TEST_F(BrowserRenderingFixture, WebAudioOscillatorGainAnalyserFftAndBuffer) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s22-audio",
        "<!DOCTYPE html><html><body><script>"
        "var ctx = new AudioContext();"
        "var osc = ctx.createOscillator();"
        "var gain = ctx.createGain();"
        "var ana = ctx.createAnalyser();"
        "osc.type = 'sine'; osc.frequency.setValueAtTime(1000, 0);"
        "gain.gain.value = 0.5;"
        "ana.fftSize = 256;"
        "osc.connect(gain); gain.connect(ana); ana.connect(ctx.destination);"
        "osc.start(0);"
        "var td = new Float32Array(128);"
        "var btd = new Uint8Array(128);"
        "var fd = new Uint8Array(ana.frequencyBinCount);"
        "ana.getFloatTimeDomainData(td);"
        "ana.getByteTimeDomainData(btd);"
        "ana.getByteFrequencyData(fd);"
        "var maxAmp = 0, maxBin = 0, maxF = 0;"
        "for (var i = 0; i < td.length; i++) maxAmp = Math.max(maxAmp, Math.abs(td[i]));"
        "for (var k = 1; k < fd.length; k++) { if (fd[k] > maxF) { maxF = fd[k]; maxBin = k; } }"
        "var buf = ctx.createBuffer(1, 64, 44100);"
        "buf.getChannelData(0)[5] = 0.75;"
        "window.out = ["
        "  ctx.state, ana.frequencyBinCount,"
        "  maxAmp > 0.4 && maxAmp < 0.55,"
        "  maxF > 180, maxBin >= 3 && maxBin <= 9,"
        "  btd.some(function(v){ return v !== 128; }),"
        "  Math.abs(buf.getChannelData(0)[5] - 0.75) < 1e-6"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "running|128|true|true|true|true|true");
}

TEST_F(BrowserRenderingFixture, PerformanceObserverRegExpEscapeAndErrorIsError) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s22-perf-es2025",
        "<!DOCTYPE html><html><body><script>"
        "window.obsSeen = [];"
        "var po = new PerformanceObserver(function(list) {"
        "  list.getEntries().forEach(function(e) { window.obsSeen.push(e.entryType + ':' + e.name); });"
        "});"
        "po.observe({ entryTypes: ['mark', 'measure'] });"
        "performance.mark('start', { startTime: 10 });"
        "performance.mark('end', { startTime: 35 });"
        "var m = performance.measure('work', 'start', 'end');"
        "var re = new RegExp(RegExp.escape('a.b+c(1)?'));"
        "window.out = ["
        "  m.duration,"
        "  re.test('a.b+c(1)?'), re.test('axbxc1'),"
        "  Error.isError(new Error('x')),"
        "  Error.isError(new TypeError('y')),"
        "  Error.isError({ name: 'Error', message: 'fake' })"
        "].join('|');"
        "</script></body></html>", true);
    for (int i = 0; i < 4 && web.evalConsole("window.obsSeen.length") != "3"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.out"), "25|true|false|true|true|false");
    EXPECT_EQ(web.evalConsole("window.obsSeen.join(',')"), "mark:start,mark:end,measure:work");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint22) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke22.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "@counter-style star { system: cyclic; symbols: '*'; suffix: ' '; }"
        "ul.s { list-style-type: star; margin:0; padding-left:12px; }"
        ".panel { width:120px; height:24px; background:#e2e8f0; }"
        ".panel:has(.flag) { background:#22c55e; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='panel' title='Tip OK'><span class='flag'>OK</span></div>"
        "<ul class='s'><li>One</li></ul>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 80, 8, 115, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_EQ(web.tooltipAt(20, 10), "Tip OK");
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke22.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, CssLineClampPixelatedImageSoftHyphenAndTextAlignLast) {
    mac::WebEngine web(qd);
    // 2x2 pixel-art sprite: TL=red, TR=green, BL=blue, BR=white (rendered 40x40 pixelated vs smooth)
    const std::string spritePng =
        "data:image/png;base64,"
        "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAFklEQVR4nGP8z8DAwMDAwMD4////fwAJAQM/x0xM6AAAAABJRU5ErkJggg==";
    web.loadHtml("https://classic.example/s23-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; font-family:monospace; font-size:12px; }"
        ".clamp { width:120px; -webkit-line-clamp:2; line-clamp:2; overflow:hidden; }"
        ".px { image-rendering: pixelated; width:40px; height:40px; display:inline-block; }"
        ".al { width:200px; text-align-last: right; }"
        "</style></head><body>"
        "<div class='clamp'>This is a very long multi-line paragraph that must be truncated cleanly with an ellipsis marker after roughly two lines.</div>"
        "<img class='px' src='" + spritePng + "' width='40' height='40'>"
        "<div class='al'>RightLast</div>"
        "<div id='shy'>Super\xC2\xAD""cali</div>"
        "</body></html>", true);
    web.render(vp, false);
    web.selectAllText();
    std::string txt = web.selectedText();
    EXPECT_NE(txt.find("\xE2\x80\xA6"), std::string::npos);
    // Verify nearest-neighbor pixelated scaling keeps sharp edge (no blurry blend right at x=18 vs x=22)
    auto leftPx = readRGB(qd, 18, 42);
    auto rightPx = readRGB(qd, 22, 42);
    // Both must be crisp (either saturated red or bright cyan/green/white, NOT mid-blended gray)
    EXPECT_TRUE(leftPx.r > 200 || leftPx.g > 200 || leftPx.b > 200);
    EXPECT_TRUE(rightPx.r > 200 || rightPx.g > 200 || rightPx.b > 200);
    // Verify soft hyphen stripped cleanly in rendered text runs (no \xC2\xAD box)
    EXPECT_EQ(txt.find("\xC2\xAD"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, DateTimeInputsDatalistAndFormResetRequestSubmit) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s23-forms",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "input { display:block; margin:4px 0; }"
        "</style></head><body>"
        "<form id='f'>"
        "<input id='d' type='date' value='2026-12-28'>"
        "<input id='t' type='time' value='14:30'>"
        "<input id='dl' list='browsers' value='Mac'>"
        "<datalist id='browsers'><option value='MacWeb'><option value='Mosaic'><option value='Netscape'></datalist>"
        "</form>"
        "<script>"
        "var d = document.getElementById('d'), t = document.getElementById('t'), f = document.getElementById('f');"
        "var dMs = d.valueAsNumber, tMs = t.valueAsNumber;"
        "var dYear = d.valueAsDate.getUTCFullYear();"
        "d.valueAsNumber = Date.UTC(2027, 0, 15);"
        "t.valueAsNumber = (9 * 3600 + 5 * 60) * 1000;"
        "var evLog = [];"
        "f.addEventListener('reset', function() { evLog.push('reset'); });"
        "f.addEventListener('submit', function(e) { e.preventDefault(); evLog.push('submit'); });"
        "f.requestSubmit();"
        "f.reset();"
        "window.out = [dMs === Date.UTC(2026, 11, 28), dYear, tMs === (14 * 3600 + 30 * 60) * 1000, d.value, t.value, evLog.join(',')].join('|');"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.out"), "true|2026|true|2026-12-28|14:30|submit,reset");
}

TEST_F(BrowserRenderingFixture, Es2025IteratorHelpersChainAndLazyEvaluation) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s23-iter",
        "<!DOCTYPE html><html><body><script>"
        "var steps = 0;"
        "function* nats() { var i = 1; while (true) { steps++; yield i++; } }"
        "var first3EvenSq = nats()"
        "  .filter(function(n) { return n % 2 === 0; })"
        "  .map(function(n) { return n * n; })"
        "  .take(3)"
        "  .toArray();"
        "var fromSet = Iterator.from(new Set([1, 2, 3, 4])).drop(1).take(2).toArray();"
        "var flat = Iterator.from([1, 2, 3]).flatMap(function(x) { return [x, x * 10]; }).toArray();"
        "var sum = [1, 2, 3, 4].values().reduce(function(a, b) { return a + b; }, 0);"
        "window.out = ["
        "  first3EvenSq.join(','), steps,"
        "  fromSet.join(','), flat.join(','), sum,"
        "  [2, 4, 6].values().every(function(x){ return x % 2 === 0; }),"
        "  [1, 3, 5].values().some(function(x){ return x === 3; }),"
        "  [1, 4, 9].values().find(function(x){ return x > 3; })"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "4,16,36|6|2,3|1,10,2,20,3,30|10|true|true|4");
}

TEST_F(BrowserRenderingFixture, CryptoRandomUuidSchedulerYieldAndReportError) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s23-platform",
        "<!DOCTYPE html><html><body><script>"
        "var u1 = crypto.randomUUID(), u2 = crypto.randomUUID();"
        "var re = /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;"
        "window.errMsg = ''; window.yieldOk = false;"
        "window.addEventListener('error', function(e) { window.errMsg = e.message; });"
        "reportError(new Error('boom23'));"
        "scheduler.yield().then(function() { window.yieldOk = true; });"
        "window.uuidOk = re.test(u1) && re.test(u2) && u1 !== u2;"
        "</script></body></html>", true);
    for (int i = 0; i < 4 && web.evalConsole("window.yieldOk") != "true"; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.uuidOk"), "true");
    EXPECT_EQ(web.evalConsole("window.yieldOk"), "true");
    EXPECT_EQ(web.evalConsole("window.errMsg"), "boom23");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint23) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke23.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".panel { width:120px; height:24px; background:#e2e8f0; }"
        ".panel:has(.flag) { background:#22c55e; }"
        ".clamp { width:120px; line-clamp:2; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='panel'><span class='flag'>OK</span></div>"
        "<div class='clamp'>One two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen.</div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 80, 8, 115, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke23.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, ContainerStyleQueriesTextDecorationsInitialLetterAndContentVis) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s24-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; }"
        ".card { --theme: dark; width:160px; height:28px; background:#e2e8f0; }"
        "@container style(--theme: dark) { .inner { background:#1e293b; color:#f8fafc; height:28px; } }"
        ".hid { content-visibility: hidden; width:120px; height:32px; background:#06b6d4; }"
        ".drop::first-letter { initial-letter: 2; color:#dc2626; }"
        ".dec-d { text-decoration: underline double #2563eb; }"
        ".dec-dot { text-decoration: underline dotted #16a34a; }"
        ".dec-dash { text-decoration: underline dashed #d97706; }"
        "</style></head><body>"
        "<div class='card'><div class='inner'>DarkStyled</div></div>"
        "<div class='hid'>ShouldHide</div>"
        "<p class='drop' style='margin:4px 0;'>Classic Mac</p>"
        "<div class='dec-d'>Double</div><div class='dec-dot'>Dotted</div><div class='dec-dash'>Dashed</div>"
        "</body></html>", true);
    web.render(vp, false);
    // @container style(--theme: dark) turned .inner slate-dark (#1e293b)
    EXPECT_TRUE(hasRGBNear(qd, 110, 8, 150, 22, 0x1e, 0x29, 0x3b, 14));
    // content-visibility: hidden hid cyan box completely
    EXPECT_FALSE(hasRGBNear(qd, 4, 28, 110, 62, 0x06, 0xb6, 0xd4, 14));
    // initial-letter: 2 rendered red drop cap 'C'
    EXPECT_TRUE(hasRGBNear(qd, 0, 28, 40, 68, 0xdc, 0x26, 0x26, 20));
    // double blue, dotted green, dashed amber underlines rendered
    EXPECT_TRUE(hasRGBNear(qd, 0, 50, 80, 120, 0x25, 0x63, 0xeb, 24));
    EXPECT_TRUE(hasRGBNear(qd, 0, 70, 80, 140, 0x16, 0xa3, 0x4a, 24));
    EXPECT_TRUE(hasRGBNear(qd, 0, 90, 80, 160, 0xd9, 0x77, 0x06, 24));
}

TEST_F(BrowserRenderingFixture, CssCustomHighlightApiLiveRangeOverlay) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s24-hl",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; font-size:16px; }"
        "::highlight(hit) { background-color:#fde047; color:#991b1b; }"
        "</style></head><body>"
        "<p id='p' style='margin:8px;'>Hello MacWeb World</p>"
        "<script>"
        "var r = document.createRange();"
        "var el = document.getElementById('p');"
        "var tn = el.firstChild || document.createTextNode(el.textContent);"
        "r.setStart(tn, 6); r.setEnd(tn, 12);"
        "var hl = new Highlight(r);"
        "CSS.highlights.set('hit', hl);"
        "window.hlInfo = hl.size + '|' + CSS.highlights.has('hit') + '|' + r.toString();"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.hlInfo"), "1|true|MacWeb");
    // Highlighted yellow ribbon (#fde047) and crimson text (#991b1b) painted over "MacWeb" without mutating DOM
    EXPECT_TRUE(hasRGBNear(qd, 35, 8, 140, 30, 0xfd, 0xe0, 0x47, 14));
}

TEST_F(BrowserRenderingFixture, HistoryPushReplacePopstateAndCreateElementNsSvgGetBBox) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s24-hist",
        "<!DOCTYPE html><html><body><script>"
        "window.pops = [];"
        "window.addEventListener('popstate', function(e) { window.pops.push((e.state && e.state.page) + ':' + location.pathname); });"
        "history.pushState({ page: 1 }, 'P1', '/step1');"
        "history.pushState({ page: 2 }, 'P2', '/step2');"
        "history.replaceState({ page: 22 }, 'P2b', '/step2b');"
        "var curState = history.state.page;"
        "history.back();"
        "history.forward();"
        "var r = document.createElementNS('http://www.w3.org/2000/svg', 'rect');"
        "r.setAttribute('x', '10'); r.setAttribute('y', '20'); r.setAttribute('width', '50'); r.setAttribute('height', '30');"
        "var bb = r.getBBox();"
        "var c = document.createElementNS('http://www.w3.org/2000/svg', 'circle');"
        "c.setAttribute('cx', '10'); c.setAttribute('cy', '10'); c.setAttribute('r', '5');"
        "var cb = c.getBBox();"
        "window.out = [curState, history.length, window.pops.join(','), r.namespaceURI.indexOf('svg')>=0, bb.x, bb.y, bb.width, bb.height, cb.x, cb.width].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "22|3|1:/step1,22:/step2b|true|10|20|50|30|5|10");
}

TEST_F(BrowserRenderingFixture, Es2025Float16ArrayAndMathF16Round) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s24-f16",
        "<!DOCTYPE html><html><body><script>"
        "var f = new Float16Array([1.0, 1.337, 65504, 70000, -0, 0.000000059604644775390625]);"
        "var sub = f.subarray(0, 2);"
        "window.out = ["
        "  f.length, f.BYTES_PER_ELEMENT, f.byteLength,"
        "  f[0], Math.abs(f[1] - 1.3369140625) < 1e-6,"
        "  f[2], f[3] === Infinity, Object.is(f[4], -0),"
        "  Math.f16round(1.337) === f[1],"
        "  sub.length, f.reduce(function(a, b) { return isFinite(b) ? a + (b > 0 && b < 2 ? 1 : 0) : a; }, 0)"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "6|2|12|1|true|65504|true|true|true|2|3");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint24) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke24.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".panel { --mode: ok; width:120px; height:24px; background:#e2e8f0; }"
        "@container style(--mode: ok) { .flag { background:#22c55e; height:24px; } }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='panel'><div class='flag'>OK</div></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 80, 8, 115, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke24.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, StartingStyleFieldSizingContentAndAccentColorCheckRadio) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s25-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; }"
        ".card { width:120px; height:24px; background:#2563eb; }"
        "@starting-style { .card { background:#93c5fd; opacity:0.2; } }"
        "input[type=text] { field-sizing: content; display:block; margin:4px 0; }"
        ".cb { accent-color:#10b981; }"
        ".rd { accent-color:#dc2626; }"
        "</style></head><body>"
        "<div class='card'>Ready</div>"
        "<input id='short' type='text' value='Hi'>"
        "<input id='long' type='text' value='Auto-sized wide text content here!'>"
        "<input class='cb' type='checkbox' checked>"
        "<input class='rd' type='radio' checked>"
        "<script>window.fsSup = CSS.supports('field-sizing', 'content');</script>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.fsSup"), "true");
    // @starting-style stripped cleanly so final #2563eb renders
    EXPECT_TRUE(hasRGBNear(qd, 60, 4, 110, 20, 0x25, 0x63, 0xeb, 14));
    // Emerald checkbox & crimson radio accents rendered
    EXPECT_TRUE(hasRGBNear(qd, 0, 68, 60, 108, 0x10, 0xb9, 0x81, 20));
    EXPECT_TRUE(hasRGBNear(qd, 12, 68, 80, 108, 0xdc, 0x26, 0x26, 20));
    // Verify long field-sizing:content input draws border well to the right of short input
    auto rightmostBorderX = [&](int y0, int y1) {
        int mx = -1;
        for (int y = y0; y <= y1; ++y)
            for (int x = 0; x < 380; ++x) {
                auto c = readRGB(qd, x, y);
                if (c.r < 200 || c.g < 200 || c.b < 200) mx = std::max(mx, x);
            }
        return mx;
    };
    EXPECT_GT(rightmostBorderX(52, 74), rightmostBorderX(28, 48) + 80);
}

TEST_F(BrowserRenderingFixture, Tc39TemporalCoreDateArithmeticTimeDateTimeDurationInstant) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s25-temporal",
        "<!DOCTYPE html><html><body><script>"
        "var d = Temporal.PlainDate.from('2024-02-28');"
        "var d2 = d.add({ days: 2 });"
        "var diff = d.until(d2);"
        "var since = d2.since(d);"
        "var t = Temporal.PlainTime.from('23:30:00').add({ minutes: 45 });"
        "var dt = Temporal.PlainDateTime.from('2026-12-28T23:00:00').add({ hours: 3 });"
        "var inst = Temporal.Instant.from('2026-01-01T00:00:00Z').add({ seconds: 90 });"
        "var nowPd = Temporal.Now.plainDateISO();"
        "window.out = ["
        "  d.inLeapYear, d.daysInMonth, d.dayOfYear, d.dayOfWeek,"
        "  d2.toString(), diff.days, since.days,"
        "  Temporal.PlainDate.from('2025-02-01').inLeapYear,"
        "  t.toString(), dt.toString(), inst.toString(),"
        "  nowPd.year >= 2024"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"),
              "true|29|59|3|2024-03-01|2|2|false|00:15:00|2026-12-29T02:00:00|2026-01-01T00:01:30.000Z|true");
}

TEST_F(BrowserRenderingFixture, AsyncCookieStoreSyncedWithDocumentCookie) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s25-cookie",
        "<!DOCTYPE html><html><body><script>"
        "window.res = '';"
        "cookieStore.set('theme', 'platinum').then(function() {"
        "  return cookieStore.set({ name: 'lang', value: 'en' });"
        "}).then(function() {"
        "  return cookieStore.get('theme');"
        "}).then(function(c) {"
        "  window.gotTheme = c ? c.value : '';"
        "  window.docHas = document.cookie.indexOf('theme=platinum') >= 0;"
        "  return cookieStore.getAll();"
        "}).then(function(all) {"
        "  window.cnt1 = all.length;"
        "  return cookieStore.delete('lang');"
        "}).then(function() {"
        "  return cookieStore.get('lang');"
        "}).then(function(gone) {"
        "  window.res = [window.gotTheme, window.docHas, window.cnt1, gone === null].join('|');"
        "});"
        "</script></body></html>", true);
    for (int i = 0; i < 8 && web.evalConsole("window.res") == ""; ++i) web.poll();
    EXPECT_EQ(web.evalConsole("window.res"), "platinum|true|2|true");
}

TEST_F(BrowserRenderingFixture, HtmlDialogNonModalShowModalAndReturnValue) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s25-dialog",
        "<!DOCTYPE html><html><body>"
        "<dialog id='d1'>NonModal</dialog>"
        "<dialog id='d2'>Modal</dialog>"
        "<script>"
        "var d1 = document.getElementById('d1'), d2 = document.getElementById('d2');"
        "var closed = [];"
        "d1.addEventListener('close', function() { closed.push('d1:' + d1.returnValue); });"
        "d2.addEventListener('close', function() { closed.push('d2:' + d2.returnValue); });"
        "d1.show();"
        "var s1 = d1.open + ':' + !!d1.__isModal;"
        "d1.close('ok');"
        "d2.showModal();"
        "var s2 = d2.open + ':' + !!d2.__isModal;"
        "d2.close('saved');"
        "window.out = [s1, d1.open, s2, d2.open, closed.join(',')].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "true:false|false|true:true|false|d1:ok,d2:saved");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint25) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke25.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".panel { width:120px; height:24px; background:#22c55e; }"
        "@starting-style { .panel { opacity:0.3; } }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='panel'>OK</div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 80, 8, 115, 20, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke25.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, CssScopeDonutScopingAndNestedLimits) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s26-scope",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "div { margin:0; padding:0; }"
        ".slot { width:160px; height:22px; background:#e2e8f0; }"
        "@scope (.card) to (.nested) {"
        "  .slot { background:#10b981; }"
        "  :scope > .hdr { background:#2563eb; height:16px; width:160px; }"
        "}"
        "</style></head><body>"
        "<div class='card'>"
        "  <div class='hdr'></div>"               // y 0..16  -> #2563eb (:scope > .hdr)
        "  <div class='slot'></div>"              // y 16..38 -> #10b981 (in outer donut)
        "  <div class='nested'>"
        "    <div class='slot'></div>"            // y 38..60 -> #e2e8f0 (EXCLUDED by to (.nested)!)
        "    <div class='card'>"
        "      <div class='slot'></div>"          // y 60..82 -> #10b981 (inner donut re-enters scope!)
        "    </div>"
        "  </div>"
        "</div>"
        "<div class='slot'></div>"                // y 82..104 -> #e2e8f0 (outside scope)
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 40, 4, 120, 12, 0x25, 0x63, 0xeb, 14));
    EXPECT_TRUE(hasRGBNear(qd, 40, 22, 120, 32, 0x10, 0xb9, 0x81, 14));
    EXPECT_TRUE(hasRGBNear(qd, 40, 44, 120, 54, 0xe2, 0xe8, 0xf0, 14));
    EXPECT_TRUE(hasRGBNear(qd, 40, 66, 120, 76, 0x10, 0xb9, 0x81, 14));
    EXPECT_TRUE(hasRGBNear(qd, 40, 88, 120, 98, 0xe2, 0xe8, 0xf0, 14));
}

TEST_F(BrowserRenderingFixture, Html5MathMlCoreFractionRadicalScriptsAndSemantics) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s26-mathml",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:8px; background:#ffffff; color:#0f172a; }"
        "</style></head><body>"
        "<math display='block' mathcolor='#1e3a8a'>"
        "  <semantics>"
        "    <mrow>"
        "      <mi>x</mi><mo>=</mo>"
        "      <mfrac>"
        "        <mrow><mo>&minus;</mo><mi>b</mi><mo>&plusmn;</mo>"
        "          <msqrt><msup><mi>b</mi><mn>2</mn></msup><mo>&minus;</mo><mn>4</mn><mi>a</mi><mi>c</mi></msqrt>"
        "        </mrow>"
        "        <mrow><mn>2</mn><mi>a</mi></mrow>"
        "      </mfrac>"
        "    </mrow>"
        "    <annotation encoding='application/x-tex'>IGNORED_TEX</annotation>"
        "  </semantics>"
        "</math>"
        "<p>Inline: <math mathcolor='#dc2626'><msubsup><mi>x</mi><mn>0</mn><mn>2</mn></msubsup><mo>+</mo><msub><mi>y</mi><mn>1</mn></msub></math></p>"
        "</body></html>", true);
    web.render(vp, false);
    // Block quadratic formula renders dark blue SVG strokes/glyphs across top band
    EXPECT_TRUE(hasRGBNear(qd, 120, 10, 520, 80, 0x1e, 0x3a, 0x8a, 45));
    // Inline subscript/superscript formula renders crimson ink below block formula
    EXPECT_TRUE(hasRGBNear(qd, 40, 50, 220, 150, 0xdc, 0x26, 0x26, 45));
    // Raw annotation LaTeX must NOT appear in visible document text
    EXPECT_EQ(web.contentHeight() > 60, true);
    EXPECT_EQ(web.selectedText().find("IGNORED_TEX"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, IntlDurationFormatAllStylesAndNegativeZero) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s26-duration",
        "<!DOCTYPE html><html><body><script>"
        "var d = { hours: 1, minutes: 25, seconds: 30 };"
        "var dfLong = new Intl.DurationFormat('en', { style: 'long' });"
        "var dfShort = new Intl.DurationFormat('en', { style: 'short' });"
        "var dfNarrow = new Intl.DurationFormat('en', { style: 'narrow' });"
        "var dfDig = new Intl.DurationFormat('en', { style: 'digital' });"
        "var parts = dfShort.formatToParts({ minutes: 5, seconds: 2 });"
        "window.out = ["
        "  dfLong.format(d),"
        "  dfShort.format(d),"
        "  dfNarrow.format(d),"
        "  dfDig.format(d),"
        "  dfDig.format({ minutes: 4, seconds: 7, milliseconds: 50 }),"
        "  dfLong.format({ hours: -2, seconds: -1 }),"
        "  dfShort.format({}),"
        "  parts.length,"
        "  dfLong.resolvedOptions().style"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"),
              "1 hour, 25 minutes, 30 seconds|1 hr, 25 min, 30 sec|1h 25m 30s|1:25:30|4:07.050|-2 hours, 1 second|0 sec|7|long");
}

TEST_F(BrowserRenderingFixture, WebLocksArrayBufferTransferDataViewFloat16AndUrlSearchParams) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s26-apis",
        "<!DOCTYPE html><html><body><script>"
        "var log = [];"
        "var rel1;"
        "var p1 = navigator.locks.request('res', { mode: 'shared' }, function(l) {"
        "  log.push('s1:' + l.mode);"
        "  return new Promise(function(r) { rel1 = r; });"
        "});"
        "var p2 = navigator.locks.request('res', { mode: 'shared' }, function(l) {"
        "  log.push('s2:' + l.mode);"
        "  return navigator.locks.query().then(function(q) { log.push('held=' + q.held.length); rel1(); });"
        "});"
        "var p3 = navigator.locks.request('res', { mode: 'exclusive', ifAvailable: true }, function(l) {"
        "  log.push('ifAvail:' + (l === null ? 'null' : l.mode));"
        "});"
        "var p4 = navigator.locks.request('res', function(l) {"
        "  log.push('ex:' + l.mode);"
        "});"
        "var ab = new ArrayBuffer(4);"
        "new Uint8Array(ab).set([10, 20, 30, 40]);"
        "var beforeDet = ab.detached;"
        "var ab2 = ab.transfer(8);"
        "var u2 = new Uint8Array(ab2);"
        "var dblThrew = false;"
        "try { ab.transfer(); } catch (e) { dblThrew = (e instanceof TypeError); }"
        "var dv = new DataView(new ArrayBuffer(8));"
        "dv.setFloat16(0, 1.5, true);"
        "dv.setFloat16(2, -3.25, false);"
        "var f16ok = (dv.getFloat16(0, true) === 1.5 && dv.getFloat16(2, false) === -3.25 && dv.getUint16(0, true) === 0x3E00);"
        "var usp = new URLSearchParams('a=1&a=2&b=3');"
        "var h1 = usp.has('a', '1'), h2 = usp.has('a', '9'), sz0 = usp.size;"
        "usp.delete('a', '1');"
        "window.syncOut = [beforeDet, ab.detached, ab.byteLength, ab2.byteLength, u2[0], u2[3], u2[4], dblThrew, f16ok, h1, h2, sz0, usp.size, usp.toString()].join('|');"
        "Promise.all([p1, p2, p3, p4]).then(function() { window.lockOut = log.join(','); });"
        "</script></body></html>", true);
    web.poll();
    EXPECT_EQ(web.evalConsole("window.syncOut"), "false|true|0|8|10|40|0|true|true|true|false|3|2|a=2&b=3");
    EXPECT_EQ(web.evalConsole("window.lockOut"), "s1:shared,s2:shared,ifAvail:null,held=2,ex:exclusive");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint26) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke26.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "@scope (.box) to (.hole) { .m { background:#22c55e; height:20px; width:120px; } }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='box'><div class='m'></div></div>"
        "<math><mfrac><mi>a</mi><mi>b</mi></mfrac></math>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 10, 110, 22, 0x22, 0xc5, 0x5e, 14));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke26.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
    EXPECT_TRUE(web.canGoBack());
    web.clearHistory();
    EXPECT_FALSE(web.canGoBack());
    EXPECT_FALSE(web.canGoForward());
}

TEST_F(BrowserRenderingFixture, BackgroundClipTextGradientAndCssTrigMathFunctions) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s27-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; }"
        ".grad {"
        "  font-family: sans-serif; font-size: 32px; font-weight: bold;"
        "  background: linear-gradient(90deg, #ef4444, #3b82f6);"
        "  -webkit-background-clip: text; background-clip: text;"
        "  color: transparent; -webkit-text-fill-color: transparent;"
        "  margin: 4px 10px;"
        "}"
        ".trig {"
        "  width: calc(sin(90deg) * 60px + sqrt(16) * 10px + abs(-20px));"
        "  height: calc(pow(2, 3) * 4px);"
        "  background: #10b981; margin: 4px 10px;"
        "}"
        ".rad { width: round(up, 42px, 20px); height: 14px; background: #6366f1; margin: 4px 10px; }"
        "</style></head><body>"
        "<div class='grad'>GRADIENT</div>"
        "<div class='trig'></div>"
        "<div class='rad'></div>"
        "</body></html>", true);
    web.render(vp, false);
    // Gradient text: red-ish pixels on the left side, blue-ish pixels on the right side, white background between glyphs!
    EXPECT_TRUE(hasRGBNear(qd, 10, 6, 75, 42, 0xef, 0x44, 0x44, 65));
    EXPECT_TRUE(hasRGBNear(qd, 110, 6, 190, 42, 0x3b, 0x82, 0xf6, 65));
    // Trig bar width = 60 + 40 + 20 = 120px, height = 32px (#10b981)
    EXPECT_TRUE(hasRGBNear(qd, 115, 50, 128, 76, 0x10, 0xb9, 0x81, 16));
    EXPECT_FALSE(hasRGBNear(qd, 134, 50, 160, 76, 0x10, 0xb9, 0x81, 16));
    // round(up, 42px, 20px) = 60px (#6366f1)
    EXPECT_TRUE(hasRGBNear(qd, 60, 82, 68, 96, 0x63, 0x66, 0xf1, 16));
    EXPECT_FALSE(hasRGBNear(qd, 74, 82, 100, 96, 0x63, 0x66, 0xf1, 16));
}

TEST_F(BrowserRenderingFixture, ReadableStreamFromAsyncIterAndResponseRequestBlobBytes) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s27-streams",
        "<!DOCTYPE html><html><body><script>"
        "var rs = ReadableStream.from([1, 2, 3]);"
        "var chunks = [];"
        "var it = rs[Symbol.asyncIterator]();"
        "function drain() {"
        "  return it.next().then(function(r) {"
        "    if (r.done) return chunks.join(',');"
        "    chunks.push(r.value);"
        "    return drain();"
        "  });"
        "}"
        "var rj = Response.json({ ok: true, n: 7 });"
        "var rr = Response.redirect('https://classic.example/next', 302);"
        "var re = Response.error();"
        "var b = new Blob(['Mac']);"
        "var req = new Request('https://classic.example/p', { method: 'POST', body: 'Hi' });"
        "Promise.all([drain(), rj.bytes(), b.bytes(), req.bytes()]).then(function(vals) {"
        "  var rjTxt = new TextDecoder().decode(vals[1]);"
        "  var bArr = Array.from(vals[2]).join(',');"
        "  var qArr = Array.from(vals[3]).join(',');"
        "  window.out = [vals[0], rjTxt, rr.status, re.type, bArr, qArr].join('|');"
        "});"
        "</script></body></html>", true);
    web.poll();
    EXPECT_EQ(web.evalConsole("window.out"),
              "1,2,3|{\"ok\":true,\"n\":7}|302|error|77,97,99|72,105");
}

TEST_F(BrowserRenderingFixture, ElementSetHtmlAndDocumentParseHtmlXssSanitizer) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s27-sanitizer",
        "<!DOCTYPE html><html><body><div id='box'></div><script>"
        "var dirty = '<b onclick=\"alert(1)\" onmouseover=evil()>Safe</b>' +"
        "  '<script>window.pwned=1;</' + 'script>' +"
        "  '<iframe src=\"https://bad.example\"></iframe>' +"
        "  '<a href=\"javascript:alert(2)\" id=\"lnk\">Link</a>' +"
        "  '<img src=\"ok.png\" onerror=\"x()\">';"
        "var box = document.getElementById('box');"
        "box.setHTML(dirty);"
        "var pdoc = Document.parseHTML(dirty);"
        "window.out = ["
        "  !window.pwned,"
        "  box.innerHTML.toLowerCase().indexOf('script') < 0,"
        "  box.innerHTML.toLowerCase().indexOf('iframe') < 0,"
        "  box.innerHTML.toLowerCase().indexOf('onclick') < 0,"
        "  box.innerHTML.toLowerCase().indexOf('onerror') < 0,"
        "  box.innerHTML.toLowerCase().indexOf('javascript:') < 0,"
        "  box.innerHTML.indexOf('<b>Safe</b>') >= 0,"
        "  pdoc.body.innerHTML.toLowerCase().indexOf('onclick') < 0"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"), "true|true|true|true|true|true|true|true");
}

TEST_F(BrowserRenderingFixture, ButtonHorizontalWidthZeroClippingForLongLabels) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s27-btn",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:12px; background:#ffffff; font-family:sans-serif; }"
        "input[type=submit] { font-size:14px; }"
        "</style></head><body>"
        "<input type='submit' value=\"I'm Feeling Lucky\">"
        "</body></html>", true);
    web.render(vp, false);
    // Find button border horizontal span; must be wide enough for "I'm Feeling Lucky" + comfortable padding (> 128px)
    int minX = 999, maxX = -1;
    for (int y = 10; y <= 44; ++y) {
        for (int x = 0; x < 300; ++x) {
            auto c = readRGB(qd, x, y);
            if (c.r < 240 || c.g < 240 || c.b < 240) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
            }
        }
    }
    EXPECT_GT(maxX - minX, 128);
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint27) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke27.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".t { font-size:20px; font-weight:bold; background:linear-gradient(90deg,#ef4444,#2563eb); -webkit-background-clip:text; color:transparent; }"
        ".b { width:calc(cos(0deg)*120px); height:18px; background:#22c55e; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='t'>Hello</div><div class='b'></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 40, 26, 115, 42, 0x22, 0xc5, 0x5e, 16));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke27.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, ContinuousGradientTextTextStrokeAndRoundedOutline) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s28-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; color:#0f172a; }"
        ".hero {"
        "  font-family: sans-serif; font-size: 32px; font-weight: bold;"
        "  background: linear-gradient(90deg, #ef4444, #3b82f6);"
        "  -webkit-background-clip: text; background-clip: text;"
        "  color: transparent; margin: 4px 12px;"
        "}"
        ".stroked {"
        "  font-family: sans-serif; font-size: 28px; font-weight: bold;"
        "  color: #ffffff; -webkit-text-stroke: 2px #1e3a8a;"
        "  margin: 4px 12px;"
        "}"
        ".ring {"
        "  width: 120px; height: 32px; margin: 12px 18px;"
        "  background: #f8fafc; border-radius: 14px;"
        "  outline: 3px solid #f59e0b; outline-offset: 4px;"
        "}"
        "</style></head><body>"
        "<div class='hero'>Hello World</div>"
        "<div class='stroked'>OUTLINE</div>"
        "<div class='ring'></div>"
        "</body></html>", true);
    web.render(vp, false);
    // Continuous gradient sweep: 'Hello' (left word) is red-heavy, 'World' (right word) is blue-heavy — NOT reset back to red at 'W'!
    EXPECT_TRUE(hasRGBNear(qd, 12, 8, 60, 42, 0xef, 0x44, 0x44, 65));
    EXPECT_TRUE(hasRGBNear(qd, 130, 8, 220, 42, 0x3b, 0x82, 0xf6, 65));
    EXPECT_FALSE(hasRGBNear(qd, 98, 8, 130, 42, 0xef, 0x44, 0x44, 30));
    // -webkit-text-stroke draws navy #1e3a8a outline pixels around white glyph interiors
    EXPECT_TRUE(hasRGBNear(qd, 12, 46, 180, 84, 0x1e, 0x3a, 0x8a, 45));
    // Rounded amber outline around .ring renders outside the box at top/sides
    EXPECT_TRUE(hasRGBNear(qd, 40, 74, 120, 108, 0xf5, 0x9e, 0x0b, 24));
    EXPECT_TRUE(hasRGBNear(qd, 10, 88, 22, 130, 0xf5, 0x9e, 0x0b, 24));
}

TEST_F(BrowserRenderingFixture, ConstructableStyleSheetsAdoptedOnDocumentAndShadowRoot) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s28-adopted",
        "<!DOCTYPE html><html><head><style>body { margin:0; padding:0; background:#ffffff; }</style></head><body>"
        "<div id='target' style='width:120px;height:24px;'></div>"
        "<div id='host'></div>"
        "<script>"
        "var s = new CSSStyleSheet();"
        "s.replaceSync('#target { background: #10b981; }');"
        "s.insertRule('.extra { color: red; }', 1);"
        "var rc1 = s.cssRules.length;"
        "s.deleteRule(1);"
        "var rc2 = s.cssRules.length;"
        "document.adoptedStyleSheets = [s];"
        "var host = document.getElementById('host');"
        "var sr = host.attachShadow({ mode: 'open' });"
        "var ss = new CSSStyleSheet();"
        "ss.replace('.pill { width:100px; height:20px; background:#6366f1; }').then(function() {"
        "  sr.adoptedStyleSheets = [ss];"
        "  var p = document.createElement('div');"
        "  p.className = 'pill';"
        "  sr.appendChild(p);"
        "});"
        "window.out = rc1 + '|' + rc2 + '|' + document.adoptedStyleSheets.length;"
        "</script></body></html>", true);
    web.poll();
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.out"), "2|1|1");
    EXPECT_TRUE(hasRGBNear(qd, 20, 4, 110, 20, 0x10, 0xb9, 0x81, 16));
    EXPECT_TRUE(hasRGBNear(qd, 20, 28, 90, 42, 0x63, 0x66, 0xf1, 16));
}

TEST_F(BrowserRenderingFixture, TextStreamsComposedPathDetailsPopoverToggleAndEs2023Helpers) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s28-apis",
        "<!DOCTYPE html><html><body>"
        "<div id='outer'><div id='host'></div></div>"
        "<details id='det'><summary>S</summary>Body</details>"
        "<div id='pop' popover='auto'>Tip</div>"
        "<script>"
        "var enc = new TextEncoderStream(), dec = new TextDecoderStream();"
        "var w = enc.writable.getWriter();"
        "w.write('Mac'); w.write('Web'); w.close();"
        "enc.readable.pipeThrough(dec);"
        "var r = dec.readable.getReader(), chunks = [];"
        "function pump() { return r.read().then(function(x) { if (x.done) return chunks.join(''); chunks.push(x.value); return pump(); }); }"
        "var host = document.getElementById('host');"
        "var sr = host.attachShadow({ mode: 'open' });"
        "var btn = document.createElement('button'); sr.appendChild(btn);"
        "var pOpen = [], pClosed = [];"
        "var ec = new Event('ping', { bubbles: true, composed: true });"
        "var en = new Event('ping', { bubbles: true, composed: false });"
        "btn.addEventListener('ping', function(e) { pOpen = e.composedPath(); });"
        "btn.dispatchEvent(ec);"
        "var crossLen = pOpen.length;"
        "var sawHostOpen = pOpen.indexOf(host) >= 0;"
        "btn.dispatchEvent(en);"
        "var sawHostClosed = en.composedPath().indexOf(host) >= 0;"
        "var detLog = [];"
        "var det = document.getElementById('det');"
        "det.addEventListener('toggle', function() { detLog.push(det.open); });"
        "det.open = true;"
        "var popLog = [];"
        "var pop = document.getElementById('pop');"
        "pop.addEventListener('beforetoggle', function(e) { popLog.push('b:' + e.oldState + '>' + e.newState); });"
        "pop.addEventListener('toggle', function(e) { popLog.push('t:' + e.oldState + '>' + e.newState); });"
        "pop.showPopover(); pop.hidePopover();"
        "var wf1 = 'abc'.isWellFormed(), wf2 = 'a\\uD800b'.isWellFormed(), twf = 'a\\uD800b'.toWellFormed() === 'a\\uFFFDb';"
        "var arr = [1, 4, 3, 6, 5];"
        "var fl = arr.findLast(function(x) { return x % 2 === 0; });"
        "var fli = arr.findLastIndex(function(x) { return x % 2 === 0; });"
        "pump().then(function(txt) {"
        "  window.out = [txt, crossLen > 3, sawHostOpen, sawHostClosed, detLog.join(','), popLog.join(','), wf1, wf2, twf, fl, fli].join('|');"
        "});"
        "</script></body></html>", true);
    web.poll();
    EXPECT_EQ(web.evalConsole("window.out"),
              "MacWeb|true|true|false|true|b:closed>open,t:closed>open,b:open>closed,t:open>closed|true|false|true|6|3");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint28) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke28.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".t { font-size:22px; font-weight:bold; background:linear-gradient(90deg,#ef4444,#2563eb); -webkit-background-clip:text; color:transparent; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='t'>Classic MacWeb</div>"
        "<div id='ok'></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var cs = new CSSStyleSheet(); cs.replaceSync('#ok { width:100px; height:20px; background:#22c55e; }');"
        "document.adoptedStyleSheets = [cs];"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 32, 95, 44, 0x22, 0xc5, 0x5e, 16));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke28.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, ColorMixExtendedOklchOklabHslLabAndRelativeColors) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s29-colors",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        "div { width:120px; height:20px; margin:2px 4px; }"
        ".m1 { background: color-mix(in oklch, #ef4444 50%, #3b82f6 50%); }"
        ".m2 { background: color-mix(in oklab, #ef4444 50%, #3b82f6 50%); }"
        ".m3 { background: color-mix(in hsl, #ff0000 50%, #0000ff 50%); }"
        ".m4 { background: color-mix(in lab, #10b981 60%, #f59e0b 40%); }"
        ".r1 { background: rgb(from #3b82f6 r calc(g + 30) b / 0.9); }"
        ".r2 { background: hsl(from #2563eb calc(h + 120) s l); }"
        "</style></head><body>"
        "<div class='m1'></div><div class='m2'></div><div class='m3'></div>"
        "<div class='m4'></div><div class='r1'></div><div class='r2'></div>"
        "</body></html>", true);
    web.render(vp, false);
    // All 6 swatches must render non-white vivid mixed/relative colors
    for (int i = 0; i < 6; ++i) {
        int y = 10 + i * 22;
        auto c = readRGB(qd, 40, y);
        EXPECT_LT(std::min(c.r, std::min(c.g, c.b)), 220) << "swatch " << i << " stayed white";
    }
    // hsl(from #2563eb calc(h+120) s l) rotates blue (~221deg) to magenta/rose (~341deg -> high R, low G)
    auto r2 = readRGB(qd, 40, 10 + 5 * 22);
    EXPECT_GT(r2.r, r2.g + 60);
}

TEST_F(BrowserRenderingFixture, CssDynamicViewportAndTypographyUnits) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s29-units",
        "<!DOCTYPE html><html><head><style>"
        "html { font-size: 16px; line-height: 20px; }"
        "body { margin:0; padding:0; background:#ffffff; }"
        ".u1 { width: 50dvw; height: 24px; background: #2563eb; }"
        ".u2 { width: 20svw; height: 10dvh; background: #10b981; }"
        ".u3 { width: calc(10ch + 2rlh); height: 18px; background: #f59e0b; }"
        "</style></head><body>"
        "<div class='u1'></div><div class='u2'></div><div class='u3'></div>"
        "</body></html>", true);
    web.render(vp, false);
    // 50dvw of 640 (~624 content width w/ scrollbar) = ~312px
    EXPECT_TRUE(hasRGBNear(qd, 280, 8, 315, 20, 0x25, 0x63, 0xeb, 18));
    EXPECT_FALSE(hasRGBNear(qd, 330, 8, 380, 20, 0x25, 0x63, 0xeb, 18));
    // 10dvh (48px) emerald box rendered below .u1
    EXPECT_TRUE(hasRGBNear(qd, 40, 30, 100, 68, 0x10, 0xb9, 0x81, 18));
    // calc(10ch + 2rlh) (~118px) amber box rendered below .u2
    EXPECT_TRUE(hasRGBNear(qd, 40, 74, 110, 88, 0xf5, 0x9e, 0x0b, 18));
}

TEST_F(BrowserRenderingFixture, IntlDisplayNamesAndIntlLocaleApis) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s29-intl",
        "<!DOCTYPE html><html><body><script>"
        "var rn = new Intl.DisplayNames(['en'], { type: 'region' });"
        "var ln = new Intl.DisplayNames(['en'], { type: 'language' });"
        "var cn = new Intl.DisplayNames(['en'], { type: 'currency' });"
        "var sn = new Intl.DisplayNames(['en'], { type: 'script' });"
        "var loc = new Intl.Locale('en-latn-us');"
        "var loc2 = new Intl.Locale('ja').maximize();"
        "var loc3 = new Intl.Locale('en-Latn-US').minimize();"
        "window.out = ["
        "  rn.of('CA'), ln.of('fr-CA'), cn.of('CAD'), sn.of('Latn'),"
        "  loc.language, loc.script, loc.region, loc.baseName,"
        "  loc2.toString(), loc3.toString()"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"),
              "Canada|French (Canada)|Canadian Dollar|Latin|en|Latn|US|en-Latn-US|ja-Jpan-JP|en");
}

TEST_F(BrowserRenderingFixture, DocumentElementFromPointAndElementsFromPoint) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s29-hit",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; }"
        "#outer { width:200px; height:120px; background:#e2e8f0; }"
        "#inner { width:100px; height:60px; margin:20px; background:#2563eb; }"
        "</style></head><body>"
        "<div id='outer'><div id='inner'></div></div>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("document.elementFromPoint(40, 40).id"), "inner");
    EXPECT_EQ(web.evalConsole("document.elementsFromPoint(40, 40).map(function(e){return e.id||e.tagName;}).join(',')"),
              "inner,outer,BODY,HTML");
    EXPECT_EQ(web.evalConsole("document.elementFromPoint(160, 100).id"), "outer");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint29) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke29.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".ok { width:25dvw; height:24px; background: color-mix(in oklch, #10b981 100%, #10b981 0%); }"
        "</style></head><body style='visibility:hidden;'>"
        "<div id='ok' class='ok'></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 8, 120, 20, 0x10, 0xb9, 0x81, 20));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke29.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, TextWrapEllipticalRadiusDashedDoubleOutlineAndMediaQueries) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s30-css",
        "<!DOCTYPE html><html><head><style>"
        "body { margin:0; padding:0; background:#ffffff; }"
        ".ell { width:140px; height:40px; margin:8px 14px; background:#eff6ff; border:2px solid #2563eb; border-radius:40px / 16px; outline:3px dashed #f59e0b; outline-offset:4px; }"
        ".dbl { width:140px; height:30px; margin:14px 14px; background:#fef2f2; outline:4px double #dc2626; outline-offset:2px; }"
        ".mq { width:120px; height:18px; margin:6px 14px; background:#94a3b8; }"
        "@media (hover: hover) and (pointer: fine) and (prefers-reduced-motion: no-preference) { .mq { background:#10b981; } }"
        ".tw { text-wrap: balance; font-size:14px; }"
        "</style></head><body>"
        "<div class='ell'></div>"
        "<div class='dbl'></div>"
        "<div class='mq'></div>"
        "<h2 class='tw'>Balanced Classic MacWeb Headline Typography</h2>"
        "<script>window.twSup = CSS.supports('text-wrap', 'balance');</script>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.twSup"), "true");
    // Rounded amber dashed outline around .ell (contains both amber and white gaps)
    EXPECT_TRUE(hasRGBNear(qd, 30, 0, 130, 10, 0xf5, 0x9e, 0x0b, 24));
    EXPECT_TRUE(hasRGBNear(qd, 30, 1, 130, 6, 0xff, 0xff, 0xff, 10));
    // Double crimson outline around .dbl
    EXPECT_TRUE(hasRGBNear(qd, 20, 56, 140, 68, 0xdc, 0x26, 0x26, 24));
    // @media (hover: hover) and (pointer: fine) and (prefers-reduced-motion: no-preference) turns .mq emerald
    EXPECT_TRUE(hasRGBNear(qd, 20, 104, 120, 128, 0x10, 0xb9, 0x81, 20));
}

TEST_F(BrowserRenderingFixture, WebCryptoGenerateExportImportJwkAndRawRoundTrip) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s30-crypto",
        "<!DOCTYPE html><html><body><script>"
        "crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, true, ['encrypt', 'decrypt']).then(function(k) {"
        "  return Promise.all([crypto.subtle.exportKey('raw', k), crypto.subtle.exportKey('jwk', k)]);"
        "}).then(function(res) {"
        "  var rawLen = res[0].byteLength;"
        "  var jwk = res[1];"
        "  return crypto.subtle.importKey('jwk', jwk, { name: 'AES-GCM' }, true, ['encrypt', 'decrypt']).then(function(k2) {"
        "    return crypto.subtle.exportKey('raw', k2).then(function(r2) {"
        "      var u1 = new Uint8Array(res[0]), u2 = new Uint8Array(r2);"
        "      var same = (u1.length === u2.length);"
        "      for (var i = 0; i < u1.length; i++) if (u1[i] !== u2[i]) same = false;"
        "      window.out = [rawLen, jwk.kty, jwk.alg, jwk.ext, same].join('|');"
        "    });"
        "  });"
        "});"
        "crypto.subtle.generateKey({ name: 'HMAC', hash: 'SHA-256' }, true, ['sign', 'verify']).then(function(hk) {"
        "  return crypto.subtle.exportKey('jwk', hk);"
        "}).then(function(hj) {"
        "  window.hmacAlg = hj.kty + ':' + hj.alg;"
        "});"
        "</script></body></html>", true);
    web.poll();
    EXPECT_EQ(web.evalConsole("window.out"), "32|oct|A256GCM|true|true");
    EXPECT_EQ(web.evalConsole("window.hmacAlg"), "oct:HS256");
}

TEST_F(BrowserRenderingFixture, DomExceptionCodesAbortSignalReasonAndDialogRequestClose) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s30-domex",
        "<!DOCTYPE html><html><body><dialog id='d'>Hi</dialog><script>"
        "var de1 = new DOMException('missing', 'NotFoundError');"
        "var de2 = new DOMException('aborted', 'AbortError');"
        "var de3 = new DOMException('dup', 'HierarchyRequestError');"
        "var s = AbortSignal.abort('user-stop');"
        "var c = new AbortController(); c.abort('timeout-hit');"
        "var d = document.getElementById('d');"
        "d.showModal();"
        "var block = true;"
        "d.addEventListener('cancel', function(e) { if (block) e.preventDefault(); });"
        "d.requestClose('nope');"
        "var stillOpen = d.open;"
        "block = false;"
        "d.requestClose('done');"
        "window.out = ["
        "  de1.code, DOMException.NOT_FOUND_ERR, de2.code, DOMException.ABORT_ERR, de3.code,"
        "  s.aborted, s.reason, c.signal.aborted, c.signal.reason,"
        "  stillOpen, d.open, d.returnValue"
        "].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.out"),
              "8|8|20|20|3|true|user-stop|true|timeout-hit|true|false|done");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint30) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke30.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        ".ok { width:140px; height:24px; background:#22c55e; border-radius:20px / 10px; text-wrap:balance; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='ok'></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 30, 8, 120, 20, 0x22, 0xc5, 0x5e, 16));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke30.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, ClipPathShapesBackdropGradientAndScrollProperties) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s31-css",
        "<!DOCTYPE html><html><head><style>"
        "html { scroll-behavior: smooth; overscroll-behavior: contain; }"
        "body { margin:0; padding:0; background:#ffffff; }"
        ".ins { width:100px; height:60px; position:absolute; left:10px; top:10px; background:#ef4444; clip-path:inset(8px round 20px 6px); }"
        ".cir { width:60px; height:60px; position:absolute; left:130px; top:10px; background:#3b82f6; clip-path:circle(50% at 50% 50%); }"
        ".ell { width:100px; height:60px; position:absolute; left:210px; top:10px; background:#10b981; clip-path:ellipse(45% 40% at 50% 50%); }"
        "dialog::backdrop { background: linear-gradient(to right, rgba(220,38,38,0.6), rgba(37,99,235,0.6)); }"
        "</style></head><body>"
        "<div class='ins'></div><div class='cir'></div><div class='ell'></div>"
        "<dialog id='d'>Modal</dialog>"
        "<script>"
        "window.sup = [CSS.supports('scroll-behavior','smooth'), CSS.supports('overscroll-behavior','contain'), CSS.supports('overscroll-behavior','none auto'), CSS.supports('overscroll-behavior','bogus')].join('|');"
        "window.scrollTo({ top: 0, behavior: 'smooth' });"
        "window.sbeh = document.__lastScrollBehavior || '';"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.sup"), "true|true|true|false");
    EXPECT_EQ(web.evalConsole("window.sbeh"), "smooth");
    // Clipped outer inset corner of .ins (10,10..17,17) stays white; center stays red
    EXPECT_TRUE(hasRGBNear(qd, 11, 11, 14, 14, 0xff, 0xff, 0xff, 10));
    EXPECT_TRUE(hasRGBNear(qd, 55, 35, 65, 45, 0xef, 0x44, 0x44, 18));
    // Circle corner (131,11) stays white; center stays blue
    EXPECT_TRUE(hasRGBNear(qd, 131, 11, 133, 13, 0xff, 0xff, 0xff, 10));
    EXPECT_TRUE(hasRGBNear(qd, 155, 35, 165, 45, 0x3b, 0x82, 0xf6, 18));
    // Ellipse corner (211,11) stays white; center stays emerald
    EXPECT_TRUE(hasRGBNear(qd, 211, 11, 214, 14, 0xff, 0xff, 0xff, 10));
    EXPECT_TRUE(hasRGBNear(qd, 255, 35, 265, 45, 0x10, 0xb9, 0x81, 18));

    // Open modal dialog and verify gradient ::backdrop tints left side reddish & right side bluish!
    web.evalConsole("document.getElementById('d').showModal(); 'ok'");
    web.poll();
    web.render(vp, false);
    const uint8_t* fb = qd.colorFramebuffer();
    const int sw = qd.screenWidth();
    const size_t lo = static_cast<size_t>(220 * sw + 12) * 3u;
    const size_t ro = static_cast<size_t>(220 * sw + 610) * 3u;
    EXPECT_GT(static_cast<int>(fb[lo + 0]), static_cast<int>(fb[lo + 2]) + 40);
    EXPECT_GT(static_cast<int>(fb[ro + 2]), static_cast<int>(fb[ro + 0]) + 40);
}

TEST_F(BrowserRenderingFixture, WebCryptoAesKwRfc3394WrapAndUnwrapRawAndJwk) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s31-aeskw",
        "<!DOCTYPE html><html><body><script>"
        "function hexToBuf(h){var a=new Uint8Array(h.length/2);for(var i=0;i<a.length;i++)a[i]=parseInt(h.substr(i*2,2),16);return a;}"
        "function bufToHex(b){var u=new Uint8Array(b),s='';for(var i=0;i<u.length;i++)s+=('0'+u[i].toString(16)).slice(-2);return s.toUpperCase();}"
        "var kekBytes = hexToBuf('000102030405060708090A0B0C0D0E0F');"
        "var keyData  = hexToBuf('00112233445566778899AABBCCDDEEFF');"
        "var expected = '1FA68B0A8112B447AEF34BD8FB5A7B829D3E862371D2CFE5';"
        "Promise.all(["
        "  crypto.subtle.importKey('raw', kekBytes, { name: 'AES-KW' }, true, ['wrapKey', 'unwrapKey']),"
        "  crypto.subtle.importKey('raw', keyData,  { name: 'AES-GCM' }, true, ['encrypt', 'decrypt'])"
        "]).then(function(ks) {"
        "  var kek = ks[0], target = ks[1];"
        "  return crypto.subtle.exportKey('jwk', kek).then(function(kj) {"
        "    return crypto.subtle.wrapKey('raw', target, kek, { name: 'AES-KW' }).then(function(wrappedRaw) {"
        "      var hex = bufToHex(wrappedRaw);"
        "      return crypto.subtle.unwrapKey('raw', wrappedRaw, kek, { name: 'AES-KW' }, { name: 'AES-GCM' }, true, ['encrypt']).then(function(unwrapped) {"
        "        return crypto.subtle.exportKey('raw', unwrapped).then(function(r2) {"
        "          return crypto.subtle.wrapKey('jwk', target, kek, { name: 'AES-KW' }).then(function(wrappedJwk) {"
        "            return crypto.subtle.unwrapKey('jwk', wrappedJwk, kek, { name: 'AES-KW' }, { name: 'AES-GCM' }, true, ['decrypt']).then(function(uJwk) {"
        "              return crypto.subtle.exportKey('raw', uJwk).then(function(r3) {"
        "                var bad = new Uint8Array(wrappedRaw.slice(0)); bad[0] ^= 0xFF;"
        "                return crypto.subtle.unwrapKey('raw', bad, kek, { name: 'AES-KW' }, { name: 'AES-GCM' }, true, ['encrypt']).then("
        "                  function() { window.kwOut = 'TAMPER_PASSED'; },"
        "                  function() { window.kwOut = [kj.alg, hex === expected, bufToHex(r2) === bufToHex(keyData), bufToHex(r3) === bufToHex(keyData), 'tamper-rejected'].join('|'); }"
        "                );"
        "              });"
        "            });"
        "          });"
        "        });"
        "      });"
        "    });"
        "  });"
        "});"
        "</script></body></html>", true);
    web.poll();
    EXPECT_EQ(web.evalConsole("window.kwOut"), "A128KW|true|true|true|tamper-rejected");
}

TEST_F(BrowserRenderingFixture, EventTargetOptionsOncePassiveAndAbortSignal) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s31-ev",
        "<!DOCTYPE html><html><body><div id='t'></div><script>"
        "var t = document.getElementById('t');"
        "var log = [];"
        "var ac = new AbortController();"
        "t.addEventListener('ping', function() { log.push('sig'); }, { signal: ac.signal });"
        "t.addEventListener('ping', function() { log.push('once'); }, { once: true });"
        "t.addEventListener('ping', function(e) { log.push('passive'); e.preventDefault(); }, { passive: true });"
        "var pre = AbortSignal.abort('done');"
        "t.addEventListener('ping', function() { log.push('never'); }, { signal: pre });"
        "var ev1 = new Event('ping', { cancelable: true });"
        "t.dispatchEvent(ev1);"
        "var preventedAfterPassive = ev1.defaultPrevented;"
        "ac.abort();"
        "var ev2 = new Event('ping', { cancelable: true });"
        "t.dispatchEvent(ev2);"
        "t.addEventListener('ping', function(e) { e.preventDefault(); });"
        "var ev3 = new Event('ping', { cancelable: true });"
        "t.dispatchEvent(ev3);"
        "window.evOut = [log.join(','), preventedAfterPassive, ev3.defaultPrevented].join('|');"
        "</script></body></html>", true);
    EXPECT_EQ(web.evalConsole("window.evOut"), "sig,once,passive,passive,passive|false|true");
}

TEST_F(BrowserRenderingFixture, InertAttributeAndWhatwgUrlPrototypeSetters) {
    mac::WebEngine web(qd);
    web.loadHtml("https://classic.example/s31-inert-url",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;'>"
        "<div id='zone' inert style='width:200px;height:40px;'>"
        "<button id='ib' style='width:120px;height:30px;' onclick='window.hits++'>Blocked</button>"
        "</div>"
        "<button id='ab' style='width:120px;height:30px;' onclick='window.hits++'>Active</button>"
        "<script>"
        "window.hits = 0;"
        "var hasProtoInert = !!(Object.getOwnPropertyDescriptor(HTMLElement.prototype, 'inert') || {}).set;"
        "var zone = document.getElementById('zone');"
        "var wasInert = zone.inert;"
        "var hasProtoHostSet = !!(Object.getOwnPropertyDescriptor(URL.prototype, 'hostname') || {}).set;"
        "var u = new URL('http://example.com:8080/a/b/c?x=1#old');"
        "u.protocol = 'https:'; u.username = 'u'; u.password = 'p'; u.hostname = 'MAC.EXAMPLE';"
        "u.port = '443'; u.pathname = 'docs/../guide'; u.search = 'k=2'; u.hash = 'top';"
        "var h1 = u.href;"
        "u.port = '8443'; u.search = ''; u.hash = '';"
        "window.urlOut = [hasProtoInert, wasInert, hasProtoHostSet, h1, u.href].join('|');"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_EQ(web.evalConsole("window.urlOut"),
              "true|true|true|https://u:p@mac.example/guide?k=2#top|https://u:p@mac.example:8443/guide");
    // Click inside inert button -> blocked!
    web.handleClick(40, 15, vp, false);
    EXPECT_EQ(web.evalConsole("window.hits"), "0");
    // elementFromPoint inside inert zone skips #zone and #ib (falls through to non-inert BODY)
    EXPECT_EQ(web.evalConsole("var h = document.elementFromPoint(40, 15); h ? h.tagName : 'NULL'"), "BODY");
    // Click active button -> fires!
    web.handleClick(40, 55, vp, false);
    EXPECT_EQ(web.evalConsole("window.hits"), "1");
    // Remove inert via JS setter -> now clickable!
    web.evalConsole("document.getElementById('zone').inert = false; 'ok'");
    web.poll();
    web.render(vp, false);
    web.handleClick(40, 15, vp, false);
    EXPECT_EQ(web.evalConsole("window.hits"), "2");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint31) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke31.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "html { scroll-behavior: smooth; overscroll-behavior: contain; }"
        ".ok { width:140px; height:40px; background:#22c55e; clip-path:inset(4px round 12px); }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='ok'></div>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 30, 12, 120, 32, 0x22, 0xc5, 0x5e, 16));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke31.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, ColorSchemeDarkFalsePositiveOnMultiThemeSite) {
    mac::WebEngine web(qd);
    // Multi-theme stylesheet (like GitHub Primer) defines color-scheme: dark under [data-color-mode="dark"]
    // while the actual page is in light mode. Inputs MUST stay light, never dark charcoal (30,34,42).
    web.loadHtml("https://github.classic.example/repo",
        "<!DOCTYPE html><html data-color-mode='light'><head><style>"
        "[data-color-mode='dark'] { color-scheme: dark; }"
        "body { margin:0; padding:12px; background:#ffffff; }"
        "input.gh { width:160px; height:28px; background-color:#0000; border:1px solid #d0d7de; border-radius:6px; }"
        "</style></head><body>"
        "<div style='background:#ffffff;padding:8px;'><input class='gh' type='text' placeholder='Go to file'/></div>"
        "</body></html>", true);
    web.render(vp, false);
    // Inside the input box (25..150, 26..42): must NOT contain dark charcoal RGB(30,34,42)
    EXPECT_FALSE(hasRGBNear(qd, 30, 28, 120, 40, 30, 34, 42, 12));
    EXPECT_TRUE(hasRGBNear(qd, 30, 28, 120, 40, 255, 255, 255, 10));
}

TEST_F(BrowserRenderingFixture, EmptyTableRowHeightSpacerExpansion) {
    mac::WebEngine web(qd);
    // Hacker News pattern: <tr style='height:10px'/> and <tr class="spacer" style="height:5px"></tr>
    web.loadHtml("https://news.classic.example/",
        "<!DOCTYPE html><html><body style='margin:0;padding:0;background:#f6f6ef;'>"
        "<table cellpadding='0' cellspacing='0'>"
        "<tr><td><div id='row1' style='width:200px;height:16px;background:#ef4444;'>A</div></td></tr>"
        "<tr style='height:10px'/>"
        "<tr><td><div id='row2' style='width:200px;height:16px;background:#3b82f6;'>B</div></td></tr>"
        "<tr class='spacer' style='height:18px'></tr>"
        "<tr><td><div id='row3' style='width:200px;height:16px;background:#10b981;'>C</div></td></tr>"
        "</table></body></html>", true);
    web.render(vp, false);
    int y1 = web.findFragmentY("row1");
    int y2 = web.findFragmentY("row2");
    int y3 = web.findFragmentY("row3");
    EXPECT_GE(y2 - y1, 24); // 16px row + >=8px from 10px spacer
    EXPECT_GE(y3 - y2, 32); // 16px row + >=16px from 18px spacer
}

TEST_F(BrowserRenderingFixture, BackgroundImageUrlSpacesPercentEncoded) {
    mac::WebEngine web(qd);
    // Macintosh Repository pattern: unencoded spaces inside CSS background-image url(...)
    web.loadHtml("https://mr.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "html { background-image: url('http://mr.classic.example/img/Mac OS 8/French Blue Dark.png'); }"
        ".card { width:160px; height:32px; background:#22c55e; }"
        "</style></head><body><div class='card'>OK</div></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 16, 16, 120, 36, 0x22, 0xc5, 0x5e, 16));
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint32) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke32.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "[data-color-mode='dark'] { color-scheme: dark; }"
        ".ok { width:140px; height:24px; background:#0ea5e9; }"
        "</style></head><body style='visibility:hidden;'>"
        "<table><tr><td><div class='ok'></div></td></tr><tr class='spacer' style='height:12px'></tr>"
        "<tr><td><input type='text' style='width:120px;height:24px;background-color:#0000;' placeholder='Go'/></td></tr></table>"
        "<form action='/search'><textarea rows='1' name='q'>mac</textarea></form>"
        "<div style='height:480px;'></div><h2 id='dest'>Dest</h2>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 8, 120, 22, 0x0e, 0xa5, 0xe9, 16));
    EXPECT_FALSE(hasRGBNear(qd, 20, 42, 110, 62, 30, 34, 42, 12));
    EXPECT_GT(web.findFragmentY("dest"), 420);
    web.navigate("https://smoke32.classic.example/#dest", true);
    EXPECT_GT(web.scrollY(), 0);
}

TEST_F(BrowserRenderingFixture, TransparentInputBackgroundDoesNotOccludeParent) {
    mac::WebEngine web(qd);
    // DuckDuckGo HTML pattern: `background: none; border: none;` on <input type="text">
    // must remain transparent so parent surface color shows right through (no opaque white wash!).
    web.loadHtml("https://ddg.classic.example/",
        "<!DOCTYPE html><html><body style='margin:0;padding:12px;background:#ffffff;'>"
        "<div style='width:240px;height:40px;background:#e0f2fe;padding:4px;'>"
        "<input type='text' style='display:block;width:100%;height:32px;background:none;border:none;padding:0;' />"
        "</div></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 30, 20, 180, 38, 0xe0, 0xf2, 0xfe, 12));
    EXPECT_FALSE(hasRGBNear(qd, 30, 20, 180, 38, 0xff, 0xff, 0xff, 5));
}

TEST_F(BrowserRenderingFixture, SubmitButtonWithBackgroundImageSuppressesAltFallbackText) {
    mac::WebEngine web(qd);
    // DuckDuckGo HTML icon submit button: value="" title="Search" alt="Search" with CSS background-image
    // must paint the background-image and suppress stamping "Search" text across the icon.
    // Base64 of: <svg xmlns='http://www.w3.org/2000/svg' width='24' height='24'><rect width='24' height='24' fill='#2563eb'/></svg>
    const std::string dataSvg = "data:image/svg+xml;base64,PHN2ZyB4bWxucz0naHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmcnIHdpZHRoPScyNCcgaGVpZ2h0PScyNCc+PHJlY3Qgd2lkdGg9JzI0JyBoZWlnaHQ9JzI0JyBmaWxsPScjMjU2M2ViJy8+PC9zdmc+";
    web.loadHtml("https://ddg.classic.example/btn",
        "<!DOCTYPE html><html><body style='margin:0;padding:12px;background:#ffffff;'>"
        "<input type='submit' value='' title='Search' alt='Search' "
        "style=\"width:44px;height:36px;border:none;background-color:transparent;background-image:url('" + dataSvg + "');background-repeat:no-repeat;background-position:center;\"/>"
        "</body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 16, 16, 52, 44, 0x25, 0x63, 0xeb, 20));
    // Must not stamp dark "Search" fallback text across the blue icon box
    EXPECT_FALSE(hasRGBNear(qd, 16, 16, 52, 44, 0x3c, 0x40, 0x43, 18));
}

TEST_F(BrowserRenderingFixture, YouTubeInitialDataSearchAndHomeRendering) {
    mac::WebEngine web(qd);
    web.loadHtml("https://www.youtube.ca/results?search_query=macintosh",
        "<!DOCTYPE html><html><body><script>"
        "var ytInitialData = {\"contents\":{\"videoRenderer\":{\"videoId\":\"dQw4w9WgXcQ\","
        "\"title\":{\"runs\":[{\"text\":\"Classic Macintosh 128K Tour\"}]},"
        "\"ownerText\":{\"runs\":[{\"text\":\"RetroMacChannel\"}]},"
        "\"shortViewCountText\":{\"simpleText\":\"12K\"},"
        "\"publishedTimeText\":{\"simpleText\":\"2 days ago\"},"
        "\"lengthText\":{\"simpleText\":\"08:15\"}}}};</script></body></html>", true);
    web.render(vp, false);
    EXPECT_NE(web.pageTitle().find("macintosh"), std::string::npos);
    EXPECT_NE(web.pageTitle().find("YouTube"), std::string::npos);
    // Home fallback when ytInitialData has 0 videos renders topic chips & search form
    mac::WebEngine web2(qd);
    web2.loadHtml("https://www.youtube.ca/",
        "<!DOCTYPE html><html><body><script>var ytInitialData = {};</script></body></html>", true);
    web2.render(vp, false);
    EXPECT_EQ(web2.pageTitle(), "YouTube - MacWeb");
}

TEST_F(BrowserRenderingFixture, LiveSitePatternRegressionSmokeSprint33) {
    mac::WebEngine web(qd);
    web.loadHtml("https://smoke33.classic.example/",
        "<!DOCTYPE html><html><head><style>"
        "[data-color-mode='dark'] { color-scheme: dark; }"
        ".wrap { width:260px; height:40px; background:#fef3c7; border:1px solid #d97706; border-radius:4px; }"
        ".inp { width:180px; height:32px; background:none; border:none; }"
        "</style></head><body style='visibility:hidden;'>"
        "<div class='wrap'><input class='inp' type='text'/></div>"
        "<table><tr><td><div style='width:120px;height:16px;background:#10b981;'>A</div></td></tr>"
        "<tr class='spacer' style='height:12px'></tr>"
        "<tr><td><div id='dest' style='width:120px;height:16px;background:#3b82f6;'>B</div></td></tr></table>"
        "<script>"
        "var s = document.createElement('style'); s.textContent = 'body { visibility: visible !important; }';"
        "document.getElementsByTagName('HEAD')[0].appendChild(s);"
        "</script></body></html>", true);
    web.render(vp, false);
    EXPECT_TRUE(hasRGBNear(qd, 20, 14, 160, 34, 0xfe, 0xf3, 0xc7, 14));
    EXPECT_FALSE(hasRGBNear(qd, 20, 14, 160, 34, 30, 34, 42, 12));
    EXPECT_GE(web.findFragmentY("dest"), 60);
}

TEST_F(BrowserRenderingFixture, YouTubeWatchLockupRelatedAndUnicodeSurrogateDecode) {
    mac::WebEngine web(qd);
    // Exercises /watch?v=... ytInitialData parsing with modern lockupViewModel related videos,
    // videoPrimaryInfoRenderer views/date, attributedDescription, and UTF-16 surrogate pair decoding.
    web.loadHtml("https://www.youtube.com/watch?v=abc123def45",
        "<!DOCTYPE html><html><body><script>"
        "var ytInitialData = {"
        "\"videoPrimaryInfoRenderer\":{\"viewCount\":{\"videoViewCountRenderer\":{\"viewCount\":{\"simpleText\":\"4,403 views\"}}},\"dateText\":{\"simpleText\":\"Dec 27, 2026\"}},"
        "\"attributedDescription\":{\"content\":\"Line one \\u20b935K \\ud83d\\udd25\\nLine two\"},"
        "\"contents\":{\"lockupViewModel\":{\"contentId\":\"rel987xyz65\","
        "\"thumbnailBadgeViewModel\":{\"text\":\"19:55\"},"
        "\"lockupMetadataViewModel\":{\"title\":{\"content\":\"Mac \\u0026 Retro \\u20b999\"},"
        "\"metadataRows\":[{\"metadataParts\":[{\"text\":{\"content\":\"RetroLab\"}}]},"
        "{\"metadataParts\":[{\"text\":{\"content\":\"1.5K\"}},{\"text\":{\"content\":\"4d ago\"}}]}]}}}"
        "};</script></body></html>", true);
    web.render(vp, false);
    const std::string& dump = web.pageHtml();
    EXPECT_NE(dump.find("Related Videos"), std::string::npos);
    EXPECT_NE(dump.find("rel987xyz65"), std::string::npos);
    EXPECT_NE(dump.find("4,403 views"), std::string::npos);
    EXPECT_NE(dump.find("Dec 27, 2026"), std::string::npos);
    EXPECT_EQ(dump.find("u20b9"), std::string::npos);
    EXPECT_EQ(dump.find("ud83d"), std::string::npos);
}

TEST_F(BrowserRenderingFixture, SummaryHidesNativeDisclosureTriangleOnFlexOrCustomBefore) {
    mac::WebEngine web(qd);
    web.loadHtml("https://mdn.classic.example/summary",
        "<!DOCTYPE html><html><head><style>"
        "summary.flexsum { display: flex; padding-left: 0; color: #ff0000; }"
        "summary.befsum { display: block; padding-left: 14px; color: #00aa00; }"
        "summary.befsum::before { content: '>'; color: #0000ff; }"
        "</style></head><body style='margin:0;padding:8px;background:#ffffff;'>"
        "<details><summary class='flexsum' style='height:20px;'><span style='margin-left:18px;'>Flex</span></summary></details>"
        "<details><summary class='befsum' style='height:20px;'><span>Custom</span></summary></details>"
        "</body></html>", true);
    web.render(vp, false);
    // Neither flex nor ::before summary should paint its native disclosure triangle pixels
    EXPECT_FALSE(hasRGBNear(qd, 10, 10, 22, 26, 0xff, 0x00, 0x00, 12));
    EXPECT_FALSE(hasRGBNear(qd, 10, 30, 22, 46, 0x00, 0xaa, 0x00, 12));
}
