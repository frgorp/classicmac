#include "web_engine.h"
#include "fonts.h"

#include <litehtml.h>
#include <quickjs.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace mac {

namespace {

static const char* kMasterCSS = R"CSS(
html, body { display: block; margin: 4px; padding: 2px; background-color: #ffffff; color: #000000; font-size: 10px; line-height: 1.35; }
head, style, script, title, meta, link, noscript { display: none; }
h1 { display: block; font-size: 16px; font-weight: bold; margin: 8px 0 4px 0; color: #1a3a7a; }
h2 { display: block; font-size: 14px; font-weight: bold; margin: 7px 0 3px 0; color: #1a3a7a; }
h3, h4 { display: block; font-size: 12px; font-weight: bold; margin: 5px 0 2px 0; color: #222244; }
p, div, section, article, header, footer, main, nav, form { display: block; margin: 3px 0; }
a { color: #1848cc; text-decoration: underline; cursor: pointer; }
b, strong { font-weight: bold; }
i, em { font-style: italic; }
code, pre, tt { font-family: monospace; background-color: #f0f2f8; }
pre { display: block; padding: 4px; border: 1px solid #8890a8; white-space: pre-wrap; margin: 4px 0; }
ul, ol { display: block; margin: 4px 0 4px 16px; padding-left: 12px; }
li { display: list-item; margin: 2px 0; }
hr { display: block; border-top: 1px solid #666688; margin: 6px 0; height: 1px; }
table { display: table; border-collapse: collapse; margin: 4px 0; max-width: 100%; width: auto !important; }
tr { display: table-row; }
td, th { display: table-cell; padding: 2px 4px; border: 1px solid #aab0c4; max-width: 100%; }
th { font-weight: bold; background-color: #e4e8f4; }
img { display: none; }
input, select, button, textarea { display: inline-block; border: 1px solid #666688; padding: 1px 3px; background-color: #f8f8fc; }
blockquote { display: block; margin: 4px 8px; padding-left: 6px; border-left: 2px solid #6678aa; }
)CSS";

struct QDFontHandle {
    int16_t fontId = FONT_GENEVA;
    uint8_t style  = STYLE_PLAIN;
    bool underline = false;
    int sizePx     = 10;
};

static std::string toLowerASCII(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string escapeHtml(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (char c : in) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out.push_back(c);
    }
    return out;
}

// Strip heavy tags/attributes that aren't useful in a classic 512px layout (keep clean readable HTML)
static std::string sanitizeForClassicView(const std::string& html) {
    // Remove <svg>...</svg> blocks so modern icon SVGs don't clutter layout
    std::string out;
    out.reserve(html.size());
    std::string low = toLowerASCII(html);
    size_t pos = 0;
    while (pos < html.size()) {
        size_t svgStart = low.find("<svg", pos);
        if (svgStart == std::string::npos) {
            out.append(html, pos, html.size() - pos);
            break;
        }
        out.append(html, pos, svgStart - pos);
        size_t svgEnd = low.find("</svg>", svgStart);
        if (svgEnd == std::string::npos) break;
        pos = svgEnd + 6;
    }
    return out;
}

} // namespace

// =========================================================================
// litehtml::document_container backed directly by ClassicMac QuickDraw!
// =========================================================================

class QuickDrawHtmlContainer : public litehtml::document_container {
public:
    explicit QuickDrawHtmlContainer(QuickDraw& qd) : qd_(qd) {}

    MacRect clientRect = {0, 0, 220, 420};
    int originOffsetX = 0;
    int originOffsetY = 0;
    std::string caption;
    std::string baseUrl;
    std::string clickedUrl;

    litehtml::uint_ptr create_font(const char* faceName, int size, int weight,
                                   litehtml::font_style italic, unsigned int decoration,
                                   litehtml::font_metrics* fm) override {
        auto* fh = new QDFontHandle();
        std::string face = faceName ? toLowerASCII(faceName) : "";
        if (face.find("mono") != std::string::npos || face.find("courier") != std::string::npos ||
            face.find("code") != std::string::npos) {
            fh->fontId = FONT_MONACO;
        } else if (size >= 13 || weight >= 600) {
            fh->fontId = FONT_CHICAGO;
        } else {
            fh->fontId = FONT_GENEVA;
        }
        fh->style = STYLE_PLAIN;
        if (weight >= 700 && fh->fontId != FONT_CHICAGO) fh->style |= STYLE_BOLD;
        if (italic == litehtml::font_style_italic) fh->style |= STYLE_ITALIC;
        if (decoration & litehtml::font_decoration_underline) {
            fh->style |= STYLE_UNDERLINE;
            fh->underline = true;
        }
        fh->sizePx = size;

        if (fm) {
            fm->ascent   = BitmapFonts::fontAscent(fh->fontId);
            fm->descent  = BitmapFonts::fontDescent(fh->fontId);
            fm->height   = BitmapFonts::lineHeight(fh->fontId) + 1;
            fm->x_height = std::max(4, fm->ascent - 2);
            fm->draw_spaces = (decoration != 0);
        }
        return reinterpret_cast<litehtml::uint_ptr>(fh);
    }

    void delete_font(litehtml::uint_ptr hFont) override {
        delete reinterpret_cast<QDFontHandle*>(hFont);
    }

    int text_width(const char* text, litehtml::uint_ptr hFont) override {
        if (!text) return 0;
        auto* fh = reinterpret_cast<QDFontHandle*>(hFont);
        int16_t fid = fh ? fh->fontId : FONT_GENEVA;
        uint8_t st  = fh ? fh->style  : STYLE_PLAIN;
        return BitmapFonts::stringWidth(fid, text, st);
    }

    void draw_text(litehtml::uint_ptr, const char* text, litehtml::uint_ptr hFont,
                   litehtml::web_color color, const litehtml::position& pos) override {
        if (!text || !*text) return;
        auto* fh = reinterpret_cast<QDFontHandle*>(hFont);
        GrafState saved = qd_.state();
        qd_.state().txFont = fh ? fh->fontId : FONT_GENEVA;
        qd_.state().txFace = fh ? fh->style  : STYLE_PLAIN;
        qd_.state().txMode = srcOr;
        if (qd_.colorMode()) {
            qd_.setForeColor({color.red, color.green, color.blue});
        } else {
            qd_.setForeColor({0, 0, 0});
        }
        int asc = BitmapFonts::fontAscent(qd_.state().txFont);
        int x = originOffsetX + pos.x;
        int y = originOffsetY + pos.y + asc;
        qd_.drawStringAt(static_cast<int16_t>(x), static_cast<int16_t>(y), text);
        qd_.state() = saved;
    }

    int pt_to_px(int pt) const override { return pt; }
    int get_default_font_size() const override { return 10; }
    const char* get_default_font_name() const override { return "Geneva"; }

    void draw_list_marker(litehtml::uint_ptr, const litehtml::list_marker& marker) override {
        GrafState saved = qd_.state();
        if (qd_.colorMode()) qd_.setForeColor({marker.color.red, marker.color.green, marker.color.blue});
        else qd_.setForeColor({0, 0, 0});
        int x = originOffsetX + marker.pos.x;
        int y = originOffsetY + marker.pos.y + 3;
        qd_.paintRect({static_cast<int16_t>(y), static_cast<int16_t>(x),
                       static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3)});
        qd_.state() = saved;
    }

    void load_image(const char*, const char*, bool) override {}
    void get_image_size(const char*, const char*, litehtml::size& sz) override {
        sz.width = 0; sz.height = 0;
    }

    void draw_background(litehtml::uint_ptr, const std::vector<litehtml::background_paint>& bg) override {
        if (bg.empty()) return;
        const auto& last = bg.back();
        if (last.color.alpha < 128) return;
        MacRect r = {
            static_cast<int16_t>(originOffsetY + last.border_box.y),
            static_cast<int16_t>(originOffsetX + last.border_box.x),
            static_cast<int16_t>(originOffsetY + last.border_box.y + last.border_box.height),
            static_cast<int16_t>(originOffsetX + last.border_box.x + last.border_box.width)
        };
        if (r.empty()) return;
        if (qd_.colorMode()) {
            qd_.fillRectRGB(r, {last.color.red, last.color.green, last.color.blue});
        } else {
            int lum = (last.color.red * 3 + last.color.green * 6 + last.color.blue) / 10;
            if (lum < 90) qd_.fillRect(r, QuickDraw::PAT_BLACK);
            else if (lum < 210) qd_.fillRect(r, QuickDraw::PAT_LTGRAY);
            else qd_.fillRect(r, QuickDraw::PAT_WHITE);
        }
    }

    void draw_borders(litehtml::uint_ptr, const litehtml::borders& borders,
                      const litehtml::position& draw_pos, bool) override {
        GrafState saved = qd_.state();
        qd_.penNormal();
        int x0 = originOffsetX + draw_pos.x;
        int y0 = originOffsetY + draw_pos.y;
        int x1 = x0 + draw_pos.width - 1;
        int y1 = y0 + draw_pos.height - 1;

        auto drawEdge = [&](const litehtml::border& b, int ax, int ay, int bx, int by) {
            if (b.width <= 0 || b.style == litehtml::border_style_none || b.style == litehtml::border_style_hidden) return;
            if (qd_.colorMode()) qd_.setForeColor({b.color.red, b.color.green, b.color.blue});
            else qd_.setForeColor({0, 0, 0});
            qd_.moveTo(static_cast<int16_t>(ax), static_cast<int16_t>(ay));
            qd_.lineTo(static_cast<int16_t>(bx), static_cast<int16_t>(by));
        };
        drawEdge(borders.top,    x0, y0, x1, y0);
        drawEdge(borders.bottom, x0, y1, x1, y1);
        drawEdge(borders.left,   x0, y0, x0, y1);
        drawEdge(borders.right,  x1, y0, x1, y1);
        qd_.state() = saved;
    }

    void set_caption(const char* cap) override {
        if (cap) caption = cap;
    }
    void set_base_url(const char* url) override {
        if (url) baseUrl = url;
    }
    void link(const std::shared_ptr<litehtml::document>&, const litehtml::element::ptr&) override {}

    void on_anchor_click(const char* url, const litehtml::element::ptr&) override {
        if (url && *url) clickedUrl = url;
    }

    void set_cursor(const char*) override {}

    void transform_text(litehtml::string& text, litehtml::text_transform tt) override {
        if (tt == litehtml::text_transform_uppercase) {
            for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else if (tt == litehtml::text_transform_lowercase) {
            for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }

    void import_css(litehtml::string&, const litehtml::string&, litehtml::string&) override {}
    void set_clip(const litehtml::position&, const litehtml::border_radiuses&) override {}
    void del_clip() override {}

    void get_client_rect(litehtml::position& client) const override {
        client.x = 0;
        client.y = 0;
        client.width  = clientRect.width();
        client.height = clientRect.height();
    }

    litehtml::element::ptr create_element(const char*, const litehtml::string_map&,
                                          const std::shared_ptr<litehtml::document>&) override {
        return nullptr;
    }

    void get_media_features(litehtml::media_features& media) const override {
        media.type = litehtml::media_type_screen;
        media.width = clientRect.width();
        media.height = clientRect.height();
        media.device_width = SCREEN_WIDTH;
        media.device_height = SCREEN_HEIGHT;
        media.color = qd_.colorMode() ? 8 : 0;
        media.monochrome = qd_.colorMode() ? 0 : 1;
        media.resolution = 72;
    }

    void get_language(litehtml::string& language, litehtml::string& culture) const override {
        language = "en";
        culture = "US";
    }

private:
    QuickDraw& qd_;
};

// =========================================================================
// Embedded QuickJS DOM Sandbox Bridge
// =========================================================================

namespace {

struct JsExecContext {
    std::chrono::steady_clock::time_point deadline;
    std::string writtenHtml;
    std::string newTitle;
    std::vector<std::string>* consoleLog = nullptr;
};

static int jsInterruptHandler(JSRuntime*, void* opaque) {
    auto* jctx = static_cast<JsExecContext*>(opaque);
    return (std::chrono::steady_clock::now() > jctx->deadline) ? 1 : 0;
}

static JSValue jsDocWrite(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx) return JS_UNDEFINED;
    for (int i = 0; i < argc; ++i) {
        const char* s = JS_ToCString(ctx, argv[i]);
        if (s) {
            jctx->writtenHtml += s;
            JS_FreeCString(ctx, s);
        }
    }
    return JS_UNDEFINED;
}

static JSValue jsDocWriteln(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
    jsDocWrite(ctx, thisVal, argc, argv);
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (jctx) jctx->writtenHtml += "\n";
    return JS_UNDEFINED;
}

static JSValue jsConsoleLog(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx || !jctx->consoleLog) return JS_UNDEFINED;
    std::string line;
    for (int i = 0; i < argc; ++i) {
        const char* s = JS_ToCString(ctx, argv[i]);
        if (s) {
            if (!line.empty()) line += " ";
            line += s;
            JS_FreeCString(ctx, s);
        }
    }
    if (jctx->consoleLog->size() < 64) jctx->consoleLog->push_back(line);
    return JS_UNDEFINED;
}

static JSValue jsNoOpStub(JSContext*, JSValueConst, int, JSValueConst*) {
    return JS_NULL;
}

static void setupBrowserGlobals(JSContext* ctx, const std::string& url, const std::string& title) {
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "window", JS_DupValue(ctx, global));
    JS_SetPropertyStr(ctx, global, "self",   JS_DupValue(ctx, global));

    JSValue nav = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, nav, "userAgent", JS_NewString(ctx, "ClassicMac/7.5.5 (Macintosh; 68K; Mac OS 7.5.5) litehtml+QuickJS"));
    JS_SetPropertyStr(ctx, nav, "platform",  JS_NewString(ctx, "Mac68K"));
    JS_SetPropertyStr(ctx, nav, "appName",   JS_NewString(ctx, "MacWeb 7.5"));
    JS_SetPropertyStr(ctx, global, "navigator", nav);

    JSValue loc = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, loc, "href", JS_NewString(ctx, url.c_str()));
    JS_SetPropertyStr(ctx, global, "location", JS_DupValue(ctx, loc));

    JSValue doc = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, doc, "title",    JS_NewString(ctx, title.c_str()));
    JS_SetPropertyStr(ctx, doc, "URL",      JS_NewString(ctx, url.c_str()));
    JS_SetPropertyStr(ctx, doc, "location", loc);
    JS_SetPropertyStr(ctx, doc, "write",    JS_NewCFunction(ctx, jsDocWrite, "write", 1));
    JS_SetPropertyStr(ctx, doc, "writeln",  JS_NewCFunction(ctx, jsDocWriteln, "writeln", 1));
    JS_SetPropertyStr(ctx, doc, "getElementById", JS_NewCFunction(ctx, jsNoOpStub, "getElementById", 1));
    JS_SetPropertyStr(ctx, global, "document", doc);

    JSValue con = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, con, "log",   JS_NewCFunction(ctx, jsConsoleLog, "log", 1));
    JS_SetPropertyStr(ctx, con, "warn",  JS_NewCFunction(ctx, jsConsoleLog, "warn", 1));
    JS_SetPropertyStr(ctx, con, "error", JS_NewCFunction(ctx, jsConsoleLog, "error", 1));
    JS_SetPropertyStr(ctx, global, "console", con);

    JS_SetPropertyStr(ctx, global, "alert", JS_NewCFunction(ctx, jsConsoleLog, "alert", 1));
    JS_FreeValue(ctx, global);
}

} // namespace

// =========================================================================
// WebEngine Implementation
// =========================================================================

WebEngine::WebEngine(QuickDraw& qd)
    : qd_(qd), container_(std::make_unique<QuickDrawHtmlContainer>(qd)) {
    navigate("about:home", true);
}

WebEngine::~WebEngine() {
    joinFetchThread();
}

void WebEngine::joinFetchThread() {
    if (fetchThread_.joinable()) {
        fetchThread_.join();
    }
}

std::string WebEngine::builtinHomeHtml() {
    return
        "<html><head><title>MacWeb 7.5 - Start Page</title></head><body>"
        "<h1>MacWeb 7.5 (litehtml + QuickJS)</h1>"
        "<p>Built-in Mac OS 7.5.5 Web Browser running <b>litehtml</b> (HTML/CSS) "
        "+ embedded <b>QuickJS</b> JavaScript engine over native TLS 1.3 HTTPS.</p>"
        "<hr>"
        "<h2>Classic Macintosh Bookmarks</h2>"
        "<ul>"
        "<li><a href=\"https://www.macintoshrepository.org/\">Macintosh Repository (macintoshrepository.org)</a></li>"
        "<li><a href=\"http://macintoshgarden.org/\">Macintosh Garden (macintoshgarden.org)</a></li>"
        "<li><a href=\"http://frogfind.com/\">FrogFind! Retro Search Engine</a></li>"
        "<li><a href=\"http://68k.news/\">68k.news Classic Headlines</a></li>"
        "<li><a href=\"about:jstest\">Embedded QuickJS Live Demo (Offline)</a></li>"
        "</ul>"
        "<hr>"
        "<p><b>Tip:</b> Click any link, type a URL in the bar above, or click a "
        "<code>.bin</code> / <code>.dsk</code> link to download and mount it on the Desktop!</p>"
        "</body></html>";
}

std::string WebEngine::builtinJsTestHtml() {
    return
        "<html><head><title>QuickJS Embedded Demo</title></head><body>"
        "<h1>Embedded QuickJS Engine Test</h1>"
        "<p>The block below is generated dynamically by inline <b>JavaScript</b> "
        "executing inside QuickJS right inside ClassicMac:</p>"
        "<script>"
        "var nums = [1, 2, 3, 4, 5, 6];"
        "var squares = nums.map(function(n) { return n * n; });"
        "console.log('QuickJS active on ' + navigator.platform);"
        "document.write('<pre>');"
        "document.write('User-Agent: ' + navigator.userAgent + '\\n');"
        "document.write('Squares(1..6): ' + squares.join(', ') + '\\n');"
        "document.write('68000 Clock * 2: ' + (8 * 2) + ' MHz\\n');"
        "document.write('JS Math.PI: ' + Math.PI.toFixed(6));"
        "document.write('</pre>');"
        "document.write('<p><b>Result:</b> Embedded QuickJS executed cleanly!</p>');"
        "</script>"
        "<p><a href=\"about:home\">Back to Start Page</a> | "
        "<a href=\"https://www.macintoshrepository.org/\">Visit Macintosh Repository</a></p>"
        "</body></html>";
}

std::string WebEngine::builtinErrorHtml(const std::string& url, const std::string& err) {
    return
        "<html><head><title>Connection Notice</title></head><body>"
        "<h1>Could not load page</h1>"
        "<p><b>URL:</b> " + escapeHtml(url) + "</p>"
        "<p><b>Details:</b> " + escapeHtml(err) + "</p>"
        "<hr>"
        "<p><a href=\"about:home\">Return to MacWeb Start Page</a></p>"
        "</body></html>";
}

std::string WebEngine::evalJsSnippet(const std::string& code, std::string* errorOut) {
    JSRuntime* rt = JS_NewRuntime();
    if (!rt) {
        if (errorOut) *errorOut = "JS_NewRuntime failed";
        return {};
    }
    JS_SetMemoryLimit(rt, 8 * 1024 * 1024);
    JSContext* ctx = JS_NewContext(rt);

    JsExecContext jctx;
    jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
    jctx.consoleLog = &jsConsole_;
    JS_SetInterruptHandler(rt, jsInterruptHandler, &jctx);
    JS_SetContextOpaque(ctx, &jctx);
    setupBrowserGlobals(ctx, currentUrl_, pageTitle_);

    JSValue val = JS_Eval(ctx, code.c_str(), code.size(), "<inline>", JS_EVAL_TYPE_GLOBAL);
    std::string result;
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx);
        const char* err = JS_ToCString(ctx, exc);
        if (errorOut && err) *errorOut = err;
        if (err) JS_FreeCString(ctx, err);
        JS_FreeValue(ctx, exc);
    } else {
        const char* s = JS_ToCString(ctx, val);
        if (s) { result = s; JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, val);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return result;
}

std::string WebEngine::executePageScripts(const std::string& html) {
    jsConsole_.clear();
    if (!jsEnabled_) return html;

    JSRuntime* rt = JS_NewRuntime();
    if (!rt) return html;
    JS_SetMemoryLimit(rt, 8 * 1024 * 1024);
    JSContext* ctx = JS_NewContext(rt);

    JsExecContext jctx;
    jctx.consoleLog = &jsConsole_;
    JS_SetInterruptHandler(rt, jsInterruptHandler, &jctx);
    JS_SetContextOpaque(ctx, &jctx);
    setupBrowserGlobals(ctx, currentUrl_, pageTitle_);

    std::string low = toLowerASCII(html);
    std::string out;
    out.reserve(html.size() + 256);

    size_t pos = 0;
    int scriptsRun = 0;
    while (pos < html.size() && scriptsRun < 24) {
        size_t sStart = low.find("<script", pos);
        if (sStart == std::string::npos) {
            out.append(html, pos, html.size() - pos);
            break;
        }
        out.append(html, pos, sStart - pos);
        size_t tagClose = low.find('>', sStart);
        if (tagClose == std::string::npos) break;
        size_t sEnd = low.find("</script>", tagClose + 1);
        if (sEnd == std::string::npos) break;

        // Only execute inline scripts (skip external src= scripts to keep retro browsing fast & safe)
        std::string openTag = low.substr(sStart, tagClose - sStart);
        if (openTag.find("src=") == std::string::npos) {
            std::string code = html.substr(tagClose + 1, sEnd - (tagClose + 1));
            if (!code.empty() && code.size() < 65536) {
                jctx.writtenHtml.clear();
                jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(120);
                JSValue v = JS_Eval(ctx, code.c_str(), code.size(), "<script>", JS_EVAL_TYPE_GLOBAL);
                if (JS_IsException(v)) {
                    JSValue exc = JS_GetException(ctx);
                    JS_FreeValue(ctx, exc);
                }
                JS_FreeValue(ctx, v);
                if (!jctx.writtenHtml.empty()) {
                    out += jctx.writtenHtml;
                }
                scriptsRun++;
            }
        }
        pos = sEnd + 9;
    }
    if (pos < html.size() && scriptsRun >= 24) {
        out.append(html, pos, html.size() - pos);
    }

    // Read back any updated document.title
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
    if (JS_IsObject(docObj)) {
        JSValue tval = JS_GetPropertyStr(ctx, docObj, "title");
        const char* ts = JS_ToCString(ctx, tval);
        if (ts && *ts) pageTitle_ = ts;
        if (ts) JS_FreeCString(ctx, ts);
        JS_FreeValue(ctx, tval);
    }
    JS_FreeValue(ctx, docObj);
    JS_FreeValue(ctx, global);

    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return out;
}

void WebEngine::loadHtml(const std::string& url, const std::string& html, bool runScripts) {
    currentUrl_ = url;
    pageTitle_ = url;
    scrollY_ = 0;

    std::string processed = sanitizeForClassicView(html);
    if (runScripts && jsEnabled_) {
        processed = executePageScripts(processed);
    }
    currentHtml_ = std::move(processed);
    container_->caption.clear();
    container_->baseUrl = url;
    container_->clickedUrl.clear();

    rebuildDocument(layoutWidth_);
    if (!container_->caption.empty()) pageTitle_ = container_->caption;
    statusText_ = "Done (" + std::to_string(currentHtml_.size() / 1024 + 1) + " KB)" +
                  (jsEnabled_ ? " [JS On]" : " [JS Off]");
}

void WebEngine::rebuildDocument(int width) {
    layoutWidth_ = std::max(160, width);
    container_->clientRect = {0, 0, 260, static_cast<int16_t>(layoutWidth_)};
    doc_ = litehtml::document::createFromString(currentHtml_.c_str(), container_.get(), kMasterCSS);
    if (doc_) {
        doc_->render(layoutWidth_);
        contentHeight_ = doc_->height();
    } else {
        contentHeight_ = 0;
    }
}

void WebEngine::navigate(const std::string& rawUrl, bool addToHistory) {
    std::string url = rawUrl;
    // Trim whitespace
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
    if (url.empty()) return;

    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 && url.rfind("about:", 0) != 0) {
        url = "https://" + url;
    }

    if (addToHistory) {
        if (historyIdx_ + 1 < static_cast<int>(history_.size())) {
            history_.resize(static_cast<size_t>(historyIdx_ + 1));
        }
        history_.push_back(url);
        historyIdx_ = static_cast<int>(history_.size()) - 1;
    }

    currentUrl_ = url;
    if (url == "about:home") {
        loadHtml(url, builtinHomeHtml(), true);
        return;
    }
    if (url == "about:jstest") {
        loadHtml(url, builtinJsTestHtml(), true);
        return;
    }

    // Launch non-blocking background HTTPS GET!
    joinFetchThread();
    {
        std::lock_guard<std::mutex> lk(fetchMutex_);
        fetchReady_ = false;
        fetchRequestedUrl_ = url;
    }
    loading_.store(true);
    statusText_ = "Connecting to " + url + "...";

    fetchThread_ = std::thread([this, url]() {
        HttpResponse resp = HttpClient::get(url, 15);
        std::lock_guard<std::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchReady_ = true;
        loading_.store(false);
    });
}

bool WebEngine::poll() {
    HttpResponse resp;
    std::string reqUrl;
    {
        std::lock_guard<std::mutex> lk(fetchMutex_);
        if (!fetchReady_) return false;
        fetchReady_ = false;
        resp = std::move(fetchResult_);
        reqUrl = fetchRequestedUrl_;
    }

    if (resp.body.empty()) {
        std::string err = resp.error.empty()
            ? ("Empty response (HTTP " + std::to_string(resp.statusCode) + ")")
            : resp.error;
        loadHtml(reqUrl, builtinErrorHtml(reqUrl, err), false);
        statusText_ = "Error: " + err;
        return true;
    }

    std::string effUrl = resp.finalUrl.empty() ? reqUrl : resp.finalUrl;
    if (HttpClient::isMacDownload(effUrl, resp.contentType) && !resp.body.empty()) {
        size_t sl = effUrl.find_last_of('/');
        std::string fname = (sl != std::string::npos && sl + 1 < effUrl.size()) ? effUrl.substr(sl + 1) : "download.bin";
        size_t q = fname.find('?');
        if (q != std::string::npos) fname.resize(q);
        statusText_ = "Downloaded " + fname + " (" + std::to_string(resp.body.size() / 1024) + " KB)";
        if (onDownloadFile) onDownloadFile(fname, resp.body);
        return true;
    }

    loadHtml(effUrl, resp.bodyAsString(), true);
    return true;
}

void WebEngine::goBack() {
    if (canGoBack()) {
        historyIdx_--;
        navigate(history_[historyIdx_], false);
    }
}

void WebEngine::goForward() {
    if (canGoForward()) {
        historyIdx_++;
        navigate(history_[historyIdx_], false);
    }
}

void WebEngine::reload() {
    if (!currentUrl_.empty()) navigate(currentUrl_, false);
}

void WebEngine::scrollBy(int dy) {
    scrollTo(scrollY_ + dy);
}

void WebEngine::scrollTo(int y) {
    int maxScroll = std::max(0, contentHeight_ - container_->clientRect.height());
    scrollY_ = std::clamp(y, 0, maxScroll);
}

void WebEngine::render(const MacRect& viewport, bool drawScrollbar) {
    int sbW = drawScrollbar ? 16 : 0;
    MacRect contentVp = {viewport.top, viewport.left, viewport.bottom,
                         static_cast<int16_t>(std::max<int>(viewport.left + 40, viewport.right - sbW))};
    int vw = std::max(100, contentVp.width());
    int vh = std::max(60, contentVp.height());
    container_->clientRect = {0, 0, static_cast<int16_t>(vh), static_cast<int16_t>(vw)};

    if (!doc_ || std::abs(vw - layoutWidth_) > 4) {
        rebuildDocument(vw);
    }

    GrafState saved = qd_.state();
    // Intersect current clip rect with global content viewport rect
    MacRect gvp = {
        static_cast<int16_t>(contentVp.top + saved.origin.v),
        static_cast<int16_t>(contentVp.left + saved.origin.h),
        static_cast<int16_t>(contentVp.bottom + saved.origin.v),
        static_cast<int16_t>(contentVp.right + saved.origin.h)
    };
    MacRect clip = {
        std::max(saved.clipRect.top, gvp.top),
        std::max(saved.clipRect.left, gvp.left),
        std::min(saved.clipRect.bottom, gvp.bottom),
        std::min(saved.clipRect.right, gvp.right)
    };
    qd_.setClipRect(clip);
    qd_.fillRect(contentVp, QuickDraw::PAT_WHITE);

    if (doc_) {
        container_->originOffsetX = contentVp.left;
        container_->originOffsetY = contentVp.top - scrollY_;
        litehtml::position clipPos(0, scrollY_, vw, vh);
        doc_->draw(0, 0, 0, &clipPos);
    }

    qd_.state() = saved;

    if (drawScrollbar) {
        MacRect sbRect = {viewport.top, contentVp.right, viewport.bottom, viewport.right};
        int maxScroll = std::max(0, contentHeight_ - vh);
        scrollY_ = std::clamp(scrollY_, 0, maxScroll);
        lastGlobalSbRect_ = {
            static_cast<int16_t>(sbRect.top + saved.origin.v),
            static_cast<int16_t>(sbRect.left + saved.origin.h),
            static_cast<int16_t>(sbRect.bottom + saved.origin.v),
            static_cast<int16_t>(sbRect.right + saved.origin.h)
        };
        lastSbPageH_ = vh;
        qd_.drawVScrollBar(sbRect, scrollY_, maxScroll, vh, true);
    }
}

bool WebEngine::handleClick(int vx, int vy, const MacRect& viewport, bool hasScrollbar) {
    if (hasScrollbar) {
        int sbW = 16;
        int contentW = std::max(40, viewport.width() - sbW);
        if (vx >= contentW) {
            int vh = std::max(60, viewport.height());
            int maxScroll = std::max(0, contentHeight_ - vh);
            if (maxScroll <= 0) return false;
            MacRect sbLocal = {0, static_cast<int16_t>(contentW), static_cast<int16_t>(vh),
                               static_cast<int16_t>(viewport.width())};
            auto g = QuickDraw::computeVScrollBar(sbLocal, scrollY_, maxScroll, vh);
            if (g.upBtn.contains(vx, vy)) {
                scrollBy(-32);
            } else if (g.downBtn.contains(vx, vy)) {
                scrollBy(32);
            } else if (!g.thumb.empty() && g.thumb.contains(vx, vy)) {
                draggingScrollbar_ = true;
                sbGrabOffsetY_ = vy - g.thumb.top;
            } else if (vy < g.thumb.top) {
                scrollBy(-std::max(32, vh - 24));
            } else if (vy >= g.thumb.bottom) {
                scrollBy(std::max(32, vh - 24));
            }
            return true;
        }
    }

    if (!doc_) return false;
    container_->clickedUrl.clear();
    litehtml::position::vector redrawBoxes;
    int docX = vx;
    int docY = vy + scrollY_;
    doc_->on_lbutton_down(docX, docY, docX, docY, redrawBoxes);
    doc_->on_lbutton_up(docX, docY, docX, docY, redrawBoxes);

    if (!container_->clickedUrl.empty()) {
        std::string target = HttpClient::resolveUrl(currentUrl_, container_->clickedUrl);
        navigate(target, true);
        return true;
    }
    return false;
}

bool WebEngine::handleScrollbarDrag(int globalY) {
    if (!draggingScrollbar_) return false;
    int maxScroll = std::max(0, contentHeight_ - lastSbPageH_);
    if (maxScroll <= 0) return false;
    auto g = QuickDraw::computeVScrollBar(lastGlobalSbRect_, scrollY_, maxScroll, lastSbPageH_);
    if (g.thumbRange <= 0) return false;
    int desiredTop = std::clamp(globalY - sbGrabOffsetY_, static_cast<int>(g.track.top),
                                static_cast<int>(g.track.top) + g.thumbRange);
    int rel = desiredTop - g.track.top;
    int newScroll = (rel * maxScroll + g.thumbRange / 2) / g.thumbRange;
    scrollTo(newScroll);
    return true;
}

} // namespace mac
