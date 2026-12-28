#include "web_engine.h"
#include "fonts.h"

#include <litehtml.h>
#include <litehtml/render_item.h>
#include <quickjs.h>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include <stb_image.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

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
td, th { display: table-cell; padding: 2px 4px; max-width: 100%; }
table[border] td, th { border: 1px solid #aab0c4; }
th { font-weight: bold; background-color: #e4e8f4; }
img { display: inline-block; max-width: 100%; }
input[type="hidden"] { display: none; }
option, optgroup { display: none; }
input, select, button, textarea { display: inline-block; margin: 2px 3px; vertical-align: middle; border: 0; padding: 0; }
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

struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    bool ready = false;
    bool failed = false;
};

static std::vector<uint8_t> decodeBase64(const std::string& in) {
    static const int8_t kDec[128] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1
    };
    std::vector<uint8_t> out;
    out.reserve((in.size() * 3) / 4);
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (c >= 128) continue;
        int d = kDec[c];
        if (d == -1) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

static bool decodeImageBytes(const uint8_t* data, size_t len, DecodedImage& out) {
    if (!data || len < 8 || len > 4 * 1024 * 1024) return false;
    int w = 0, h = 0, comp = 0;
    unsigned char* pixels = stbi_load_from_memory(data, static_cast<int>(len), &w, &h, &comp, 4);
    if (!pixels || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }
    // Downscale oversized images on decode so RAM & QuickDraw blitting stay snappy on 512x342!
    constexpr int MAX_DIM = 420;
    if (w > MAX_DIM || h > MAX_DIM) {
        double scale = std::min(static_cast<double>(MAX_DIM) / w, static_cast<double>(MAX_DIM) / h);
        int nw = std::max(1, static_cast<int>(w * scale));
        int nh = std::max(1, static_cast<int>(h * scale));
        out.width = nw;
        out.height = nh;
        out.rgba.resize(static_cast<size_t>(nw * nh * 4));
        for (int dy = 0; dy < nh; ++dy) {
            int sy = (dy * h) / nh;
            for (int dx = 0; dx < nw; ++dx) {
                int sx = (dx * w) / nw;
                const unsigned char* sp = pixels + (sy * w + sx) * 4;
                uint8_t* dp = out.rgba.data() + (dy * nw + dx) * 4;
                dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = sp[3];
            }
        }
    } else {
        out.width = w;
        out.height = h;
        out.rgba.assign(pixels, pixels + static_cast<size_t>(w * h * 4));
    }
    stbi_image_free(pixels);
    out.ready = true;
    out.failed = false;
    return true;
}

} // namespace

class QuickDrawHtmlContainer;

static std::string percentEncodeQuery(const std::string& in) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(in.size() + 16);
    for (unsigned char c : in) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

// Native Classic Mac HTML Form Control (<input>, <button>, <textarea>, <select>) rendered inside litehtml!
class FormControlElement : public litehtml::html_tag {
public:
    enum class Kind { Hidden, Text, Password, Textarea, Submit, Reset, Button, Checkbox, Radio, Select };

    struct SelectOption {
        std::string value;
        std::string label;
    };

    FormControlElement(const std::shared_ptr<litehtml::document>& doc,
                       QuickDrawHtmlContainer* owner,
                       const std::string& tagName)
        : litehtml::html_tag(doc), owner_(owner), tagName_(tagName) {
        m_css.set_display(litehtml::display_inline_block);
    }

    Kind kind = Kind::Text;
    std::string ctrlName;
    std::string value;
    std::string defaultValue;
    std::string placeholder;
    bool checked = false;
    bool defaultChecked = false;
    int sizeAttr = 24;
    int colsAttr = 32;
    int rowsAttr = 3;
    size_t cursor = 0;
    bool focused = false;
    std::vector<SelectOption> options;
    int selectedIdx = 0;
    int defaultSelectedIdx = 0;
    bool optionsParsed = false;
    litehtml::position lastDocPos{0, 0, 0, 0};

    bool is_replaced() const override { return true; }

    static std::string cleanOptionText(const std::string& raw) {
        std::string clean;
        clean.reserve(raw.size());
        bool prevSp = true;
        for (size_t i = 0; i < raw.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(raw[i]);
            // Map UTF-8 triangle arrows (e.g. Macintosh Repository Ascending/Descending ▲/▼) to ASCII
            if (c == 0xE2 && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x96) {
                unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
                if (b2 == 0xB2 || b2 == 0xB3) { clean.push_back('^'); prevSp = false; i += 2; continue; }
                if (b2 == 0xBC || b2 == 0xBD) { clean.push_back('v'); prevSp = false; i += 2; continue; }
            }
            if (std::isspace(c)) {
                if (!prevSp) { clean.push_back(' '); prevSp = true; }
            } else if (c >= 32 && c < 127) {
                clean.push_back(static_cast<char>(c));
                prevSp = false;
            }
        }
        while (!clean.empty() && clean.back() == ' ') clean.pop_back();
        return clean;
    }

    void collectSelectOptions(const std::shared_ptr<litehtml::element>& parent) {
        auto* tag = dynamic_cast<litehtml::html_tag*>(parent.get());
        if (!tag) return;
        for (const auto& ch : tag->children()) {
            if (!ch) continue;
            const char* tn = ch->get_tagName();
            std::string low = tn ? toLowerASCII(tn) : "";
            if (low == "option") {
                litehtml::string txt;
                ch->get_text(txt);
                std::string lbl = cleanOptionText(txt);
                const char* valAttr = ch->get_attr("value");
                std::string val = valAttr ? std::string(valAttr) : lbl;
                if (lbl.empty()) lbl = val;
                int idx = static_cast<int>(options.size());
                options.push_back({val, lbl});
                if (ch->get_attr("selected") != nullptr) {
                    selectedIdx = idx;
                    defaultSelectedIdx = idx;
                }
            } else if (low == "optgroup") {
                collectSelectOptions(ch);
            }
        }
    }

    void ensureSelectOptions() {
        if (optionsParsed || kind != Kind::Select) return;
        optionsParsed = true;
        options.clear();
        selectedIdx = 0;
        defaultSelectedIdx = 0;
        collectSelectOptions(shared_from_this());
        if (!options.empty()) {
            selectedIdx = std::clamp(selectedIdx, 0, static_cast<int>(options.size()) - 1);
            defaultSelectedIdx = selectedIdx;
            value = options[selectedIdx].value;
            defaultValue = value;
        }
    }

    std::string effectiveSelectLabel() {
        ensureSelectOptions();
        if (selectedIdx >= 0 && selectedIdx < static_cast<int>(options.size())) {
            return options[selectedIdx].label;
        }
        return "(Select)";
    }

    std::string longestSelectLabel() {
        ensureSelectOptions();
        std::string best = "(Select)";
        int bestW = BitmapFonts::stringWidth(FONT_GENEVA, best);
        for (const auto& opt : options) {
            int w = BitmapFonts::stringWidth(FONT_GENEVA, opt.label);
            if (w > bestW) { bestW = w; best = opt.label; }
        }
        return best;
    }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        const char* nm = get_attr("name");
        if (nm) ctrlName = nm;
        const char* ph = get_attr("placeholder");
        if (ph) placeholder = ph;
        else {
            const char* ti = get_attr("title");
            if (ti && tagName_ == "input") placeholder = ti;
        }
        const char* val = get_attr("value");
        if (val) { value = val; defaultValue = val; }
        const char* sz = get_attr("size");
        if (sz) { try { sizeAttr = std::clamp(std::stoi(sz), 4, 80); } catch (...) {} }
        const char* cl = get_attr("cols");
        if (cl) { try { colsAttr = std::clamp(std::stoi(cl), 8, 80); } catch (...) {} }
        const char* rw = get_attr("rows");
        if (rw) { try { rowsAttr = std::clamp(std::stoi(rw), 2, 12); } catch (...) {} }
        checked = defaultChecked = (get_attr("checked") != nullptr);

        if (tagName_ == "select") {
            kind = Kind::Select;
        } else if (tagName_ == "textarea") {
            kind = Kind::Textarea;
        } else if (tagName_ == "button") {
            std::string t = toLowerASCII(get_attr("type", "submit"));
            if (t == "reset") kind = Kind::Reset;
            else if (t == "button") kind = Kind::Button;
            else kind = Kind::Submit;
        } else {
            std::string t = toLowerASCII(get_attr("type", "text"));
            if (t == "hidden") kind = Kind::Hidden;
            else if (t == "submit" || t == "image") kind = Kind::Submit;
            else if (t == "reset") kind = Kind::Reset;
            else if (t == "button") kind = Kind::Button;
            else if (t == "password") kind = Kind::Password;
            else if (t == "checkbox") kind = Kind::Checkbox;
            else if (t == "radio") kind = Kind::Radio;
            else kind = Kind::Text;
        }
        cursor = value.size();
    }

    void compute_styles(bool recursive = true) override {
        litehtml::html_tag::compute_styles(recursive);
        if (kind == Kind::Hidden) {
            m_css.set_display(litehtml::display_none);
        } else if (m_css.get_display() == litehtml::display_inline) {
            // Replaced form controls with `style="display:inline"` (e.g. Macintosh Repository <select>)
            // must lay out as atomic inline-block boxes per HTML/CSS spec!
            m_css.set_display(litehtml::display_inline_block);
        }
    }

    std::string effectiveButtonLabel() {
        if (!value.empty()) return value;
        const char* alt = get_attr("alt");
        if (alt && *alt) return alt;
        if (tagName_ == "button") {
            litehtml::string txt;
            get_text(txt);
            // Collapse whitespace
            std::string clean;
            bool prevSp = true;
            for (char c : txt) {
                if (std::isspace(static_cast<unsigned char>(c))) {
                    if (!prevSp) { clean.push_back(' '); prevSp = true; }
                } else {
                    clean.push_back(c);
                    prevSp = false;
                }
            }
            while (!clean.empty() && clean.back() == ' ') clean.pop_back();
            if (!clean.empty()) return clean;
        }
        if (kind == Kind::Reset) return "Reset";
        if (kind == Kind::Button) return "Button";
        return "Submit";
    }

    // Map HTML control kind -> framework-neutral widget kind (used by IWidgetFramework adapters)
    WidgetControlKind widgetKind() const {
        switch (kind) {
            case Kind::Password: return WidgetControlKind::PasswordField;
            case Kind::Textarea: return WidgetControlKind::TextArea;
            case Kind::Submit:   return WidgetControlKind::DefaultButton;
            case Kind::Reset:
            case Kind::Button:   return WidgetControlKind::PushButton;
            case Kind::Checkbox: return WidgetControlKind::Checkbox;
            case Kind::Radio:    return WidgetControlKind::RadioButton;
            case Kind::Select:   return WidgetControlKind::PopupSelect;
            default:             return WidgetControlKind::TextField;
        }
    }

    bool isTextEditable() const {
        return kind == Kind::Text || kind == Kind::Password || kind == Kind::Textarea;
    }

    // Measurement is delegated to the active widget framework (defined after the container)
    void get_content_size(litehtml::size& sz, int max_width) override;

    std::shared_ptr<litehtml::render_item> create_render_item(const std::shared_ptr<litehtml::render_item>& parent_ri) override;

    // Suppress site CSS background/borders so native Classic Mac chrome stays crisp
    void draw_background(litehtml::uint_ptr, int, int, const litehtml::position*,
                         const std::shared_ptr<litehtml::render_item>&) override {}

    void draw(litehtml::uint_ptr hdc, int x, int y, const litehtml::position* clip,
              const std::shared_ptr<litehtml::render_item>& ri) override;

    litehtml::string dump_get_name() override { return tagName_; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
    std::string tagName_;
};

// Custom render_item for form controls: respects CSS width/height independently
// (unlike render_item_image, which aspect-ratio-stretches controls when only one axis is styled).
class FormControlRenderItem : public litehtml::render_item {
public:
    explicit FormControlRenderItem(std::shared_ptr<litehtml::element> src_el)
        : litehtml::render_item(std::move(src_el)) {}

    std::shared_ptr<litehtml::render_item> clone() override {
        return std::make_shared<FormControlRenderItem>(src_el());
    }

protected:
    int _render(int x, int y, const litehtml::containing_block_context& cbc,
                litehtml::formatting_context*, bool) override {
        int parentW = std::max(40, static_cast<int>(cbc.width));
        calc_outlines(parentW);
        m_pos.move_to(x, y);

        auto doc = src_el()->get_document();
        litehtml::size nat{0, 0};
        src_el()->get_content_size(nat, parentW);
        if (nat.width == 0 && nat.height == 0) {
            m_pos.width = 0;
            m_pos.height = 0;
            return 0;
        }

        const auto& css = src_el()->css();
        int w = nat.width;
        int h = nat.height;

        if (!css.get_width().is_predefined()) {
            int cw = static_cast<int>(css.get_width().calc_percent(parentW));
            if (cw > 0) w = std::clamp(cw, 24, std::max(40, parentW - 8));
        }
        if (!css.get_max_width().is_predefined()) {
            int mw = doc->to_pixels(css.get_max_width(), css.get_font_size(), parentW);
            if (mw > 0 && w > mw) w = mw;
        }
        if (!css.get_height().is_predefined()) {
            int cbH = (cbc.height.type == litehtml::containing_block_context::cbc_value_type_auto)
                          ? 0
                          : std::max(0, static_cast<int>(cbc.height));
            int ch = doc->to_pixels(css.get_height(), css.get_font_size(), cbH);
            if (ch > 0) {
                int maxH = (nat.height >= 36) ? 160 : 28;
                int minH = (nat.height <= 16) ? 12 : 20;
                h = std::clamp(ch, minH, maxH);
            }
        }

        auto* fce = dynamic_cast<FormControlElement*>(src_el().get());
        if (fce && (fce->kind == FormControlElement::Kind::Submit ||
                    fce->kind == FormControlElement::Kind::Reset ||
                    fce->kind == FormControlElement::Kind::Button)) {
            w = std::max(w, nat.width);
        }

        m_pos.width  = w;
        m_pos.height = h;
        src_el()->css_w().set_line_height(height());

        m_pos.x += content_offset_left();
        m_pos.y += content_offset_top();
        return m_pos.width + content_offset_left() + content_offset_right();
    }
};

std::shared_ptr<litehtml::render_item> FormControlElement::create_render_item(
    const std::shared_ptr<litehtml::render_item>&) {
    return std::make_shared<FormControlRenderItem>(shared_from_this());
}

// =========================================================================
// litehtml::document_container backed directly by ClassicMac QuickDraw!
// =========================================================================

class QuickDrawHtmlContainer : public litehtml::document_container {
public:
    explicit QuickDrawHtmlContainer(QuickDraw& qd) : qd_(qd) {}

    QuickDraw& qd() { return qd_; }

    MacRect clientRect = {0, 0, 220, 420};
    int originOffsetX = 0;
    int originOffsetY = 0;
    std::string caption;
    std::string baseUrl;
    std::string clickedUrl;

    std::vector<std::weak_ptr<FormControlElement>> formControls;
    std::weak_ptr<FormControlElement> focusedControl;
    std::weak_ptr<FormControlElement> openSelect;
    int openSelectScroll = 0;
    MacRect openSelectMenuVpRect{0, 0, 0, 0};
    int openSelectVisibleRows = 0;
    bool openSelectHasTopArrow = false;
    bool openSelectHasBotArrow = false;
    const IWidgetFramework* widgets = nullptr; // Active pluggable widget framework (owned by WebEngine)

    mutable sync::mutex imgMutex;
    std::unordered_map<std::string, DecodedImage> imgCache;
    std::function<void(const std::string&)> onRequestImage;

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

    std::string resolveImgUrl(const char* src, const char* baseurl) const {
        if (!src || !*src) return {};
        std::string b = (baseurl && *baseurl) ? baseurl : baseUrl;
        return HttpClient::resolveUrl(b, src);
    }

    void load_image(const char* src, const char* baseurl, bool) override {
        std::string url = resolveImgUrl(src, baseurl);
        if (url.empty()) return;

        // Skip SVG icons (stb_image decodes raster formats: PNG, JPEG, GIF, BMP, TGA, PNM)
        std::string low = toLowerASCII(url);
        if (low.find(".svg") != std::string::npos && low.rfind("data:image/png", 0) != 0) return;

        {
            sync::lock_guard<sync::mutex> lk(imgMutex);
            if (imgCache.find(url) != imgCache.end()) return;
            if (imgCache.size() > 160) imgCache.clear();
            imgCache[url] = DecodedImage{};
        }

        // Inline data:image/...;base64,... URIs decode immediately offline!
        if (url.rfind("data:image/", 0) == 0) {
            size_t b64 = url.find(";base64,");
            if (b64 != std::string::npos) {
                std::vector<uint8_t> raw = decodeBase64(url.substr(b64 + 8));
                DecodedImage img;
                if (decodeImageBytes(raw.data(), raw.size(), img)) {
                    sync::lock_guard<sync::mutex> lk(imgMutex);
                    imgCache[url] = std::move(img);
                    return;
                }
            }
            sync::lock_guard<sync::mutex> lk(imgMutex);
            imgCache[url].failed = true;
            return;
        }

        if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) {
            if (onRequestImage) onRequestImage(url);
        }
    }

    void get_image_size(const char* src, const char* baseurl, litehtml::size& sz) override {
        sz.width = 0;
        sz.height = 0;
        std::string url = resolveImgUrl(src, baseurl);
        if (url.empty()) return;

        sync::lock_guard<sync::mutex> lk(imgMutex);
        auto it = imgCache.find(url);
        if (it == imgCache.end() || !it->second.ready || it->second.width <= 0 || it->second.height <= 0) {
            return;
        }
        int w = it->second.width;
        int h = it->second.height;
        int maxW = std::max(80, clientRect.width() - 16);
        if (w > maxW) {
            h = std::max(1, (h * maxW) / w);
            w = maxW;
        }
        sz.width = w;
        sz.height = h;
    }

    void draw_background(litehtml::uint_ptr, const std::vector<litehtml::background_paint>& bg) override {
        if (bg.empty()) return;
        const auto& last = bg.back();
        if (last.color.alpha >= 128) {
            MacRect r = {
                static_cast<int16_t>(originOffsetY + last.border_box.y),
                static_cast<int16_t>(originOffsetX + last.border_box.x),
                static_cast<int16_t>(originOffsetY + last.border_box.y + last.border_box.height),
                static_cast<int16_t>(originOffsetX + last.border_box.x + last.border_box.width)
            };
            if (!r.empty()) {
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(r, {last.color.red, last.color.green, last.color.blue});
                } else {
                    int lum = (last.color.red * 3 + last.color.green * 6 + last.color.blue) / 10;
                    if (lum < 90) qd_.fillRect(r, QuickDraw::PAT_BLACK);
                    else if (lum < 210) qd_.fillRect(r, QuickDraw::PAT_LTGRAY);
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                }
            }
        }

        // Draw decoded <img> elements (litehtml invokes draw_background with no_repeat + image_size)
        for (auto it = bg.rbegin(); it != bg.rend(); ++it) {
            if (it->image.empty()) continue;
            if (it->repeat != litehtml::background_repeat_no_repeat) continue;
            int dstW = it->image_size.width;
            int dstH = it->image_size.height;
            if (dstW <= 0 || dstH <= 0) continue;

            std::string url = resolveImgUrl(it->image.c_str(), it->baseurl.c_str());
            DecodedImage snap;
            {
                sync::lock_guard<sync::mutex> lk(imgMutex);
                auto found = imgCache.find(url);
                if (found == imgCache.end() || !found->second.ready || found->second.rgba.empty()) continue;
                snap = found->second;
            }

            // Convert local coords -> global framebuffer coords & intersect with QuickDraw clipRect
            const GrafState& st = qd_.state();
            int gx0 = st.origin.h + originOffsetX + it->position_x;
            int gy0 = st.origin.v + originOffsetY + it->position_y;
            int cx0 = std::max<int>(gx0, st.clipRect.left);
            int cy0 = std::max<int>(gy0, st.clipRect.top);
            int cx1 = std::min<int>(gx0 + dstW, st.clipRect.right);
            int cy1 = std::min<int>(gy0 + dstH, st.clipRect.bottom);
            if (cx0 >= cx1 || cy0 >= cy1) continue;

            // 4x4 Bayer ordered dithering matrix for crisp 1-bit Classic Mac monochrome images!
            static const uint8_t kBayer4x4[4][4] = {
                {  8, 136,  40, 168},
                {200,  72, 232, 104},
                { 56, 184,  24, 152},
                {248, 120, 216,  88}
            };

            bool color = qd_.colorMode();
            int sw = snap.width;
            int sh = snap.height;
            const uint8_t* rgba = snap.rgba.data();

            for (int gy = cy0; gy < cy1; ++gy) {
                int sy = ((gy - gy0) * sh) / dstH;
                if (sy < 0) sy = 0;
                if (sy >= sh) sy = sh - 1;
                for (int gx = cx0; gx < cx1; ++gx) {
                    int sx = ((gx - gx0) * sw) / dstW;
                    if (sx < 0) sx = 0;
                    if (sx >= sw) sx = sw - 1;
                    const uint8_t* p = rgba + (sy * sw + sx) * 4;
                    uint8_t a = p[3];
                    if (a < 64) continue; // Transparent pixel
                    uint8_t r = p[0], g = p[1], b = p[2];
                    if (a < 250) {
                        // Alpha composite over white page background
                        r = static_cast<uint8_t>((r * a + 255 * (255 - a)) / 255);
                        g = static_cast<uint8_t>((g * a + 255 * (255 - a)) / 255);
                        b = static_cast<uint8_t>((b * a + 255 * (255 - a)) / 255);
                    }
                    if (color) {
                        qd_.setPixelRGBGlobal(gx, gy, {r, g, b});
                    } else {
                        int lum = (r * 77 + g * 150 + b * 29) >> 8;
                        bool black = (lum < kBayer4x4[gy & 3][gx & 3]);
                        qd_.setPixelGlobal(gx, gy, black);
                    }
                }
            }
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

    litehtml::element::ptr create_element(const char* tag_name, const litehtml::string_map&,
                                          const std::shared_ptr<litehtml::document>& doc) override {
        if (!tag_name) return nullptr;
        std::string t = toLowerASCII(tag_name);
        if (t == "input" || t == "button" || t == "textarea" || t == "select") {
            auto el = std::make_shared<FormControlElement>(doc, this, t);
            formControls.push_back(el);
            return el;
        }
        return nullptr;
    }

    void get_media_features(litehtml::media_features& media) const override {
        media.type = litehtml::media_type_screen;
        media.width = clientRect.width();
        media.height = clientRect.height();
        media.device_width = qd_.screenWidth();
        media.device_height = qd_.screenHeight();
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

void FormControlElement::get_content_size(litehtml::size& sz, int max_width) {
    if (kind == Kind::Hidden) {
        sz.width = 0;
        sz.height = 0;
        return;
    }
    if (kind == Kind::Textarea && value.empty()) {
        litehtml::string txt;
        get_text(txt);
        if (!txt.empty()) { value = txt; defaultValue = txt; cursor = value.size(); }
    }
    std::string label;
    if (kind == Kind::Submit || kind == Kind::Reset || kind == Kind::Button) {
        label = effectiveButtonLabel();
    } else if (kind == Kind::Select) {
        label = longestSelectLabel();
    }
    int cols = (kind == Kind::Textarea) ? colsAttr : sizeAttr;
    int w = 0, h = 0;
    if (owner_ && owner_->widgets) {
        owner_->widgets->measureControl(widgetKind(), label, cols, rowsAttr, max_width, w, h);
    } else {
        MacToolboxWidgetAdapter fallback;
        fallback.measureControl(widgetKind(), label, cols, rowsAttr, max_width, w, h);
    }
    sz.width = w;
    sz.height = h;
}

void FormControlElement::draw(litehtml::uint_ptr, int x, int y, const litehtml::position* clip,
                              const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || kind == Kind::Hidden) return;
    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    lastDocPos = pos;
    if (clip && !pos.does_intersect(clip)) return;
    if (pos.width <= 0 || pos.height <= 0) return;

    QuickDraw& qd = owner_->qd();
    GrafState saved = qd.state();
    qd.penNormal();

    int lx = owner_->originOffsetX + pos.x;
    int ly = owner_->originOffsetY + pos.y;
    int w = std::max(14, pos.width);
    int h = std::max(14, pos.height);
    MacRect r = {static_cast<int16_t>(ly), static_cast<int16_t>(lx),
                 static_cast<int16_t>(ly + h), static_cast<int16_t>(lx + w)};

    // Delegate painting to the active pluggable widget framework adapter
    WidgetPaintState st;
    st.bounds = r;
    st.kind = widgetKind();
    if (kind == Kind::Submit || kind == Kind::Reset || kind == Kind::Button) {
        st.text = effectiveButtonLabel();
    } else if (kind == Kind::Select) {
        st.text = effectiveSelectLabel();
    } else {
        st.text = value;
    }
    st.placeholder = placeholder;
    st.cursorPos = cursor;
    st.focused = focused;
    st.checked = checked;
    if (owner_->widgets) {
        owner_->widgets->drawControl(qd, st);
    } else {
        MacToolboxWidgetAdapter fallback;
        fallback.drawControl(qd, st);
    }
    qd.state() = saved;
}

// =========================================================================
// Embedded QuickJS DOM Sandbox Bridge
// =========================================================================

namespace {

struct JsExecContext {
    std::chrono::steady_clock::time_point deadline;
    std::string writtenHtml;
    std::string newTitle;
    std::string pageUrl;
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

static JSValue jsGetCookie(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    std::string hdr = (jctx && !jctx->pageUrl.empty()) ? HttpClient::cookieHeaderForUrl(jctx->pageUrl) : std::string();
    return JS_NewString(ctx, hdr.c_str());
}

static JSValue jsSetCookie(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (jctx && !jctx->pageUrl.empty() && argc >= 1) {
        const char* s = JS_ToCString(ctx, argv[0]);
        if (s) {
            HttpClient::storeSetCookie(jctx->pageUrl, s);
            JS_FreeCString(ctx, s);
        }
    }
    return JS_UNDEFINED;
}

static void setupBrowserGlobals(JSContext* ctx, const std::string& url, const std::string& title) {
    if (auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx))) {
        jctx->pageUrl = url;
    }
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
    JSAtom cookieAtom = JS_NewAtom(ctx, "cookie");
    JS_DefinePropertyGetSet(ctx, doc, cookieAtom,
                            JS_NewCFunction(ctx, jsGetCookie, "get cookie", 0),
                            JS_NewCFunction(ctx, jsSetCookie, "set cookie", 1),
                            JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE);
    JS_FreeAtom(ctx, cookieAtom);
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
    : qd_(qd),
      widgetFw_(createDefaultWidgetFramework()),
      container_(std::make_unique<QuickDrawHtmlContainer>(qd)) {
    container_->widgets = widgetFw_.get();
    container_->onRequestImage = [this](const std::string& url) {
        enqueueImageFetch(url);
    };
    startImageWorker();
    navigate("about:home", true);
}

WebEngine::~WebEngine() {
    joinFetchThread();
    stopImageWorker();
}

void WebEngine::startImageWorker() {
    imgStop_.store(false);
#if defined(MACWEB_NO_THREADS)
    // No background worker on Classic Mac OS: poll() drains imgQueue_ synchronously.
}

void WebEngine::processOneImageJobSync() {
    if (imgQueue_.empty()) return;
    ImageJob job = std::move(imgQueue_.front());
    imgQueue_.pop_front();
    if (job.generation != pageGen_.load()) return;
    HttpResponse resp = HttpClient::get(job.url, 8);
    DecodedImage img;
    bool ok = resp.ok && !resp.body.empty() &&
              decodeImageBytes(resp.body.data(), resp.body.size(), img);
    if (ok) {
        container_->imgCache[job.url] = std::move(img);
        imagesDirty_.store(true);
    } else {
        container_->imgCache[job.url].failed = true;
    }
}
#else
    imgWorker_ = std::thread([this]() {
        while (!imgStop_.load()) {
            ImageJob job;
            {
                sync::unique_lock<sync::mutex> lk(imgQueueMutex_);
                imgQueueCv_.wait(lk, [this]() { return imgStop_.load() || !imgQueue_.empty(); });
                if (imgStop_.load()) break;
                job = std::move(imgQueue_.front());
                imgQueue_.pop_front();
                imgInFlight_.fetch_add(1);
            }

            if (job.generation == pageGen_.load()) {
                HttpResponse resp = HttpClient::get(job.url, 8);
                DecodedImage img;
                bool ok = resp.ok && !resp.body.empty() &&
                          decodeImageBytes(resp.body.data(), resp.body.size(), img);
                {
                    sync::lock_guard<sync::mutex> lk(container_->imgMutex);
                    if (ok) {
                        container_->imgCache[job.url] = std::move(img);
                        imagesDirty_.store(true);
                    } else {
                        container_->imgCache[job.url].failed = true;
                    }
                }
            }
            imgInFlight_.fetch_sub(1);
        }
    });
}
#endif

void WebEngine::stopImageWorker() {
    imgStop_.store(true);
    imgQueueCv_.notify_all();
#if !defined(MACWEB_NO_THREADS)
    if (imgWorker_.joinable()) imgWorker_.join();
#endif
}

void WebEngine::enqueueImageFetch(const std::string& resolvedUrl) {
    if (pageQueuedImages_ >= 80) return; // Cap per-page image fetches so retro browsing stays fast
    pageQueuedImages_++;
    {
        sync::lock_guard<sync::mutex> lk(imgQueueMutex_);
        imgQueue_.push_back({resolvedUrl, pageGen_.load()});
    }
    imgQueueCv_.notify_one();
}

void WebEngine::waitForImages(int maxMs) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxMs);
    while (std::chrono::steady_clock::now() < deadline) {
        bool idle = false;
        {
            sync::lock_guard<sync::mutex> lk(imgQueueMutex_);
            idle = imgQueue_.empty() && imgInFlight_.load() == 0;
        }
        poll();
        if (idle) break;
#if !defined(MACWEB_NO_THREADS)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
#endif
    }
    poll();
}

int WebEngine::loadedImageCount() const {
    sync::lock_guard<sync::mutex> lk(container_->imgMutex);
    int n = 0;
    for (const auto& kv : container_->imgCache) {
        if (kv.second.ready) n++;
    }
    return n;
}

void WebEngine::joinFetchThread() {
#if !defined(MACWEB_NO_THREADS)
    if (fetchThread_.joinable()) {
        fetchThread_.join();
    }
#endif
}

void WebEngine::setWidgetFramework(std::unique_ptr<IWidgetFramework> fw) {
    if (!fw) return;
    widgetFw_ = std::move(fw);
    container_->widgets = widgetFw_.get();
    // Different frameworks measure controls differently -> relayout
    if (doc_) rebuildDocument(layoutWidth_);
}

void WebEngine::setWidgetBackend(MacWebWidgetBackend kind) {
    setWidgetFramework(createWidgetFramework(kind));
}

const IWidgetFramework& WebEngine::widgetFramework() const {
    return *widgetFw_;
}

MacWebBuildInfo WebEngine::buildInfo() const {
    MacWebBuildInfo info;
    info.proxyUrl = HttpClient::proxyUrl();
    info.activeWidgetBackend = widgetFw_ ? widgetFw_->backendName() : MACWEB_WIDGET_DEFAULT_NAME;
    return info;
}

std::string WebEngine::builtinVersionHtml(const MacWebBuildInfo& info) {
    std::string proxyRow;
#if MACWEB_NETWORK_MODE == MACWEB_NET_MODE_PROXY
    proxyRow = "<tr><th>Proxy URL</th><td>" + escapeHtml(info.proxyUrl) + "</td></tr>";
#endif
    return
        "<html><head><title>About MacWeb</title></head><body>"
        "<h1>About MacWeb " + escapeHtml(info.version) + "</h1>"
        "<table border=\"1\">"
        "<tr><th>Build network mode</th><td>" + escapeHtml(info.modeDetailLabel()) + "</td></tr>"
        + proxyRow +
        "<tr><th>Widget framework</th><td>" + escapeHtml(info.activeWidgetBackend) + "</td></tr>"
        "<tr><th>Target</th><td>" + escapeHtml(info.targetArch) + "</td></tr>"
        "</table>"
        "<h2>Which version am I running?</h2>"
        "<ul>"
        "<li><b>Mode 1 (Proxy)</b>: built with <code>-DMACWEB_NETWORK_MODE=PROXY</code>. "
        "All traffic goes as plain HTTP through a companion proxy (zero on-device TLS).</li>"
        "<li><b>Mode 3 (Standalone TLS)</b>: built with <code>-DMACWEB_NETWORK_MODE=STANDALONE</code>. "
        "Connects straight to HTTPS sites and performs TLS on-device (WinHTTP, libcurl, or Open Transport + mbedTLS on PowerPC).</li>"
        "</ul>"
        "<p>The window title, the status bar, and <code>--version</code> also show this build's mode.</p>"
        "<p><a href=\"about:home\">Back to Start Page</a></p>"
        "</body></html>";
}

std::string WebEngine::builtinHomeHtml(const MacWebBuildInfo& info) {
    return
        "<html><head><title>MacWeb 7.5 - Start Page</title></head><body>"
        "<h1>MacWeb 7.5 (litehtml + QuickJS)</h1>"
        "<p>Built-in Mac OS 7.5.5 Web Browser running <b>litehtml</b> (HTML/CSS) "
        "+ embedded <b>QuickJS</b> JavaScript engine.</p>"
        "<p><b>" + escapeHtml(info.modeShortLabel()) + "</b> | Widgets: " +
        escapeHtml(info.activeWidgetBackend) + " | <a href=\"about:version\">About this build</a></p>"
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

void WebEngine::runElementEventJs(const std::string& code, const std::string& elValue, int selectedIndex) {
    if (code.empty() || !jsEnabled_) return;
    JSRuntime* rt = JS_NewRuntime();
    if (!rt) return;
    JS_SetMemoryLimit(rt, 8 * 1024 * 1024);
    JSContext* ctx = JS_NewContext(rt);

    JsExecContext jctx;
    jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
    jctx.consoleLog = &jsConsole_;
    JS_SetInterruptHandler(rt, jsInterruptHandler, &jctx);
    JS_SetContextOpaque(ctx, &jctx);
    setupBrowserGlobals(ctx, currentUrl_, pageTitle_);

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue elObj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, elObj, "value", JS_NewString(ctx, elValue.c_str()));
    JS_SetPropertyStr(ctx, elObj, "selectedIndex", JS_NewInt32(ctx, selectedIndex));
    JS_SetPropertyStr(ctx, global, "__macweb_el", elObj);

    std::string wrapped = "(function(){ " + code + " }).call(__macweb_el);";
    JSValue v = JS_Eval(ctx, wrapped.c_str(), wrapped.size(), "<event>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) {
        JSValue exc = JS_GetException(ctx);
        JS_FreeValue(ctx, exc);
    }
    JS_FreeValue(ctx, v);

    // Check if handler navigated via `window.location = '...'` or `window.location.href = '...'`!
    std::string nextUrl;
    JSValue locVal = JS_GetPropertyStr(ctx, global, "location");
    if (JS_IsString(locVal)) {
        const char* s = JS_ToCString(ctx, locVal);
        if (s && *s && currentUrl_ != s) nextUrl = s;
        if (s) JS_FreeCString(ctx, s);
    } else if (JS_IsObject(locVal)) {
        JSValue hrefVal = JS_GetPropertyStr(ctx, locVal, "href");
        if (JS_IsString(hrefVal)) {
            const char* s = JS_ToCString(ctx, hrefVal);
            if (s && *s && currentUrl_ != s) nextUrl = s;
            if (s) JS_FreeCString(ctx, s);
        }
        JS_FreeValue(ctx, hrefVal);
    }
    JS_FreeValue(ctx, locVal);
    JS_FreeValue(ctx, global);

    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);

    if (!nextUrl.empty()) {
        std::string resolved = HttpClient::resolveUrl(currentUrl_, nextUrl);
        navigate(resolved, true);
    }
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

    // Advance page generation & drop queued images from the previous page
    pageGen_.fetch_add(1);
    pageQueuedImages_ = 0;
    {
        sync::lock_guard<sync::mutex> lk(imgQueueMutex_);
        imgQueue_.clear();
    }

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
                  (jsEnabled_ ? " [JS On]" : " [JS Off]") +
                  (HttpClient::networkMode() == MacWebNetMode::Proxy ? " [Mode 1]" : " [Mode 3]");
}

void WebEngine::rebuildDocument(int width) {
    layoutWidth_ = std::max(160, width);
    container_->clientRect = {0, 0, 260, static_cast<int16_t>(layoutWidth_)};
    container_->formControls.clear();
    container_->focusedControl.reset();
    container_->openSelect.reset();
    container_->openSelectScroll = 0;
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
        loadHtml(url, builtinHomeHtml(buildInfo()), true);
        return;
    }
    if (url == "about:version" || url == "about:macweb") {
        loadHtml(url, builtinVersionHtml(buildInfo()), false);
        return;
    }
    if (url == "about:jstest") {
        loadHtml(url, builtinJsTestHtml(), true);
        return;
    }
    if (url.rfind("about:", 0) == 0) {
        loadHtml(url, "<html><head><title>" + escapeHtml(url) + "</title></head><body>"
                      "<h1>" + escapeHtml(url) + "</h1><p><a href=\"about:home\">Home</a></p></body></html>", false);
        return;
    }

    // Launch non-blocking background HTTP/HTTPS GET!
    joinFetchThread();
    {
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchReady_ = false;
        fetchRequestedUrl_ = url;
        fetchPostBody_.clear();
        fetchIsPost_ = false;
    }
    loading_.store(true);
    statusText_ = "Connecting to " + url + "...";

#if defined(MACWEB_NO_THREADS)
    // Classic Mac OS: the blocking request runs on the next poll()
#else
    fetchThread_ = std::thread([this, url]() {
        HttpResponse resp = HttpClient::get(url, 15);
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchReady_ = true;
        loading_.store(false);
    });
#endif
}

void WebEngine::navigatePost(const std::string& rawUrl, const std::string& formBody, bool addToHistory) {
    std::string url = rawUrl;
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
    if (url.empty()) return;

    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 && url.rfind("about:", 0) != 0) {
        url = "https://" + url;
    }

    lastPostBody_ = formBody;
    if (addToHistory) {
        if (historyIdx_ + 1 < static_cast<int>(history_.size())) {
            history_.resize(static_cast<size_t>(historyIdx_ + 1));
        }
        history_.push_back(url);
        historyIdx_ = static_cast<int>(history_.size()) - 1;
    }

    currentUrl_ = url;
    if (url.rfind("about:", 0) == 0) {
        loadHtml(url, "<html><head><title>POST " + escapeHtml(url) + "</title></head><body>"
                      "<h1>POST " + escapeHtml(url) + "</h1><pre>" + escapeHtml(formBody) + "</pre></body></html>", false);
        return;
    }

    joinFetchThread();
    {
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchReady_ = false;
        fetchRequestedUrl_ = url;
        fetchPostBody_ = formBody;
        fetchIsPost_ = true;
    }
    loading_.store(true);
    statusText_ = "Posting to " + url + "...";

#if defined(MACWEB_NO_THREADS)
    // Classic Mac OS: the blocking POST runs on the next poll()
#else
    fetchThread_ = std::thread([this, url, formBody]() {
        HttpResponse resp = HttpClient::post(url, formBody, 30);
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchReady_ = true;
        loading_.store(false);
    });
#endif
}

bool WebEngine::poll() {
    bool updated = false;

#if defined(MACWEB_NO_THREADS)
    if (loading_.load() && !fetchReady_) {
        fetchResult_ = fetchIsPost_
            ? HttpClient::post(fetchRequestedUrl_, fetchPostBody_, 30)
            : HttpClient::get(fetchRequestedUrl_, 15);
        fetchReady_ = true;
        loading_.store(false);
    } else if (!imgQueue_.empty()) {
        processOneImageJobSync(); // one image per poll keeps the event loop responsive
    }
#endif

    // Reflow cleanly when newly fetched background images finish decoding!
    if (imagesDirty_.exchange(false) && doc_) {
        int prevScroll = scrollY_;
        doc_->render(layoutWidth_);
        contentHeight_ = doc_->height();
        scrollTo(prevScroll);
        updated = true;
    }

    HttpResponse resp;
    std::string reqUrl;
    {
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        if (!fetchReady_) return updated;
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
    if (HttpClient::isMacDownload(effUrl, resp.contentType, resp.suggestedFilename) && !resp.body.empty()) {
        std::string fname = resp.suggestedFilename;
        if (fname.empty()) {
            size_t sl = effUrl.find_last_of('/');
            fname = (sl != std::string::npos && sl + 1 < effUrl.size()) ? effUrl.substr(sl + 1) : "download.bin";
            size_t q = fname.find('?');
            if (q != std::string::npos) fname.resize(q);
        }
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
    if (auto sel = container_->openSelect.lock()) {
        sel->ensureSelectOptions();
        int total = static_cast<int>(sel->options.size());
        int vis = std::max(1, container_->openSelectVisibleRows);
        if (total > vis) {
            int step = (dy > 0) ? 2 : -2;
            container_->openSelectScroll = std::clamp(container_->openSelectScroll + step, 0, total - vis);
            return;
        }
    }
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

    // Draw any open Classic Mac OS 7.5.5 <select> popup dropdown menu on top of the page!
    if (auto sel = container_->openSelect.lock()) {
        sel->ensureSelectOptions();
        int total = static_cast<int>(sel->options.size());
        if (total > 0) {
            constexpr int kRowH = 16;
            int maxRows = std::clamp((vh - 28) / kRowH, 3, 14);
            bool needScroll = (total > maxRows);
            int visItems = needScroll ? std::max(1, maxRows - 2) : total;
            container_->openSelectScroll = std::clamp(container_->openSelectScroll, 0, std::max(0, total - visItems));
            bool hasTop = needScroll && (container_->openSelectScroll > 0);
            bool hasBot = needScroll && (container_->openSelectScroll + visItems < total);
            int totalRows = visItems + (hasTop ? 1 : 0) + (hasBot ? 1 : 0);

            int menuW = std::max(sel->lastDocPos.width, 96);
            for (const auto& opt : sel->options) {
                int ow = BitmapFonts::stringWidth(FONT_GENEVA, opt.label) + 22;
                if (ow > menuW) menuW = ow;
            }
            menuW = std::min(menuW, std::max(120, vw - 12));
            int menuH = totalRows * kRowH + 4;

            int anchorVx = sel->lastDocPos.x;
            int anchorVy = sel->lastDocPos.y - scrollY_;
            int menuVx = std::clamp(anchorVx, 2, std::max(2, vw - menuW - 4));
            int menuVy = anchorVy + sel->lastDocPos.height + 1;
            if (menuVy + menuH > vh - 2) {
                int aboveVy = anchorVy - menuH - 1;
                menuVy = (aboveVy >= 2) ? aboveVy : std::max(2, vh - menuH - 2);
            }

            container_->openSelectMenuVpRect = {
                static_cast<int16_t>(menuVy), static_cast<int16_t>(menuVx),
                static_cast<int16_t>(menuVy + menuH), static_cast<int16_t>(menuVx + menuW)
            };
            container_->openSelectVisibleRows = visItems;
            container_->openSelectHasTopArrow = hasTop;
            container_->openSelectHasBotArrow = hasBot;

            MacRect mr = {
                static_cast<int16_t>(contentVp.top + menuVy),
                static_cast<int16_t>(contentVp.left + menuVx),
                static_cast<int16_t>(contentVp.top + menuVy + menuH),
                static_cast<int16_t>(contentVp.left + menuVx + menuW)
            };
            qd_.penNormal();
            // Drop shadow
            qd_.fillRect({static_cast<int16_t>(mr.top + 2), mr.right,
                          static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect({mr.bottom, static_cast<int16_t>(mr.left + 2),
                          static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect(mr, QuickDraw::PAT_WHITE);
            qd_.frameRect(mr);

            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txFace = STYLE_PLAIN;
            qd_.state().txMode = srcOr;

            int curY = mr.top + 2;
            if (hasTop) {
                MacRect tr = {static_cast<int16_t>(curY), static_cast<int16_t>(mr.left + 1),
                              static_cast<int16_t>(curY + kRowH), static_cast<int16_t>(mr.right - 1)};
                if (qd_.colorMode()) qd_.fillRectRGB(tr, {236, 238, 246});
                qd_.setForeColor({60, 68, 104});
                qd_.drawCenteredString(tr, "^ Earlier options ^");
                qd_.setForeColor({0, 0, 0});
                curY += kRowH;
            }
            for (int r = 0; r < visItems; ++r) {
                int optIdx = container_->openSelectScroll + r;
                if (optIdx >= total) break;
                bool isSel = (optIdx == sel->selectedIdx);
                MacRect rr = {static_cast<int16_t>(curY), static_cast<int16_t>(mr.left + 1),
                              static_cast<int16_t>(curY + kRowH), static_cast<int16_t>(mr.right - 1)};
                if (isSel) {
                    if (qd_.colorMode()) {
                        qd_.fillRectRGB(rr, {44, 92, 196});
                        qd_.setForeColor({255, 255, 255});
                    } else {
                        qd_.fillRect(rr, QuickDraw::PAT_BLACK);
                        qd_.state().txMode = notSrcBic;
                    }
                } else {
                    qd_.setForeColor({0, 0, 0});
                    qd_.state().txMode = srcOr;
                }
                int textY = curY + BitmapFonts::fontAscent(FONT_GENEVA) + 2;
                std::string itemText = (isSel ? "* " : "  ") + sel->options[optIdx].label;
                qd_.drawStringAt(static_cast<int16_t>(mr.left + 5), static_cast<int16_t>(textY), itemText);
                qd_.setForeColor({0, 0, 0});
                qd_.state().txMode = srcOr;
                curY += kRowH;
            }
            if (hasBot) {
                MacRect br = {static_cast<int16_t>(curY), static_cast<int16_t>(mr.left + 1),
                              static_cast<int16_t>(curY + kRowH), static_cast<int16_t>(mr.right - 1)};
                if (qd_.colorMode()) qd_.fillRectRGB(br, {236, 238, 246});
                qd_.setForeColor({60, 68, 104});
                qd_.drawCenteredString(br, "v More options v");
                qd_.setForeColor({0, 0, 0});
            }
        }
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

static std::shared_ptr<litehtml::element> findEnclosingForm(const std::shared_ptr<litehtml::element>& el) {
    auto cur = el ? el->parent() : nullptr;
    while (cur) {
        const char* tn = cur->get_tagName();
        if (tn && toLowerASCII(tn) == "form") return cur;
        cur = cur->parent();
    }
    return nullptr;
}

bool WebEngine::hasFocusedInput() const {
    if (!container_->openSelect.expired()) return true;
    auto fc = container_->focusedControl.lock();
    return fc && fc->focused;
}

void WebEngine::blurFocusedInput() {
    container_->openSelect.reset();
    if (auto fc = container_->focusedControl.lock()) {
        fc->focused = false;
    }
    container_->focusedControl.reset();
}

std::string WebEngine::copyFocusedInput() const {
    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused || fc->kind == FormControlElement::Kind::Password) return {};
    return fc->value;
}

std::string WebEngine::cutFocusedInput() {
    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused || fc->kind == FormControlElement::Kind::Password) return {};
    std::string out = fc->value;
    fc->value.clear();
    fc->cursor = 0;
    return out;
}

bool WebEngine::pasteIntoFocusedInput(const std::string& text) {
    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused || !fc->isTextEditable()) return false;
    bool multiline = (fc->kind == FormControlElement::Kind::Textarea);
    std::string clean;
    clean.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (multiline) clean.push_back('\n');
        } else if (c == '\n') {
            if (multiline) clean.push_back('\n');
        } else if (c == '\t') {
            clean.push_back(' ');
        } else if (c >= 32 && c < 127) {
            clean.push_back(static_cast<char>(c));
        }
    }
    if (clean.empty()) return false;
    size_t pos = std::min(fc->cursor, fc->value.size());
    fc->value.insert(pos, clean);
    fc->cursor = pos + clean.size();
    return true;
}

bool WebEngine::handleKeyDown(uint8_t ascii, bool shift, bool cmd) {
    (void)shift; (void)cmd;
    // Handle keyboard navigation when a <select> popup dropdown menu is open!
    if (auto sel = container_->openSelect.lock()) {
        sel->ensureSelectOptions();
        int total = static_cast<int>(sel->options.size());
        if (ascii == 27) { // Escape -> close popup
            container_->openSelect.reset();
            return true;
        }
        if (ascii == 30 && total > 0) { // Up arrow
            sel->selectedIdx = std::max(0, sel->selectedIdx - 1);
            sel->value = sel->options[sel->selectedIdx].value;
            if (sel->selectedIdx < container_->openSelectScroll) {
                container_->openSelectScroll = sel->selectedIdx;
            }
            return true;
        }
        if (ascii == 31 && total > 0) { // Down arrow
            sel->selectedIdx = std::min(total - 1, sel->selectedIdx + 1);
            sel->value = sel->options[sel->selectedIdx].value;
            int vis = std::max(1, container_->openSelectVisibleRows);
            if (sel->selectedIdx >= container_->openSelectScroll + vis) {
                container_->openSelectScroll = sel->selectedIdx - vis + 1;
            }
            return true;
        }
        if ((ascii == '\r' || ascii == '\n' || ascii == ' ') && total > 0) {
            std::string val = sel->options[sel->selectedIdx].value;
            int idx = sel->selectedIdx;
            const char* onchange = sel->get_attr("onchange");
            std::string js = onchange ? onchange : "";
            container_->openSelect.reset();
            if (!js.empty()) runElementEventJs(js, val, idx);
            return true;
        }
        return true;
    }

    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused) return false;

    if (ascii == 27) { // Escape -> blur
        blurFocusedInput();
        return true;
    }
    if (ascii == 9) { // Tab -> cycle focus to next text input / textarea
        std::vector<std::shared_ptr<FormControlElement>> editables;
        for (const auto& wp : container_->formControls) {
            auto c = wp.lock();
            if (c && (c->kind == FormControlElement::Kind::Text ||
                      c->kind == FormControlElement::Kind::Password ||
                      c->kind == FormControlElement::Kind::Textarea)) {
                editables.push_back(c);
            }
        }
        if (editables.size() > 1) {
            size_t idx = 0;
            for (size_t i = 0; i < editables.size(); ++i) {
                if (editables[i] == fc) { idx = i; break; }
            }
            size_t next = shift ? ((idx + editables.size() - 1) % editables.size())
                                : ((idx + 1) % editables.size());
            blurFocusedInput();
            editables[next]->focused = true;
            editables[next]->cursor = editables[next]->value.size();
            container_->focusedControl = editables[next];
        }
        return true;
    }
    bool multiline = (fc->kind == FormControlElement::Kind::Textarea);
    if (ascii == '\r' || ascii == '\n') {
        if (multiline) {
            return widgetFw_->handleTextKey(fc->value, fc->cursor, ascii, true);
        }
        // Submit the enclosing <form> when pressing Enter inside a single-line <input>!
        auto form = findEnclosingForm(fc);
        std::string action = form ? form->get_attr("action", "") : "";
        std::string method = form ? toLowerASCII(form->get_attr("method", "get")) : "get";
        std::string target = action.empty() ? currentUrl_ : HttpClient::resolveUrl(currentUrl_, action);
        std::string payload;
        auto appendField = [&](const std::string& k, const std::string& v) {
            if (k.empty()) return;
            if (!payload.empty()) payload.push_back('&');
            payload += percentEncodeQuery(k) + "=" + percentEncodeQuery(v);
        };
        for (const auto& wp : container_->formControls) {
            auto c = wp.lock();
            if (!c) continue;
            if (form && findEnclosingForm(c) != form) continue;
            if (c->kind == FormControlElement::Kind::Hidden ||
                c->kind == FormControlElement::Kind::Text ||
                c->kind == FormControlElement::Kind::Password ||
                c->kind == FormControlElement::Kind::Textarea ||
                c->kind == FormControlElement::Kind::Select) {
                appendField(c->ctrlName, c->value);
            } else if ((c->kind == FormControlElement::Kind::Checkbox ||
                        c->kind == FormControlElement::Kind::Radio) && c->checked) {
                appendField(c->ctrlName, c->value.empty() ? "on" : c->value);
            }
        }
        blurFocusedInput();
        if (method == "post") {
            // Preserve full action URL INCLUDING query params (e.g. download.php?u=0&id=6710&go=1)!
            navigatePost(target, payload, true);
        } else {
            size_t qPos = target.find('?');
            std::string baseTarget = (qPos == std::string::npos) ? target : target.substr(0, qPos);
            if (!payload.empty()) baseTarget += "?" + payload;
            navigate(baseTarget, true);
        }
        return true;
    }
    // Text editing (typing, Backspace, Delete, arrows, Home/End) goes through the widget framework's
    // TextEdit-compatible handler so every adapter edits text the same way.
    return widgetFw_->handleTextKey(fc->value, fc->cursor, ascii, multiline);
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
    int docX = vx;
    int docY = vy + scrollY_;

    // 0. If a <select> popup menu is currently open, hit-test its menu rows FIRST!
    if (auto sel = container_->openSelect.lock()) {
        sel->ensureSelectOptions();
        const MacRect& mr = container_->openSelectMenuVpRect;
        int total = static_cast<int>(sel->options.size());
        if (mr.contains(vx, vy) && total > 0) {
            constexpr int kRowH = 16;
            int row = (vy - (mr.top + 2)) / kRowH;
            if (container_->openSelectHasTopArrow) {
                if (row == 0) {
                    int step = std::max(1, container_->openSelectVisibleRows - 1);
                    container_->openSelectScroll = std::max(0, container_->openSelectScroll - step);
                    return true;
                }
                row -= 1;
            }
            if (container_->openSelectHasBotArrow && row >= container_->openSelectVisibleRows) {
                int step = std::max(1, container_->openSelectVisibleRows - 1);
                container_->openSelectScroll = std::min(std::max(0, total - container_->openSelectVisibleRows),
                                                        container_->openSelectScroll + step);
                return true;
            }
            int optIdx = container_->openSelectScroll + row;
            if (optIdx >= 0 && optIdx < total) {
                sel->selectedIdx = optIdx;
                sel->value = sel->options[optIdx].value;
                const char* onchange = sel->get_attr("onchange");
                std::string js = onchange ? onchange : "";
                container_->openSelect.reset();
                if (!js.empty()) {
                    runElementEventJs(js, sel->value, optIdx);
                }
                return true;
            }
        }
        // Clicked outside open popup -> close it (and consume click unless clicking the same select)
        container_->openSelect.reset();
        const auto& sr = sel->lastDocPos;
        if (docX >= sr.x && docX < sr.x + sr.width && docY >= sr.y && docY < sr.y + sr.height) {
            return true;
        }
    }

    // 1. Check native HTML form controls (<input>, <button>, <textarea>, <select>) FIRST!
    for (const auto& wp : container_->formControls) {
        auto c = wp.lock();
        if (!c || c->kind == FormControlElement::Kind::Hidden) continue;
        const auto& r = c->lastDocPos;
        if (r.width <= 0 || r.height <= 0) continue;
        if (docX >= r.x && docX < r.x + r.width && docY >= r.y && docY < r.y + r.height) {
            if (c->kind == FormControlElement::Kind::Text ||
                c->kind == FormControlElement::Kind::Password ||
                c->kind == FormControlElement::Kind::Textarea) {
                blurFocusedInput();
                c->focused = true;
                // Position cursor close to clicked horizontal offset for single-line inputs
                if (c->kind != FormControlElement::Kind::Textarea && !c->value.empty()) {
                    WidgetPaintState st;
                    st.bounds = {static_cast<int16_t>(r.y), static_cast<int16_t>(r.x),
                                 static_cast<int16_t>(r.y + r.height), static_cast<int16_t>(r.x + r.width)};
                    st.kind = c->widgetKind();
                    st.text = c->value;
                    c->cursor = widgetFw_->hitTestTextCursor(st, docX);
                } else {
                    c->cursor = c->value.size();
                }
                container_->focusedControl = c;
                return true;
            }
            if (c->kind == FormControlElement::Kind::Checkbox) {
                c->checked = !c->checked;
                return true;
            }
            if (c->kind == FormControlElement::Kind::Radio) {
                auto form = findEnclosingForm(c);
                for (const auto& owp : container_->formControls) {
                    auto oc = owp.lock();
                    if (oc && oc->kind == FormControlElement::Kind::Radio &&
                        oc->ctrlName == c->ctrlName && findEnclosingForm(oc) == form) {
                        oc->checked = false;
                    }
                }
                c->checked = true;
                return true;
            }
            if (c->kind == FormControlElement::Kind::Select) {
                blurFocusedInput();
                c->ensureSelectOptions();
                container_->openSelect = c;
                container_->openSelectScroll = std::max(0, c->selectedIdx - 2);
                return true;
            }
            if (c->kind == FormControlElement::Kind::Reset) {
                auto form = findEnclosingForm(c);
                for (const auto& owp : container_->formControls) {
                    auto oc = owp.lock();
                    if (oc && (!form || findEnclosingForm(oc) == form)) {
                        oc->value = oc->defaultValue;
                        oc->checked = oc->defaultChecked;
                        oc->selectedIdx = oc->defaultSelectedIdx;
                        oc->cursor = oc->value.size();
                    }
                }
                return true;
            }
            if (c->kind == FormControlElement::Kind::Submit || c->kind == FormControlElement::Kind::Button) {
                auto form = findEnclosingForm(c);
                if (form) {
                    std::string action = form->get_attr("action", "");
                    std::string method = toLowerASCII(form->get_attr("method", "get"));
                    std::string target = action.empty() ? currentUrl_ : HttpClient::resolveUrl(currentUrl_, action);
                    std::string payload;
                    auto appendField = [&](const std::string& k, const std::string& v) {
                        if (k.empty()) return;
                        if (!payload.empty()) payload.push_back('&');
                        payload += percentEncodeQuery(k) + "=" + percentEncodeQuery(v);
                    };
                    for (const auto& owp : container_->formControls) {
                        auto oc = owp.lock();
                        if (!oc || findEnclosingForm(oc) != form) continue;
                        if (oc->kind == FormControlElement::Kind::Hidden ||
                            oc->kind == FormControlElement::Kind::Text ||
                            oc->kind == FormControlElement::Kind::Password ||
                            oc->kind == FormControlElement::Kind::Textarea ||
                            oc->kind == FormControlElement::Kind::Select) {
                            appendField(oc->ctrlName, oc->value);
                        } else if ((oc->kind == FormControlElement::Kind::Checkbox ||
                                    oc->kind == FormControlElement::Kind::Radio) && oc->checked) {
                            appendField(oc->ctrlName, oc->value.empty() ? "on" : oc->value);
                        }
                    }
                    // Include clicked submit button's name=value (e.g. Google's btnG / btnI)
                    if (!c->ctrlName.empty()) {
                        appendField(c->ctrlName, c->value.empty() ? c->effectiveButtonLabel() : c->value);
                    }
                    blurFocusedInput();
                    if (method == "post") {
                        // Preserve full action URL INCLUDING query params (e.g. download.php?u=0&id=6710&go=1)!
                        navigatePost(target, payload, true);
                    } else {
                        size_t qPos = target.find('?');
                        std::string baseTarget = (qPos == std::string::npos) ? target : target.substr(0, qPos);
                        if (!payload.empty()) baseTarget += "?" + payload;
                        navigate(baseTarget, true);
                    }
                    return true;
                }
                // Standalone <button> with onclick (e.g. Macintosh Repository's onclick="window.location = ...")
                const char* onclick = c->get_attr("onclick");
                if (onclick && *onclick && jsEnabled_) {
                    runElementEventJs(onclick, c->value, 0);
                }
                return true;
            }
        }
    }

    // Clicked outside form controls -> blur any focused page input & check links
    blurFocusedInput();
    container_->clickedUrl.clear();
    litehtml::position::vector redrawBoxes;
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
