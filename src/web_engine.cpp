#include "web_engine.h"
#include "fonts.h"

#include <litehtml.h>
#include <litehtml/el_image.h>
#include <litehtml/render_item.h>
#include <litehtml/render_image.h>
#include <quickjs.h>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include <stb_image.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#if !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
#  include <dlfcn.h>
#  include <unistd.h>
#elif defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <objbase.h>
#  include <mfapi.h>
#  include <mfidl.h>
#  include <mfreadwrite.h>
#  include <mferror.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <unordered_set>
#if !defined(MACWEB_REAL_MACOS)
#  include <random>
#endif

namespace mac {

using litehtml::operator""_px;

namespace {

static constexpr float kPi = 3.14159265358979323846f;

// Small supplement appended on top of litehtml::master_css for semantic HTML5 elements
static const char* kExtraUserAgentCSS = R"CSS(
noscript { display: none !important; }
template { display: none !important; }
video { display: inline-block; background-color: #000000; }
audio { display: inline-block; }
canvas { display: inline-block; }
iframe { display: inline-block; border: 1px solid #8c95a6; background-color: #ffffff; }
progress, meter { display: inline-block; vertical-align: -0.15em; }
details { display: block; }
summary { display: block; padding-left: 16px; cursor: pointer; }
fieldset { display: block; border: 1px solid #9aa4b4; border-radius: 4px; padding: 14px 12px 10px 12px; margin: 12px 0; }
legend { display: block; padding: 0 6px; font-weight: bold; }
fieldset > legend { margin-top: -22px; margin-bottom: 6px; width: fit-content; }
mark { background-color: #fff176; color: #000000; padding: 0 2px; }
abbr[title] { text-decoration: none; border-bottom: 1px dotted #555555; cursor: help; }
kbd { font-family: monospace; font-size: 0.88em; background-color: #f3f4f6; border: 1px solid #aeb8c6; border-bottom-width: 2px; border-radius: 3px; padding: 1px 4px; color: #1f2328; }
samp { font-family: monospace; font-size: 0.92em; background-color: #f6f8fa; padding: 0 3px; color: #24292f; }
del { text-decoration: line-through; }
ins { text-decoration: underline; }
sup { font-size: 0.75em; vertical-align: super; line-height: 0; }
sub { font-size: 0.75em; vertical-align: sub; line-height: 0; }
dialog {
  display: block;
  position: fixed;
  left: 16%;
  right: 16%;
  top: 52px;
  padding: 16px 20px;
  background-color: #ffffff;
  color: #1f2328;
  border: 2px solid #2b4370;
  border-radius: 6px;
  box-shadow: 0 8px 28px rgba(0, 0, 0, 0.32);
  z-index: 10000;
}
source, track, datalist { display: none !important; }
picture { display: inline; }
textarea[rows="1"] { height: auto; }
figure { display: block; margin: 12px 20px; }
figcaption { display: block; font-size: 0.9em; color: #525c70; margin-top: 4px; }
blockquote { display: block; margin: 12px 24px; padding: 6px 12px; border-left: 3px solid #6b7fa3; color: #2b3446; background-color: #f6f8fc; }
dl { display: block; margin: 10px 0; }
dt { display: block; font-weight: bold; }
dd { display: block; margin: 0 0 6px 28px; }
output { display: inline; font-weight: 600; }
time { display: inline; }
main, nav, header, footer, section, article, aside, hgroup, search { display: block; }
[hidden] { display: none !important; }
)CSS";

static const char* kExtraUserAgentCSSNoScriptVisible = R"CSS(
noscript { display: block; }
template { display: none !important; }
video { display: inline-block; background-color: #000000; }
audio { display: inline-block; }
canvas { display: inline-block; }
iframe { display: inline-block; border: 1px solid #8c95a6; background-color: #ffffff; }
progress, meter { display: inline-block; vertical-align: -0.15em; }
details { display: block; }
summary { display: block; padding-left: 16px; cursor: pointer; }
fieldset { display: block; border: 1px solid #9aa4b4; border-radius: 4px; padding: 14px 12px 10px 12px; margin: 12px 0; }
legend { display: block; padding: 0 6px; font-weight: bold; }
fieldset > legend { margin-top: -22px; margin-bottom: 6px; width: fit-content; }
mark { background-color: #fff176; color: #000000; padding: 0 2px; }
abbr[title] { text-decoration: none; border-bottom: 1px dotted #555555; cursor: help; }
kbd { font-family: monospace; font-size: 0.88em; background-color: #f3f4f6; border: 1px solid #aeb8c6; border-bottom-width: 2px; border-radius: 3px; padding: 1px 4px; color: #1f2328; }
samp { font-family: monospace; font-size: 0.92em; background-color: #f6f8fa; padding: 0 3px; color: #24292f; }
del { text-decoration: line-through; }
ins { text-decoration: underline; }
sup { font-size: 0.75em; vertical-align: super; line-height: 0; }
sub { font-size: 0.75em; vertical-align: sub; line-height: 0; }
dialog {
  display: block;
  position: fixed;
  left: 16%;
  right: 16%;
  top: 52px;
  padding: 16px 20px;
  background-color: #ffffff;
  color: #1f2328;
  border: 2px solid #2b4370;
  border-radius: 6px;
  box-shadow: 0 8px 28px rgba(0, 0, 0, 0.32);
  z-index: 10000;
}
source, track, datalist { display: none !important; }
picture { display: inline; }
textarea[rows="1"] { height: auto; }
figure { display: block; margin: 12px 20px; }
figcaption { display: block; font-size: 0.9em; color: #525c70; margin-top: 4px; }
blockquote { display: block; margin: 12px 24px; padding: 6px 12px; border-left: 3px solid #6b7fa3; color: #2b3446; background-color: #f6f8fc; }
dl { display: block; margin: 10px 0; }
dt { display: block; font-weight: bold; }
dd { display: block; margin: 0 0 6px 28px; }
output { display: inline; font-weight: 600; }
time { display: inline; }
main, nav, header, footer, section, article, aside, hgroup, search { display: block; }
[hidden] { display: none !important; }
)CSS";

static std::string toLowerASCII(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trimASCII(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

static std::string escapeHtml(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (char c : in) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out.push_back(c);
    }
    return out;
}

static std::string decodeHtmlEntitiesSimple(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            if (in.compare(i, 5, "&amp;") == 0) { out.push_back('&'); i += 4; continue; }
            if (in.compare(i, 4, "&lt;") == 0)  { out.push_back('<'); i += 3; continue; }
            if (in.compare(i, 4, "&gt;") == 0)  { out.push_back('>'); i += 3; continue; }
            if (in.compare(i, 6, "&quot;") == 0){ out.push_back('"'); i += 5; continue; }
            if (in.compare(i, 5, "&#39;") == 0 || in.compare(i, 6, "&apos;") == 0) {
                out.push_back('\'');
                i += (in[i + 1] == '#') ? 4 : 5;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

static std::string percentDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            int hi = hexVal(in[i + 1]);
            int lo = hexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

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

struct DecodedImage {
    struct AnimFrame {
        std::vector<uint8_t> rgba;
        int delayMs = 100;
    };
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    bool ready = false;
    bool failed = false;
    bool isSvg = false;
    std::string svgSource;
    std::vector<AnimFrame> animFrames;
    size_t currentAnimFrame = 0;
    std::chrono::steady_clock::time_point nextAnimSwap{};
};

// =========================================================================
// Dynamic WebP Decoder (Linux x64 runtime dlopen("libwebp.so"), safe on m68k/ppc/Retro68)
// =========================================================================
#if !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
namespace {
struct DynWebP {
    using PFN_WebPDecodeRGBA = uint8_t* (*)(const uint8_t*, size_t, int*, int*);
    using PFN_WebPFree       = void (*)(void*);
    sync::mutex mu;
    void* handle = nullptr;
    PFN_WebPDecodeRGBA decodeRGBA = nullptr;
    PFN_WebPFree webpFree = nullptr;
    bool tried = false;

    bool load() {
        sync::lock_guard<sync::mutex> lk(mu);
        if (tried) return decodeRGBA != nullptr;
        tried = true;
        const char* names[] = {"libwebp.so.7", "libwebpdecoder.so.3", "libwebp.so.6", "libwebp.so"};
        for (const char* n : names) {
            handle = dlopen(n, RTLD_LAZY);
            if (handle) break;
        }
        if (!handle) return false;
        decodeRGBA = reinterpret_cast<PFN_WebPDecodeRGBA>(dlsym(handle, "WebPDecodeRGBA"));
        webpFree   = reinterpret_cast<PFN_WebPFree>(dlsym(handle, "WebPFree"));
        if (!decodeRGBA) return false;
        return true;
    }
};
static DynWebP gWebP;
} // namespace
#endif

// =========================================================================
// Pure C++17 Anti-Aliased SVG Rasterizer (Portable x64, Windows, m68k, ppc!)
// =========================================================================
namespace svg {

struct RGBA {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool none = false;
    bool isCurrentColor = false;
    bool isUrl = false;
    std::string urlId;
};

struct Mat2D {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    void apply(float x, float y, float& ox, float& oy) const {
        ox = a * x + c * y + e;
        oy = b * x + d * y + f;
    }
    Mat2D mul(const Mat2D& m) const {
        Mat2D r;
        r.a = a * m.a + c * m.b;
        r.b = b * m.a + d * m.b;
        r.c = a * m.c + c * m.d;
        r.d = b * m.c + d * m.d;
        r.e = a * m.e + c * m.f + e;
        r.f = b * m.e + d * m.f + f;
        return r;
    }
};

struct Pt { float x = 0, y = 0; };

struct GradStop {
    float offset = 0.0f;
    RGBA color;
};

struct LinearGrad {
    bool isRadial = false;
    float x1 = 0, y1 = 0, x2 = 1, y2 = 0;
    float cx = 0.5f, cy = 0.5f, r = 0.5f, fx = 0.5f, fy = 0.5f;
    bool objectBoundingBox = true;
    std::vector<GradStop> stops;
};

struct PaintStyle {
    RGBA fill{0, 0, 0, 255, false, false, false, {}};
    bool fillSet = false;
    RGBA stroke{0, 0, 0, 255, true, false, false, {}};
    bool strokeSet = false;
    float strokeWidth = 1.0f;
    std::vector<float> strokeDashArray;
    float strokeDashOffset = 0.0f;
    float opacity = 1.0f;
    float fillOpacity = 1.0f;
    float strokeOpacity = 1.0f;
    bool evenOdd = false;
    std::string clipPathId;
    std::string filterId;
    float fontSize = 14.0f;
    std::string fontFamily;
    bool fontBold = false;
    bool fontItalic = false;
    std::string textAnchor;
    bool visible = true;
};

struct SvgFilterDef {
    bool hasBlur = false;
    float blurStdDevX = 0.0f;
    float blurStdDevY = 0.0f;
    bool hasDropShadow = false;
    float dsDx = 0.0f;
    float dsDy = 0.0f;
    float dsStdDev = 0.0f;
    RGBA dsColor{0, 0, 0, 255, false, false, false, {}};
    float dsOpacity = 1.0f;
};

static std::vector<float> parseDashArrayStr(const std::string& raw) {
    std::string low = toLowerASCII(trimASCII(raw));
    if (low.empty() || low == "none") return {};
    std::vector<float> out;
    size_t i = 0;
    while (i < low.size() && out.size() < 32) {
        while (i < low.size() && (std::isspace(static_cast<unsigned char>(low[i])) || low[i] == ',')) ++i;
        if (i >= low.size()) break;
        const char* start = low.c_str() + i;
        char* endPtr = nullptr;
        float v = std::strtof(start, &endPtr);
        if (endPtr == start) { ++i; continue; }
        if (std::isfinite(v) && v >= 0.0f) out.push_back(v);
        i = static_cast<size_t>(endPtr - low.c_str());
        while (i < low.size() && (std::isalpha(static_cast<unsigned char>(low[i])) || low[i] == '%')) ++i;
    }
    return out;
}

static bool parseSvgColor(const std::string& raw, RGBA& out, RGBA currentColor) {
    std::string s = toLowerASCII(trimASCII(raw));
    if (s.empty()) return false;
    out = RGBA{};
    if (s == "none") { out.none = true; return true; }
    if (s == "transparent") { out.a = 0; return true; }
    if (s == "currentcolor") { out = currentColor; out.isCurrentColor = true; return true; }
    if (s.rfind("url(#", 0) == 0) {
        size_t end = s.find(')');
        if (end != std::string::npos && end > 5) {
            out.isUrl = true;
            out.urlId = raw.substr(raw.find('#') + 1, raw.find(')') - raw.find('#') - 1);
            // trim quotes
            while (!out.urlId.empty() && (out.urlId.back() == '\'' || out.urlId.back() == '"')) out.urlId.pop_back();
            return true;
        }
    }
    if (s[0] == '#') {
        auto hex = [](char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
            return -1;
        };
        if (s.size() == 4) {
            int r = hex(s[1]), g = hex(s[2]), b = hex(s[3]);
            if (r >= 0 && g >= 0 && b >= 0) {
                out.r = static_cast<uint8_t>(r * 17);
                out.g = static_cast<uint8_t>(g * 17);
                out.b = static_cast<uint8_t>(b * 17);
                out.a = 255;
                return true;
            }
        } else if (s.size() == 7 || s.size() == 9) {
            int r = (hex(s[1]) << 4) | hex(s[2]);
            int g = (hex(s[3]) << 4) | hex(s[4]);
            int b = (hex(s[5]) << 4) | hex(s[6]);
            int a = (s.size() == 9) ? ((hex(s[7]) << 4) | hex(s[8])) : 255;
            if (r >= 0 && g >= 0 && b >= 0 && a >= 0) {
                out.r = static_cast<uint8_t>(r);
                out.g = static_cast<uint8_t>(g);
                out.b = static_cast<uint8_t>(b);
                out.a = static_cast<uint8_t>(a);
                return true;
            }
        }
        return false;
    }
    if (s.rfind("rgb(", 0) == 0 || s.rfind("rgba(", 0) == 0) {
        size_t lp = s.find('(');
        size_t rp = s.find(')', lp);
        if (rp != std::string::npos) {
            std::string inner = s.substr(lp + 1, rp - lp - 1);
            for (char& ch : inner) if (ch == ',' || ch == '/') ch = ' ';
            float vals[4] = {0, 0, 0, 1.0f};
            int n = std::sscanf(inner.c_str(), "%f %f %f %f", &vals[0], &vals[1], &vals[2], &vals[3]);
            if (n >= 3) {
                out.r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vals[0])), 0, 255));
                out.g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vals[1])), 0, 255));
                out.b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vals[2])), 0, 255));
                out.a = (n >= 4) ? static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vals[3] * 255.0f)), 0, 255)) : 255;
                return true;
            }
        }
    }
    // Common SVG named colors
    static const std::pair<const char*, uint32_t> kNamed[] = {
        {"black", 0x000000}, {"white", 0xFFFFFF}, {"red", 0xFF0000}, {"green", 0x008000},
        {"blue", 0x0000FF}, {"yellow", 0xFFFF00}, {"orange", 0xFFA500}, {"purple", 0x800080},
        {"gray", 0x808080}, {"grey", 0x808080}, {"silver", 0xC0C0C0}, {"navy", 0x000080},
        {"teal", 0x008080}, {"cyan", 0x00FFFF}, {"aqua", 0x00FFFF}, {"magenta", 0xFF00FF},
        {"lime", 0x00FF00}, {"maroon", 0x800000}, {"olive", 0x808000}, {"darkgray", 0xA9A9A9},
        {"darkgrey", 0xA9A9A9}, {"lightgray", 0xD3D3D3}, {"lightgrey", 0xD3D3D3},
        {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"gold", 0xFFD700}, {"crimson", 0xDC143C}
    };
    for (const auto& kv : kNamed) {
        if (s == kv.first) {
            out.r = static_cast<uint8_t>((kv.second >> 16) & 0xFF);
            out.g = static_cast<uint8_t>((kv.second >> 8) & 0xFF);
            out.b = static_cast<uint8_t>(kv.second & 0xFF);
            out.a = 255;
            return true;
        }
    }
    return false;
}

static float parseSvgFloat(const std::string& s, float def = 0.0f) {
    if (s.empty()) return def;
    char* end = nullptr;
    float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str()) return def;
    return v;
}

static float parseSvgLength(const std::string& raw, float refDim, float def = 0.0f) {
    std::string s = trimASCII(raw);
    if (s.empty()) return def;
    char* end = nullptr;
    float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str()) return def;
    if (*end == '%') return (v * 0.01f) * refDim;
    if (std::strncmp(end, "em", 2) == 0) return v * 16.0f;
    if (std::strncmp(end, "pt", 2) == 0) return v * (96.0f / 72.0f);
    return v;
}

static Mat2D parseTransform(const std::string& str) {
    Mat2D cur;
    size_t i = 0;
    while (i < str.size()) {
        while (i < str.size() && (std::isspace(static_cast<unsigned char>(str[i])) || str[i] == ',')) ++i;
        size_t nameStart = i;
        while (i < str.size() && std::isalpha(static_cast<unsigned char>(str[i]))) ++i;
        std::string fn = toLowerASCII(str.substr(nameStart, i - nameStart));
        while (i < str.size() && std::isspace(static_cast<unsigned char>(str[i]))) ++i;
        if (i >= str.size() || str[i] != '(') break;
        ++i;
        size_t close = str.find(')', i);
        if (close == std::string::npos) break;
        std::string argStr = str.substr(i, close - i);
        i = close + 1;

        std::vector<float> vals;
        const char* p = argStr.c_str();
        while (*p) {
            while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
            if (!*p) break;
            char* ep = nullptr;
            float v = std::strtof(p, &ep);
            if (ep == p) break;
            vals.push_back(v);
            p = ep;
        }

        Mat2D m;
        if (fn == "translate" && !vals.empty()) {
            m.e = vals[0];
            m.f = (vals.size() >= 2) ? vals[1] : 0.0f;
        } else if (fn == "scale" && !vals.empty()) {
            m.a = vals[0];
            m.d = (vals.size() >= 2) ? vals[1] : vals[0];
        } else if (fn == "rotate" && !vals.empty()) {
            float rad = vals[0] * (kPi / 180.0f);
            float cs = std::cos(rad), sn = std::sin(rad);
            m.a = cs; m.b = sn; m.c = -sn; m.d = cs;
            if (vals.size() >= 3) {
                float cx = vals[1], cy = vals[2];
                Mat2D t1{1, 0, 0, 1, cx, cy};
                Mat2D t2{1, 0, 0, 1, -cx, -cy};
                m = t1.mul(m).mul(t2);
            }
        } else if (fn == "matrix" && vals.size() >= 6) {
            m.a = vals[0]; m.b = vals[1]; m.c = vals[2];
            m.d = vals[3]; m.e = vals[4]; m.f = vals[5];
        } else if (fn == "skewx" && !vals.empty()) {
            m.c = std::tan(vals[0] * (kPi / 180.0f));
        } else if (fn == "skewy" && !vals.empty()) {
            m.b = std::tan(vals[0] * (kPi / 180.0f));
        }
        cur = cur.mul(m);
    }
    return cur;
}

// Parse SVG path `d` attribute into flattened subpaths (polylines)
static void flattenCubic(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
                         std::vector<Pt>& pts, int depth = 0) {
    // Flatness check
    float dx = x3 - x0, dy = y3 - y0;
    float d2 = std::fabs((x1 - x3) * dy - (y1 - y3) * dx);
    float d3 = std::fabs((x2 - x3) * dy - (y2 - y3) * dx);
    if ((d2 + d3) * (d2 + d3) <= 0.12f * (dx * dx + dy * dy + 0.01f) || depth >= 7) {
        pts.push_back({x3, y3});
        return;
    }
    float x01 = (x0 + x1) * 0.5f, y01 = (y0 + y1) * 0.5f;
    float x12 = (x1 + x2) * 0.5f, y12 = (y1 + y2) * 0.5f;
    float x23 = (x2 + x3) * 0.5f, y23 = (y2 + y3) * 0.5f;
    float x012 = (x01 + x12) * 0.5f, y012 = (y01 + y12) * 0.5f;
    float x123 = (x12 + x23) * 0.5f, y123 = (y12 + y23) * 0.5f;
    float x0123 = (x012 + x123) * 0.5f, y0123 = (y012 + y123) * 0.5f;
    flattenCubic(x0, y0, x01, y01, x012, y012, x0123, y0123, pts, depth + 1);
    flattenCubic(x0123, y0123, x123, y123, x23, y23, x3, y3, pts, depth + 1);
}

static void flattenQuad(float x0, float y0, float x1, float y1, float x2, float y2,
                        std::vector<Pt>& pts) {
    float c1x = x0 + (2.0f / 3.0f) * (x1 - x0);
    float c1y = y0 + (2.0f / 3.0f) * (y1 - y0);
    float c2x = x2 + (2.0f / 3.0f) * (x1 - x2);
    float c2y = y2 + (2.0f / 3.0f) * (y1 - y2);
    flattenCubic(x0, y0, c1x, c1y, c2x, c2y, x2, y2, pts);
}

// W3C SVG 1.1 Implementation Notes F.6.5: Endpoint to center elliptical arc conversion
static void flattenArc(float x1, float y1, float rx, float ry, float xAxisRotDeg,
                       bool largeArc, bool sweep, float x2, float y2, std::vector<Pt>& pts) {
    if (std::fabs(x1 - x2) < 1e-4f && std::fabs(y1 - y2) < 1e-4f) return;
    rx = std::fabs(rx);
    ry = std::fabs(ry);
    if (rx < 1e-4f || ry < 1e-4f) {
        pts.push_back({x2, y2});
        return;
    }
    float phi = xAxisRotDeg * (kPi / 180.0f);
    float cosP = std::cos(phi), sinP = std::sin(phi);
    float dx2 = (x1 - x2) * 0.5f;
    float dy2 = (y1 - y2) * 0.5f;
    float x1p = cosP * dx2 + sinP * dy2;
    float y1p = -sinP * dx2 + cosP * dy2;

    float rx2 = rx * rx, ry2 = ry * ry;
    float x1p2 = x1p * x1p, y1p2 = y1p * y1p;
    float lambda = x1p2 / rx2 + y1p2 / ry2;
    if (lambda > 1.0f) {
        float s = std::sqrt(lambda);
        rx *= s; ry *= s;
        rx2 = rx * rx; ry2 = ry * ry;
    }
    float num = std::max(0.0f, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2);
    float den = rx2 * y1p2 + ry2 * x1p2;
    float coef = (den > 1e-9f) ? std::sqrt(num / den) : 0.0f;
    if (largeArc == sweep) coef = -coef;
    float cxp = coef * (rx * y1p / ry);
    float cyp = coef * (-ry * x1p / rx);
    float cx = cosP * cxp - sinP * cyp + (x1 + x2) * 0.5f;
    float cy = sinP * cxp + cosP * cyp + (y1 + y2) * 0.5f;

    auto angleBetween = [](float ux, float uy, float vx, float vy) -> float {
        float dot = ux * vx + uy * vy;
        float len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
        float c = (len > 1e-9f) ? std::clamp(dot / len, -1.0f, 1.0f) : 1.0f;
        float ang = std::acos(c);
        return (ux * vy - uy * vx < 0.0f) ? -ang : ang;
    };

    float ux = (x1p - cxp) / rx, uy = (y1p - cyp) / ry;
    float vx = (-x1p - cxp) / rx, vy = (-y1p - cyp) / ry;
    float theta1 = angleBetween(1.0f, 0.0f, ux, uy);
    float dtheta = angleBetween(ux, uy, vx, vy);
    if (!sweep && dtheta > 0.0f) dtheta -= 2.0f * kPi;
    else if (sweep && dtheta < 0.0f) dtheta += 2.0f * kPi;

    int steps = std::clamp(static_cast<int>(std::ceil(std::fabs(dtheta) / (kPi / 12.0f))), 2, 48);
    for (int i = 1; i <= steps; ++i) {
        float t = theta1 + dtheta * (static_cast<float>(i) / static_cast<float>(steps));
        float ex = rx * std::cos(t);
        float ey = ry * std::sin(t);
        pts.push_back({cosP * ex - sinP * ey + cx, sinP * ex + cosP * ey + cy});
    }
}

struct SubPath {
    std::vector<Pt> pts;
    bool closed = false;
};

static std::vector<SubPath> parsePathData(const std::string& d) {
    std::vector<SubPath> subs;
    const char* p = d.c_str();
    auto skipSep = [&]() {
        while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
    };
    auto hasNumber = [&]() -> bool {
        skipSep();
        return *p && (std::isdigit(static_cast<unsigned char>(*p)) || *p == '.' || *p == '-' || *p == '+');
    };
    auto readNum = [&](float& out) -> bool {
        skipSep();
        if (!*p) return false;
        const char* start = p;
        if (*p == '+' || *p == '-') ++p;
        bool hasDot = false;
        while (*p && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        if (*p == '.') { hasDot = true; ++p; while (*p && std::isdigit(static_cast<unsigned char>(*p))) ++p; }
        if (p == start || (p == start + 1 && (*start == '+' || *start == '-' || hasDot))) { p = start; return false; }
        if (*p == 'e' || *p == 'E') {
            const char* ep = p + 1;
            if (*ep == '+' || *ep == '-') ++ep;
            if (std::isdigit(static_cast<unsigned char>(*ep))) {
                p = ep;
                while (*p && std::isdigit(static_cast<unsigned char>(*p))) ++p;
            }
        }
        char buf[64];
        size_t n = std::min<size_t>(sizeof(buf) - 1, static_cast<size_t>(p - start));
        std::memcpy(buf, start, n);
        buf[n] = '\0';
        out = std::strtof(buf, nullptr);
        return true;
    };
    auto readFlag = [&](bool& out) -> bool {
        skipSep();
        if (*p == '0' || *p == '1') { out = (*p == '1'); ++p; return true; }
        return false;
    };

    float cx = 0, cy = 0, sx = 0, sy = 0;
    float lastCtrlX = 0, lastCtrlY = 0;
    char cmd = 0, prevCmd = 0;
    SubPath cur;
    auto flushCur = [&]() {
        if (!cur.pts.empty()) { subs.push_back(std::move(cur)); cur = SubPath{}; }
    };

    while (*p) {
        skipSep();
        if (!*p) break;
        if (std::isalpha(static_cast<unsigned char>(*p))) {
            cmd = *p++;
        } else if (cmd == 0) {
            break;
        }
        bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
        char ucmd = static_cast<char>(std::toupper(static_cast<unsigned char>(cmd)));

        if (ucmd == 'M') {
            float x, y;
            if (!readNum(x) || !readNum(y)) break;
            if (rel) { x += cx; y += cy; }
            flushCur();
            cx = sx = x; cy = sy = y;
            cur.pts.push_back({cx, cy});
            cmd = rel ? 'l' : 'L';
            prevCmd = ucmd;
        } else if (ucmd == 'L') {
            float x, y;
            if (!readNum(x) || !readNum(y)) break;
            if (rel) { x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            cx = x; cy = y;
            cur.pts.push_back({cx, cy});
            prevCmd = ucmd;
        } else if (ucmd == 'H') {
            float x;
            if (!readNum(x)) break;
            cx = rel ? (cx + x) : x;
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            cur.pts.push_back({cx, cy});
            prevCmd = ucmd;
        } else if (ucmd == 'V') {
            float y;
            if (!readNum(y)) break;
            cy = rel ? (cy + y) : y;
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            cur.pts.push_back({cx, cy});
            prevCmd = ucmd;
        } else if (ucmd == 'C') {
            float x1, y1, x2, y2, x, y;
            if (!readNum(x1) || !readNum(y1) || !readNum(x2) || !readNum(y2) || !readNum(x) || !readNum(y)) break;
            if (rel) { x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            flattenCubic(cx, cy, x1, y1, x2, y2, x, y, cur.pts);
            lastCtrlX = x2; lastCtrlY = y2;
            cx = x; cy = y;
            prevCmd = ucmd;
        } else if (ucmd == 'S') {
            float x2, y2, x, y;
            if (!readNum(x2) || !readNum(y2) || !readNum(x) || !readNum(y)) break;
            float x1 = (prevCmd == 'C' || prevCmd == 'S') ? (2.0f * cx - lastCtrlX) : cx;
            float y1 = (prevCmd == 'C' || prevCmd == 'S') ? (2.0f * cy - lastCtrlY) : cy;
            if (rel) { x2 += cx; y2 += cy; x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            flattenCubic(cx, cy, x1, y1, x2, y2, x, y, cur.pts);
            lastCtrlX = x2; lastCtrlY = y2;
            cx = x; cy = y;
            prevCmd = ucmd;
        } else if (ucmd == 'Q') {
            float x1, y1, x, y;
            if (!readNum(x1) || !readNum(y1) || !readNum(x) || !readNum(y)) break;
            if (rel) { x1 += cx; y1 += cy; x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            flattenQuad(cx, cy, x1, y1, x, y, cur.pts);
            lastCtrlX = x1; lastCtrlY = y1;
            cx = x; cy = y;
            prevCmd = ucmd;
        } else if (ucmd == 'T') {
            float x, y;
            if (!readNum(x) || !readNum(y)) break;
            float x1 = (prevCmd == 'Q' || prevCmd == 'T') ? (2.0f * cx - lastCtrlX) : cx;
            float y1 = (prevCmd == 'Q' || prevCmd == 'T') ? (2.0f * cy - lastCtrlY) : cy;
            if (rel) { x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            flattenQuad(cx, cy, x1, y1, x, y, cur.pts);
            lastCtrlX = x1; lastCtrlY = y1;
            cx = x; cy = y;
            prevCmd = ucmd;
        } else if (ucmd == 'A') {
            float rx, ry, rot, x, y;
            bool la = false, sw = false;
            if (!readNum(rx) || !readNum(ry) || !readNum(rot) || !readFlag(la) || !readFlag(sw) || !readNum(x) || !readNum(y)) break;
            if (rel) { x += cx; y += cy; }
            if (cur.pts.empty()) cur.pts.push_back({cx, cy});
            flattenArc(cx, cy, rx, ry, rot, la, sw, x, y, cur.pts);
            cx = x; cy = y;
            prevCmd = ucmd;
        } else if (ucmd == 'Z') {
            cur.closed = true;
            cx = sx; cy = sy;
            flushCur();
            prevCmd = ucmd;
            if (!hasNumber()) cmd = 0;
        } else {
            break;
        }
        if (subs.size() > 2000) break;
    }
    flushCur();
    return subs;
}

struct Edge {
    float y0, y1, x0, dxdy;
    int dir;
};

static void rasterizeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                              const std::vector<SubPath>& subs, const Mat2D& xform,
                              const RGBA& color, float opacity, bool evenOdd,
                              const LinearGrad* grad = nullptr,
                              const std::vector<uint8_t>* clipMask = nullptr) {
    if (subs.empty() || opacity <= 0.001f || (color.a == 0 && !grad)) return;
    std::vector<Edge> edges;
    float minX = static_cast<float>(imgW), minY = static_cast<float>(imgH);
    float maxX = 0.0f, maxY = 0.0f;

    for (const auto& sp : subs) {
        if (sp.pts.size() < 2) continue;
        std::vector<Pt> tpts;
        tpts.reserve(sp.pts.size());
        for (const auto& p : sp.pts) {
            float tx, ty;
            xform.apply(p.x, p.y, tx, ty);
            tpts.push_back({tx, ty});
            minX = std::min(minX, tx); minY = std::min(minY, ty);
            maxX = std::max(maxX, tx); maxY = std::max(maxY, ty);
        }
        size_t n = tpts.size();
        for (size_t i = 0; i < n; ++i) {
            size_t j = (i + 1) % n;
            float ax = tpts[i].x, ay = tpts[i].y;
            float bx = tpts[j].x, by = tpts[j].y;
            if (std::fabs(ay - by) < 1e-4f) continue;
            Edge e;
            if (ay < by) {
                e.y0 = ay; e.y1 = by; e.x0 = ax; e.dxdy = (bx - ax) / (by - ay); e.dir = 1;
            } else {
                e.y0 = by; e.y1 = ay; e.x0 = bx; e.dxdy = (ax - bx) / (ay - by); e.dir = -1;
            }
            edges.push_back(e);
        }
    }
    if (edges.empty()) return;

    int yStart = std::max(0, static_cast<int>(std::floor(minY)));
    int yEnd   = std::min(imgH - 1, static_cast<int>(std::ceil(maxY)));
    int xStart = std::max(0, static_cast<int>(std::floor(minX)));
    int xEnd   = std::min(imgW - 1, static_cast<int>(std::ceil(maxX)));
    if (yStart > yEnd || xStart > xEnd) return;

    float bbW = std::max(1e-3f, maxX - minX);
    float bbH = std::max(1e-3f, maxY - minY);

    // 4x4 supersampled scanline anti-aliasing!
    constexpr int kSS = 4;
    std::vector<uint8_t> rowCov(static_cast<size_t>(xEnd - xStart + 1), 0);
    std::vector<std::pair<float, int>> hits;
    hits.reserve(32);

    auto sampleGrad = [&](float px, float py) -> RGBA {
        if (!grad || grad->stops.empty()) return color;
        float t = 0.0f;
        if (grad->isRadial) {
            float gcx = grad->objectBoundingBox ? (minX + grad->cx * bbW) : grad->cx;
            float gcy = grad->objectBoundingBox ? (minY + grad->cy * bbH) : grad->cy;
            float grx = grad->objectBoundingBox ? (std::max(1e-3f, grad->r * bbW)) : std::max(1e-3f, grad->r);
            float gry = grad->objectBoundingBox ? (std::max(1e-3f, grad->r * bbH)) : std::max(1e-3f, grad->r);
            float dxn = (px - gcx) / grx;
            float dyn = (py - gcy) / gry;
            t = std::sqrt(dxn * dxn + dyn * dyn);
        } else {
            float gx1 = grad->objectBoundingBox ? (minX + grad->x1 * bbW) : grad->x1;
            float gy1 = grad->objectBoundingBox ? (minY + grad->y1 * bbH) : grad->y1;
            float gx2 = grad->objectBoundingBox ? (minX + grad->x2 * bbW) : grad->x2;
            float gy2 = grad->objectBoundingBox ? (minY + grad->y2 * bbH) : grad->y2;
            float vx = gx2 - gx1, vy = gy2 - gy1;
            float len2 = vx * vx + vy * vy;
            t = (len2 > 1e-6f) ? ((px - gx1) * vx + (py - gy1) * vy) / len2 : 0.0f;
        }
        t = std::clamp(t, 0.0f, 1.0f);
        if (t <= grad->stops.front().offset) return grad->stops.front().color;
        if (t >= grad->stops.back().offset) return grad->stops.back().color;
        for (size_t i = 0; i + 1 < grad->stops.size(); ++i) {
            const auto& s0 = grad->stops[i];
            const auto& s1 = grad->stops[i + 1];
            if (t >= s0.offset && t <= s1.offset) {
                float u = (s1.offset > s0.offset) ? (t - s0.offset) / (s1.offset - s0.offset) : 0.0f;
                RGBA c;
                c.r = static_cast<uint8_t>(std::lround(s0.color.r + (s1.color.r - s0.color.r) * u));
                c.g = static_cast<uint8_t>(std::lround(s0.color.g + (s1.color.g - s0.color.g) * u));
                c.b = static_cast<uint8_t>(std::lround(s0.color.b + (s1.color.b - s0.color.b) * u));
                c.a = static_cast<uint8_t>(std::lround(s0.color.a + (s1.color.a - s0.color.a) * u));
                return c;
            }
        }
        return grad->stops.back().color;
    };

    for (int py = yStart; py <= yEnd; ++py) {
        std::fill(rowCov.begin(), rowCov.end(), 0);
        for (int sy = 0; sy < kSS; ++sy) {
            float sampleY = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSS);
            hits.clear();
            for (const auto& e : edges) {
                if (sampleY >= e.y0 && sampleY < e.y1) {
                    hits.push_back({e.x0 + (sampleY - e.y0) * e.dxdy, e.dir});
                }
            }
            if (hits.size() < 2) continue;
            std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

            int winding = 0;
            for (size_t hi = 0; hi + 1 < hits.size(); ++hi) {
                winding += hits[hi].second;
                bool inside = evenOdd ? ((winding & 1) != 0) : (winding != 0);
                if (!inside) continue;
                float x0 = hits[hi].first;
                float x1 = hits[hi + 1].first;
                if (x1 <= static_cast<float>(xStart) || x0 >= static_cast<float>(xEnd + 1)) continue;
                int ix0 = std::max(xStart, static_cast<int>(std::floor(x0)));
                int ix1 = std::min(xEnd, static_cast<int>(std::floor(x1)));
                for (int px = ix0; px <= ix1; ++px) {
                    float left = std::max(x0, static_cast<float>(px));
                    float right = std::min(x1, static_cast<float>(px + 1));
                    int sub = static_cast<int>(std::lround(std::clamp(right - left, 0.0f, 1.0f) * kSS));
                    rowCov[static_cast<size_t>(px - xStart)] = static_cast<uint8_t>(
                        std::min(kSS * kSS, static_cast<int>(rowCov[static_cast<size_t>(px - xStart)]) + sub));
                }
            }
        }

        uint8_t* dstRow = rgba.data() + static_cast<size_t>(py * imgW) * 4;
        const uint8_t* maskRow = (clipMask && clipMask->size() == static_cast<size_t>(imgW) * static_cast<size_t>(imgH))
                                     ? (clipMask->data() + static_cast<size_t>(py * imgW))
                                     : nullptr;
        for (int px = xStart; px <= xEnd; ++px) {
            uint8_t cov = rowCov[static_cast<size_t>(px - xStart)];
            if (cov == 0) continue;
            float maskMul = 1.0f;
            if (maskRow) {
                if (maskRow[px] == 0) continue;
                maskMul = static_cast<float>(maskRow[px]) * (1.0f / 255.0f);
            }
            RGBA c = grad ? sampleGrad(static_cast<float>(px) + 0.5f, static_cast<float>(py) + 0.5f) : color;
            float sa = (static_cast<float>(cov) / static_cast<float>(kSS * kSS)) * (static_cast<float>(c.a) / 255.0f) * opacity * maskMul;
            if (sa <= 0.001f) continue;

            uint8_t* dp = dstRow + static_cast<size_t>(px) * 4;
            float da = static_cast<float>(dp[3]) / 255.0f;
            float outA = sa + da * (1.0f - sa);
            if (outA > 1e-4f) {
                dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((c.r * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((c.g * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((c.b * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
            }
        }
    }
}

static void boxBlurRgba(std::vector<uint8_t>& rgba, int w, int h, int radX, int radY) {
    if (w <= 0 || h <= 0 || (radX <= 0 && radY <= 0)) return;
    radX = std::clamp(radX, 0, 48);
    radY = std::clamp(radY, 0, 48);
    const size_t nPix = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (rgba.size() < nPix * 4u) return;

    // Work in premultiplied RGBA so transparent boundaries blur smoothly without dark halos!
    std::vector<float> cur(nPix * 4u, 0.0f);
    std::vector<float> tmp(nPix * 4u, 0.0f);
    for (size_t i = 0; i < nPix; ++i) {
        float a = static_cast<float>(rgba[i * 4 + 3]) / 255.0f;
        cur[i * 4 + 0] = static_cast<float>(rgba[i * 4 + 0]) * a;
        cur[i * 4 + 1] = static_cast<float>(rgba[i * 4 + 1]) * a;
        cur[i * 4 + 2] = static_cast<float>(rgba[i * 4 + 2]) * a;
        cur[i * 4 + 3] = static_cast<float>(rgba[i * 4 + 3]);
    }

    // Two separable box-blur passes yield a smooth tent/Gaussian-like falloff.
    for (int pass = 0; pass < 2; ++pass) {
        if (radX > 0) {
            float inv = 1.0f / static_cast<float>(2 * radX + 1);
            for (int y = 0; y < h; ++y) {
                const float* sRow = cur.data() + static_cast<size_t>(y * w) * 4u;
                float* dRow = tmp.data() + static_cast<size_t>(y * w) * 4u;
                float sum[4] = {0, 0, 0, 0};
                for (int k = -radX; k <= radX; ++k) {
                    int cx = std::clamp(k, 0, w - 1);
                    for (int c = 0; c < 4; ++c) sum[c] += sRow[static_cast<size_t>(cx) * 4u + c];
                }
                for (int x = 0; x < w; ++x) {
                    for (int c = 0; c < 4; ++c) dRow[static_cast<size_t>(x) * 4u + c] = sum[c] * inv;
                    int xOut = std::clamp(x - radX, 0, w - 1);
                    int xIn  = std::clamp(x + radX + 1, 0, w - 1);
                    for (int c = 0; c < 4; ++c) {
                        sum[c] += sRow[static_cast<size_t>(xIn) * 4u + c] - sRow[static_cast<size_t>(xOut) * 4u + c];
                    }
                }
            }
            cur.swap(tmp);
        }
        if (radY > 0) {
            float inv = 1.0f / static_cast<float>(2 * radY + 1);
            for (int x = 0; x < w; ++x) {
                float sum[4] = {0, 0, 0, 0};
                for (int k = -radY; k <= radY; ++k) {
                    int cy = std::clamp(k, 0, h - 1);
                    const float* sp = cur.data() + static_cast<size_t>(cy * w + x) * 4u;
                    for (int c = 0; c < 4; ++c) sum[c] += sp[c];
                }
                for (int y = 0; y < h; ++y) {
                    float* dp = tmp.data() + static_cast<size_t>(y * w + x) * 4u;
                    for (int c = 0; c < 4; ++c) dp[c] = sum[c] * inv;
                    int yOut = std::clamp(y - radY, 0, h - 1);
                    int yIn  = std::clamp(y + radY + 1, 0, h - 1);
                    const float* pOut = cur.data() + static_cast<size_t>(yOut * w + x) * 4u;
                    const float* pIn  = cur.data() + static_cast<size_t>(yIn * w + x) * 4u;
                    for (int c = 0; c < 4; ++c) sum[c] += pIn[c] - pOut[c];
                }
            }
            cur.swap(tmp);
        }
    }

    for (size_t i = 0; i < nPix; ++i) {
        float a255 = std::clamp(cur[i * 4 + 3], 0.0f, 255.0f);
        rgba[i * 4 + 3] = static_cast<uint8_t>(std::lround(a255));
        if (a255 > 0.5f) {
            float invA = 255.0f / a255;
            rgba[i * 4 + 0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(cur[i * 4 + 0] * invA)), 0, 255));
            rgba[i * 4 + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(cur[i * 4 + 1] * invA)), 0, 255));
            rgba[i * 4 + 2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(cur[i * 4 + 2] * invA)), 0, 255));
        } else {
            rgba[i * 4 + 0] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 0;
        }
    }
}

static void compositeRgbaOver(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src,
                              const std::vector<uint8_t>* clipMask = nullptr) {
    const size_t nPix = std::min(dst.size(), src.size()) / 4u;
    const bool hasMask = (clipMask && clipMask->size() >= nPix);
    for (size_t i = 0; i < nPix; ++i) {
        uint8_t sa8 = src[i * 4 + 3];
        if (sa8 == 0) continue;
        float sa = static_cast<float>(sa8) / 255.0f;
        if (hasMask) {
            uint8_t ma = (*clipMask)[i];
            if (ma == 0) continue;
            sa *= static_cast<float>(ma) / 255.0f;
        }
        uint8_t* dp = dst.data() + i * 4u;
        float da = static_cast<float>(dp[3]) / 255.0f;
        float outA = sa + da * (1.0f - sa);
        if (outA > 1e-4f) {
            dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((src[i * 4 + 0] * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
            dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((src[i * 4 + 1] * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
            dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((src[i * 4 + 2] * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
            dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
        }
    }
}

static void strokeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                           const std::vector<SubPath>& subs, const Mat2D& xform,
                           const RGBA& color, float strokeW, float opacity,
                           const std::vector<uint8_t>* clipMask = nullptr,
                           const std::vector<float>* dashArray = nullptr,
                           float dashOffset = 0.0f) {
    if (subs.empty() || strokeW <= 0.0f || opacity <= 0.001f || color.a == 0) return;
    float scaleEst = std::sqrt(std::fabs(xform.a * xform.d - xform.b * xform.c));
    if (scaleEst < 1e-4f) scaleEst = 1.0f;
    float halfW = std::max(0.5f, strokeW * scaleEst * 0.5f);

    // Prepare normalized screen-space dash pattern (double odd-length patterns per SVG/Canvas2D spec)
    std::vector<float> dashes;
    float patternLen = 0.0f;
    if (dashArray && !dashArray->empty()) {
        dashes.reserve(dashArray->size() * 2u);
        for (float d : *dashArray) {
            float sd = std::max(0.0f, d * scaleEst);
            dashes.push_back(sd);
            patternLen += sd;
        }
        if ((dashes.size() & 1u) != 0u) {
            size_t origN = dashes.size();
            for (size_t k = 0; k < origN; ++k) {
                dashes.push_back(dashes[k]);
                patternLen += dashes[k];
            }
        }
        if (patternLen < 1e-3f) dashes.clear();
    }

    std::vector<SubPath> quads;
    auto emitSegQuad = [&](float ax, float ay, float bx, float by) {
        float dx = bx - ax, dy = by - ay;
        float len = std::hypot(dx, dy);
        if (len < 1e-4f) return;
        float nx = (-dy / len) * halfW;
        float ny = (dx / len) * halfW;
        SubPath q;
        q.closed = true;
        q.pts.reserve(4);
        q.pts.push_back({ax + nx, ay + ny});
        q.pts.push_back({bx + nx, by + ny});
        q.pts.push_back({bx - nx, by - ny});
        q.pts.push_back({ax - nx, ay - ny});
        quads.push_back(std::move(q));
    };

    Mat2D ident;
    for (const auto& sp : subs) {
        if (sp.pts.size() < 2) continue;
        size_t count = sp.closed ? sp.pts.size() : (sp.pts.size() - 1);
        if (dashes.empty()) {
            for (size_t i = 0; i < count; ++i) {
                size_t j = (i + 1) % sp.pts.size();
                float ax, ay, bx, by;
                xform.apply(sp.pts[i].x, sp.pts[i].y, ax, ay);
                xform.apply(sp.pts[j].x, sp.pts[j].y, bx, by);
                emitSegQuad(ax, ay, bx, by);
            }
        } else {
            float off = std::fmod(dashOffset * scaleEst, patternLen);
            if (off < 0.0f) off += patternLen;
            size_t di = 0;
            while (di + 1 < dashes.size() && off >= dashes[di]) {
                off -= dashes[di];
                ++di;
            }
            float rem = std::max(0.0f, dashes[di] - off);
            for (size_t i = 0; i < count; ++i) {
                size_t j = (i + 1) % sp.pts.size();
                float ax, ay, bx, by;
                xform.apply(sp.pts[i].x, sp.pts[i].y, ax, ay);
                xform.apply(sp.pts[j].x, sp.pts[j].y, bx, by);
                float segLen = std::hypot(bx - ax, by - ay);
                if (segLen < 1e-4f) continue;
                float ux = (bx - ax) / segLen;
                float uy = (by - ay) / segLen;
                float pos = 0.0f;
                int guard = 0;
                while (pos < segLen - 1e-4f && guard++ < 4096) {
                    if (rem <= 1e-4f) {
                        di = (di + 1) % dashes.size();
                        rem = dashes[di];
                        continue;
                    }
                    float step = std::min(rem, segLen - pos);
                    if ((di & 1u) == 0u && step > 1e-3f) {
                        emitSegQuad(ax + ux * pos, ay + uy * pos,
                                    ax + ux * (pos + step), ay + uy * (pos + step));
                    }
                    pos += step;
                    rem -= step;
                    if (rem <= 1e-4f) {
                        di = (di + 1) % dashes.size();
                        rem = dashes[di];
                    }
                }
            }
        }
    }
    rasterizeSubpaths(rgba, imgW, imgH, quads, ident, color, opacity, false, nullptr, clipMask);
}

static std::vector<SubPath> makeRectPath(float x, float y, float w, float h, float rx, float ry) {
    if (w <= 0 || h <= 0) return {};
    rx = std::clamp(rx, 0.0f, w * 0.5f);
    ry = std::clamp(ry, 0.0f, h * 0.5f);
    SubPath sp;
    sp.closed = true;
    if (rx < 0.1f && ry < 0.1f) {
        sp.pts.reserve(4);
        sp.pts.push_back({x, y});
        sp.pts.push_back({x + w, y});
        sp.pts.push_back({x + w, y + h});
        sp.pts.push_back({x, y + h});
    } else {
        auto addArc = [&](float cx, float cy, float a0, float a1) {
            constexpr int kSteps = 8;
            for (int i = 0; i <= kSteps; ++i) {
                float a = a0 + (a1 - a0) * (static_cast<float>(i) / kSteps);
                sp.pts.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
            }
        };
        addArc(x + w - rx, y + ry, -kPi * 0.5f, 0.0f);
        addArc(x + w - rx, y + h - ry, 0.0f, kPi * 0.5f);
        addArc(x + rx, y + h - ry, kPi * 0.5f, kPi);
        addArc(x + rx, y + ry, kPi, kPi * 1.5f);
    }
    return {sp};
}

static std::vector<SubPath> makeEllipsePath(float cx, float cy, float rx, float ry) {
    if (rx <= 0 || ry <= 0) return {};
    SubPath sp;
    sp.closed = true;
    constexpr int kSteps = 32;
    sp.pts.reserve(kSteps);
    for (int i = 0; i < kSteps; ++i) {
        float a = (2.0f * kPi * static_cast<float>(i)) / kSteps;
        sp.pts.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
    }
    return {sp};
}

static std::vector<SubPath> parsePointsAttr(const std::string& raw, bool closed) {
    std::vector<float> vals;
    const char* p = raw.c_str();
    while (*p) {
        while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
        if (!*p) break;
        char* ep = nullptr;
        float v = std::strtof(p, &ep);
        if (ep == p) break;
        vals.push_back(v);
        p = ep;
    }
    if (vals.size() < 4) return {};
    SubPath sp;
    sp.closed = closed;
    for (size_t i = 0; i + 1 < vals.size(); i += 2) {
        sp.pts.push_back({vals[i], vals[i + 1]});
    }
    return {sp};
}

struct SvgAttrMap {
    std::unordered_map<std::string, std::string> attrs;
    std::string get(const char* k) const {
        auto it = attrs.find(k);
        return (it != attrs.end()) ? it->second : std::string();
    }
    bool has(const char* k) const { return attrs.find(k) != attrs.end(); }
};

static SvgAttrMap parseTagAttrs(const std::string& tagBody) {
    SvgAttrMap m;
    size_t i = 0;
    // skip tag name
    while (i < tagBody.size() && !std::isspace(static_cast<unsigned char>(tagBody[i])) && tagBody[i] != '/' && tagBody[i] != '>') ++i;
    while (i < tagBody.size()) {
        while (i < tagBody.size() && std::isspace(static_cast<unsigned char>(tagBody[i]))) ++i;
        if (i >= tagBody.size() || tagBody[i] == '/' || tagBody[i] == '>') break;
        size_t kStart = i;
        while (i < tagBody.size() && !std::isspace(static_cast<unsigned char>(tagBody[i])) && tagBody[i] != '=' && tagBody[i] != '/' && tagBody[i] != '>') ++i;
        std::string key = toLowerASCII(tagBody.substr(kStart, i - kStart));
        while (i < tagBody.size() && std::isspace(static_cast<unsigned char>(tagBody[i]))) ++i;
        std::string val;
        if (i < tagBody.size() && tagBody[i] == '=') {
            ++i;
            while (i < tagBody.size() && std::isspace(static_cast<unsigned char>(tagBody[i]))) ++i;
            if (i < tagBody.size() && (tagBody[i] == '"' || tagBody[i] == '\'')) {
                char q = tagBody[i++];
                size_t vStart = i;
                while (i < tagBody.size() && tagBody[i] != q) ++i;
                val = decodeHtmlEntitiesSimple(tagBody.substr(vStart, i - vStart));
                if (i < tagBody.size()) ++i;
            } else {
                size_t vStart = i;
                while (i < tagBody.size() && !std::isspace(static_cast<unsigned char>(tagBody[i])) && tagBody[i] != '>' && tagBody[i] != '/') ++i;
                val = decodeHtmlEntitiesSimple(tagBody.substr(vStart, i - vStart));
            }
        }
        if (!key.empty()) m.attrs[key] = std::move(val);
    }
    return m;
}

static bool extractSvgDimensions(const std::string& svgSrc, float& outW, float& outH,
                                 float& vbX, float& vbY, float& vbW, float& vbH, bool& hasViewBox) {
    outW = 0; outH = 0; vbX = 0; vbY = 0; vbW = 0; vbH = 0; hasViewBox = false;
    std::string low = toLowerASCII(svgSrc);
    size_t pos = low.find("<svg");
    if (pos == std::string::npos) return false;
    size_t gt = svgSrc.find('>', pos);
    if (gt == std::string::npos) return false;
    SvgAttrMap a = parseTagAttrs(svgSrc.substr(pos + 1, gt - pos - 1));
    std::string vb = a.get("viewbox");
    if (!vb.empty()) {
        std::string clean = vb;
        for (char& ch : clean) if (ch == ',') ch = ' ';
        if (std::sscanf(clean.c_str(), "%f %f %f %f", &vbX, &vbY, &vbW, &vbH) == 4 && vbW > 0 && vbH > 0) {
            hasViewBox = true;
        }
    }
    std::string ws = a.get("width");
    std::string hs = a.get("height");
    if (!ws.empty() && ws.find('%') == std::string::npos) outW = parseSvgLength(ws, vbW > 0 ? vbW : 300.0f, 0.0f);
    if (!hs.empty() && hs.find('%') == std::string::npos) outH = parseSvgLength(hs, vbH > 0 ? vbH : 150.0f, 0.0f);
    if (outW <= 0 && hasViewBox) outW = (outH > 0) ? (outH * vbW / vbH) : vbW;
    if (outH <= 0 && hasViewBox) outH = (outW > 0) ? (outW * vbH / vbW) : vbH;
    if (outW <= 0) outW = 24.0f;
    if (outH <= 0) outH = 24.0f;
    if (!hasViewBox) { vbX = 0; vbY = 0; vbW = outW; vbH = outH; }
    return true;
}

static bool rasterizeSvg(const std::string& svgSrc, int targetW, int targetH,
                         RGBA currentColor, bool hasRootFill, RGBA rootFill,
                         DecodedImage& out) {
    float natW = 0, natH = 0, vbX = 0, vbY = 0, vbW = 0, vbH = 0;
    bool hasVb = false;
    if (!extractSvgDimensions(svgSrc, natW, natH, vbX, vbY, vbW, vbH, hasVb)) return false;

    int w = (targetW > 0) ? targetW : std::clamp(static_cast<int>(std::ceil(natW)), 1, 1024);
    int h = (targetH > 0) ? targetH : std::clamp(static_cast<int>(std::ceil(natH)), 1, 1024);
    w = std::clamp(w, 1, 1024);
    h = std::clamp(h, 1, 1024);

    out.width = w;
    out.height = h;
    out.rgba.assign(static_cast<size_t>(w) * h * 4, 0);

    // Base viewBox -> viewport transform (meet / aspect-preserving centered)
    float sx = static_cast<float>(w) / std::max(1e-3f, vbW);
    float sy = static_cast<float>(h) / std::max(1e-3f, vbH);
    float s = std::min(sx, sy);
    float ox = (static_cast<float>(w) - vbW * s) * 0.5f - vbX * s;
    float oy = (static_cast<float>(h) - vbH * s) * 0.5f - vbY * s;
    Mat2D rootMat{s, 0, 0, s, ox, oy};

    // Parse simple CSS class styles inside <style>...</style>
    std::unordered_map<std::string, std::string> classStyles;
    {
        std::string low = toLowerASCII(svgSrc);
        size_t sp = 0;
        while ((sp = low.find("<style", sp)) != std::string::npos) {
            size_t gt = low.find('>', sp);
            if (gt == std::string::npos) break;
            size_t end = low.find("</style>", gt);
            if (end == std::string::npos) break;
            std::string css = svgSrc.substr(gt + 1, end - gt - 1);
            size_t ci = 0;
            while (ci < css.size()) {
                size_t lb = css.find('{', ci);
                if (lb == std::string::npos) break;
                size_t rb = css.find('}', lb);
                if (rb == std::string::npos) break;
                std::string sel = trimASCII(css.substr(ci, lb - ci));
                std::string body = trimASCII(css.substr(lb + 1, rb - lb - 1));
                if (!sel.empty() && sel[0] == '.') {
                    // Support comma-separated class selectors
                    size_t p = 0;
                    while (p <= sel.size()) {
                        size_t cm = sel.find(',', p);
                        std::string one = trimASCII(cm == std::string::npos ? sel.substr(p) : sel.substr(p, cm - p));
                        if (!one.empty() && one[0] == '.') {
                            classStyles[one.substr(1)] += ";" + body;
                        }
                        if (cm == std::string::npos) break;
                        p = cm + 1;
                    }
                }
                ci = rb + 1;
            }
            sp = end + 8;
        }
    }

    auto extractUrlRefId = [](const std::string& val) -> std::string {
        size_t u = toLowerASCII(val).find("url(");
        if (u == std::string::npos) return {};
        size_t h = val.find('#', u + 4);
        size_t e = val.find(')', u + 4);
        if (h == std::string::npos || e == std::string::npos || h >= e) return {};
        std::string id = trimASCII(val.substr(h + 1, e - h - 1));
        while (!id.empty() && (id.back() == '"' || id.back() == '\'')) id.pop_back();
        return id;
    };

    auto applyStyleProps = [&](const std::string& styleStr, PaintStyle& ps) {
        size_t i = 0;
        while (i < styleStr.size()) {
            size_t semi = styleStr.find(';', i);
            std::string decl = (semi == std::string::npos) ? styleStr.substr(i) : styleStr.substr(i, semi - i);
            size_t colon = decl.find(':');
            if (colon != std::string::npos) {
                std::string k = toLowerASCII(trimASCII(decl.substr(0, colon)));
                std::string v = trimASCII(decl.substr(colon + 1));
                if (k == "fill") { if (parseSvgColor(v, ps.fill, currentColor)) ps.fillSet = true; }
                else if (k == "stroke") { if (parseSvgColor(v, ps.stroke, currentColor)) ps.strokeSet = true; }
                else if (k == "stroke-width") { ps.strokeWidth = parseSvgFloat(v, ps.strokeWidth); }
                else if (k == "stroke-dasharray") { ps.strokeDashArray = parseDashArrayStr(v); }
                else if (k == "stroke-dashoffset") { ps.strokeDashOffset = parseSvgFloat(v, 0.0f); }
                else if (k == "opacity") { ps.opacity *= std::clamp(parseSvgFloat(v, 1.0f), 0.0f, 1.0f); }
                else if (k == "fill-opacity") { ps.fillOpacity = std::clamp(parseSvgFloat(v, 1.0f), 0.0f, 1.0f); }
                else if (k == "stroke-opacity") { ps.strokeOpacity = std::clamp(parseSvgFloat(v, 1.0f), 0.0f, 1.0f); }
                else if (k == "fill-rule") { ps.evenOdd = (toLowerASCII(v) == "evenodd"); }
                else if (k == "clip-path") {
                    std::string cid = extractUrlRefId(v);
                    if (!cid.empty()) ps.clipPathId = cid;
                }
                else if (k == "filter") {
                    std::string fid = extractUrlRefId(v);
                    if (!fid.empty()) ps.filterId = fid;
                    else if (toLowerASCII(v) == "none") ps.filterId.clear();
                }
                else if (k == "font-size") { ps.fontSize = std::max(4.0f, parseSvgFloat(v, ps.fontSize)); }
                else if (k == "font-family") { ps.fontFamily = v; }
                else if (k == "font-weight") {
                    std::string lv = toLowerASCII(v);
                    ps.fontBold = (lv == "bold" || lv == "bolder" || std::atoi(lv.c_str()) >= 600);
                }
                else if (k == "font-style") {
                    std::string lv = toLowerASCII(v);
                    ps.fontItalic = (lv == "italic" || lv == "oblique");
                }
                else if (k == "text-anchor") { ps.textAnchor = toLowerASCII(v); }
                else if (k == "display" && toLowerASCII(v) == "none") { ps.visible = false; }
                else if (k == "visibility" && toLowerASCII(v) == "hidden") { ps.visible = false; }
            }
            if (semi == std::string::npos) break;
            i = semi + 1;
        }
    };

    auto applyAttrsToStyle = [&](const SvgAttrMap& a, PaintStyle& ps) {
        std::string cls = a.get("class");
        if (!cls.empty()) {
            std::istringstream iss(cls);
            std::string cname;
            while (iss >> cname) {
                auto it = classStyles.find(cname);
                if (it != classStyles.end()) applyStyleProps(it->second, ps);
            }
        }
        if (a.has("fill")) { if (parseSvgColor(a.get("fill"), ps.fill, currentColor)) ps.fillSet = true; }
        if (a.has("stroke")) { if (parseSvgColor(a.get("stroke"), ps.stroke, currentColor)) ps.strokeSet = true; }
        if (a.has("stroke-width")) ps.strokeWidth = parseSvgFloat(a.get("stroke-width"), ps.strokeWidth);
        if (a.has("stroke-dasharray")) ps.strokeDashArray = parseDashArrayStr(a.get("stroke-dasharray"));
        if (a.has("stroke-dashoffset")) ps.strokeDashOffset = parseSvgFloat(a.get("stroke-dashoffset"), 0.0f);
        if (a.has("opacity")) ps.opacity *= std::clamp(parseSvgFloat(a.get("opacity"), 1.0f), 0.0f, 1.0f);
        if (a.has("fill-opacity")) ps.fillOpacity = std::clamp(parseSvgFloat(a.get("fill-opacity"), 1.0f), 0.0f, 1.0f);
        if (a.has("stroke-opacity")) ps.strokeOpacity = std::clamp(parseSvgFloat(a.get("stroke-opacity"), 1.0f), 0.0f, 1.0f);
        if (a.has("fill-rule")) ps.evenOdd = (toLowerASCII(a.get("fill-rule")) == "evenodd");
        if (a.has("clip-path")) {
            std::string cid = extractUrlRefId(a.get("clip-path"));
            if (!cid.empty()) ps.clipPathId = cid;
        }
        if (a.has("filter")) {
            std::string fid = extractUrlRefId(a.get("filter"));
            if (!fid.empty()) ps.filterId = fid;
            else if (toLowerASCII(a.get("filter")) == "none") ps.filterId.clear();
        }
        if (a.has("font-size")) ps.fontSize = std::max(4.0f, parseSvgFloat(a.get("font-size"), ps.fontSize));
        if (a.has("font-family")) ps.fontFamily = a.get("font-family");
        if (a.has("font-weight")) {
            std::string lv = toLowerASCII(a.get("font-weight"));
            ps.fontBold = (lv == "bold" || lv == "bolder" || std::atoi(lv.c_str()) >= 600);
        }
        if (a.has("font-style")) {
            std::string lv = toLowerASCII(a.get("font-style"));
            ps.fontItalic = (lv == "italic" || lv == "oblique");
        }
        if (a.has("text-anchor")) ps.textAnchor = toLowerASCII(a.get("text-anchor"));
        if (toLowerASCII(a.get("display")) == "none" || toLowerASCII(a.get("visibility")) == "hidden") ps.visible = false;
        if (a.has("style")) applyStyleProps(a.get("style"), ps);
    };

    auto buildShapeSubpaths = [&](const std::string& shapeTag, const SvgAttrMap& a) -> std::vector<SubPath> {
        if (shapeTag == "path") return parsePathData(a.get("d"));
        if (shapeTag == "rect") {
            float x = parseSvgLength(a.get("x"), vbW, 0.0f);
            float y = parseSvgLength(a.get("y"), vbH, 0.0f);
            float rw = parseSvgLength(a.get("width"), vbW, 0.0f);
            float rh = parseSvgLength(a.get("height"), vbH, 0.0f);
            float rx = a.has("rx") ? parseSvgLength(a.get("rx"), vbW, 0.0f)
                                   : (a.has("ry") ? parseSvgLength(a.get("ry"), vbH, 0.0f) : 0.0f);
            float ry = a.has("ry") ? parseSvgLength(a.get("ry"), vbH, 0.0f) : rx;
            return makeRectPath(x, y, rw, rh, rx, ry);
        }
        if (shapeTag == "circle") {
            float cx = parseSvgLength(a.get("cx"), vbW, 0.0f);
            float cy = parseSvgLength(a.get("cy"), vbH, 0.0f);
            float r  = parseSvgLength(a.get("r"), std::min(vbW, vbH), 0.0f);
            return makeEllipsePath(cx, cy, r, r);
        }
        if (shapeTag == "ellipse") {
            float cx = parseSvgLength(a.get("cx"), vbW, 0.0f);
            float cy = parseSvgLength(a.get("cy"), vbH, 0.0f);
            float rx = parseSvgLength(a.get("rx"), vbW, 0.0f);
            float ry = parseSvgLength(a.get("ry"), vbH, 0.0f);
            return makeEllipsePath(cx, cy, rx, ry);
        }
        if (shapeTag == "polygon") return parsePointsAttr(a.get("points"), true);
        if (shapeTag == "polyline") return parsePointsAttr(a.get("points"), false);
        if (shapeTag == "line") {
            SubPath sp;
            sp.closed = false;
            sp.pts.reserve(2);
            sp.pts.push_back({parseSvgLength(a.get("x1"), vbW, 0.0f), parseSvgLength(a.get("y1"), vbH, 0.0f)});
            sp.pts.push_back({parseSvgLength(a.get("x2"), vbW, 0.0f), parseSvgLength(a.get("y2"), vbH, 0.0f)});
            return {std::move(sp)};
        }
        return {};
    };

    // Walk XML tokens linearly with a stack of (Mat2D, PaintStyle, inDefs/skipDepth)
    struct StackEntry {
        std::string tag;
        Mat2D mat;
        PaintStyle style;
        bool skipRender = false;
    };
    PaintStyle baseStyle;
    if (hasRootFill) {
        baseStyle.fill = rootFill;
        baseStyle.fillSet = true;
    } else {
        baseStyle.fill = {0, 0, 0, 255, false, false, false, {}};
    }

    std::vector<StackEntry> stack;
    stack.push_back({"root", rootMat, baseStyle, false});

    std::unordered_map<std::string, LinearGrad> gradients;
    std::string activeGradId;
    struct DefShape {
        std::string tag;
        std::string rawTag;
    };
    std::unordered_map<std::string, DefShape> defElements; // id -> tag + attrs for <use>
    std::unordered_map<std::string, std::vector<std::pair<std::vector<SubPath>, Mat2D>>> clipPathShapes;
    std::unordered_map<std::string, std::vector<uint8_t>> clipPathMasks;
    std::string activeClipPathId;
    std::unordered_map<std::string, SvgFilterDef> svgFilters;
    std::string activeFilterId;

    auto applySvgFilterAndComposite = [&](const std::vector<uint8_t>& shapeBuf,
                                          const SvgFilterDef& flt,
                                          const std::vector<uint8_t>* cmask) {
        if (flt.hasDropShadow) {
            std::vector<uint8_t> shBuf(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
            int dxPx = static_cast<int>(std::lround(flt.dsDx * s));
            int dyPx = static_cast<int>(std::lround(flt.dsDy * s));
            float opMul = std::clamp(flt.dsOpacity * (static_cast<float>(flt.dsColor.a) / 255.0f), 0.0f, 1.0f);
            for (int py = 0; py < h; ++py) {
                int sy = py - dyPx;
                if (sy < 0 || sy >= h) continue;
                for (int px = 0; px < w; ++px) {
                    int sx = px - dxPx;
                    if (sx < 0 || sx >= w) continue;
                    uint8_t sa = shapeBuf[static_cast<size_t>(sy * w + sx) * 4u + 3u];
                    if (sa == 0) continue;
                    size_t di = static_cast<size_t>(py * w + px) * 4u;
                    shBuf[di + 0] = flt.dsColor.r;
                    shBuf[di + 1] = flt.dsColor.g;
                    shBuf[di + 2] = flt.dsColor.b;
                    shBuf[di + 3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sa * opMul)), 0, 255));
                }
            }
            int rad = static_cast<int>(std::lround(flt.dsStdDev * s * 1.5f));
            if (rad > 0) boxBlurRgba(shBuf, w, h, rad, rad);
            compositeRgbaOver(out.rgba, shBuf, cmask);
            compositeRgbaOver(out.rgba, shapeBuf, cmask);
        } else if (flt.hasBlur) {
            std::vector<uint8_t> blurred = shapeBuf;
            int radX = static_cast<int>(std::lround(flt.blurStdDevX * s * 1.5f));
            int radY = static_cast<int>(std::lround(flt.blurStdDevY * s * 1.5f));
            if (radX > 0 || radY > 0) boxBlurRgba(blurred, w, h, radX, radY);
            compositeRgbaOver(out.rgba, blurred, cmask);
        } else {
            compositeRgbaOver(out.rgba, shapeBuf, cmask);
        }
    };

    auto resolveClipMask = [&](const std::string& cid) -> const std::vector<uint8_t>* {
        if (cid.empty()) return nullptr;
        auto mit = clipPathMasks.find(cid);
        if (mit != clipPathMasks.end()) return &mit->second;
        auto sit = clipPathShapes.find(cid);
        if (sit == clipPathShapes.end() || sit->second.empty()) return nullptr;
        std::vector<uint8_t> tmpRgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
        RGBA white{255, 255, 255, 255, false, false, false, {}};
        for (const auto& entry : sit->second) {
            rasterizeSubpaths(tmpRgba, w, h, entry.first, entry.second, white, 1.0f, false);
        }
        std::vector<uint8_t> mask(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        for (size_t i = 0; i < mask.size(); ++i) mask[i] = tmpRgba[i * 4 + 3];
        auto inserted = clipPathMasks.emplace(cid, std::move(mask));
        return &inserted.first->second;
    };

    size_t pos = 0;
    while (pos < svgSrc.size()) {
        size_t lt = svgSrc.find('<', pos);
        if (lt == std::string::npos) break;
        if (svgSrc.compare(lt, 4, "<!--") == 0) {
            size_t endC = svgSrc.find("-->", lt + 4);
            pos = (endC == std::string::npos) ? svgSrc.size() : (endC + 3);
            continue;
        }
        if (svgSrc.compare(lt, 2, "<?") == 0 || svgSrc.compare(lt, 2, "<!") == 0) {
            size_t endP = svgSrc.find('>', lt + 2);
            pos = (endP == std::string::npos) ? svgSrc.size() : (endP + 1);
            continue;
        }
        size_t gt = svgSrc.find('>', lt + 1);
        if (gt == std::string::npos) break;
        std::string rawTag = svgSrc.substr(lt + 1, gt - lt - 1);
        pos = gt + 1;

        if (rawTag.empty()) continue;
        if (rawTag[0] == '/') {
            std::string closeName = toLowerASCII(trimASCII(rawTag.substr(1)));
            if (closeName == "lineargradient" || closeName == "radialgradient") activeGradId.clear();
            if (closeName == "clippath") activeClipPathId.clear();
            if (closeName == "filter") activeFilterId.clear();
            if (stack.size() > 1) {
                for (int si = static_cast<int>(stack.size()) - 1; si >= 1; --si) {
                    if (stack[si].tag == closeName) {
                        stack.resize(static_cast<size_t>(si));
                        break;
                    }
                }
            }
            continue;
        }

        bool selfClosing = (!rawTag.empty() && rawTag.back() == '/');
        size_t nEnd = 0;
        while (nEnd < rawTag.size() && !std::isspace(static_cast<unsigned char>(rawTag[nEnd])) && rawTag[nEnd] != '/') ++nEnd;
        std::string tag = toLowerASCII(rawTag.substr(0, nEnd));
        // Strip namespace prefix (e.g. svg:path)
        size_t colon = tag.find(':');
        if (colon != std::string::npos) tag = tag.substr(colon + 1);

        SvgAttrMap attrs = parseTagAttrs(rawTag);
        if (attrs.has("id")) {
            defElements[attrs.get("id")] = {tag, rawTag};
        }

        if (tag == "lineargradient" || tag == "radialgradient") {
            activeGradId = attrs.get("id");
            if (!activeGradId.empty()) {
                LinearGrad g;
                g.isRadial = (tag == "radialgradient");
                g.objectBoundingBox = (toLowerASCII(attrs.get("gradientunits")) != "userspaceonuse");
                float refW = g.objectBoundingBox ? 1.0f : vbW;
                float refH = g.objectBoundingBox ? 1.0f : vbH;
                if (g.isRadial) {
                    g.cx = parseSvgLength(attrs.get("cx"), refW, refW * 0.5f);
                    g.cy = parseSvgLength(attrs.get("cy"), refH, refH * 0.5f);
                    g.r  = parseSvgLength(attrs.get("r"),  std::min(refW, refH), std::min(refW, refH) * 0.5f);
                    g.fx = attrs.has("fx") ? parseSvgLength(attrs.get("fx"), refW, g.cx) : g.cx;
                    g.fy = attrs.has("fy") ? parseSvgLength(attrs.get("fy"), refH, g.cy) : g.cy;
                    if (!g.objectBoundingBox) {
                        float tcx, tcy;
                        rootMat.apply(g.cx, g.cy, tcx, tcy);
                        g.cx = tcx; g.cy = tcy;
                        g.r *= s;
                    }
                } else {
                    g.x1 = parseSvgLength(attrs.get("x1"), refW, 0.0f);
                    g.y1 = parseSvgLength(attrs.get("y1"), refH, 0.0f);
                    g.x2 = parseSvgLength(attrs.get("x2"), refW, refW);
                    g.y2 = parseSvgLength(attrs.get("y2"), refH, 0.0f);
                    if (!g.objectBoundingBox) {
                        float tx1, ty1, tx2, ty2;
                        rootMat.apply(g.x1, g.y1, tx1, ty1);
                        rootMat.apply(g.x2, g.y2, tx2, ty2);
                        g.x1 = tx1; g.y1 = ty1; g.x2 = tx2; g.y2 = ty2;
                    }
                }
                gradients[activeGradId] = std::move(g);
            }
            if (!selfClosing) {
                stack.push_back({tag, stack.back().mat, stack.back().style, true});
            }
            continue;
        }
        if (tag == "clippath") {
            activeClipPathId = attrs.get("id");
            if (!selfClosing) {
                stack.push_back({tag, stack.back().mat, stack.back().style, true});
            }
            continue;
        }
        if (tag == "filter") {
            activeFilterId = attrs.get("id");
            if (!activeFilterId.empty()) {
                svgFilters[activeFilterId] = SvgFilterDef{};
            }
            if (!selfClosing) {
                stack.push_back({tag, stack.back().mat, stack.back().style, true});
            }
            continue;
        }
        if (!activeFilterId.empty() && (tag == "fegaussianblur" || tag == "fedropshadow")) {
            auto& flt = svgFilters[activeFilterId];
            std::string sdStr = attrs.get("stddeviation");
            float sdX = 0.0f, sdY = 0.0f;
            if (!sdStr.empty()) {
                std::string clean = sdStr;
                for (char& ch : clean) if (ch == ',') ch = ' ';
                int cnt = std::sscanf(clean.c_str(), "%f %f", &sdX, &sdY);
                if (cnt == 1) sdY = sdX;
                sdX = std::max(0.0f, sdX);
                sdY = std::max(0.0f, sdY);
            }
            if (tag == "fegaussianblur") {
                flt.hasBlur = true;
                flt.blurStdDevX = sdX;
                flt.blurStdDevY = sdY;
            } else {
                flt.hasDropShadow = true;
                flt.dsDx = parseSvgFloat(attrs.get("dx"), 2.0f);
                flt.dsDy = parseSvgFloat(attrs.get("dy"), 2.0f);
                flt.dsStdDev = sdStr.empty() ? 2.0f : sdX;
                std::string fc = attrs.get("flood-color");
                if (!fc.empty()) parseSvgColor(fc, flt.dsColor, currentColor);
                flt.dsOpacity = std::clamp(parseSvgFloat(attrs.get("flood-opacity"), 1.0f), 0.0f, 1.0f);
            }
            if (!selfClosing) {
                stack.push_back({tag, stack.back().mat, stack.back().style, true});
            }
            continue;
        }
        if (tag == "stop" && !activeGradId.empty()) {
            auto it = gradients.find(activeGradId);
            if (it != gradients.end()) {
                GradStop gs;
                gs.offset = std::clamp(parseSvgLength(attrs.get("offset"), 1.0f, 0.0f), 0.0f, 1.0f);
                std::string sc = attrs.get("stop-color");
                float so = parseSvgFloat(attrs.get("stop-opacity"), 1.0f);
                if (attrs.has("style")) {
                    std::string st = attrs.get("style");
                    size_t scPos = toLowerASCII(st).find("stop-color:");
                    if (scPos != std::string::npos) {
                        size_t se = st.find(';', scPos + 11);
                        sc = trimASCII(se == std::string::npos ? st.substr(scPos + 11) : st.substr(scPos + 11, se - (scPos + 11)));
                    }
                    size_t soPos = toLowerASCII(st).find("stop-opacity:");
                    if (soPos != std::string::npos) {
                        size_t se = st.find(';', soPos + 13);
                        so = parseSvgFloat(trimASCII(se == std::string::npos ? st.substr(soPos + 13) : st.substr(soPos + 13, se - (soPos + 13))), so);
                    }
                }
                parseSvgColor(sc.empty() ? "#000000" : sc, gs.color, currentColor);
                gs.color.a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(gs.color.a * so)), 0, 255));
                it->second.stops.push_back(gs);
            }
            continue;
        }

        const auto& parent = stack.back();
        Mat2D localMat = parent.mat;
        if (attrs.has("transform")) {
            localMat = localMat.mul(parseTransform(attrs.get("transform")));
        }
        PaintStyle localStyle = parent.style;
        applyAttrsToStyle(attrs, localStyle);

        // Collect child shapes inside <clipPath id="...">
        if (!activeClipPathId.empty()) {
            auto cpaths = buildShapeSubpaths(tag, attrs);
            if (!cpaths.empty()) {
                clipPathShapes[activeClipPathId].push_back({std::move(cpaths), localMat});
            }
            if (!selfClosing) {
                stack.push_back({tag, localMat, localStyle, true});
            }
            continue;
        }

        bool skip = parent.skipRender || !localStyle.visible ||
                    tag == "defs" || tag == "clippath" || tag == "mask" ||
                    tag == "style" || tag == "title" || tag == "desc" ||
                    tag == "metadata" || tag == "symbol" || tag == "filter" || tag == "radialgradient";

        if (!skip && tag == "text" && !selfClosing) {
            // Render SVG <text> (and inner <tspan> text) into out.rgba!
            std::string lowRest = toLowerASCII(svgSrc.substr(pos));
            size_t closeRel = lowRest.find("</text>");
            if (closeRel != std::string::npos) {
                std::string inner = svgSrc.substr(pos, closeRel);
                pos += closeRel + 7;
                // Strip inner XML tags (e.g. <tspan>) leaving clean text
                std::string txt;
                txt.reserve(inner.size());
                bool inTag = false;
                for (char ch : inner) {
                    if (ch == '<') inTag = true;
                    else if (ch == '>') inTag = false;
                    else if (!inTag) txt.push_back(ch);
                }
                txt = trimASCII(decodeHtmlEntitiesSimple(txt));
                if (!txt.empty() && !localStyle.fill.none) {
                    float tx = parseSvgLength(attrs.get("x"), vbW, 0.0f);
                    float ty = parseSvgLength(attrs.get("y"), vbH, 0.0f);
                    float px = 0.0f, py = 0.0f;
                    localMat.apply(tx, ty, px, py);
                    float scaleEst = std::sqrt(std::fabs(localMat.a * localMat.d - localMat.b * localMat.c));
                    TTFontSpec fspec;
                    fspec.family = localStyle.fontFamily.empty()
                                       ? TTFontFamily::Sans
                                       : TrueTypeFonts::matchCssFamily(localStyle.fontFamily);
                    fspec.sizePx = std::clamp(localStyle.fontSize * scaleEst, 6.0f, 128.0f);
                    fspec.bold = localStyle.fontBold;
                    fspec.italic = localStyle.fontItalic;
                    float tw = TrueTypeFonts::instance().measureText(fspec, txt);
                    if (localStyle.textAnchor == "middle") px -= tw * 0.5f;
                    else if (localStyle.textAnchor == "end") px -= tw;
                    uint8_t effA = static_cast<uint8_t>(std::clamp(
                        static_cast<int>(std::lround(localStyle.fill.a * localStyle.opacity * localStyle.fillOpacity)), 0, 255));
                    const std::vector<uint8_t>* cmask = resolveClipMask(localStyle.clipPathId);
                    if (cmask) {
                        std::vector<uint8_t> tmpTxt(out.rgba.size(), 0);
                        TrueTypeFonts::instance().drawTextToRgba(tmpTxt.data(), w, h, fspec, txt.data(), txt.size(),
                                                                 px, py, {localStyle.fill.r, localStyle.fill.g, localStyle.fill.b}, effA);
                        for (size_t i = 0; i < cmask->size(); ++i) {
                            uint8_t ta = tmpTxt[i * 4 + 3];
                            uint8_t ma = (*cmask)[i];
                            if (ta == 0 || ma == 0) continue;
                            float sa = (ta / 255.0f) * (ma / 255.0f);
                            uint8_t* dp = out.rgba.data() + i * 4;
                            float da = dp[3] / 255.0f;
                            float outA = sa + da * (1.0f - sa);
                            if (outA > 1e-4f) {
                                dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((tmpTxt[i * 4 + 0] * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                                dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((tmpTxt[i * 4 + 1] * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                                dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((tmpTxt[i * 4 + 2] * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                                dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
                            }
                        }
                    } else {
                        TrueTypeFonts::instance().drawTextToRgba(out.rgba.data(), w, h, fspec, txt.data(), txt.size(),
                                                                 px, py, {localStyle.fill.r, localStyle.fill.g, localStyle.fill.b}, effA);
                    }
                }
                continue;
            }
        }

        if (!skip) {
            std::vector<SubPath> shapePaths = buildShapeSubpaths(tag, attrs);
            std::string effTag = tag;
            if (tag == "use") {
                std::string href = attrs.get("href");
                if (href.empty()) href = attrs.get("xlink:href");
                if (!href.empty() && href[0] == '#') {
                    auto dit = defElements.find(href.substr(1));
                    if (dit != defElements.end()) {
                        Mat2D useMat = localMat;
                        float ux = parseSvgLength(attrs.get("x"), vbW, 0.0f);
                        float uy = parseSvgLength(attrs.get("y"), vbH, 0.0f);
                        if (ux != 0 || uy != 0) useMat = useMat.mul({1, 0, 0, 1, ux, uy});
                        SvgAttrMap da = parseTagAttrs(dit->second.rawTag);
                        if (da.has("transform")) useMat = useMat.mul(parseTransform(da.get("transform")));
                        PaintStyle useStyle = localStyle;
                        if (!attrs.has("fill") && !attrs.has("style")) {
                            applyAttrsToStyle(da, useStyle);
                        } else {
                            PaintStyle defStyle = parent.style;
                            applyAttrsToStyle(da, defStyle);
                            applyAttrsToStyle(attrs, defStyle);
                            useStyle = defStyle;
                        }
                        shapePaths = buildShapeSubpaths(dit->second.tag, da);
                        effTag = dit->second.tag;
                        localMat = useMat;
                        localStyle = useStyle;
                    }
                }
            }

            if (!shapePaths.empty()) {
                const std::vector<uint8_t>* cmask = resolveClipMask(localStyle.clipPathId);
                const SvgFilterDef* activeFlt = nullptr;
                if (!localStyle.filterId.empty()) {
                    auto fit = svgFilters.find(localStyle.filterId);
                    if (fit != svgFilters.end()) activeFlt = &fit->second;
                }
                std::vector<uint8_t> filterBuf;
                std::vector<uint8_t>& drawTarget = activeFlt
                    ? (filterBuf.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0), filterBuf)
                    : out.rgba;
                const std::vector<uint8_t>* drawMask = activeFlt ? nullptr : cmask;
                if (!localStyle.fill.none && effTag != "line") {
                    const LinearGrad* grad = nullptr;
                    if (localStyle.fill.isUrl) {
                        auto git = gradients.find(localStyle.fill.urlId);
                        if (git != gradients.end()) grad = &git->second;
                    }
                    rasterizeSubpaths(drawTarget, w, h, shapePaths, localMat,
                                      localStyle.fill, localStyle.opacity * localStyle.fillOpacity,
                                      localStyle.evenOdd, grad, drawMask);
                }
                if (!localStyle.stroke.none && localStyle.strokeWidth > 0.0f) {
                    const std::vector<float>* dashPtr = localStyle.strokeDashArray.empty() ? nullptr : &localStyle.strokeDashArray;
                    strokeSubpaths(drawTarget, w, h, shapePaths, localMat,
                                   localStyle.stroke, localStyle.strokeWidth,
                                   localStyle.opacity * localStyle.strokeOpacity, drawMask,
                                   dashPtr, localStyle.strokeDashOffset);
                }
                if (activeFlt) {
                    applySvgFilterAndComposite(filterBuf, *activeFlt, cmask);
                }
            }
        }

        if (!selfClosing) {
            stack.push_back({tag, localMat, localStyle, skip});
        }
    }

    out.ready = true;
    out.failed = false;
    return true;
}

} // namespace svg

// =========================================================================
// Unified Image Decoder: PNG / JPEG / GIF / BMP (stb_image) + WebP + SVG!
// =========================================================================
static bool looksLikeSvgBytes(const uint8_t* data, size_t len) {
    if (!data || len < 5) return false;
    size_t i = 0;
    while (i < len && i < 256 && std::isspace(data[i])) ++i;
    if (i + 4 > len) return false;
    std::string head(reinterpret_cast<const char*>(data + i), std::min<size_t>(len - i, 256));
    std::string low = toLowerASCII(head);
    return (low.find("<svg") != std::string::npos);
}

static bool downscaleRgbaIfLarge(const uint8_t* src, int w, int h, DecodedImage& out, int maxDim = 1600) {
    if (w <= maxDim && h <= maxDim) {
        out.width = w;
        out.height = h;
        out.rgba.assign(src, src + static_cast<size_t>(w) * h * 4);
        return true;
    }
    double scale = std::min(static_cast<double>(maxDim) / w, static_cast<double>(maxDim) / h);
    int nw = std::max(1, static_cast<int>(std::lround(w * scale)));
    int nh = std::max(1, static_cast<int>(std::lround(h * scale)));
    out.width = nw;
    out.height = nh;
    out.rgba.resize(static_cast<size_t>(nw) * nh * 4);
    // Crisp 2x2 area-averaged downscale
    for (int dy = 0; dy < nh; ++dy) {
        int sy0 = (dy * h) / nh;
        int sy1 = std::min(h - 1, std::max(sy0, ((dy + 1) * h) / nh - 1));
        for (int dx = 0; dx < nw; ++dx) {
            int sx0 = (dx * w) / nw;
            int sx1 = std::min(w - 1, std::max(sx0, ((dx + 1) * w) / nw - 1));
            uint32_t r = 0, g = 0, b = 0, a = 0, cnt = 0;
            for (int sy = sy0; sy <= sy1; ++sy) {
                for (int sx = sx0; sx <= sx1; ++sx) {
                    const uint8_t* sp = src + static_cast<size_t>((sy * w + sx) * 4);
                    r += sp[0]; g += sp[1]; b += sp[2]; a += sp[3];
                    ++cnt;
                }
            }
            uint8_t* dp = out.rgba.data() + static_cast<size_t>((dy * nw + dx) * 4);
            dp[0] = static_cast<uint8_t>(r / cnt);
            dp[1] = static_cast<uint8_t>(g / cnt);
            dp[2] = static_cast<uint8_t>(b / cnt);
            dp[3] = static_cast<uint8_t>(a / cnt);
        }
    }
    return true;
}

static bool decodeImageBytes(const uint8_t* data, size_t len, DecodedImage& out) {
    if (!data || len < 8 || len > 12 * 1024 * 1024) return false;

    // 1. SVG markup (external .svg or data:image/svg+xml)
    if (looksLikeSvgBytes(data, len)) {
        std::string src(reinterpret_cast<const char*>(data), len);
        svg::RGBA black{0, 0, 0, 255, false, false, false, {}};
        if (svg::rasterizeSvg(src, 0, 0, black, false, black, out)) {
            out.isSvg = true;
            out.svgSource = std::move(src);
            return true;
        }
        return false;
    }

    // 2. WebP ("RIFF....WEBP") via dynamic libwebp on desktop Linux
#if !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
    if (len >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
        if (gWebP.load()) {
            int w = 0, h = 0;
            uint8_t* pixels = gWebP.decodeRGBA(data, len, &w, &h);
            if (pixels && w > 0 && h > 0 && w <= 8192 && h <= 8192) {
                downscaleRgbaIfLarge(pixels, w, h, out);
                if (gWebP.webpFree) gWebP.webpFree(pixels);
                else std::free(pixels);
                out.ready = true;
                out.failed = false;
                return true;
            }
            if (pixels) {
                if (gWebP.webpFree) gWebP.webpFree(pixels);
                else std::free(pixels);
            }
        }
        return false;
    }
#endif

    // 2.5 Multi-frame Animated GIF via stbi_load_gif_from_memory (works on ALL platforms!)
    if (len >= 6 && (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0)) {
        int* delays = nullptr;
        int w = 0, h = 0, z = 0, comp = 0;
        unsigned char* frames = stbi_load_gif_from_memory(data, static_cast<int>(len), &delays, &w, &h, &z, &comp, 4);
        if (frames && w > 0 && h > 0 && w <= 4096 && h <= 4096 && z >= 1) {
            if (z > 1) {
                int maxFrames = std::min(z, 120);
                size_t frameStride = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
                out.animFrames.clear();
                out.animFrames.reserve(static_cast<size_t>(maxFrames));
                for (int fi = 0; fi < maxFrames; ++fi) {
                    DecodedImage tmp;
                    downscaleRgbaIfLarge(frames + static_cast<size_t>(fi) * frameStride, w, h, tmp);
                    if (fi == 0) {
                        out.width = tmp.width;
                        out.height = tmp.height;
                    }
                    int dms = (delays && delays[fi] > 0) ? delays[fi] : 100;
                    DecodedImage::AnimFrame af;
                    af.rgba = std::move(tmp.rgba);
                    af.delayMs = std::clamp(dms, 20, 5000);
                    out.animFrames.push_back(std::move(af));
                }
                if (delays) stbi_image_free(delays);
                stbi_image_free(frames);
                if (!out.animFrames.empty()) {
                    out.rgba = out.animFrames[0].rgba;
                    out.currentAnimFrame = 0;
                    out.nextAnimSwap = std::chrono::steady_clock::now() +
                                       std::chrono::milliseconds(out.animFrames[0].delayMs);
                    out.ready = true;
                    out.failed = false;
                    return true;
                }
                return false;
            }
            downscaleRgbaIfLarge(frames, w, h, out);
            if (delays) stbi_image_free(delays);
            stbi_image_free(frames);
            out.ready = true;
            out.failed = false;
            return true;
        }
        if (delays) stbi_image_free(delays);
        if (frames) stbi_image_free(frames);
    }

    // 3. Standard raster formats (PNG, JPEG, GIF, BMP, TGA, PNM) via stb_image
    int w = 0, h = 0, comp = 0;
    unsigned char* pixels = stbi_load_from_memory(data, static_cast<int>(len), &w, &h, &comp, 4);
    if (!pixels || w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }
    downscaleRgbaIfLarge(pixels, w, h, out);
    stbi_image_free(pixels);
    out.ready = true;
    out.failed = false;
    return true;
}

static bool decodeDataUriImage(const std::string& uri, DecodedImage& out) {
    if (uri.rfind("data:", 0) != 0) return false;
    size_t comma = uri.find(',');
    if (comma == std::string::npos) return false;
    std::string meta = toLowerASCII(uri.substr(5, comma - 5));
    std::string payload = uri.substr(comma + 1);
    if (meta.find(";base64") != std::string::npos) {
        std::vector<uint8_t> raw = decodeBase64(payload);
        return decodeImageBytes(raw.data(), raw.size(), out);
    }
    if (meta.find("svg+xml") != std::string::npos) {
        std::string decoded = percentDecode(payload);
        return decodeImageBytes(reinterpret_cast<const uint8_t*>(decoded.data()), decoded.size(), out);
    }
    return false;
}

// =========================================================================
// Anti-Aliased 2D Graphics Helpers (Rounded Rects, Gradients, Shadows, Clip)
// =========================================================================

// Signed distance from point (px, py) to rounded rectangle [rx, rx+rw] x [ry, ry+rh]
static float roundedRectSDF(float px, float py, float rx, float ry, float rw, float rh,
                            const litehtml::border_radiuses& rad) {
    float cx = px - rx;
    float cy = py - ry;
    float radX = 0.0f, radY = 0.0f;
    bool leftSide = (cx < rw * 0.5f);
    bool topSide  = (cy < rh * 0.5f);
    if (leftSide && topSide)       { radX = rad.top_left_x.value();     radY = rad.top_left_y.value(); }
    else if (!leftSide && topSide) { radX = rad.top_right_x.value();    radY = rad.top_right_y.value(); }
    else if (leftSide && !topSide) { radX = rad.bottom_left_x.value();  radY = rad.bottom_left_y.value(); }
    else                           { radX = rad.bottom_right_x.value(); radY = rad.bottom_right_y.value(); }

    radX = std::clamp(radX, 0.0f, rw * 0.5f);
    radY = std::clamp(radY, 0.0f, rh * 0.5f);

    // Signed distance to outer straight box edges (negative inside, positive outside)
    float edgeX = std::fabs(cx - rw * 0.5f) - rw * 0.5f;
    float edgeY = std::fabs(cy - rh * 0.5f) - rh * 0.5f;

    // Distance into the corner inset box; positive on both axes => inside one of the 4 rounded corners
    float dx = edgeX + radX;
    float dy = edgeY + radY;
    if (dx > 0.0f && dy > 0.0f && radX > 0.01f && radY > 0.01f) {
        if (std::fabs(radX - radY) < 0.01f) {
            return std::sqrt(dx * dx + dy * dy) - radX;
        }
        float invRx = 1.0f / radX;
        float invRy = 1.0f / radY;
        float nx = dx * invRx;
        float ny = dy * invRy;
        float k0 = std::sqrt(nx * nx + ny * ny);
        if (k0 < 1e-6f) return -std::min(radX, radY);
        float gx = nx * invRx;
        float gy = ny * invRy;
        float k1 = std::sqrt(gx * gx + gy * gy);
        return (k0 - 1.0f) * k0 / std::max(1e-6f, k1);
    }
    if (edgeX > 0.0f && edgeY > 0.0f) {
        return std::sqrt(edgeX * edgeX + edgeY * edgeY);
    }
    return std::max(edgeX, edgeY);
}

// Evaluate simple calc(Apx +/- Bpx) expressions inside @media (...) queries so
// responsive rules like Wikipedia's `@media screen and (max-width: calc(1120px - 1px))`
// Strip CSS Generated Content Level 3 accessibility alt-text (`content: "..." / "alt"`)
// so litehtml accepts the modern declaration instead of falling back to visible text.
static std::string stripCssContentAltText(const std::string& css) {
    if (css.find("content:") == std::string::npos && css.find("content :") == std::string::npos) {
        return css;
    }
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t cp = css.find("content", pos);
        if (cp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        // Require CSS property boundary before "content" (exclude justify-content, align-content, etc.)
        bool boundaryBefore = (cp == 0);
        if (!boundaryBefore) {
            char prev = css[cp - 1];
            boundaryBefore = (prev == '{' || prev == ';' || prev == ' ' || prev == '\t' || prev == '\n' || prev == '\r');
        }
        size_t after = cp + 7;
        while (after < css.size() && (css[after] == ' ' || css[after] == '\t')) ++after;
        if (!boundaryBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, cp + 7 - pos);
            pos = cp + 7;
            continue;
        }
        // Scan declaration value up to ';' or '}' respecting quoted strings
        size_t valStart = after + 1;
        size_t i = valStart;
        size_t slashPos = std::string::npos;
        size_t altEnd = std::string::npos;
        while (i < css.size() && css[i] != ';' && css[i] != '}') {
            if (css[i] == '"' || css[i] == '\'') {
                char q = css[i++];
                while (i < css.size() && css[i] != q) {
                    if (css[i] == '\\' && i + 1 < css.size()) ++i;
                    ++i;
                }
                if (i < css.size()) ++i;
                continue;
            }
            if (css[i] == '/' && slashPos == std::string::npos) {
                size_t k = i + 1;
                while (k < css.size() && (css[k] == ' ' || css[k] == '\t')) ++k;
                if (k < css.size() && (css[k] == '"' || css[k] == '\'')) {
                    slashPos = i;
                    // Consume one or more space-separated alt-text strings
                    while (k < css.size() && (css[k] == '"' || css[k] == '\'')) {
                        char q = css[k++];
                        while (k < css.size() && css[k] != q) {
                            if (css[k] == '\\' && k + 1 < css.size()) ++k;
                            ++k;
                        }
                        if (k < css.size()) ++k;
                        altEnd = k;
                        while (k < css.size() && (css[k] == ' ' || css[k] == '\t')) ++k;
                    }
                    i = altEnd;
                    continue;
                }
            }
            ++i;
        }
        if (slashPos != std::string::npos && altEnd != std::string::npos && altEnd > slashPos) {
            out.append(css, pos, slashPos - pos);
            out.append(css, altEnd, i - altEnd);
        } else {
            out.append(css, pos, i - pos);
        }
        pos = i;
    }
    return out;
}

// Recursive CSS math expression evaluator for min(...), max(...), clamp(min, val, max), and calc(...)
// Resolving px, vw, vh, vmin, vmax, em, rem, pt, and % cleanly for litehtml.
struct CssMathVal {
    double num = 0.0;
    bool isPercent = false;
    bool valid = false;
};

static bool evalCssMathExpression(const std::string& expr, double vw, double vh, bool keepPercent, CssMathVal& out);

static std::vector<std::string> splitCssTopLevelCommas(const std::string& s) {
    std::vector<std::string> parts;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '(') ++depth;
        else if (s[i] == ')' && depth > 0) --depth;
        else if (s[i] == ',' && depth == 0) {
            parts.push_back(trimASCII(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    parts.push_back(trimASCII(s.substr(start)));
    return parts;
}

static bool parseCssMathNumber(const std::string& s, size_t& pos, double vw, double vh, bool keepPercent, CssMathVal& out) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    if (pos >= s.size()) return false;

    // Handle nested min(...), max(...), clamp(...), calc(...)
    if (std::isalpha(static_cast<unsigned char>(s[pos]))) {
        size_t fStart = pos;
        while (pos < s.size() && (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '-')) ++pos;
        std::string fname = toLowerASCII(s.substr(fStart, pos - fStart));
        if (pos >= s.size() || s[pos] != '(') return false;
        int depth = 1;
        size_t argStart = pos + 1;
        ++pos;
        while (pos < s.size() && depth > 0) {
            if (s[pos] == '(') ++depth;
            else if (s[pos] == ')') --depth;
            ++pos;
        }
        if (depth != 0) return false;
        std::string inner = s.substr(argStart, (pos - 1) - argStart);
        if (fname == "calc") {
            return evalCssMathExpression(inner, vw, vh, keepPercent, out);
        }
        auto args = splitCssTopLevelCommas(inner);
        if (args.empty()) return false;
        // Check if every argument evaluates as pure percentage
        bool allPct = true;
        std::vector<CssMathVal> vals;
        vals.reserve(args.size());
        for (const auto& a : args) {
            CssMathVal v;
            if (!evalCssMathExpression(a, vw, vh, true, v)) return false;
            if (!v.isPercent) allPct = false;
            vals.push_back(v);
        }
        if (!allPct) {
            vals.clear();
            for (const auto& a : args) {
                CssMathVal v;
                if (!evalCssMathExpression(a, vw, vh, false, v)) return false;
                vals.push_back(v);
            }
        }
        out.isPercent = allPct && keepPercent;
        out.valid = true;
        if (fname == "min") {
            double best = vals[0].num;
            for (size_t i = 1; i < vals.size(); ++i) best = std::min(best, vals[i].num);
            out.num = best;
            return true;
        }
        if (fname == "max") {
            double best = vals[0].num;
            for (size_t i = 1; i < vals.size(); ++i) best = std::max(best, vals[i].num);
            out.num = best;
            return true;
        }
        if (fname == "clamp" && vals.size() == 3) {
            out.num = std::max(vals[0].num, std::min(vals[1].num, vals[2].num));
            return true;
        }
        return false;
    }

    if (s[pos] == '(') {
        int depth = 1;
        size_t innerStart = pos + 1;
        ++pos;
        while (pos < s.size() && depth > 0) {
            if (s[pos] == '(') ++depth;
            else if (s[pos] == ')') --depth;
            ++pos;
        }
        if (depth != 0) return false;
        return evalCssMathExpression(s.substr(innerStart, (pos - 1) - innerStart), vw, vh, keepPercent, out);
    }

    const char* startPtr = s.c_str() + pos;
    char* endPtr = nullptr;
    double val = std::strtod(startPtr, &endPtr);
    if (endPtr == startPtr) return false;
    pos = static_cast<size_t>(endPtr - s.c_str());

    size_t uStart = pos;
    if (pos < s.size() && s[pos] == '%') {
        ++pos;
    } else {
        while (pos < s.size() && std::isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
    }
    std::string unit = toLowerASCII(s.substr(uStart, pos - uStart));
    out.valid = true;
    out.isPercent = false;
    if (unit.empty() || unit == "px") {
        out.num = val;
    } else if (unit == "%") {
        if (keepPercent) { out.num = val; out.isPercent = true; }
        else { out.num = val * (vw / 100.0); }
    } else if (unit == "vw") {
        out.num = val * (vw / 100.0);
    } else if (unit == "vh") {
        out.num = val * (vh / 100.0);
    } else if (unit == "vmin") {
        out.num = val * (std::min(vw, vh) / 100.0);
    } else if (unit == "vmax") {
        out.num = val * (std::max(vw, vh) / 100.0);
    } else if (unit == "rem" || unit == "em") {
        out.num = val * 16.0;
    } else if (unit == "pt") {
        out.num = val * (96.0 / 72.0);
    } else if (unit == "ch") {
        out.num = val * 8.0;
    } else {
        return false;
    }
    return true;
}

static bool evalCssMathExpression(const std::string& expr, double vw, double vh, bool keepPercent, CssMathVal& out) {
    size_t pos = 0;
    auto parseTerm = [&](CssMathVal& termOut) -> bool {
        if (!parseCssMathNumber(expr, pos, vw, vh, keepPercent, termOut)) return false;
        while (true) {
            while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
            if (pos >= expr.size() || (expr[pos] != '*' && expr[pos] != '/')) break;
            char op = expr[pos++];
            CssMathVal rhs;
            if (!parseCssMathNumber(expr, pos, vw, vh, keepPercent, rhs)) return false;
            if (op == '*') termOut.num *= rhs.num;
            else {
                if (std::fabs(rhs.num) < 1e-9) return false;
                termOut.num /= rhs.num;
            }
            termOut.isPercent = termOut.isPercent || rhs.isPercent;
        }
        return true;
    };
    if (!parseTerm(out)) return false;
    while (true) {
        while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
        if (pos >= expr.size() || (expr[pos] != '+' && expr[pos] != '-')) break;
        char op = expr[pos++];
        CssMathVal rhs;
        if (!parseTerm(rhs)) return false;
        if (out.isPercent != rhs.isPercent) {
            if (keepPercent) return false;
        }
        out.num = (op == '+') ? (out.num + rhs.num) : (out.num - rhs.num);
    }
    while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
    return pos == expr.size();
}

static std::string resolveCssMathFunctions(const std::string& css, double vw, double vh) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("min(") == std::string::npos &&
        lcss.find("max(") == std::string::npos &&
        lcss.find("clamp(") == std::string::npos) {
        return css;
    }
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        // Find earliest min(, max(, or clamp(
        size_t best = std::string::npos;
        size_t nameLen = 0;
        for (const char* kw : {"min(", "max(", "clamp("}) {
            size_t kwLen = std::strlen(kw);
            size_t f = lcss.find(kw, pos);
            while (f != std::string::npos) {
                bool okBefore = (f == 0);
                if (!okBefore) {
                    char prev = css[f - 1];
                    okBefore = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '-' || prev == '_');
                }
                if (okBefore) {
                    if (best == std::string::npos || f < best) { best = f; nameLen = kwLen; }
                    break;
                }
                f = lcss.find(kw, f + 1);
            }
        }
        if (best == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, best - pos);
        int depth = 1;
        size_t j = best + nameLen;
        while (j < css.size() && depth > 0) {
            if (css[j] == '(') ++depth;
            else if (css[j] == ')') --depth;
            ++j;
        }
        if (depth != 0) {
            out.append(css, best, css.size() - best);
            break;
        }
        std::string fullCall = css.substr(best, j - best);
        CssMathVal res;
        size_t p0 = 0;
        if (parseCssMathNumber(fullCall, p0, vw, vh, true, res) && p0 == fullCall.size() && res.valid) {
            char buf[48];
            const char* unit = res.isPercent ? "%" : "px";
            if (std::fabs(res.num - std::round(res.num)) < 0.01) {
                std::snprintf(buf, sizeof(buf), "%d%s", static_cast<int>(std::lround(res.num)), unit);
            } else {
                std::snprintf(buf, sizeof(buf), "%.2f%s", res.num, unit);
            }
            out += buf;
        } else {
            out += fullCall;
        }
        pos = j;
    }
    return out;
}

// Forward CSS `letter-spacing: <val>` via litehtml's inherited `text-emphasis-style` property
// (`text-emphasis-style: "__mwls:<val>"`) so both text_width() and draw_text() honor exact letter spacing!
static std::string rewriteCssLetterSpacing(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("letter-spacing") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t lp = lcss.find("letter-spacing", pos);
        if (lp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (lp == 0);
        if (!okBefore) {
            char prev = css[lp - 1];
            okBefore = (prev == '{' || prev == ';' || std::isspace(static_cast<unsigned char>(prev)));
        }
        size_t after = lp + 14;
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, lp + 14 - pos);
            pos = lp + 14;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string rawVal = trimASCII(css.substr(valStart, valEnd - valStart));
        std::string lowVal = toLowerASCII(rawVal);
        bool imp = false;
        size_t impPos = lowVal.find("!important");
        if (impPos != std::string::npos) {
            imp = true;
            rawVal = trimASCII(rawVal.substr(0, impPos));
        }
        // Sanitize token to safe identifier characters
        std::string token;
        for (char ch : rawVal) {
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '-' || ch == '+') {
                token.push_back(ch);
            }
        }
        out.append(css, pos, lp - pos);
        if (!token.empty()) {
            out += "text-emphasis-style:__mwls_" + token + (imp ? " !important" : "");
        } else {
            out.append(css, lp, valEnd - lp);
        }
        pos = valEnd;
    }
    return out;
}

// Expand CSS Grid/Flexbox place-items / place-content / place-self shorthands into align-* + justify-*
static std::string expandCssPlaceShorthands(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("place-items") == std::string::npos &&
        lcss.find("place-content") == std::string::npos &&
        lcss.find("place-self") == std::string::npos) {
        return css;
    }
    struct Spec { const char* name; size_t len; const char* alignP; const char* justifyP; };
    static constexpr Spec kSpecs[3] = {
        {"place-items",   11, "align-items",   "justify-items"},
        {"place-content", 13, "align-content", "justify-content"},
        {"place-self",    10, "align-self",    "justify-self"}
    };
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t best = std::string::npos;
        int bestIdx = -1;
        for (int s = 0; s < 3; ++s) {
            size_t f = lcss.find(kSpecs[s].name, pos);
            while (f != std::string::npos) {
                bool okBefore = (f == 0 || css[f - 1] == '{' || css[f - 1] == ';' || std::isspace(static_cast<unsigned char>(css[f - 1])));
                size_t after = f + kSpecs[s].len;
                while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
                if (okBefore && after < css.size() && css[after] == ':') {
                    if (best == std::string::npos || f < best) { best = f; bestIdx = s; }
                    break;
                }
                f = lcss.find(kSpecs[s].name, f + 1);
            }
        }
        if (best == std::string::npos || bestIdx < 0) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        const auto& sp = kSpecs[bestIdx];
        size_t colon = css.find(':', best + sp.len);
        size_t valEnd = colon + 1;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string rawVal = trimASCII(css.substr(colon + 1, valEnd - (colon + 1)));
        std::string lowVal = toLowerASCII(rawVal);
        bool imp = false;
        size_t impPos = lowVal.find("!important");
        if (impPos != std::string::npos) {
            imp = true;
            rawVal = trimASCII(rawVal.substr(0, impPos));
        }
        // Split 1 or 2 tokens (e.g. "center" -> align=center, justify=center; "start end" -> align=start, justify=end)
        std::vector<std::string> toks;
        size_t ti = 0;
        while (ti < rawVal.size()) {
            while (ti < rawVal.size() && std::isspace(static_cast<unsigned char>(rawVal[ti]))) ++ti;
            size_t tj = ti;
            while (tj < rawVal.size() && !std::isspace(static_cast<unsigned char>(rawVal[tj]))) ++tj;
            if (tj > ti) toks.push_back(rawVal.substr(ti, tj - ti));
            ti = tj;
        }
        out.append(css, pos, best - pos);
        if (!toks.empty()) {
            std::string aVal = toks[0];
            std::string jVal = (toks.size() >= 2) ? toks[1] : toks[0];
            std::string impS = imp ? " !important" : "";
            out += std::string(sp.alignP) + ":" + aVal + impS + ";" + std::string(sp.justifyP) + ":" + jVal + impS;
        } else {
            out.append(css, best, valEnd - best);
        }
        pos = valEnd;
    }
    return out;
}

// Forward CSS `font-variant: small-caps` via litehtml's inherited `text-emphasis-style`
static std::string rewriteCssFontVariantSmallCaps(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("font-variant") == std::string::npos || lcss.find("small-caps") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t fp = lcss.find("font-variant", pos);
        if (fp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (fp == 0 || css[fp - 1] == '{' || css[fp - 1] == ';' || std::isspace(static_cast<unsigned char>(css[fp - 1])));
        size_t after = fp + 12;
        if (after < css.size() && css[after] == '-') {
            // e.g. font-variant-caps
            while (after < css.size() && (std::isalnum(static_cast<unsigned char>(css[after])) || css[after] == '-')) ++after;
        }
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, fp + 12 - pos);
            pos = fp + 12;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string lowVal = toLowerASCII(trimASCII(css.substr(valStart, valEnd - valStart)));
        out.append(css, pos, fp - pos);
        if (lowVal.find("small-caps") != std::string::npos) {
            bool imp = (lowVal.find("!important") != std::string::npos);
            out += "text-emphasis-style:__mwsc" + std::string(imp ? " !important" : "");
        } else {
            out.append(css, fp, valEnd - fp);
        }
        pos = valEnd;
    }
    return out;
}

// =========================================================================
// CSS @supports & CSS.supports() Feature Query Evaluator (not / and / or)
// =========================================================================
static bool evaluateCssSupportsDeclaration(const std::string& rawProp, const std::string& rawVal) {
    std::string prop = toLowerASCII(trimASCII(rawProp));
    std::string val = trimASCII(rawVal);
    if (prop.empty() || val.empty()) return false;
    // Strip trailing !important
    std::string lowVal = toLowerASCII(val);
    size_t impPos = lowVal.rfind("!important");
    if (impPos != std::string::npos && impPos + 10 == lowVal.size()) {
        lowVal = trimASCII(lowVal.substr(0, impPos));
    }
    if (lowVal.empty()) return false;
    // CSS Custom Properties (--foo: bar) are always supported!
    if (prop.rfind("--", 0) == 0 && prop.size() > 2) return true;
    // Basic balanced-paren syntax check
    int paren = 0;
    for (char ch : lowVal) {
        if (ch == '(') ++paren;
        else if (ch == ')') { if (--paren < 0) return false; }
    }
    if (paren != 0) return false;

    static const std::unordered_set<std::string> kSupportedProps = {
        "display", "position", "float", "clear", "visibility", "overflow", "overflow-x", "overflow-y",
        "z-index", "box-sizing", "width", "height", "min-width", "max-width", "min-height", "max-height",
        "aspect-ratio", "top", "right", "bottom", "left", "inset", "vertical-align", "order",
        "margin", "margin-top", "margin-right", "margin-bottom", "margin-left",
        "padding", "padding-top", "padding-right", "padding-bottom", "padding-left",
        "flex", "flex-direction", "flex-wrap", "flex-flow", "flex-grow", "flex-shrink", "flex-basis",
        "justify-content", "justify-items", "justify-self", "align-items", "align-content", "align-self",
        "place-items", "place-content", "place-self", "gap", "row-gap", "column-gap", "grid-gap",
        "grid", "grid-template", "grid-template-columns", "grid-template-rows", "grid-template-areas",
        "grid-column", "grid-column-start", "grid-column-end", "grid-row", "grid-row-start", "grid-row-end",
        "grid-area", "grid-auto-flow", "grid-auto-columns", "grid-auto-rows",
        "color", "background", "background-color", "background-image", "background-position",
        "background-size", "background-repeat", "background-clip", "background-origin", "background-attachment",
        "border", "border-width", "border-style", "border-color", "border-radius",
        "border-top", "border-right", "border-bottom", "border-left",
        "border-top-width", "border-right-width", "border-bottom-width", "border-left-width",
        "border-top-style", "border-right-style", "border-bottom-style", "border-left-style",
        "border-top-color", "border-right-color", "border-bottom-color", "border-left-color",
        "border-top-left-radius", "border-top-right-radius", "border-bottom-left-radius", "border-bottom-right-radius",
        "border-collapse", "border-spacing", "table-layout",
        "outline", "outline-width", "outline-style", "outline-color", "outline-offset",
        "box-shadow", "text-shadow", "opacity", "transform", "transform-origin",
        "transition", "transition-property", "transition-duration", "transition-timing-function", "transition-delay",
        "filter", "backdrop-filter", "mix-blend-mode", "clip-path", "cursor", "pointer-events",
        "user-select", "appearance", "content", "quotes",
        "font", "font-family", "font-size", "font-weight", "font-style", "font-variant",
        "line-height", "letter-spacing", "word-spacing", "text-align", "text-decoration",
        "text-decoration-line", "text-decoration-color", "text-decoration-style",
        "text-transform", "text-indent", "text-overflow", "white-space",
        "word-break", "overflow-wrap", "word-wrap",
        "list-style", "list-style-type", "list-style-position", "list-style-image"
    };
    if (kSupportedProps.find(prop) == kSupportedProps.end()) return false;

    // Validate specific value vocabularies for commonly feature-queried properties
    if (lowVal == "inherit" || lowVal == "initial" || lowVal == "unset" || lowVal.find("var(") != std::string::npos) {
        return true;
    }
    if (prop == "display") {
        static const std::unordered_set<std::string> kDisplays = {
            "block", "inline", "inline-block", "flex", "inline-flex", "grid", "inline-grid",
            "table", "inline-table", "table-row", "table-cell", "table-row-group",
            "table-header-group", "table-footer-group", "table-column", "table-column-group",
            "table-caption", "list-item", "none", "flow-root", "contents"
        };
        return kDisplays.find(lowVal) != kDisplays.end();
    }
    if (prop == "position") {
        return lowVal == "static" || lowVal == "relative" || lowVal == "absolute" ||
               lowVal == "fixed" || lowVal == "sticky";
    }
    if (prop == "mix-blend-mode") {
        return lowVal == "normal" || lowVal == "multiply" || lowVal == "screen" ||
               lowVal == "overlay" || lowVal == "darken" || lowVal == "lighten" || lowVal == "difference";
    }
    if (prop == "backdrop-filter" || prop == "filter") {
        return lowVal == "none" || lowVal.find("blur(") != std::string::npos ||
               lowVal.find("brightness(") != std::string::npos || lowVal.find("contrast(") != std::string::npos ||
               lowVal.find("grayscale(") != std::string::npos || lowVal.find("sepia(") != std::string::npos ||
               lowVal.find("invert(") != std::string::npos || lowVal.find("saturate(") != std::string::npos ||
               lowVal.find("opacity(") != std::string::npos || lowVal.find("drop-shadow(") != std::string::npos ||
               lowVal.find("hue-rotate(") != std::string::npos;
    }
    if (prop == "clip-path") {
        return lowVal == "none" || lowVal.find("circle(") != std::string::npos ||
               lowVal.find("ellipse(") != std::string::npos || lowVal.find("inset(") != std::string::npos ||
               lowVal.find("polygon(") != std::string::npos || lowVal.find("url(") != std::string::npos;
    }
    if (prop == "font-variant") {
        return lowVal == "normal" || lowVal == "small-caps" || lowVal == "none";
    }
    if (prop == "word-break") {
        return lowVal == "normal" || lowVal == "break-all" || lowVal == "keep-all" || lowVal == "break-word";
    }
    if (prop == "overflow-wrap" || prop == "word-wrap") {
        return lowVal == "normal" || lowVal == "break-word" || lowVal == "anywhere";
    }
    return true;
}

static bool evaluateCssSupportsCondition(const std::string& rawCond, int depth = 0) {
    if (depth > 16) return false;
    std::string s = trimASCII(rawCond);
    if (s.empty()) return false;

    // Strip redundant outer balanced parens only if the opening '(' matches the very last ')'
    while (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        int d = 0;
        bool closesEarly = false;
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') { --d; if (d == 0) { closesEarly = true; break; } }
        }
        if (closesEarly || d != 1) break;
        s = trimASCII(s.substr(1, s.size() - 2));
    }
    if (s.empty()) return false;

    std::string low = toLowerASCII(s);
    auto isWordSep = [](char ch) {
        return std::isspace(static_cast<unsigned char>(ch)) || ch == '(' || ch == ')';
    };

    // Split top-level `or` (lowest precedence)
    {
        int d = 0;
        std::vector<std::string> parts;
        size_t start = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 2 <= low.size() && low.compare(i, 2, "or") == 0 &&
                     (i == 0 || isWordSep(low[i - 1])) &&
                     (i + 2 == low.size() || isWordSep(low[i + 2]))) {
                parts.push_back(s.substr(start, i - start));
                start = i + 2;
                i += 1;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(start));
            for (const auto& p : parts) {
                if (evaluateCssSupportsCondition(p, depth + 1)) return true;
            }
            return false;
        }
    }

    // Split top-level `and`
    {
        int d = 0;
        std::vector<std::string> parts;
        size_t start = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 3 <= low.size() && low.compare(i, 3, "and") == 0 &&
                     (i == 0 || isWordSep(low[i - 1])) &&
                     (i + 3 == low.size() || isWordSep(low[i + 3]))) {
                parts.push_back(s.substr(start, i - start));
                start = i + 3;
                i += 2;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(start));
            for (const auto& p : parts) {
                if (!evaluateCssSupportsCondition(p, depth + 1)) return false;
            }
            return true;
        }
    }

    // Unary `not (...)`
    if (low.size() > 3 && low.compare(0, 3, "not") == 0 && isWordSep(low[3])) {
        return !evaluateCssSupportsCondition(s.substr(3), depth + 1);
    }

    // Optional selector(...) function query
    if (low.rfind("selector(", 0) == 0 && s.back() == ')') {
        std::string inner = trimASCII(s.substr(9, s.size() - 10));
        return !inner.empty() && inner.find(":has(") == std::string::npos;
    }

    // Leaf `prop: value` declaration
    size_t colon = s.find(':');
    if (colon == std::string::npos) return false;
    return evaluateCssSupportsDeclaration(s.substr(0, colon), s.substr(colon + 1));
}

static std::string resolveCssSupportsRules(const std::string& css, int depth = 0) {
    if (depth > 8) return css;
    std::string low = toLowerASCII(css);
    if (low.find("@supports") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t sp = low.find("@supports", pos);
        if (sp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, sp - pos);
        size_t brace = css.find('{', sp + 9);
        if (brace == std::string::npos) {
            out.append(css, sp, css.size() - sp);
            break;
        }
        std::string cond = trimASCII(css.substr(sp + 9, brace - (sp + 9)));
        int bdepth = 1;
        size_t j = brace + 1;
        bool inStr = false;
        char strCh = 0;
        while (j < css.size() && bdepth > 0) {
            char ch = css[j];
            if (inStr) {
                if (ch == '\\' && j + 1 < css.size()) { j += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{') ++bdepth;
                else if (ch == '}') --bdepth;
            }
            ++j;
        }
        if (bdepth != 0) {
            out.append(css, sp, css.size() - sp);
            break;
        }
        std::string body = css.substr(brace + 1, j - brace - 2);
        if (evaluateCssSupportsCondition(cond)) {
            out += resolveCssSupportsRules(body, depth + 1);
        }
        pos = j;
    }
    return out;
}

// Resolve @supports, @media calc(...), CSS Generated Content alt-text, min()/max()/clamp(), letter-spacing, small-caps, and place-*!
static std::string preprocessCssForLitehtml(const std::string& rawCss, int viewportW = 1024, int viewportH = 768) {
    double vw = static_cast<double>(std::max(160, viewportW));
    double vh = static_cast<double>(std::max(120, viewportH));
    std::string css = resolveCssSupportsRules(rawCss);
    css = stripCssContentAltText(css);
    css = resolveCssMathFunctions(css, vw, vh);
    css = rewriteCssFontVariantSmallCaps(css);
    css = rewriteCssLetterSpacing(css);
    css = expandCssPlaceShorthands(css);
    if (css.find("calc(") == std::string::npos || css.find("@media") == std::string::npos) {
        return css;
    }
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t mpos = css.find("@media", pos);
        if (mpos == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, mpos - pos);
        size_t brace = css.find('{', mpos);
        if (brace == std::string::npos) {
            out.append(css, mpos, css.size() - mpos);
            break;
        }
        std::string hdr = css.substr(mpos, brace - mpos);
        std::string fixedHdr;
        size_t hi = 0;
        while (hi < hdr.size()) {
            size_t cpos = hdr.find("calc(", hi);
            if (cpos == std::string::npos) {
                fixedHdr.append(hdr, hi, hdr.size() - hi);
                break;
            }
            fixedHdr.append(hdr, hi, cpos - hi);
            int depth = 1;
            size_t j = cpos + 5;
            while (j < hdr.size() && depth > 0) {
                if (hdr[j] == '(') ++depth;
                else if (hdr[j] == ')') --depth;
                ++j;
            }
            if (depth != 0) {
                fixedHdr.append(hdr, cpos, hdr.size() - cpos);
                break;
            }
            std::string expr = trimASCII(hdr.substr(cpos + 5, j - (cpos + 5) - 1));
            float a = 0.0f, b = 0.0f;
            char unitA[8] = {}, op = 0, unitB[8] = {};
            if (std::sscanf(expr.c_str(), "%f%7[a-zA-Z] %c %f%7[a-zA-Z]", &a, unitA, &op, &b, unitB) == 5 &&
                (op == '+' || op == '-') && std::strcmp(unitA, unitB) == 0) {
                float res = (op == '+') ? (a + b) : (a - b);
                char numBuf[48];
                if (std::fabs(res - std::round(res)) < 0.001f) {
                    std::snprintf(numBuf, sizeof(numBuf), "%d%s", static_cast<int>(std::lround(res)), unitA);
                } else {
                    std::snprintf(numBuf, sizeof(numBuf), "%.3f%s", res, unitA);
                }
                fixedHdr += numBuf;
            } else {
                fixedHdr.append(hdr, cpos, j - cpos);
            }
            hi = j;
        }
        out += fixedHdr;
        out.push_back('{');
        pos = brace + 1;
    }
    return out;
}

static std::string preprocessCssMediaCalc(const std::string& rawCss) {
    return preprocessCssForLitehtml(rawCss, 1024, 768);
}

// Preprocess <style> blocks and inline style="..." attributes against live viewport (vw, vh)
static std::string preprocessHtmlCssForLitehtml(const std::string& html, int viewportW, int viewportH) {
    std::string lhtml = toLowerASCII(html);
    bool hasStyleTag = (lhtml.find("<style") != std::string::npos);
    bool hasMathOrLs = (lhtml.find("min(") != std::string::npos ||
                        lhtml.find("max(") != std::string::npos ||
                        lhtml.find("clamp(") != std::string::npos ||
                        lhtml.find("letter-spacing") != std::string::npos ||
                        lhtml.find("small-caps") != std::string::npos ||
                        lhtml.find("place-items") != std::string::npos ||
                        lhtml.find("place-content") != std::string::npos ||
                        lhtml.find("place-self") != std::string::npos);
    bool hasStyleNeeds = hasStyleTag && (hasMathOrLs ||
                        lhtml.find("@supports") != std::string::npos ||
                        (lhtml.find("@media") != std::string::npos && lhtml.find("calc(") != std::string::npos) ||
                        lhtml.find("content:") != std::string::npos);
    if (!hasStyleNeeds && !hasMathOrLs) return html;

    std::string work = html;
    if (hasStyleNeeds) {
        std::string fixed;
        fixed.reserve(work.size() + 64);
        size_t sp = 0;
        while (sp < work.size()) {
            size_t st = lhtml.find("<style", sp);
            if (st == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            size_t gt = work.find('>', st);
            if (gt == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            size_t en = lhtml.find("</style>", gt + 1);
            if (en == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            fixed.append(work, sp, gt + 1 - sp);
            fixed += preprocessCssForLitehtml(work.substr(gt + 1, en - (gt + 1)), viewportW, viewportH);
            fixed.append(work, en, 8);
            sp = en + 8;
        }
        work = std::move(fixed);
        lhtml = toLowerASCII(work);
    }

    // Rewrite inline style="..." attributes containing min()/max()/clamp()/letter-spacing/small-caps/place-*
    if (lhtml.find("style=") != std::string::npos && hasMathOrLs) {
        std::string out;
        out.reserve(work.size() + 64);
        size_t p = 0;
        while (p < work.size()) {
            size_t stPos = lhtml.find("style=", p);
            if (stPos == std::string::npos) {
                out.append(work, p, work.size() - p);
                break;
            }
            bool okBefore = (stPos == 0 || std::isspace(static_cast<unsigned char>(work[stPos - 1])));
            size_t vs = stPos + 6;
            if (!okBefore || vs >= work.size() || (work[vs] != '"' && work[vs] != '\'')) {
                out.append(work, p, vs - p);
                p = vs;
                continue;
            }
            char q = work[vs];
            size_t ve = work.find(q, vs + 1);
            if (ve == std::string::npos) {
                out.append(work, p, work.size() - p);
                break;
            }
            std::string val = work.substr(vs + 1, ve - (vs + 1));
            std::string lval = toLowerASCII(val);
            if (lval.find("min(") != std::string::npos || lval.find("max(") != std::string::npos ||
                lval.find("clamp(") != std::string::npos || lval.find("letter-spacing") != std::string::npos ||
                lval.find("small-caps") != std::string::npos ||
                lval.find("place-items") != std::string::npos || lval.find("place-content") != std::string::npos ||
                lval.find("place-self") != std::string::npos) {
                std::string rewritten = preprocessCssForLitehtml(val, viewportW, viewportH);
                out.append(work, p, vs + 1 - p);
                out += rewritten;
                out.push_back(q);
            } else {
                out.append(work, p, ve + 1 - p);
            }
            p = ve + 1;
        }
        work = std::move(out);
    }
    return work;
}

static bool hasAnyRadius(const litehtml::border_radiuses& r) {
    return r.top_left_x.value() > 0.01f || r.top_left_y.value() > 0.01f ||
           r.top_right_x.value() > 0.01f || r.top_right_y.value() > 0.01f ||
           r.bottom_left_x.value() > 0.01f || r.bottom_left_y.value() > 0.01f ||
           r.bottom_right_x.value() > 0.01f || r.bottom_right_y.value() > 0.01f;
}

struct ActiveClipBox {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    struct RoundedNode {
        float x, y, w, h;
        litehtml::border_radiuses rad;
    };
    static constexpr int kMaxRoundedClips = 8;
    RoundedNode roundedClips[kMaxRoundedClips];
    int roundedClipCount = 0;

    bool hasRoundedClips() const { return roundedClipCount > 0; }

    // A rounded rectangle is convex, so [rx0, rx1) x [ry0, ry1) has 100% coverage iff all 4 corners have sd <= -0.5!
    bool isRectFullyInsideRoundedClips(int rx0, int ry0, int rx1, int ry1) const {
        if (roundedClipCount == 0) return true;
        if (rx0 >= rx1 || ry0 >= ry1) return true;
        float fx0 = static_cast<float>(rx0) + 0.5f;
        float fy0 = static_cast<float>(ry0) + 0.5f;
        float fx1 = static_cast<float>(rx1 - 1) + 0.5f;
        float fy1 = static_cast<float>(ry1 - 1) + 0.5f;
        for (int i = 0; i < roundedClipCount; ++i) {
            const auto& rc = roundedClips[i];
            if (roundedRectSDF(fx0, fy0, rc.x, rc.y, rc.w, rc.h, rc.rad) > -0.5f) return false;
            if (roundedRectSDF(fx1, fy0, rc.x, rc.y, rc.w, rc.h, rc.rad) > -0.5f) return false;
            if (roundedRectSDF(fx0, fy1, rc.x, rc.y, rc.w, rc.h, rc.rad) > -0.5f) return false;
            if (roundedRectSDF(fx1, fy1, rc.x, rc.y, rc.w, rc.h, rc.rad) > -0.5f) return false;
        }
        return true;
    }

    float coverage(int gx, int gy) const {
        if (gx < x0 || gx >= x1 || gy < y0 || gy >= y1) return 0.0f;
        float cov = 1.0f;
        float fx = static_cast<float>(gx) + 0.5f;
        float fy = static_cast<float>(gy) + 0.5f;
        for (int i = 0; i < roundedClipCount; ++i) {
            const auto& rc = roundedClips[i];
            float sd = roundedRectSDF(fx, fy, rc.x, rc.y, rc.w, rc.h, rc.rad);
            if (sd >= 0.5f) return 0.0f;
            if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
        }
        return cov;
    }
};

static ActiveClipBox computeClipBox(const QuickDraw& qd, int originOffX, int originOffY,
                                    const litehtml::clipping* clipChain) {
    ActiveClipBox out;
    const GrafState& st = qd.state();
    out.x0 = std::max<int>(0, st.clipRect.left);
    out.y0 = std::max<int>(0, st.clipRect.top);
    out.x1 = std::min<int>(qd.screenWidth(), st.clipRect.right);
    out.y1 = std::min<int>(qd.screenHeight(), st.clipRect.bottom);
    int gxOff = st.origin.h + originOffX;
    int gyOff = st.origin.v + originOffY;

    if (clipChain) {
        clipChain->apply([&](const litehtml::clipping& node) {
            const auto& p = node.pos();
            if (node.clips_x()) {
                out.x0 = std::max(out.x0, gxOff + static_cast<int>(std::floor(p.x.value())));
                out.x1 = std::min(out.x1, gxOff + static_cast<int>(std::ceil(p.x.value() + p.width.value())));
            }
            if (node.clips_y()) {
                out.y0 = std::max(out.y0, gyOff + static_cast<int>(std::floor(p.y.value())));
                out.y1 = std::min(out.y1, gyOff + static_cast<int>(std::ceil(p.y.value() + p.height.value())));
            }
            if (hasAnyRadius(node.radius()) && out.roundedClipCount < ActiveClipBox::kMaxRoundedClips) {
                out.roundedClips[out.roundedClipCount++] = {
                    static_cast<float>(gxOff) + p.x.value(),
                    static_cast<float>(gyOff) + p.y.value(),
                    p.width.value(),
                    p.height.value(),
                    node.radius()
                };
            }
        });
    }
    return out;
}

static inline void blendPixelFast(QuickDraw& qd, int gx, int gy, RGBColor src, uint8_t alpha) {
    if (alpha == 0) return;
    if (!qd.colorMode()) {
        if (alpha >= 128) {
            int lum = (src.r * 3 + src.g * 6 + src.b) / 10;
            qd.setPixelGlobal(gx, gy, lum < 140);
        }
        return;
    }
    if (alpha >= 253) {
        qd.setPixelRGBGlobal(gx, gy, src);
        return;
    }
    int sw = qd.screenWidth();
    const uint8_t* cfb = qd.colorFramebuffer();
    size_t off = static_cast<size_t>((gy * sw + gx) * 3);
    uint32_t a = alpha;
    uint32_t inv = 255u - a;
    qd.setPixelRGBGlobal(gx, gy, {
        static_cast<uint8_t>(((src.r * a + cfb[off + 0] * inv + 128u) * 257u) >> 16),
        static_cast<uint8_t>(((src.g * a + cfb[off + 1] * inv + 128u) * 257u) >> 16),
        static_cast<uint8_t>(((src.b * a + cfb[off + 2] * inv + 128u) * 257u) >> 16)
    });
}

static litehtml::web_color sampleGradientStops(const std::vector<litehtml::background_layer::color_point>& pts, float t) {
    if (pts.empty()) return litehtml::web_color::transparent;
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= pts.front().offset) return pts.front().color;
    if (t >= pts.back().offset) return pts.back().color;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const auto& a = pts[i];
        const auto& b = pts[i + 1];
        if (t >= a.offset && t <= b.offset) {
            float span = b.offset - a.offset;
            float u = (span > 1e-6f) ? (t - a.offset) / span : 0.0f;
            return litehtml::web_color(
                static_cast<litehtml::byte>(std::clamp(static_cast<int>(std::lround(a.color.red   + (b.color.red   - a.color.red)   * u)), 0, 255)),
                static_cast<litehtml::byte>(std::clamp(static_cast<int>(std::lround(a.color.green + (b.color.green - a.color.green) * u)), 0, 255)),
                static_cast<litehtml::byte>(std::clamp(static_cast<int>(std::lround(a.color.blue  + (b.color.blue  - a.color.blue)  * u)), 0, 255)),
                static_cast<litehtml::byte>(std::clamp(static_cast<int>(std::lround(a.color.alpha + (b.color.alpha - a.color.alpha) * u)), 0, 255))
            );
        }
    }
    return pts.back().color;
}

static void blitRgbaBilinear(QuickDraw& qd, const DecodedImage& img,
                             int dstX, int dstY, int dstW, int dstH,
                             const ActiveClipBox& clip,
                             const litehtml::position* radBox,
                             const litehtml::border_radiuses* rad,
                             float opacityMul,
                             const std::function<float(int, int)>* maskFn = nullptr,
                             const std::function<void(RGBColor&, uint8_t&)>* filterFn = nullptr) {
    if (!img.ready || img.width <= 0 || img.height <= 0 || dstW <= 0 || dstH <= 0 || opacityMul <= 0.001f) return;
    int cx0 = std::max(dstX, clip.x0);
    int cy0 = std::max(dstY, clip.y0);
    int cx1 = std::min(dstX + dstW, clip.x1);
    int cy1 = std::min(dstY + dstH, clip.y1);
    if (cx0 >= cx1 || cy0 >= cy1) return;

    static const uint8_t kBayer4x4[4][4] = {
        {  8, 136,  40, 168},
        {200,  72, 232, 104},
        { 56, 184,  24, 152},
        {248, 120, 216,  88}
    };

    const bool color = qd.colorMode();
    const int sw = img.width;
    const int sh = img.height;
    const uint8_t* rgba = img.rgba.data();
    const bool useRad = (radBox && rad && hasAnyRadius(*rad));
    const bool exactSize = (sw == dstW && sh == dstH);
    const bool needRoundClip = clip.hasRoundedClips() && !clip.isRectFullyInsideRoundedClips(cx0, cy0, cx1, cy1);

    // Ultra-fast integer 1:1 blit for unclipped, unrounded, unmasked, unfiltered opaque/alpha images
    if (exactSize && !useRad && !maskFn && !filterFn && !needRoundClip && opacityMul >= 0.996f && color) {
        const int fbW = qd.screenWidth();
        const uint8_t* cfb = qd.colorFramebuffer();
        for (int gy = cy0; gy < cy1; ++gy) {
            const uint8_t* srcRow = rgba + static_cast<size_t>((gy - dstY) * sw + (cx0 - dstX)) * 4;
            const uint8_t* dstRow = cfb + static_cast<size_t>(gy * fbW) * 3;
            for (int gx = cx0; gx < cx1; ++gx, srcRow += 4) {
                uint32_t a = srcRow[3];
                if (a == 0) continue;
                if (a >= 253) {
                    qd.setPixelRGBGlobal(gx, gy, {srcRow[0], srcRow[1], srcRow[2]});
                } else {
                    const uint8_t* d = dstRow + static_cast<size_t>(gx) * 3;
                    uint32_t inv = 255u - a;
                    qd.setPixelRGBGlobal(gx, gy, {
                        static_cast<uint8_t>(((srcRow[0] * a + d[0] * inv + 128u) * 257u) >> 16),
                        static_cast<uint8_t>(((srcRow[1] * a + d[1] * inv + 128u) * 257u) >> 16),
                        static_cast<uint8_t>(((srcRow[2] * a + d[2] * inv + 128u) * 257u) >> 16)
                    });
                }
            }
        }
        return;
    }

    for (int gy = cy0; gy < cy1; ++gy) {
        float fy = (static_cast<float>(gy - dstY) + 0.5f) * static_cast<float>(sh) / static_cast<float>(dstH) - 0.5f;
        int sy0 = std::clamp(static_cast<int>(std::floor(fy)), 0, sh - 1);
        int sy1 = std::min(sh - 1, sy0 + 1);
        float ty = std::clamp(fy - static_cast<float>(sy0), 0.0f, 1.0f);

        for (int gx = cx0; gx < cx1; ++gx) {
            float cov = !needRoundClip ? 1.0f : clip.coverage(gx, gy);
            if (cov <= 0.001f) continue;
            if (useRad) {
                float sd = roundedRectSDF(static_cast<float>(gx) + 0.5f, static_cast<float>(gy) + 0.5f,
                                          radBox->x.value(), radBox->y.value(),
                                          radBox->width.value(), radBox->height.value(), *rad);
                if (sd >= 0.5f) continue;
                if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
            }
            if (maskFn) {
                cov *= (*maskFn)(gx, gy);
                if (cov <= 0.002f) continue;
            }

            uint8_t r, g, b, a;
            if (exactSize) {
                const uint8_t* p = rgba + static_cast<size_t>((gy - dstY) * sw + (gx - dstX)) * 4;
                r = p[0]; g = p[1]; b = p[2]; a = p[3];
            } else {
                float fx = (static_cast<float>(gx - dstX) + 0.5f) * static_cast<float>(sw) / static_cast<float>(dstW) - 0.5f;
                int sx0 = std::clamp(static_cast<int>(std::floor(fx)), 0, sw - 1);
                int sx1 = std::min(sw - 1, sx0 + 1);
                float tx = std::clamp(fx - static_cast<float>(sx0), 0.0f, 1.0f);

                const uint8_t* p00 = rgba + static_cast<size_t>(sy0 * sw + sx0) * 4;
                const uint8_t* p10 = rgba + static_cast<size_t>(sy0 * sw + sx1) * 4;
                const uint8_t* p01 = rgba + static_cast<size_t>(sy1 * sw + sx0) * 4;
                const uint8_t* p11 = rgba + static_cast<size_t>(sy1 * sw + sx1) * 4;
                float w00 = (1.0f - tx) * (1.0f - ty);
                float w10 = tx * (1.0f - ty);
                float w01 = (1.0f - tx) * ty;
                float w11 = tx * ty;
                float fa = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
                a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(fa)), 0, 255));
                if (a == 0) continue;
                // Premultiplied interpolation avoids dark halos around transparent PNG/SVG edges!
                float pa00 = p00[3] * w00, pa10 = p10[3] * w10, pa01 = p01[3] * w01, pa11 = p11[3] * w11;
                float aSum = pa00 + pa10 + pa01 + pa11;
                if (aSum > 1e-3f) {
                    r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((p00[0] * pa00 + p10[0] * pa10 + p01[0] * pa01 + p11[0] * pa11) / aSum)), 0, 255));
                    g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((p00[1] * pa00 + p10[1] * pa10 + p01[1] * pa01 + p11[1] * pa11) / aSum)), 0, 255));
                    b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((p00[2] * pa00 + p10[2] * pa10 + p01[2] * pa01 + p11[2] * pa11) / aSum)), 0, 255));
                } else {
                    r = g = b = 0;
                }
            }

            uint8_t effA = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(a * cov * opacityMul)), 0, 255));
            if (effA == 0) continue;

            RGBColor rgb{r, g, b};
            if (filterFn) {
                (*filterFn)(rgb, effA);
                if (effA == 0) continue;
            }

            if (color) {
                blendPixelFast(qd, gx, gy, rgb, effA);
            } else if (effA >= 64) {
                int lum = (rgb.r * 77 + rgb.g * 150 + rgb.b * 29) >> 8;
                bool black = (lum < kBayer4x4[gy & 3][gx & 3]);
                qd.setPixelGlobal(gx, gy, black);
            }
        }
    }
}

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

#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
static std::string shellSingleQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}
#endif
#endif

static std::string formatTimestamp(double sec) {
    if (sec < 0) sec = 0;
    int total = static_cast<int>(sec);
    int h = total / 3600;
    int m = (total % 3600) / 60;
    int s = total % 60;
    char buf[32];
    if (h > 0) std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, s);
    else std::snprintf(buf, sizeof(buf), "%d:%02d", m, s);
    return buf;
}

// =========================================================================
// HTML Preprocessor (lazy images, srcset, <picture>, <details>, <base>, YouTube watch)
// =========================================================================
static std::string pickBestSrcsetUrl(const std::string& srcset, int targetWidth = 800) {
    // Format: "url1 1x, url2 1.5x, url3 2x" or "url1 320w, url2 640w, url3 1200w"
    struct Cand {
        std::string url;
        float widthW = 0.0f;
        float densityX = 1.0f;
        bool hasWidth = false;
    };
    std::vector<Cand> cands;
    size_t pos = 0;
    while (pos < srcset.size()) {
        while (pos < srcset.size() && (std::isspace(static_cast<unsigned char>(srcset[pos])) || srcset[pos] == ',')) ++pos;
        if (pos >= srcset.size()) break;
        size_t urlStart = pos;
        bool isDataUri = (srcset.compare(pos, 5, "data:") == 0 || srcset.compare(pos, 5, "DATA:") == 0);
        while (pos < srcset.size() && !std::isspace(static_cast<unsigned char>(srcset[pos]))) {
            if (srcset[pos] == ',' && !isDataUri) break;
            ++pos;
        }
        std::string url = srcset.substr(urlStart, pos - urlStart);
        while (!url.empty() && url.back() == ',') url.pop_back();
        size_t comma = srcset.find(',', pos);
        std::string desc = trimASCII((comma == std::string::npos) ? srcset.substr(pos) : srcset.substr(pos, comma - pos));
        if (!url.empty()) {
            Cand c;
            c.url = url;
            if (!desc.empty()) {
                char last = static_cast<char>(std::tolower(static_cast<unsigned char>(desc.back())));
                float v = std::strtof(desc.c_str(), nullptr);
                if (last == 'w' && v > 0.0f) {
                    c.widthW = v;
                    c.hasWidth = true;
                } else if (last == 'x' && v > 0.0f) {
                    c.densityX = v;
                }
            }
            cands.push_back(std::move(c));
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    if (cands.empty()) return {};
    bool anyW = false;
    for (const auto& c : cands) if (c.hasWidth) { anyW = true; break; }
    if (anyW) {
        // Pick smallest width >= targetWidth, or largest available if all are smaller
        const Cand* bestGe = nullptr;
        const Cand* bestMax = nullptr;
        for (const auto& c : cands) {
            if (!c.hasWidth) continue;
            if (!bestMax || c.widthW > bestMax->widthW) bestMax = &c;
            if (c.widthW >= static_cast<float>(targetWidth)) {
                if (!bestGe || c.widthW < bestGe->widthW) bestGe = &c;
            }
        }
        if (bestGe) return bestGe->url;
        if (bestMax) return bestMax->url;
    }
    // Density descriptors: prefer closest to 1x (or 1.5x/2x if no 1x)
    const Cand* best = &cands[0];
    float bestDist = std::fabs(best->densityX - 1.0f);
    for (const auto& c : cands) {
        float d = std::fabs(c.densityX - 1.0f);
        if (d < bestDist) { bestDist = d; best = &c; }
    }
    return best->url;
}

static bool pictureSourceMediaMatches(const std::string& mediaAttr, int viewportWidth) {
    std::string m = toLowerASCII(trimASCII(mediaAttr));
    if (m.empty() || m == "all" || m == "screen") return true;
    if (m.find("print") != std::string::npos) return false;
    if (m.find("prefers-color-scheme") != std::string::npos && m.find("dark") != std::string::npos) return false;
    auto checkPxBound = [&](const char* key, bool isMin) -> bool {
        size_t p = m.find(key);
        if (p == std::string::npos) return true;
        p += std::strlen(key);
        while (p < m.size() && (std::isspace(static_cast<unsigned char>(m[p])) || m[p] == ':')) ++p;
        float px = std::strtof(m.c_str() + p, nullptr);
        if (px <= 0.0f) return true;
        return isMin ? (static_cast<float>(viewportWidth) >= px) : (static_cast<float>(viewportWidth) <= px);
    };
    if (!checkPxBound("min-width", true)) return false;
    if (!checkPxBound("max-width", false)) return false;
    return true;
}

static bool pictureSourceTypeSupported(const std::string& typeAttr) {
    std::string t = toLowerASCII(trimASCII(typeAttr));
    if (t.empty()) return true;
    if (t.find("avif") != std::string::npos || t.find("jxl") != std::string::npos ||
        t.find("heic") != std::string::npos || t.find("heif") != std::string::npos) {
        return false;
    }
    return true;
}

static std::string extractJsonStringField(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t k = json.find(needle);
    if (k == std::string::npos) return {};
    size_t colon = json.find(':', k + needle.size());
    if (colon == std::string::npos) return {};
    size_t q1 = json.find('"', colon + 1);
    if (q1 == std::string::npos) return {};
    std::string out;
    for (size_t i = q1 + 1; i < json.size(); ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) {
            char n = json[++i];
            if (n == '"' || n == '\\' || n == '/') out.push_back(n);
            else if (n == 'n') out.push_back('\n');
            else if (n == 't') out.push_back('\t');
            else out.push_back(n);
        } else if (json[i] == '"') {
            break;
        } else {
            out.push_back(json[i]);
        }
    }
    return out;
}

static std::string maybeEnhanceYouTubeWatchHtml(const std::string& url, const std::string& html) {
    std::string lowUrl = toLowerASCII(url);
    bool isYtWatch = (lowUrl.find("youtube.com/watch") != std::string::npos ||
                      lowUrl.find("youtu.be/") != std::string::npos);
    if (!isYtWatch) return html;
    // If page already has a visible <video> tag with a playable src, leave it untouched
    if (toLowerASCII(html).find("<video") != std::string::npos) return html;

    // Extract video ID
    std::string vid;
    size_t vp = url.find("v=");
    if (vp != std::string::npos) {
        vp += 2;
        size_t ve = url.find_first_of("&#", vp);
        vid = (ve == std::string::npos) ? url.substr(vp) : url.substr(vp, ve - vp);
    } else {
        size_t yb = lowUrl.find("youtu.be/");
        if (yb != std::string::npos) {
            yb += 9;
            size_t ve = url.find_first_of("?&#/", yb);
            vid = (ve == std::string::npos) ? url.substr(yb) : url.substr(yb, ve - yb);
        }
    }
    if (vid.empty()) return html;

    // Query official public YouTube oEmbed endpoint (no bot bypass, standard public API!)
    std::string oembedUrl = "https://www.youtube.com/oembed?url=https://www.youtube.com/watch?v=" +
                            percentEncodeQuery(vid) + "&format=json";
    HttpResponse oe = HttpClient::getCached(oembedUrl, url, 6);
    if (!oe.ok || oe.body.empty()) return html;

    std::string json = oe.bodyAsString();
    std::string title = extractJsonStringField(json, "title");
    std::string author = extractJsonStringField(json, "author_name");
    std::string authorUrl = extractJsonStringField(json, "author_url");
    std::string thumb = extractJsonStringField(json, "thumbnail_url");
    if (title.empty()) title = "YouTube Video (" + vid + ")";
    if (thumb.empty()) thumb = "https://i.ytimg.com/vi/" + vid + "/hqdefault.jpg";

    std::string watchCanonical = "https://www.youtube.com/watch?v=" + vid;
    return
        "<!DOCTYPE html><html><head><title>" + escapeHtml(title) + " - YouTube</title>"
        "<style>"
        "body { margin: 0; font-family: Roboto, Arial, sans-serif; background: #ffffff; color: #0f0f0f; }"
        ".yt-hdr { display: flex; align-items: center; justify-content: space-between; height: 56px; padding: 0 24px; border-bottom: 1px solid #e5e5e5; }"
        ".yt-brand { display: flex; align-items: center; gap: 6px; font-size: 20px; font-weight: bold; color: #0f0f0f; text-decoration: none; }"
        ".yt-search { display: flex; align-items: center; width: 460px; border: 1px solid #cccccc; border-radius: 20px; padding: 4px 12px; background: #fff; }"
        ".yt-main { max-width: 960px; margin: 20px auto; padding: 0 24px; }"
        ".yt-title { font-size: 20px; font-weight: 700; margin: 14px 0 8px 0; color: #0f0f0f; }"
        ".yt-meta { display: flex; align-items: center; justify-content: space-between; padding: 8px 0 14px 0; border-bottom: 1px solid #e5e5e5; }"
        ".yt-author { font-size: 15px; font-weight: 600; color: #0f0f0f; text-decoration: none; }"
        ".yt-pill { background: #f2f2f2; color: #0f0f0f; border-radius: 18px; padding: 8px 16px; font-size: 13px; font-weight: 600; text-decoration: none; }"
        ".yt-desc { margin-top: 14px; padding: 12px 14px; background: #f2f2f2; border-radius: 12px; font-size: 14px; line-height: 1.5; color: #222; }"
        "</style></head><body>"
        "<div class=\"yt-hdr\">"
        "  <a class=\"yt-brand\" href=\"https://www.youtube.com/\">"
        "    <svg width=\"30\" height=\"22\" viewBox=\"0 0 30 22\"><rect x=\"0\" y=\"0\" width=\"30\" height=\"22\" rx=\"6\" fill=\"#FF0000\"/><polygon points=\"12,6 12,16 21,11\" fill=\"#FFFFFF\"/></svg>"
        "    <span>YouTube</span>"
        "  </a>"
        "  <form action=\"https://www.youtube.com/results\" method=\"get\" class=\"yt-search\">"
        "    <input name=\"search_query\" placeholder=\"Search\" style=\"border:0;width:375px;height:28px;background:transparent;\">"
        "    <input type=\"submit\" value=\"Search\" style=\"border:0;background:#f0f0f0;border-radius:14px;width:68px;height:28px;color:#0f0f0f;\">"
        "  </form>"
        "</div>"
        "<div class=\"yt-main\">"
        "  <video width=\"854\" height=\"480\" controls poster=\"" + escapeHtml(thumb) + "\" data-yt-url=\"" + escapeHtml(watchCanonical) + "\"></video>"
        "  <div class=\"yt-title\">" + escapeHtml(title) + "</div>"
        "  <div class=\"yt-meta\">"
        "    <a class=\"yt-author\" href=\"" + escapeHtml(authorUrl.empty() ? "https://www.youtube.com/" : authorUrl) + "\">" + escapeHtml(author.empty() ? "YouTube Channel" : author) + "</a>"
        "    <span class=\"yt-pill\">Watch on MacWeb</span>"
        "  </div>"
        "  <div class=\"yt-desc\">Source: <a href=\"" + escapeHtml(watchCanonical) + "\">" + escapeHtml(watchCanonical) + "</a></div>"
        "</div></body></html>";
}

static std::string extractMetaContent(const std::string& html, const std::string& propName) {
    std::string low = toLowerASCII(html);
    std::string key = toLowerASCII(propName);
    size_t pos = 0;
    while ((pos = low.find("<meta", pos)) != std::string::npos) {
        size_t end = html.find('>', pos);
        if (end == std::string::npos) break;
        svg::SvgAttrMap a = svg::parseTagAttrs(html.substr(pos + 1, end - pos - 1));
        pos = end + 1;
        if (toLowerASCII(a.get("property")) == key || toLowerASCII(a.get("name")) == key) {
            std::string val = a.get("content");
            if (!val.empty()) return val;
        }
    }
    return {};
}

static std::string maybeEnhanceArchiveOrgHtml(const std::string& url, const std::string& html) {
    std::string lowUrl = toLowerASCII(url);
    if (lowUrl.find("archive.org/details/") == std::string::npos) return html;
    std::string low = toLowerASCII(html);
    if (low.find("<video") != std::string::npos || low.find("<audio") != std::string::npos) return html;

    std::string mediaUrl = extractMetaContent(html, "og:video");
    bool isAudio = false;
    if (mediaUrl.empty()) {
        mediaUrl = extractMetaContent(html, "og:audio");
        isAudio = !mediaUrl.empty();
    }
    if (mediaUrl.empty()) return html;
    std::string posterUrl = extractMetaContent(html, "og:image");

    size_t wrapPos = low.find("id=\"theatre-ia-wrap\"");
    if (wrapPos == std::string::npos) wrapPos = low.find("id='theatre-ia-wrap'");
    if (wrapPos == std::string::npos) return html;
    size_t gt = html.find('>', wrapPos);
    if (gt == std::string::npos) return html;

    std::string playerHtml;
    if (isAudio) {
        playerHtml = "<div style=\"display:flex;justify-content:center;padding:24px 0;background:#111;\">"
                     "<audio controls src=\"" + escapeHtml(mediaUrl) + "\"></audio></div>";
    } else {
        playerHtml = "<div style=\"display:flex;justify-content:center;align-items:center;padding:12px 0;background:#000;\">"
                     "<video width=\"640\" height=\"360\" controls"
                     + (posterUrl.empty() ? std::string() : (" poster=\"" + escapeHtml(posterUrl) + "\""))
                     + " src=\"" + escapeHtml(mediaUrl) + "\"></video></div>";
    }
    std::string out = html;
    out.insert(gt + 1, playerHtml);
    return out;
}

struct ActiveFilter {
    float grayscale = 0.0f;   // 0..1
    float brightness = 1.0f;  // >= 0
    float invert = 0.0f;      // 0..1
    float opacity = 1.0f;     // 0..1
    size_t opacityDepth = 0;

    bool isIdentity() const {
        return grayscale <= 0.001f && std::fabs(brightness - 1.0f) <= 0.001f &&
               invert <= 0.001f && opacity >= 0.999f;
    }

    void apply(RGBColor& c, uint8_t& a) const {
        float r = static_cast<float>(c.r);
        float g = static_cast<float>(c.g);
        float b = static_cast<float>(c.b);
        if (std::fabs(brightness - 1.0f) > 0.001f) {
            r = std::clamp(r * brightness, 0.0f, 255.0f);
            g = std::clamp(g * brightness, 0.0f, 255.0f);
            b = std::clamp(b * brightness, 0.0f, 255.0f);
        }
        if (grayscale > 0.001f) {
            float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            r = r + (lum - r) * grayscale;
            g = g + (lum - g) * grayscale;
            b = b + (lum - b) * grayscale;
        }
        if (invert > 0.001f) {
            r = r + ((255.0f - r) - r) * invert;
            g = g + ((255.0f - g) - g) * invert;
            b = b + ((255.0f - b) - b) * invert;
        }
        c.r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(r)), 0, 255));
        c.g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(g)), 0, 255));
        c.b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(b)), 0, 255));
        if (opacity < 0.999f) {
            a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(static_cast<float>(a) * opacity)), 0, 255));
        }
    }
};

static ActiveFilter parseCssFilterString(const std::string& raw) {
    ActiveFilter f;
    std::string low = toLowerASCII(trimASCII(raw));
    if (low.empty() || low == "none") return f;
    size_t pos = 0;
    while (pos < low.size()) {
        while (pos < low.size() && std::isspace(static_cast<unsigned char>(low[pos]))) ++pos;
        size_t fnStart = pos;
        while (pos < low.size() && (std::isalpha(static_cast<unsigned char>(low[pos])) || low[pos] == '-')) ++pos;
        std::string fn = low.substr(fnStart, pos - fnStart);
        while (pos < low.size() && std::isspace(static_cast<unsigned char>(low[pos]))) ++pos;
        if (pos >= low.size() || low[pos] != '(') { ++pos; continue; }
        size_t close = low.find(')', pos + 1);
        if (close == std::string::npos) break;
        std::string arg = trimASCII(low.substr(pos + 1, close - (pos + 1)));
        pos = close + 1;

        float val = 1.0f;
        if (!arg.empty()) {
            bool pct = (arg.back() == '%');
            val = std::strtof(arg.c_str(), nullptr);
            if (pct) val *= 0.01f;
        }
        if (fn == "grayscale") {
            f.grayscale = std::clamp(val, 0.0f, 1.0f);
        } else if (fn == "brightness") {
            f.brightness = std::clamp(val, 0.0f, 8.0f);
        } else if (fn == "invert") {
            f.invert = std::clamp(val, 0.0f, 1.0f);
        } else if (fn == "opacity") {
            f.opacity = std::clamp(f.opacity * std::clamp(val, 0.0f, 1.0f), 0.0f, 1.0f);
        }
    }
    return f;
}

static std::string extractInlineCssProp(const std::string& styleStr, const char* propName) {
    if (styleStr.empty() || !propName) return {};
    std::string target = toLowerASCII(propName);
    size_t pos = 0;
    while (pos < styleStr.size()) {
        size_t semi = styleStr.find(';', pos);
        if (semi == std::string::npos) semi = styleStr.size();
        std::string decl = styleStr.substr(pos, semi - pos);
        pos = semi + 1;
        size_t colon = decl.find(':');
        if (colon == std::string::npos) continue;
        std::string prop = toLowerASCII(trimASCII(decl.substr(0, colon)));
        if (prop == target) {
            std::string v = trimASCII(decl.substr(colon + 1));
            size_t imp = toLowerASCII(v).find("!important");
            if (imp != std::string::npos) v = trimASCII(v.substr(0, imp));
            return v;
        }
    }
    return {};
}

static std::string extractInlineFilterValue(const std::string& styleStr) {
    return extractInlineCssProp(styleStr, "filter");
}

static std::string extractInlineClipPathValue(const std::string& styleStr) {
    return extractInlineCssProp(styleStr, "clip-path");
}

static std::string extractInlineBackdropFilterValue(const std::string& styleStr) {
    std::string v = extractInlineCssProp(styleStr, "backdrop-filter");
    if (v.empty()) v = extractInlineCssProp(styleStr, "-webkit-backdrop-filter");
    return v;
}

static std::string extractInlineMixBlendModeValue(const std::string& styleStr) {
    return extractInlineCssProp(styleStr, "mix-blend-mode");
}

enum class CssBlendMode : uint8_t { Normal = 0, Multiply, Screen, Overlay, Difference };

static CssBlendMode parseCssBlendModeString(const std::string& raw) {
    std::string low = toLowerASCII(trimASCII(raw));
    if (low == "multiply")   return CssBlendMode::Multiply;
    if (low == "screen")     return CssBlendMode::Screen;
    if (low == "overlay")    return CssBlendMode::Overlay;
    if (low == "difference") return CssBlendMode::Difference;
    return CssBlendMode::Normal;
}

static float parseBackdropBlurPx(const std::string& raw) {
    std::string low = toLowerASCII(raw);
    size_t bp = low.find("blur(");
    if (bp == std::string::npos) return 0.0f;
    size_t cl = low.find(')', bp + 5);
    if (cl == std::string::npos) return 0.0f;
    float v = std::strtof(low.substr(bp + 5, cl - (bp + 5)).c_str(), nullptr);
    return std::clamp(v, 0.0f, 24.0f);
}

static void applyBackdropBlurRegion(QuickDraw& qd, int gx0, int gy0, int gx1, int gy1, float blurPx) {
    if (!qd.colorMode() || blurPx < 0.5f) return;
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    int x0 = std::clamp(gx0, 0, sw);
    int y0 = std::clamp(gy0, 0, sh);
    int x1 = std::clamp(gx1, 0, sw);
    int y1 = std::clamp(gy1, 0, sh);
    int w = x1 - x0;
    int h = y1 - y0;
    if (w <= 1 || h <= 1 || w * h > 1024 * 1024) return;

    int rad = std::clamp(static_cast<int>(std::lround(blurPx)), 1, 16);
    const uint8_t* cfb = qd.colorFramebuffer();
    std::vector<uint8_t> bufA(static_cast<size_t>(w) * static_cast<size_t>(h) * 3u);
    std::vector<uint8_t> bufB(bufA.size());
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = cfb + static_cast<size_t>((y0 + y) * sw + x0) * 3u;
        std::memcpy(bufA.data() + static_cast<size_t>(y * w) * 3u, src, static_cast<size_t>(w) * 3u);
    }

    // Two separable box-blur passes approximate a smooth Gaussian frosted-glass backdrop!
    for (int pass = 0; pass < 2; ++pass) {
        // Horizontal pass: bufA -> bufB
        for (int y = 0; y < h; ++y) {
            const uint8_t* row = bufA.data() + static_cast<size_t>(y * w) * 3u;
            uint8_t* dst = bufB.data() + static_cast<size_t>(y * w) * 3u;
            int sumR = 0, sumG = 0, sumB = 0;
            int win = 2 * rad + 1;
            for (int k = -rad; k <= rad; ++k) {
                int sx = std::clamp(k, 0, w - 1);
                sumR += row[sx * 3 + 0];
                sumG += row[sx * 3 + 1];
                sumB += row[sx * 3 + 2];
            }
            for (int x = 0; x < w; ++x) {
                dst[x * 3 + 0] = static_cast<uint8_t>(sumR / win);
                dst[x * 3 + 1] = static_cast<uint8_t>(sumG / win);
                dst[x * 3 + 2] = static_cast<uint8_t>(sumB / win);
                int outX = std::clamp(x - rad, 0, w - 1);
                int inX  = std::clamp(x + rad + 1, 0, w - 1);
                sumR += row[inX * 3 + 0] - row[outX * 3 + 0];
                sumG += row[inX * 3 + 1] - row[outX * 3 + 1];
                sumB += row[inX * 3 + 2] - row[outX * 3 + 2];
            }
        }
        // Vertical pass: bufB -> bufA
        for (int x = 0; x < w; ++x) {
            int sumR = 0, sumG = 0, sumB = 0;
            int win = 2 * rad + 1;
            for (int k = -rad; k <= rad; ++k) {
                int sy = std::clamp(k, 0, h - 1);
                size_t off = static_cast<size_t>(sy * w + x) * 3u;
                sumR += bufB[off + 0];
                sumG += bufB[off + 1];
                sumB += bufB[off + 2];
            }
            for (int y = 0; y < h; ++y) {
                size_t doff = static_cast<size_t>(y * w + x) * 3u;
                bufA[doff + 0] = static_cast<uint8_t>(sumR / win);
                bufA[doff + 1] = static_cast<uint8_t>(sumG / win);
                bufA[doff + 2] = static_cast<uint8_t>(sumB / win);
                int outY = std::clamp(y - rad, 0, h - 1);
                int inY  = std::clamp(y + rad + 1, 0, h - 1);
                size_t oOff = static_cast<size_t>(outY * w + x) * 3u;
                size_t iOff = static_cast<size_t>(inY * w + x) * 3u;
                sumR += bufB[iOff + 0] - bufB[oOff + 0];
                sumG += bufB[iOff + 1] - bufB[oOff + 1];
                sumB += bufB[iOff + 2] - bufB[oOff + 2];
            }
        }
    }

    for (int y = 0; y < h; ++y) {
        const uint8_t* src = bufA.data() + static_cast<size_t>(y * w) * 3u;
        for (int x = 0; x < w; ++x) {
            qd.setPixelRGBGlobal(x0 + x, y0 + y, {src[x * 3 + 0], src[x * 3 + 1], src[x * 3 + 2]});
        }
    }
}

static inline uint8_t blendChannelCss(uint8_t d, uint8_t s, CssBlendMode mode) {
    switch (mode) {
        case CssBlendMode::Multiply:
            return static_cast<uint8_t>((static_cast<uint32_t>(d) * static_cast<uint32_t>(s) + 127u) / 255u);
        case CssBlendMode::Screen:
            return static_cast<uint8_t>(255u - ((static_cast<uint32_t>(255u - d) * static_cast<uint32_t>(255u - s) + 127u) / 255u));
        case CssBlendMode::Overlay:
            if (d < 128u) {
                return static_cast<uint8_t>((2u * static_cast<uint32_t>(d) * static_cast<uint32_t>(s) + 127u) / 255u);
            }
            return static_cast<uint8_t>(255u - ((2u * static_cast<uint32_t>(255u - d) * static_cast<uint32_t>(255u - s) + 127u) / 255u));
        case CssBlendMode::Difference:
            return static_cast<uint8_t>((d >= s) ? (d - s) : (s - d));
        default:
            return s;
    }
}

// =========================================================================
// In-Memory Blob / ObjectURL Store (`blob:` scheme for <img>/<video>/<audio>/<a>/fetch)
// =========================================================================
struct WebBlobEntry {
    std::vector<uint8_t> bytes;
    std::string mimeType;
};

struct WebBlobStore {
    sync::mutex mu;
    std::unordered_map<std::string, WebBlobEntry> entries;
    std::deque<std::string> order;
    size_t totalBytes = 0;
    uint64_t nextSeq = 1;
};

static WebBlobStore& webBlobStore() {
    static WebBlobStore s;
    return s;
}

static std::string createBlobObjectUrl(std::vector<uint8_t>&& data, const std::string& mimeType, const std::string& origin) {
    auto& st = webBlobStore();
    sync::lock_guard<sync::mutex> lk(st.mu);
    constexpr size_t kMaxTotal = 32u * 1024u * 1024u;
    while ((!st.order.empty()) && (st.entries.size() >= 64 || st.totalBytes + data.size() > kMaxTotal)) {
        std::string oldKey = st.order.front();
        st.order.pop_front();
        auto it = st.entries.find(oldKey);
        if (it != st.entries.end()) {
            st.totalBytes = (st.totalBytes > it->second.bytes.size()) ? (st.totalBytes - it->second.bytes.size()) : 0;
            st.entries.erase(it);
        }
    }
    std::string orig = origin.empty() ? "null" : origin;
    uint64_t id = st.nextSeq++;
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%llu-%08x", static_cast<unsigned long long>(id),
                  static_cast<unsigned>(id * 2654435761u));
    std::string url = "blob:" + orig + "/" + buf;
    st.totalBytes += data.size();
    st.entries[url] = WebBlobEntry{std::move(data), mimeType};
    st.order.push_back(url);
    return url;
}

static bool lookupBlobObjectUrl(const std::string& url, std::vector<uint8_t>& outBytes, std::string& outMime) {
    auto& st = webBlobStore();
    sync::lock_guard<sync::mutex> lk(st.mu);
    auto it = st.entries.find(url);
    if (it == st.entries.end()) return false;
    outBytes = it->second.bytes;
    outMime = it->second.mimeType;
    return true;
}

static void revokeBlobObjectUrl(const std::string& url) {
    auto& st = webBlobStore();
    sync::lock_guard<sync::mutex> lk(st.mu);
    auto it = st.entries.find(url);
    if (it != st.entries.end()) {
        st.totalBytes = (st.totalBytes > it->second.bytes.size()) ? (st.totalBytes - it->second.bytes.size()) : 0;
        st.entries.erase(it);
    }
}

struct ClipVal {
    float val = 0.0f;
    bool pct = false;
    float resolve(float ref) const { return pct ? (val * 0.01f * ref) : val; }
};

struct ActiveClipPath {
    enum class Kind { None, Inset, Circle, Ellipse };
    Kind kind = Kind::None;
    ClipVal top, right, bottom, left, roundR;
    ClipVal r, rx, ry;
    ClipVal cx{50.0f, true}, cy{50.0f, true};
    bool hasExplicitR = false;
    bool hasExplicitRx = false;
    bool hasExplicitRy = false;

    bool isActive() const { return kind != Kind::None; }
};

static ClipVal parseClipValToken(const std::string& tok) {
    ClipVal cv;
    std::string t = toLowerASCII(trimASCII(tok));
    if (t.empty()) return cv;
    if (t == "left" || t == "top") { cv.val = 0.0f; cv.pct = true; return cv; }
    if (t == "center") { cv.val = 50.0f; cv.pct = true; return cv; }
    if (t == "right" || t == "bottom") { cv.val = 100.0f; cv.pct = true; return cv; }
    cv.pct = (!t.empty() && t.back() == '%');
    cv.val = std::strtof(t.c_str(), nullptr);
    return cv;
}

static ActiveClipPath parseCssClipPathString(const std::string& raw) {
    ActiveClipPath cp;
    std::string low = toLowerASCII(trimASCII(raw));
    if (low.empty() || low == "none") return cp;
    size_t op = low.find('(');
    size_t cl = low.rfind(')');
    if (op == std::string::npos || cl == std::string::npos || cl <= op) return cp;
    std::string fn = trimASCII(low.substr(0, op));
    std::string arg = trimASCII(low.substr(op + 1, cl - op - 1));
    std::istringstream iss(arg);
    std::vector<std::string> toks;
    std::string w;
    while (iss >> w) toks.push_back(w);

    if (fn == "inset") {
        cp.kind = ActiveClipPath::Kind::Inset;
        std::vector<ClipVal> edges;
        for (size_t i = 0; i < toks.size(); ++i) {
            if (toks[i] == "round" && i + 1 < toks.size()) {
                cp.roundR = parseClipValToken(toks[i + 1]);
                break;
            }
            edges.push_back(parseClipValToken(toks[i]));
        }
        if (edges.size() == 1) { cp.top = cp.right = cp.bottom = cp.left = edges[0]; }
        else if (edges.size() == 2) { cp.top = cp.bottom = edges[0]; cp.right = cp.left = edges[1]; }
        else if (edges.size() == 3) { cp.top = edges[0]; cp.right = cp.left = edges[1]; cp.bottom = edges[2]; }
        else if (edges.size() >= 4) { cp.top = edges[0]; cp.right = edges[1]; cp.bottom = edges[2]; cp.left = edges[3]; }
    } else if (fn == "circle") {
        cp.kind = ActiveClipPath::Kind::Circle;
        size_t atIdx = toks.size();
        for (size_t i = 0; i < toks.size(); ++i) if (toks[i] == "at") { atIdx = i; break; }
        if (atIdx >= 1 && toks[0] != "closest-side" && toks[0] != "farthest-side") {
            cp.r = parseClipValToken(toks[0]);
            cp.hasExplicitR = true;
        }
        if (atIdx + 1 < toks.size()) cp.cx = parseClipValToken(toks[atIdx + 1]);
        if (atIdx + 2 < toks.size()) cp.cy = parseClipValToken(toks[atIdx + 2]);
    } else if (fn == "ellipse") {
        cp.kind = ActiveClipPath::Kind::Ellipse;
        size_t atIdx = toks.size();
        for (size_t i = 0; i < toks.size(); ++i) if (toks[i] == "at") { atIdx = i; break; }
        if (atIdx >= 1 && toks[0] != "closest-side" && toks[0] != "farthest-side") {
            cp.rx = parseClipValToken(toks[0]);
            cp.hasExplicitRx = true;
        }
        if (atIdx >= 2 && toks[1] != "closest-side" && toks[1] != "farthest-side") {
            cp.ry = parseClipValToken(toks[1]);
            cp.hasExplicitRy = true;
        }
        if (atIdx + 1 < toks.size()) cp.cx = parseClipValToken(toks[atIdx + 1]);
        if (atIdx + 2 < toks.size()) cp.cy = parseClipValToken(toks[atIdx + 2]);
    }
    return cp;
}

static std::string propagateCssFilterRules(const std::string& html) {
    std::string low = toLowerASCII(html);
    if (low.find("<style") == std::string::npos ||
        (low.find("filter") == std::string::npos &&
         low.find("clip-path") == std::string::npos &&
         low.find("mix-blend-mode") == std::string::npos)) {
        return html;
    }
    struct FilterRule {
        std::string tag;
        std::string id;
        std::string cls;
        std::string filterVal;
        std::string clipPathVal;
        std::string backdropVal;
        std::string blendVal;
    };
    std::vector<FilterRule> rules;
    size_t sp = 0;
    while ((sp = low.find("<style", sp)) != std::string::npos && rules.size() < 64) {
        size_t gt = html.find('>', sp);
        if (gt == std::string::npos) break;
        size_t en = low.find("</style>", gt + 1);
        if (en == std::string::npos) break;
        std::string css = html.substr(gt + 1, en - (gt + 1));
        sp = en + 8;

        size_t rpos = 0;
        while (rpos < css.size() && rules.size() < 64) {
            size_t ob = css.find('{', rpos);
            if (ob == std::string::npos) break;
            size_t cb = css.find('}', ob + 1);
            if (cb == std::string::npos) break;
            std::string selList = trimASCII(css.substr(rpos, ob - rpos));
            std::string body = css.substr(ob + 1, cb - ob - 1);
            rpos = cb + 1;
            if (!selList.empty() && selList[0] == '@') continue;
            std::string fval = extractInlineFilterValue(body);
            std::string cpval = extractInlineClipPathValue(body);
            std::string bfval = extractInlineBackdropFilterValue(body);
            std::string bmval = extractInlineMixBlendModeValue(body);
            if (toLowerASCII(fval) == "none") fval.clear();
            if (toLowerASCII(cpval) == "none") cpval.clear();
            if (toLowerASCII(bfval) == "none") bfval.clear();
            if (toLowerASCII(bmval) == "normal") bmval.clear();
            if (fval.empty() && cpval.empty() && bfval.empty() && bmval.empty()) continue;

            size_t sStart = 0;
            while (sStart < selList.size() && rules.size() < 64) {
                size_t comma = selList.find(',', sStart);
                if (comma == std::string::npos) comma = selList.size();
                std::string sel = trimASCII(selList.substr(sStart, comma - sStart));
                sStart = comma + 1;
                if (sel.empty() || sel.find(' ') != std::string::npos ||
                    sel.find('>') != std::string::npos || sel.find(':') != std::string::npos) {
                    continue;
                }
                FilterRule r;
                r.filterVal = fval;
                r.clipPathVal = cpval;
                r.backdropVal = bfval;
                r.blendVal = bmval;
                if (sel[0] == '#') {
                    r.id = sel.substr(1);
                } else if (sel[0] == '.') {
                    r.cls = sel.substr(1);
                } else {
                    size_t dot = sel.find('.');
                    size_t hash = sel.find('#');
                    if (dot != std::string::npos) {
                        r.tag = toLowerASCII(sel.substr(0, dot));
                        r.cls = sel.substr(dot + 1);
                    } else if (hash != std::string::npos) {
                        r.tag = toLowerASCII(sel.substr(0, hash));
                        r.id = sel.substr(hash + 1);
                    } else {
                        r.tag = toLowerASCII(sel);
                    }
                }
                if (!r.tag.empty() || !r.id.empty() || !r.cls.empty()) {
                    rules.push_back(std::move(r));
                }
            }
        }
    }
    if (rules.empty()) return html;

    auto classListHas = [](const std::string& clsAttr, const std::string& want) -> bool {
        if (clsAttr.empty() || want.empty()) return false;
        size_t i = 0;
        while (i < clsAttr.size()) {
            while (i < clsAttr.size() && std::isspace(static_cast<unsigned char>(clsAttr[i]))) ++i;
            size_t j = i;
            while (j < clsAttr.size() && !std::isspace(static_cast<unsigned char>(clsAttr[j]))) ++j;
            if (j - i == want.size() && clsAttr.compare(i, want.size(), want) == 0) return true;
            i = j;
        }
        return false;
    };

    std::string out;
    out.reserve(html.size() + 256);
    size_t pos = 0;
    while (pos < html.size()) {
        size_t lt = html.find('<', pos);
        if (lt == std::string::npos) {
            out.append(html, pos, html.size() - pos);
            break;
        }
        out.append(html, pos, lt - pos);
        if (lt + 1 >= html.size() || html[lt + 1] == '/' || html[lt + 1] == '!' || html[lt + 1] == '?') {
            out.push_back('<');
            pos = lt + 1;
            continue;
        }
        size_t gt = html.find('>', lt + 1);
        if (gt == std::string::npos) {
            out.append(html, lt, html.size() - lt);
            break;
        }
        std::string tag = html.substr(lt, gt - lt + 1);
        size_t tnEnd = 1;
        while (tnEnd < tag.size() &&
               (std::isalnum(static_cast<unsigned char>(tag[tnEnd])) || tag[tnEnd] == '-')) {
            ++tnEnd;
        }
        std::string tn = toLowerASCII(tag.substr(1, tnEnd - 1));
        if (tn == "style" || tn == "script") {
            out += tag;
            size_t en = low.find("</" + tn + ">", gt + 1);
            if (en == std::string::npos) {
                out.append(html, gt + 1, html.size() - (gt + 1));
                break;
            }
            out.append(html, gt + 1, (en + tn.size() + 3) - (gt + 1));
            pos = en + tn.size() + 3;
            continue;
        }
        svg::SvgAttrMap attrs = svg::parseTagAttrs(tag.substr(1, tag.size() - 2));
        std::string eid = attrs.get("id");
        std::string ecls = attrs.get("class");
        std::string matchedF;
        std::string matchedCp;
        std::string matchedBf;
        std::string matchedBm;
        for (const auto& r : rules) {
            if (!r.tag.empty() && r.tag != tn) continue;
            if (!r.id.empty() && r.id != eid) continue;
            if (!r.cls.empty() && !classListHas(ecls, r.cls)) continue;
            if (!r.filterVal.empty()) matchedF = r.filterVal;
            if (!r.clipPathVal.empty()) matchedCp = r.clipPathVal;
            if (!r.backdropVal.empty()) matchedBf = r.backdropVal;
            if (!r.blendVal.empty()) matchedBm = r.blendVal;
        }
        auto insertAttr = [&](const char* name, const std::string& val) {
            if (val.empty() || attrs.has(name)) return;
            size_t ins = tag.size() - 1;
            if (ins > 0 && tag[ins - 1] == '/') --ins;
            tag.insert(ins, " " + std::string(name) + "=\"" + escapeHtml(val) + "\"");
        };
        insertAttr("data-mw-filter", matchedF);
        insertAttr("data-mw-clip-path", matchedCp);
        insertAttr("data-mw-backdrop-filter", matchedBf);
        insertAttr("data-mw-mix-blend-mode", matchedBm);
        out += tag;
        pos = gt + 1;
    }
    return out;
}

static std::string preprocessModernHtml(const std::string& url, const std::string& html, int viewportWidth = 800) {
    std::string work = maybeEnhanceYouTubeWatchHtml(url, html);
    work = maybeEnhanceArchiveOrgHtml(url, work);

    // 1. Resolve <picture><source media="..." type="..." srcset="..."> into nested <img>
    {
        std::string lwork = toLowerASCII(work);
        if (lwork.find("<picture") != std::string::npos) {
            std::string picOut;
            picOut.reserve(work.size() + 128);
            size_t p = 0;
            while (p < work.size()) {
                size_t ps = lwork.find("<picture", p);
                if (ps == std::string::npos) {
                    picOut.append(work, p, work.size() - p);
                    break;
                }
                size_t pe = lwork.find("</picture>", ps);
                if (pe == std::string::npos) {
                    picOut.append(work, p, work.size() - p);
                    break;
                }
                picOut.append(work, p, ps - p);
                std::string block = work.substr(ps, (pe + 10) - ps);
                std::string lblock = toLowerASCII(block);

                std::string chosenSrc;
                size_t sp = 0;
                while ((sp = lblock.find("<source", sp)) != std::string::npos) {
                    size_t sgt = block.find('>', sp);
                    if (sgt == std::string::npos) break;
                    svg::SvgAttrMap sa = svg::parseTagAttrs(block.substr(sp + 1, sgt - sp - 1));
                    std::string ss = sa.get("srcset");
                    if (!ss.empty() &&
                        pictureSourceTypeSupported(sa.get("type")) &&
                        pictureSourceMediaMatches(sa.get("media"), viewportWidth)) {
                        chosenSrc = pickBestSrcsetUrl(ss, viewportWidth);
                        if (!chosenSrc.empty()) break;
                    }
                    sp = sgt + 1;
                }

                if (!chosenSrc.empty()) {
                    size_t im = lblock.find("<img");
                    size_t imEnd = (im != std::string::npos) ? block.find('>', im) : std::string::npos;
                    if (im != std::string::npos && imEnd != std::string::npos) {
                        std::string imgTag = block.substr(im, imEnd - im + 1);
                        std::string limg = toLowerASCII(imgTag);
                        size_t srcPos = limg.find("src=");
                        if (srcPos != std::string::npos && (srcPos == 0 || std::isspace(static_cast<unsigned char>(imgTag[srcPos - 1])))) {
                            size_t vs = srcPos + 4;
                            char q = (vs < imgTag.size() && (imgTag[vs] == '"' || imgTag[vs] == '\'')) ? imgTag[vs] : 0;
                            size_t ve = q ? imgTag.find(q, vs + 1) : imgTag.find_first_of(" \t\r\n>", vs);
                            if (ve != std::string::npos) {
                                if (q) ++ve;
                                imgTag.replace(srcPos, ve - srcPos, "src=\"" + escapeHtml(chosenSrc) + "\"");
                            }
                        } else {
                            size_t ins = imgTag.size() - 1;
                            if (ins > 0 && imgTag[ins - 1] == '/') --ins;
                            imgTag.insert(ins, " src=\"" + escapeHtml(chosenSrc) + "\"");
                        }
                        block.replace(im, imEnd - im + 1, imgTag);
                    }
                }
                picOut += block;
                p = pe + 10;
            }
            work = std::move(picOut);
        }
    }

    // 2. Ensure every <details> without a <summary> gets a default <summary>Details</summary>
    {
        std::string lwork = toLowerASCII(work);
        if (lwork.find("<details") != std::string::npos) {
            std::string detOut;
            detOut.reserve(work.size() + 64);
            size_t p = 0;
            while (p < work.size()) {
                size_t ds = lwork.find("<details", p);
                if (ds == std::string::npos) {
                    detOut.append(work, p, work.size() - p);
                    break;
                }
                size_t dgt = work.find('>', ds);
                if (dgt == std::string::npos) {
                    detOut.append(work, p, work.size() - p);
                    break;
                }
                size_t de = lwork.find("</details>", dgt + 1);
                detOut.append(work, p, (dgt + 1) - p);
                if (de != std::string::npos) {
                    std::string innerLow = lwork.substr(dgt + 1, de - (dgt + 1));
                    if (innerLow.find("<summary") == std::string::npos) {
                        detOut += "<summary>Details</summary>";
                    }
                }
                p = dgt + 1;
            }
            work = std::move(detOut);
        }
    }

    // 3. Promote data-src / srcset on <img> elements that lack a real src (lazy-loading images)
    std::string out;
    out.reserve(work.size() + 256);
    std::string low = toLowerASCII(work);
    size_t pos = 0;
    while (pos < work.size()) {
        size_t imgStart = low.find("<img", pos);
        if (imgStart == std::string::npos) {
            out.append(work, pos, work.size() - pos);
            break;
        }
        // Make sure next char is whitespace or '>'
        if (imgStart + 4 < work.size() && !std::isspace(static_cast<unsigned char>(work[imgStart + 4])) && work[imgStart + 4] != '>') {
            out.append(work, pos, imgStart + 4 - pos);
            pos = imgStart + 4;
            continue;
        }
        size_t tagEnd = work.find('>', imgStart);
        if (tagEnd == std::string::npos) {
            out.append(work, pos, work.size() - pos);
            break;
        }
        out.append(work, pos, imgStart - pos);
        std::string tag = work.substr(imgStart, tagEnd - imgStart + 1);
        svg::SvgAttrMap attrs = svg::parseTagAttrs(tag.substr(1, tag.size() - 2));
        std::string src = attrs.get("src");
        bool badSrc = src.empty() || src.rfind("data:image/gif", 0) == 0;
        if (badSrc) {
            std::string rep = attrs.get("data-src");
            if (rep.empty()) rep = attrs.get("data-lazy-src");
            if (rep.empty() && attrs.has("srcset")) rep = pickBestSrcsetUrl(attrs.get("srcset"), viewportWidth);
            if (!rep.empty()) {
                size_t insPos = tag.size() - 1;
                if (insPos > 0 && tag[insPos - 1] == '/') --insPos;
                tag.insert(insPos, " src=\"" + escapeHtml(rep) + "\"");
            }
        }
        out += tag;
        pos = tagEnd + 1;
    }

    // Rewrite @media (... calc(...)) and content:"..."/"alt" inside inline <style> blocks too
    {
        std::string loutCheck = toLowerASCII(out);
        if (loutCheck.find("<style") != std::string::npos &&
            ((loutCheck.find("@media") != std::string::npos && loutCheck.find("calc(") != std::string::npos) ||
             loutCheck.find("content:") != std::string::npos)) {
            std::string fixed;
            fixed.reserve(out.size());
            size_t sp = 0;
            while (sp < out.size()) {
                size_t st = loutCheck.find("<style", sp);
                if (st == std::string::npos) {
                    fixed.append(out, sp, out.size() - sp);
                    break;
                }
                size_t gt = out.find('>', st);
                if (gt == std::string::npos) {
                    fixed.append(out, sp, out.size() - sp);
                    break;
                }
                size_t en = loutCheck.find("</style>", gt + 1);
                if (en == std::string::npos) {
                    fixed.append(out, sp, out.size() - sp);
                    break;
                }
                fixed.append(out, sp, gt + 1 - sp);
                fixed += preprocessCssMediaCalc(out.substr(gt + 1, en - (gt + 1)));
                fixed.append(out, en, 8);
                sp = en + 8;
            }
            return propagateCssFilterRules(fixed);
        }
    }
    return propagateCssFilterRules(out);
}

} // namespace

class QuickDrawHtmlContainer;

// =========================================================================
// HTML Form Control (<input>, <button>, <textarea>, <select>) for litehtml HEAD
// =========================================================================
class FormControlElement : public litehtml::html_tag {
public:
    enum class Kind { Hidden, Text, Password, Textarea, Submit, Reset, Button, Checkbox, Radio, Select, Range, Color, Date, Number };

    struct SelectOption {
        std::string value;
        std::string label;
    };

    FormControlElement(const std::shared_ptr<litehtml::document>& doc,
                       QuickDrawHtmlContainer* owner,
                       const std::string& tagName)
        : litehtml::html_tag(doc), owner_(owner), tagName_(tagName) {
        if (tagName != "button") {
            m_css->set_display(litehtml::display_inline_block);
        }
    }

    Kind kind = Kind::Text;
    std::string inputType = "text";
    bool nativeCssButton = false;
    std::string ctrlName;
    std::string listId;
    std::string value;
    std::string defaultValue;
    std::string placeholder;
    bool checked = false;
    bool defaultChecked = false;
    bool requiredAttr = false;
    std::string patternAttr;
    int minLengthAttr = -1;
    int maxLengthAttr = -1;
    bool hasMinAttr = false;
    bool hasMaxAttr = false;
    double minNumAttr = 0.0;
    double maxNumAttr = 0.0;
    double stepNumAttr = 1.0;
    bool stepAnyAttr = false;
    int sizeAttr = 20;
    int colsAttr = 24;
    int rowsAttr = 3;
    double rangeMin = 0.0;
    double rangeMax = 100.0;
    double rangeStep = 1.0;
    double rangeVal = 50.0;
    size_t cursor = 0;
    size_t selAnchor = 0;
    size_t selStart = 0;
    size_t selEnd = 0;
    bool focused = false;
    bool lastHasAuthorStyle = false;
    float lastFontSizePx = 13.0f;
    std::vector<SelectOption> options;
    int selectedIdx = 0;
    int defaultSelectedIdx = 0;
    bool optionsParsed = false;
    litehtml::position lastDocPos{0_px, 0_px, 0_px, 0_px};

    bool hasSelectionRange() const { return selEnd > selStart; }

    void collapseCursor(size_t pos) {
        pos = std::min(pos, value.size());
        cursor = selAnchor = selStart = selEnd = pos;
    }

    void setSelection(size_t anchor, size_t focus) {
        anchor = std::min(anchor, value.size());
        focus = std::min(focus, value.size());
        selAnchor = anchor;
        cursor = focus;
        selStart = std::min(anchor, focus);
        selEnd = std::max(anchor, focus);
    }

    void selectAll() {
        selAnchor = 0;
        selStart = 0;
        selEnd = cursor = value.size();
    }

    std::string selectedSubstr() const {
        size_t s0 = std::min(selStart, value.size());
        size_t s1 = std::min(selEnd, value.size());
        return (s1 > s0) ? value.substr(s0, s1 - s0) : std::string();
    }

    WidgetPaintState makeHitTestState() const {
        WidgetPaintState st;
        st.bounds = {static_cast<int16_t>(std::lround(lastDocPos.y.value())),
                     static_cast<int16_t>(std::lround(lastDocPos.x.value())),
                     static_cast<int16_t>(std::lround(lastDocPos.y.value() + lastDocPos.height.value())),
                     static_cast<int16_t>(std::lround(lastDocPos.x.value() + lastDocPos.width.value()))};
        st.kind = widgetKind();
        st.text = value;
        st.cursorPos = cursor;
        st.selStart = selStart;
        st.selEnd = selEnd;
        st.hasSelectionRange = true;
        st.focused = focused;
        st.hasAuthorStyle = lastHasAuthorStyle;
        st.fontSizePx = lastFontSizePx;
        return st;
    }

    static std::string formatRangeValue(double v, double step) {
        if (step >= 1.0 && std::fabs(step - std::round(step)) < 1e-6 &&
            std::fabs(v - std::round(v)) < 1e-6) {
            return std::to_string(static_cast<long long>(std::llround(v)));
        }
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.4g", v);
        return buf;
    }

    bool is_replaced() const override { return !nativeCssButton; }

    static std::string cleanOptionText(const std::string& raw) {
        std::string clean;
        clean.reserve(raw.size());
        bool prevSp = true;
        for (size_t i = 0; i < raw.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(raw[i]);
            if (std::isspace(c)) {
                if (!prevSp) { clean.push_back(' '); prevSp = true; }
            } else {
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
                std::string txt;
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

    std::vector<SelectOption> datalistSuggestions(const std::shared_ptr<litehtml::document>& doc) const {
        std::vector<SelectOption> out;
        if (listId.empty() || !doc || !doc->root()) return out;
        auto dl = doc->root()->select_one("#" + listId);
        if (!dl) return out;
        std::string needle = toLowerASCII(trimASCII(value));
        std::function<void(const std::shared_ptr<litehtml::element>&)> walk =
            [&](const std::shared_ptr<litehtml::element>& node) {
                if (!node || out.size() >= 12) return;
                for (const auto& ch : node->children()) {
                    if (!ch || ch->is_text()) continue;
                    const char* tn = ch->get_tagName();
                    if (tn && toLowerASCII(tn) == "option") {
                        std::string optVal = ch->get_attr("value", "");
                        std::string rawTxt;
                        ch->get_text(rawTxt);
                        std::string optLbl = cleanOptionText(rawTxt);
                        if (optVal.empty()) optVal = optLbl;
                        if (optLbl.empty()) optLbl = optVal;
                        if (!optVal.empty()) {
                            std::string lv = toLowerASCII(optVal);
                            std::string ll = toLowerASCII(optLbl);
                            if (needle.empty() || lv.find(needle) != std::string::npos || ll.find(needle) != std::string::npos) {
                                out.push_back({optVal, (optLbl != optVal) ? (optVal + " - " + optLbl) : optVal});
                            }
                        }
                    } else {
                        walk(ch);
                    }
                }
            };
        walk(dl);
        return out;
    }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        const char* nm = get_attr("name");
        if (nm) ctrlName = nm;
        const char* li = get_attr("list");
        if (li) listId = li;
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
        if (rw) { try { rowsAttr = std::clamp(std::stoi(rw), 1, 12); } catch (...) {} }
        checked = defaultChecked = (get_attr("checked") != nullptr);
        requiredAttr = (get_attr("required") != nullptr);
        if (const char* pat = get_attr("pattern")) patternAttr = pat;
        if (const char* minl = get_attr("minlength"); minl && *minl) {
            int v = std::atoi(minl);
            if (v >= 0) minLengthAttr = v;
        }
        if (const char* maxl = get_attr("maxlength"); maxl && *maxl) {
            int v = std::atoi(maxl);
            if (v >= 0) maxLengthAttr = v;
        }
        if (const char* mn = get_attr("min"); mn && *mn) {
            char* ep = nullptr;
            double v = std::strtod(mn, &ep);
            if (ep && ep != mn && std::isfinite(v)) { hasMinAttr = true; minNumAttr = v; }
        }
        if (const char* mx = get_attr("max"); mx && *mx) {
            char* ep = nullptr;
            double v = std::strtod(mx, &ep);
            if (ep && ep != mx && std::isfinite(v)) { hasMaxAttr = true; maxNumAttr = v; }
        }
        if (const char* st = get_attr("step"); st && *st) {
            if (toLowerASCII(st) == "any") {
                stepAnyAttr = true;
            } else {
                char* ep = nullptr;
                double v = std::strtod(st, &ep);
                if (ep && ep != st && std::isfinite(v) && v > 0.0) stepNumAttr = v;
            }
        }

        if (tagName_ == "select") {
            kind = Kind::Select;
            inputType = "select-one";
        } else if (tagName_ == "textarea") {
            // Single-row <textarea rows="1"> or role="combobox"/"searchbox" (like Google's search bar)
            // behaves like a single-line search input visually & submits on Enter!
            kind = isSingleRowTextarea() ? Kind::Text : Kind::Textarea;
            inputType = "textarea";
        } else if (tagName_ == "button") {
            std::string t = toLowerASCII(get_attr("type", "submit"));
            inputType = t;
            if (t == "reset") kind = Kind::Reset;
            else if (t == "button") kind = Kind::Button;
            else kind = Kind::Submit;
            // Modern HTML5 <button> elements containing child elements (<span>/<svg>) or author CSS
            // classes/styles render natively via litehtml's Flexbox/inline CSS engine (GitHub, MDN, Wikipedia),
            // while classic unstyled <button> tags keep pluggable IWidgetFramework Platinum chrome!
            nativeCssButton = hasRichElementChildren() ||
                              (get_attr("class") != nullptr) ||
                              (get_attr("style") != nullptr);
        } else {
            std::string t = toLowerASCII(get_attr("type", "text"));
            inputType = t;
            if (t == "hidden") kind = Kind::Hidden;
            else if (t == "submit" || t == "image") kind = Kind::Submit;
            else if (t == "reset") kind = Kind::Reset;
            else if (t == "button") kind = Kind::Button;
            else if (t == "password") kind = Kind::Password;
            else if (t == "checkbox") kind = Kind::Checkbox;
            else if (t == "radio") kind = Kind::Radio;
            else if (t == "number") {
                kind = Kind::Number;
            } else if (t == "range") {
                kind = Kind::Range;
                if (const char* mn = get_attr("min"); mn && *mn) rangeMin = std::atof(mn);
                if (const char* mx = get_attr("max"); mx && *mx) rangeMax = std::atof(mx);
                if (rangeMax <= rangeMin) rangeMax = rangeMin + 100.0;
                if (const char* st = get_attr("step"); st && *st) {
                    if (toLowerASCII(st) == "any") rangeStep = 0.0;
                    else {
                        double sv = std::atof(st);
                        if (sv > 0.0) rangeStep = sv;
                    }
                }
                rangeVal = (val && *val) ? std::atof(val) : (rangeMin + rangeMax) * 0.5;
                rangeVal = std::clamp(rangeVal, rangeMin, rangeMax);
                value = formatRangeValue(rangeVal, rangeStep);
                defaultValue = value;
            } else if (t == "color") {
                kind = Kind::Color;
                if (value.empty() || value[0] != '#') {
                    value = "#000000";
                    defaultValue = value;
                }
            } else if (t == "date") {
                kind = Kind::Date;
                if (placeholder.empty()) placeholder = "YYYY-MM-DD";
            } else if (t == "time") {
                kind = Kind::Text;
                if (placeholder.empty()) placeholder = "HH:MM";
            } else {
                kind = Kind::Text;
            }
        }
        collapseCursor(value.size());
    }

    void compute_styles(bool recursive = true) override {
        litehtml::html_tag::compute_styles(recursive);
        if (nativeCssButton) return;
        if (kind == Kind::Hidden) {
            m_css->set_display(litehtml::display_none);
        } else if (css().get_display() == litehtml::display_inline) {
            m_css->set_display(litehtml::display_inline_block);
        }
    }

    bool hasRichElementChildren() {
        for (const auto& ch : children()) {
            if (!ch || ch->is_text()) continue;
            return true;
        }
        return false;
    }

    std::string effectiveButtonLabel() {
        if (tagName_ == "button" && hasRichElementChildren()) return {};
        if (!value.empty()) return value;
        const char* alt = get_attr("alt");
        if (alt && *alt) return alt;
        if (tagName_ == "button") {
            std::string txt;
            get_text(txt);
            std::string clean = cleanOptionText(txt);
            if (!clean.empty()) return clean;
        }
        if (kind == Kind::Reset) return "Reset";
        if (kind == Kind::Button) return "";
        return "Submit";
    }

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
        return kind == Kind::Text || kind == Kind::Password || kind == Kind::Textarea ||
               kind == Kind::Date || kind == Kind::Number;
    }

    bool stepNumber(int delta) {
        if (kind != Kind::Number || delta == 0) return false;
        double cur = 0.0;
        bool parsed = false;
        if (!value.empty()) {
            char* ep = nullptr;
            double v = std::strtod(value.c_str(), &ep);
            if (ep && ep != value.c_str() && std::isfinite(v)) { cur = v; parsed = true; }
        }
        double step = (stepNumAttr > 1e-9) ? stepNumAttr : 1.0;
        if (!parsed) {
            cur = hasMinAttr ? minNumAttr : 0.0;
            if (delta < 0 && hasMaxAttr && !hasMinAttr) cur = maxNumAttr;
        } else {
            cur += static_cast<double>(delta) * step;
        }
        if (hasMinAttr && cur < minNumAttr) cur = minNumAttr;
        if (hasMaxAttr && cur > maxNumAttr) cur = maxNumAttr;
        value = formatRangeValue(cur, stepAnyAttr ? 0.0 : step);
        collapseCursor(value.size());
        return true;
    }

    std::string validateNative() const {
        if (kind == Kind::Hidden || kind == Kind::Submit || kind == Kind::Reset || kind == Kind::Button) return {};
        if (get_attr("disabled") != nullptr) return {};
        if (requiredAttr) {
            if (kind == Kind::Checkbox || kind == Kind::Radio) {
                if (!checked) return "Please check this box if you want to proceed.";
            } else if (value.empty()) {
                return "Please fill out this field.";
            }
        }
        if (value.empty()) return {};
        if (minLengthAttr >= 0 && static_cast<int>(value.size()) < minLengthAttr) {
            return "Please lengthen this text to " + std::to_string(minLengthAttr) + " characters or more.";
        }
        if (maxLengthAttr >= 0 && static_cast<int>(value.size()) > maxLengthAttr) {
            return "Please shorten this text to " + std::to_string(maxLengthAttr) + " characters or less.";
        }
        if (inputType == "email") {
            size_t at = value.find('@');
            size_t dot = (at != std::string::npos) ? value.find('.', at + 2) : std::string::npos;
            if (at == std::string::npos || at == 0 || dot == std::string::npos || dot + 1 >= value.size() ||
                value.find(' ') != std::string::npos) {
                return "Please enter a valid email address.";
            }
        } else if (inputType == "url") {
            size_t sch = value.find("://");
            if (sch == std::string::npos || sch == 0 || sch + 3 >= value.size() ||
                value.find(' ') != std::string::npos) {
                return "Please enter a valid URL.";
            }
        } else if (inputType == "time") {
            int hh = -1, mm = -1;
            if (value.size() < 5 || value[2] != ':' ||
                std::sscanf(value.c_str(), "%2d:%2d", &hh, &mm) != 2 ||
                hh < 0 || hh > 23 || mm < 0 || mm > 59) {
                return "Please enter a valid time (HH:MM).";
            }
        } else if (kind == Kind::Number) {
            char* ep = nullptr;
            double v = std::strtod(value.c_str(), &ep);
            if (!ep || ep == value.c_str() || *trimASCII(ep).c_str() != '\0' || !std::isfinite(v)) {
                return "Please enter a number.";
            }
            if (hasMinAttr && v < minNumAttr) {
                return "Value must be greater than or equal to " + formatRangeValue(minNumAttr, 0.0) + ".";
            }
            if (hasMaxAttr && v > maxNumAttr) {
                return "Value must be less than or equal to " + formatRangeValue(maxNumAttr, 0.0) + ".";
            }
        }
        return {};
    }

    const std::string& tagName() const { return tagName_; }

    bool isSingleRowTextarea() const {
        if (tagName_ != "textarea") return false;
        if (rowsAttr == 1) return true;
        const char* role = get_attr("role");
        if (role) {
            std::string r = toLowerASCII(role);
            if (r == "combobox" || r == "searchbox") return true;
        }
        return false;
    }

    void get_content_size(litehtml::size& sz, litehtml::pixel_t max_width) override;

    std::shared_ptr<litehtml::render_item> create_render_item(const std::shared_ptr<litehtml::render_item>& parent_ri) override;

    void draw_background(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
                         const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override {
        if (nativeCssButton) {
            litehtml::html_tag::draw_background(hdc, x, y, clip, clip_chain, ri);
        }
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return tagName_; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
    std::string tagName_;
};

class FormControlRenderItem : public litehtml::render_item {
public:
    explicit FormControlRenderItem(std::shared_ptr<litehtml::element> src_el)
        : litehtml::render_item(std::move(src_el)) {}

    std::shared_ptr<litehtml::render_item> clone() override {
        return std::make_shared<FormControlRenderItem>(src_el());
    }

    void draw_children(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                       const litehtml::position* clip, litehtml::draw_flag flag, int zindex,
                       const litehtml::render_item* stacking_context = nullptr,
                       const litehtml::clipping* cur_clipping = nullptr,
                       const litehtml::clipping* abs_clipping = nullptr,
                       const litehtml::clipping* fixed_clipping = nullptr) override {
        auto* fce = dynamic_cast<FormControlElement*>(src_el().get());
        if (fce && fce->hasRichElementChildren() &&
            (fce->kind == FormControlElement::Kind::Button ||
             fce->kind == FormControlElement::Kind::Submit ||
             fce->kind == FormControlElement::Kind::Reset)) {
            litehtml::render_item::draw_children(hdc, x, y, clip, flag, zindex,
                                                 stacking_context, cur_clipping, abs_clipping, fixed_clipping);
        }
    }

protected:
    void calc_intrinsic_size() override {
        litehtml::size nat{0_px, 0_px};
        src_el()->get_content_size(nat, 600_px);
        const auto& css = src_el()->css();
        auto doc = src_el()->get_document();
        litehtml::pixel_t w = nat.width;
        litehtml::pixel_t h = nat.height;
        if (!css.get_width().is_predefined() && css.get_width().units() != litehtml::css_units_percentage) {
            litehtml::pixel_t cw = doc->to_pixels(css.get_width(), css.get_font_metrics(), 0_px);
            if (cw > 0_px) w = cw;
        }
        if (!css.get_height().is_predefined() && css.get_height().units() != litehtml::css_units_percentage) {
            litehtml::pixel_t ch = doc->to_pixels(css.get_height(), css.get_font_metrics(), 0_px);
            if (ch > 0_px) h = ch;
        }
        m_intrinsic_min_size = {w, h};
        m_intrinsic_max_size = {w, h};
        m_intrinsic_content_min_width = w;
        m_intrinsic_content_max_width = w;
        m_intrinsic_content_height = h;
    }

    litehtml::pixel_t _render(litehtml::pixel_t x, litehtml::pixel_t y,
                              const litehtml::containing_block_context& cbc,
                              litehtml::formatting_context*, bool) override {
        litehtml::pixel_t parentW = std::max<litehtml::pixel_t>(40_px, cbc.width);
        calc_outlines(parentW);
        m_pos.move_to(x, y);

        auto doc = src_el()->get_document();
        litehtml::size nat{0_px, 0_px};
        src_el()->get_content_size(nat, parentW);
        if (nat.width <= 0_px && nat.height <= 0_px) {
            m_pos.width = 0_px;
            m_pos.height = 0_px;
            return 0_px;
        }

        const auto& css = src_el()->css();
        float w = nat.width.value();
        float h = nat.height.value();

        if (!css.get_width().is_predefined()) {
            float cw = doc->to_pixels(css.get_width(), css.get_font_metrics(), parentW).value();
            if (cw > 0.0f) w = std::clamp(cw, 12.0f, std::max(40.0f, parentW.value()));
        }
        if (!css.get_min_width().is_predefined()) {
            float mw = doc->to_pixels(css.get_min_width(), css.get_font_metrics(), parentW).value();
            if (mw > 0.0f && w < mw) w = mw;
        }
        if (!css.get_max_width().is_predefined()) {
            float mw = doc->to_pixels(css.get_max_width(), css.get_font_metrics(), parentW).value();
            if (mw > 0.0f && w > mw) w = mw;
        }
        if (!css.get_height().is_predefined()) {
            litehtml::pixel_t cbH = (cbc.height.type == litehtml::containing_block_context::cbc_value_type_auto)
                                        ? 0_px
                                        : std::max<litehtml::pixel_t>(0_px, cbc.height);
            float ch = doc->to_pixels(css.get_height(), css.get_font_metrics(), cbH).value();
            if (ch > 0.0f) {
                float maxH = (nat.height.value() >= 36.0f) ? 240.0f : 64.0f;
                float minH = (nat.height.value() <= 16.0f) ? 10.0f : 18.0f;
                h = std::clamp(ch, minH, maxH);
            }
        }

        auto* fce = dynamic_cast<FormControlElement*>(src_el().get());
        if (fce && (fce->kind == FormControlElement::Kind::Submit ||
                    fce->kind == FormControlElement::Kind::Reset ||
                    fce->kind == FormControlElement::Kind::Button) && !fce->effectiveButtonLabel().empty()) {
            if (css.get_width().is_predefined()) {
                w = std::max(w, nat.width.value());
            }
        }

        m_pos.width  = litehtml::pixel_t(w);
        m_pos.height = litehtml::pixel_t(h);
        m_pos.x += content_offset_left();
        m_pos.y += content_offset_top();
        return m_pos.width + content_offset_left() + content_offset_right();
    }
};

std::shared_ptr<litehtml::render_item> FormControlElement::create_render_item(
    const std::shared_ptr<litehtml::render_item>& parent_ri) {
    if (kind == Kind::Hidden || css().get_display() == litehtml::display_none) {
        return nullptr;
    }
    if (nativeCssButton) {
        return litehtml::html_tag::create_render_item(parent_ri);
    }
    auto ret = std::make_shared<FormControlRenderItem>(shared_from_this());
    ret->parent(parent_ri);
    return ret;
}

// =========================================================================
// HTML5 <video> & <audio> Element + Live ffmpeg Playback Backend
// =========================================================================
class MediaElement : public litehtml::html_tag {
public:
    MediaElement(const std::shared_ptr<litehtml::document>& doc,
                 QuickDrawHtmlContainer* owner,
                 bool isAudio)
        : litehtml::html_tag(doc), isAudio_(isAudio), owner_(owner) {
        m_css->set_display(litehtml::display_inline_block);
    }

    ~MediaElement() override {
        stopPlayback();
        if (!cachedMediaFile.empty()) {
            std::remove(cachedMediaFile.c_str());
            cachedMediaFile.clear();
        }
    }

    bool isAudio_ = false;
    std::string mediaUrl;
    std::string posterUrl;
    std::string ytWatchUrl;
    int attrWidth = 0;
    int attrHeight = 0;
    double durationSec = 0.0;
    double bufferedSec = 0.0;
    bool codecEverWorked = false;
    std::string cachedMediaFile;
    bool sourcesParsed = false;
    bool muted = false;
    bool loopAttr = false;
    float volume = 1.0f;
    litehtml::position lastDocPos{0_px, 0_px, 0_px, 0_px};
    litehtml::uint_ptr posterImgId = 0;

    // Live playback state (updated by built-in decoder, Win32 Media Foundation, or optional runtime ffmpeg)
    struct BuiltInVideoFrame {
        size_t offset = 0;
        size_t size = 0;
        int delayMs = 66;
        bool isPredecoded = false;
        DecodedImage predecoded;
    };
    std::atomic<bool> playing{false};
    std::atomic<bool> ended{false};
    std::atomic<bool> stopFlag{false};
    std::atomic<bool> frameDirty{false};
    std::atomic<uint32_t> currentTimeMs{0};
    bool endedDispatchedForJs = false;
    uint32_t lastTimeupdateMs = 0;
    mutable sync::mutex frameMutex;
    DecodedImage liveFrame;
    std::string statusNote;

    // Built-in pure-C++ zero-dependency playback state (RIFF AVI MJPEG+PCM, WAV, MJPEG, Animated GIF)
    std::vector<uint8_t> builtinRaw;
    std::vector<BuiltInVideoFrame> builtinFrames;
    std::vector<int16_t> builtinPcm;
    size_t builtinPcmPos = 0;
    bool builtinActive = false;
    bool builtinLoaded = false;
    int builtinCurFrame = -1;
    double builtinSeekBase = 0.0;
    std::chrono::steady_clock::time_point builtinStartWall{};

#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS)
    std::thread videoThread;
    std::thread audioThread;
#endif

    double clampSeekSec(double seekSec) const {
        if (!std::isfinite(seekSec) || seekSec <= 0.0) return 0.0;
        if (durationSec > 0.25) return std::clamp(seekSec, 0.0, std::max(0.0, durationSec - 0.15));
        if (durationSec > 0.01) return std::clamp(seekSec, 0.0, durationSec * 0.95);
        return seekSec;
    }

    bool initBuiltinFromBytes(std::vector<uint8_t>&& payload, double seekSec);
    bool tickBuiltinPlayback();

    bool is_replaced() const override { return true; }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        if (const char* s = get_attr("src"); s && *s) mediaUrl = s;
        if (const char* p = get_attr("poster"); p && *p) posterUrl = p;
        if (const char* y = get_attr("data-yt-url"); y && *y) ytWatchUrl = y;
        if (const char* w = get_attr("width"); w && *w) {
            attrWidth = std::clamp(std::atoi(w), 64, 1280);
            map_to_dimension_property(litehtml::_width_, w);
        }
        if (const char* h = get_attr("height"); h && *h) {
            attrHeight = std::clamp(std::atoi(h), 32, 720);
            map_to_dimension_property(litehtml::_height_, h);
        }
        if (const char* d = get_attr("data-durationhint"); d && *d) {
            durationSec = std::max(0.0, std::atof(d));
        }
        muted = (get_attr("muted") != nullptr);
        loopAttr = (get_attr("loop") != nullptr);
    }

    void ensureSourcesParsed();
    void startPlayback(double seekSec = 0.0);
    void stopPlayback();
    void togglePlayback();

    void get_content_size(litehtml::size& sz, litehtml::pixel_t max_width) override {
        ensureSourcesParsed();
        if (isAudio_) {
            sz.width = std::min<litehtml::pixel_t>(300_px, std::max<litehtml::pixel_t>(160_px, max_width));
            sz.height = 44_px;
        } else {
            int w = (attrWidth > 0) ? attrWidth : 640;
            int h = (attrHeight > 0) ? attrHeight : 360;
            if (max_width.value() > 64.0f && static_cast<float>(w) > max_width.value()) {
                h = std::max(32, static_cast<int>(h * (max_width.value() / static_cast<float>(w))));
                w = static_cast<int>(max_width.value());
            }
            sz.width = litehtml::pixel_t(w);
            sz.height = litehtml::pixel_t(h);
        }
    }

    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item>& parent_ri) override {
        if (css().get_display() == litehtml::display_none) return nullptr;
        auto ret = std::make_shared<litehtml::render_item_image>(shared_from_this());
        ret->parent(parent_ri);
        return ret;
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return isAudio_ ? "audio" : "video"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

// =========================================================================
// HTML5 <progress>, <meter>, <canvas> (2D), and <details>/<summary> Elements
// =========================================================================

class ProgressMeterElement : public litehtml::html_tag {
public:
    ProgressMeterElement(const std::shared_ptr<litehtml::document>& doc,
                         QuickDrawHtmlContainer* owner,
                         bool isMeter)
        : litehtml::html_tag(doc), isMeter_(isMeter), owner_(owner) {
        m_css->set_display(litehtml::display_inline_block);
    }

    bool isMeter_ = false;
    bool hasValue_ = false;
    double value_ = 0.0;
    double min_ = 0.0;
    double max_ = 1.0;
    bool hasLow_ = false, hasHigh_ = false, hasOptimum_ = false;
    double low_ = 0.0, high_ = 1.0, optimum_ = 0.5;

    bool is_replaced() const override { return true; }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        if (const char* mn = get_attr("min"); mn && *mn) min_ = std::atof(mn);
        if (const char* mx = get_attr("max"); mx && *mx) max_ = std::atof(mx);
        if (isMeter_) {
            if (max_ < min_) max_ = min_;
        } else {
            min_ = 0.0;
            if (max_ <= 0.0) max_ = 1.0;
        }
        if (const char* v = get_attr("value"); v && *v) {
            hasValue_ = true;
            value_ = std::atof(v);
        }
        if (const char* lo = get_attr("low"); lo && *lo) { hasLow_ = true; low_ = std::atof(lo); }
        if (const char* hi = get_attr("high"); hi && *hi) { hasHigh_ = true; high_ = std::atof(hi); }
        if (const char* op = get_attr("optimum"); op && *op) { hasOptimum_ = true; optimum_ = std::atof(op); }
    }

    void get_content_size(litehtml::size& sz, litehtml::pixel_t) override {
        sz.width = isMeter_ ? 100_px : 160_px;
        sz.height = 14_px;
    }

    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item>& parent_ri) override {
        if (css().get_display() == litehtml::display_none) return nullptr;
        auto ret = std::make_shared<FormControlRenderItem>(shared_from_this());
        ret->parent(parent_ri);
        return ret;
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return isMeter_ ? "meter" : "progress"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

struct CanvasSurface {
    int width = 300;
    int height = 150;
    std::vector<uint8_t> rgba;
    void ensureSize(int w, int h) {
        w = std::clamp(w, 1, 1024);
        h = std::clamp(h, 1, 1024);
        if (width != w || height != h || rgba.size() != static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
            width = w;
            height = h;
            rgba.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
        }
    }
};

class CanvasElement : public litehtml::html_tag {
public:
    CanvasElement(const std::shared_ptr<litehtml::document>& doc,
                  QuickDrawHtmlContainer* owner,
                  int index)
        : litehtml::html_tag(doc), index_(index), owner_(owner) {
        m_css->set_display(litehtml::display_inline_block);
    }

    int index_ = 0;
    int attrW_ = 300;
    int attrH_ = 150;
    std::string canvasKey_;

    bool is_replaced() const override { return true; }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        if (const char* w = get_attr("width"); w && *w) {
            attrW_ = std::clamp(std::atoi(w), 1, 1024);
            map_to_dimension_property(litehtml::_width_, w);
        }
        if (const char* h = get_attr("height"); h && *h) {
            attrH_ = std::clamp(std::atoi(h), 1, 1024);
            map_to_dimension_property(litehtml::_height_, h);
        }
        const char* id = get_attr("id");
        canvasKey_ = (id && *id) ? std::string(id) : ("__canvas_" + std::to_string(index_));
    }

    void get_content_size(litehtml::size& sz, litehtml::pixel_t) override {
        sz.width = litehtml::pixel_t(attrW_);
        sz.height = litehtml::pixel_t(attrH_);
    }

    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item>& parent_ri) override {
        if (css().get_display() == litehtml::display_none) return nullptr;
        auto ret = std::make_shared<FormControlRenderItem>(shared_from_this());
        ret->parent(parent_ri);
        return ret;
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return "canvas"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class DetailsElement : public litehtml::html_tag {
public:
    DetailsElement(const std::shared_ptr<litehtml::document>& doc, int index)
        : litehtml::html_tag(doc), detailsIdx(index) {}

    int detailsIdx = 0;
    bool isOpen = false;

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        isOpen = (get_attr("open") != nullptr);
    }

    void compute_styles(bool recursive = true) override {
        litehtml::html_tag::compute_styles(recursive);
        if (!isOpen) {
            bool keptSummary = false;
            for (const auto& ch : children()) {
                if (!ch) continue;
                const char* tn = ch->get_tagName();
                if (!keptSummary && tn && toLowerASCII(tn) == "summary") {
                    keptSummary = true;
                    continue;
                }
                ch->css().set_display(litehtml::display_none);
            }
        }
    }

    std::string dump_get_name() override { return "details"; }
};

class SummaryElement : public litehtml::html_tag {
public:
    SummaryElement(const std::shared_ptr<litehtml::document>& doc, QuickDrawHtmlContainer* owner)
        : litehtml::html_tag(doc), owner_(owner) {}

    litehtml::position lastDocPos{0_px, 0_px, 0_px, 0_px};

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return "summary"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class DialogElement : public litehtml::html_tag {
public:
    DialogElement(const std::shared_ptr<litehtml::document>& doc, QuickDrawHtmlContainer* owner)
        : litehtml::html_tag(doc), owner_(owner) {}

    bool isOpen = false;
    bool isModal = false;

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        isOpen = (get_attr("open") != nullptr);
        isModal = (get_attr("data-mw-modal") != nullptr);
    }

    void compute_styles(bool recursive = true) override {
        litehtml::html_tag::compute_styles(recursive);
        if (!isOpen) {
            m_css->set_display(litehtml::display_none);
        }
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return "dialog"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class FilteredElement : public litehtml::html_tag {
public:
    FilteredElement(const std::shared_ptr<litehtml::document>& doc,
                    QuickDrawHtmlContainer* owner,
                    const std::string& tagName)
        : litehtml::html_tag(doc), owner_(owner), tagName_(tagName) {}

    ActiveFilter filter_;
    ActiveClipPath clipPath_;
    float backdropBlurPx_ = 0.0f;
    CssBlendMode blendMode_ = CssBlendMode::Normal;

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        std::string fstr, cpstr, bfstr, bmstr;
        if (const char* st = get_attr("style"); st && *st) {
            fstr = extractInlineFilterValue(st);
            cpstr = extractInlineClipPathValue(st);
            bfstr = extractInlineBackdropFilterValue(st);
            bmstr = extractInlineMixBlendModeValue(st);
        }
        if (fstr.empty())  { if (const char* v = get_attr("data-mw-filter"); v && *v) fstr = v; }
        if (cpstr.empty()) { if (const char* v = get_attr("data-mw-clip-path"); v && *v) cpstr = v; }
        if (bfstr.empty()) { if (const char* v = get_attr("data-mw-backdrop-filter"); v && *v) bfstr = v; }
        if (bmstr.empty()) { if (const char* v = get_attr("data-mw-mix-blend-mode"); v && *v) bmstr = v; }
        filter_ = parseCssFilterString(fstr);
        clipPath_ = parseCssClipPathString(cpstr);
        backdropBlurPx_ = parseBackdropBlurPx(bfstr);
        blendMode_ = parseCssBlendModeString(bmstr);
    }

    void compute_styles(bool recursive = true) override {
        litehtml::html_tag::compute_styles(recursive);
        // CSS `filter`, `clip-path`, `backdrop-filter`, and `mix-blend-mode` create a stacking context;
        // ensuring opacity < 1.0 (0.9995 rounds identically to 255/255) lets litehtml wrap this element AND children!
        if ((!filter_.isIdentity() || clipPath_.isActive() || blendMode_ != CssBlendMode::Normal) &&
            m_css->get_opacity() >= 1.0f) {
            m_css->set_opacity(0.9995f);
        }
    }

    void draw_background(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
                         const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return tagName_; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
    std::string tagName_;
};

class FilteredImageElement : public litehtml::el_image {
public:
    FilteredImageElement(const std::shared_ptr<litehtml::document>& doc,
                         QuickDrawHtmlContainer* owner)
        : litehtml::el_image(doc), owner_(owner) {}

    ActiveFilter filter_;
    ActiveClipPath clipPath_;
    CssBlendMode blendMode_ = CssBlendMode::Normal;

    void parse_attributes() override {
        litehtml::el_image::parse_attributes();
        std::string fstr, cpstr, bmstr;
        if (const char* st = get_attr("style"); st && *st) {
            fstr = extractInlineFilterValue(st);
            cpstr = extractInlineClipPathValue(st);
            bmstr = extractInlineMixBlendModeValue(st);
        }
        if (fstr.empty())  { if (const char* v = get_attr("data-mw-filter"); v && *v) fstr = v; }
        if (cpstr.empty()) { if (const char* v = get_attr("data-mw-clip-path"); v && *v) cpstr = v; }
        if (bmstr.empty()) { if (const char* v = get_attr("data-mw-mix-blend-mode"); v && *v) bmstr = v; }
        filter_ = parseCssFilterString(fstr);
        clipPath_ = parseCssClipPathString(cpstr);
        blendMode_ = parseCssBlendModeString(bmstr);
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class IframeElement : public litehtml::html_tag {
public:
    IframeElement(const std::shared_ptr<litehtml::document>& doc, QuickDrawHtmlContainer* owner)
        : litehtml::html_tag(doc), owner_(owner) {
        m_css->set_display(litehtml::display_inline_block);
    }
    ~IframeElement() override;

    int attrW_ = 300;
    int attrH_ = 150;
    std::string srcdoc_;
    std::string src_;
    std::string title_;
    bool childBuilt_ = false;
    int lastChildW_ = 0;
    std::unique_ptr<QuickDrawHtmlContainer> childContainer_;
    std::shared_ptr<litehtml::document> childDoc_;

    bool is_replaced() const override { return true; }

    void parse_attributes() override {
        litehtml::html_tag::parse_attributes();
        if (const char* w = get_attr("width"); w && *w) {
            attrW_ = std::clamp(std::atoi(w), 16, 1600);
            map_to_dimension_property(litehtml::_width_, w);
        }
        if (const char* h = get_attr("height"); h && *h) {
            attrH_ = std::clamp(std::atoi(h), 16, 1600);
            map_to_dimension_property(litehtml::_height_, h);
        }
        if (const char* sd = get_attr("srcdoc"); sd) srcdoc_ = sd;
        if (const char* s = get_attr("src"); s) src_ = trimASCII(s);
        if (const char* t = get_attr("title"); t) title_ = t;
    }

    void get_content_size(litehtml::size& sz, litehtml::pixel_t) override {
        sz.width = litehtml::pixel_t(attrW_);
        sz.height = litehtml::pixel_t(attrH_);
    }

    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item>& parent_ri) override {
        if (css().get_display() == litehtml::display_none) return nullptr;
        auto ret = std::make_shared<FormControlRenderItem>(shared_from_this());
        ret->parent(parent_ri);
        return ret;
    }

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return "iframe"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class FieldsetElement : public litehtml::html_tag {
public:
    FieldsetElement(const std::shared_ptr<litehtml::document>& doc, QuickDrawHtmlContainer* owner)
        : litehtml::html_tag(doc), owner_(owner) {}

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return "fieldset"; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
};

class ContentEditableElement : public litehtml::html_tag {
public:
    ContentEditableElement(const std::shared_ptr<litehtml::document>& doc,
                           QuickDrawHtmlContainer* owner,
                           const std::string& tagName,
                           int idx)
        : litehtml::html_tag(doc), editableIdx(idx), owner_(owner), tagName_(tagName) {}

    int editableIdx = 0;
    std::string text;
    size_t cursor = 0;
    size_t selAnchor = 0;
    size_t selStart = 0;
    size_t selEnd = 0;
    bool focused = false;
    bool edited = false;
    bool textInitialized = false;
    litehtml::position lastDocPos{0_px, 0_px, 0_px, 0_px};
    float lastContentDocX = 0.0f;
    float lastContentDocY = 0.0f;

    bool hasSelectionRange() const { return selEnd > selStart; }

    void collapseCursor(size_t pos) {
        pos = std::min(pos, text.size());
        cursor = selAnchor = selStart = selEnd = pos;
    }

    void setSelection(size_t anchor, size_t focus) {
        anchor = std::min(anchor, text.size());
        focus = std::min(focus, text.size());
        selAnchor = anchor;
        cursor = focus;
        selStart = std::min(anchor, focus);
        selEnd = std::max(anchor, focus);
    }

    void selectAll() {
        selAnchor = 0;
        selStart = 0;
        selEnd = cursor = text.size();
    }

    std::string selectedSubstr() const {
        size_t s0 = std::min(selStart, text.size());
        size_t s1 = std::min(selEnd, text.size());
        return (s1 > s0) ? text.substr(s0, s1 - s0) : std::string();
    }

    size_t hitTestDocPos(float docX, float docY);
    void ensureTextInitialized();

    void draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
              const litehtml::clipping* clip_chain, const std::shared_ptr<litehtml::render_item>& ri) override;

    std::string dump_get_name() override { return tagName_; }

private:
    QuickDrawHtmlContainer* owner_ = nullptr;
    std::string tagName_;
};

// =========================================================================
// litehtml HEAD document_container backed by QuickDraw + TrueType + SVG
// =========================================================================

struct WebFontHandle {
    TTFontSpec ttSpec;
    int16_t bmpFontId = FONT_GENEVA;
    uint8_t bmpStyle  = STYLE_PLAIN;
    int decorationLine = 0;
    litehtml::text_decoration_style decorationStyle = litehtml::text_decoration_style_solid;
    litehtml::web_color decorationColor = litehtml::web_color::current_color;
    float decorationThickness = 1.0f;
    TTFontMetrics cachedMetrics;
    bool useTrueType = false;
    bool smallCaps = false;
};

struct SvgEntry {
    std::string source;
    float natW = 24.0f;
    float natH = 24.0f;
    // Cached rasterized version keyed by (w, h, color, fill)
    int lastW = 0, lastH = 0;
    uint32_t lastColorKey = 0;
    uint32_t lastFillKey = 0;
    DecodedImage raster;
};

class QuickDrawHtmlContainer : public litehtml::document_container {
public:
    explicit QuickDrawHtmlContainer(QuickDraw& qd) : qd_(qd) {}

    QuickDraw& qd() { return qd_; }

    MacRect clientRect = {0, 0, 768, 1024};
    int originOffsetX = 0;
    int originOffsetY = 0;
    int currentScrollY = 0;
    int iframeDepth = 0;
    bool skipPaint = false;
    bool inTextShadow = false;
    bool modalBackdropDrawn = false;
    std::string caption;
    std::string baseUrl;
    std::string clickedUrl;

    // Find-in-Page match rectangles (document coordinates)
    struct FindRect {
        float docX = 0.0f;
        float docY = 0.0f;
        float width = 0.0f;
        float height = 14.0f;
    };
    struct FindMatch {
        std::vector<FindRect> rects;
        float centerY = 0.0f;
    };
    std::vector<FindMatch> findMatches;

    // Recorded visible text runs from the latest draw pass for character-exact selection & copy
    struct RenderedTextRun {
        std::string text;
        float vpX = 0.0f;
        float vpY = 0.0f;
        float docX = 0.0f;
        float docY = 0.0f;
        float width = 0.0f;
        float height = 14.0f;
        int lineGroup = 0;
        bool useTrueType = false;
        TTFontSpec ttSpec;
        int16_t bmpFontId = FONT_GENEVA;
        uint8_t bmpStyle = STYLE_PLAIN;
    };
    std::vector<RenderedTextRun> textRuns;
    bool selectAllActive = false;
    int selScrollY = 0;
    float selAnchorDocX = 0.0f;
    float selAnchorDocY = 0.0f;
    float selFocusDocX = 0.0f;
    float selFocusDocY = 0.0f;
    bool selHasDocCoords = false;

    // CSS position: sticky tracking
    struct StickyItem {
        std::weak_ptr<litehtml::render_item> item;
        float naturalRelY = 0.0f;
        float parentAbsTop = 0.0f;
        float parentContentH = 0.0f;
        float itemBoxH = 0.0f;
        float topOffsetPx = 0.0f;
        bool hasTop = false;
        float bottomOffsetPx = 0.0f;
        bool hasBottom = false;
    };
    std::vector<StickyItem> stickyItems;

    void collectStickyItems(const std::shared_ptr<litehtml::document>& doc) {
        stickyItems.clear();
        if (!doc || !doc->root_render()) return;
        std::function<void(const std::shared_ptr<litehtml::render_item>&, float, float)> walk;
        walk = [&](const std::shared_ptr<litehtml::render_item>& ri, float parentAbsY, float parentH) {
            if (!ri) return;
            auto el = ri->src_el();
            float myRelY = ri->pos().y.value();
            float myAbsY = parentAbsY + myRelY;
            float myContentH = ri->pos().height.value();
            if (el && el->css().get_position() == litehtml::element_position_sticky) {
                const auto& offs = el->css().get_offsets();
                bool hasT = !offs.top.is_predefined();
                bool hasB = !offs.bottom.is_predefined();
                if (hasT || hasB) {
                    StickyItem si;
                    si.item = ri;
                    si.naturalRelY = myRelY;
                    si.parentAbsTop = parentAbsY;
                    si.parentContentH = std::max(parentH, myRelY + myContentH);
                    si.itemBoxH = std::max(1.0f, ri->height().value());
                    if (hasT) {
                        si.hasTop = true;
                        si.topOffsetPx = doc->to_pixels(offs.top, el->css().get_font_metrics(),
                                                        litehtml::pixel_t(clientRect.height())).value();
                    }
                    if (hasB) {
                        si.hasBottom = true;
                        si.bottomOffsetPx = doc->to_pixels(offs.bottom, el->css().get_font_metrics(),
                                                           litehtml::pixel_t(clientRect.height())).value();
                    }
                    stickyItems.push_back(std::move(si));
                }
            }
            for (const auto& ch : ri->children()) {
                walk(ch, myAbsY, myContentH);
            }
        };
        walk(doc->root_render(), 0.0f, doc->height().value());
    }

    void updateStickyPositions(int scrollY, int viewportH) {
        for (const auto& s : stickyItems) {
            auto ri = s.item.lock();
            if (!ri) continue;
            float naturalDocY = s.parentAbsTop + s.naturalRelY;
            float targetDocY = naturalDocY;
            if (s.hasTop) {
                float maxDocY = s.parentAbsTop + std::max(s.naturalRelY, s.parentContentH - s.itemBoxH);
                float stickY = static_cast<float>(scrollY) + s.topOffsetPx;
                targetDocY = std::clamp(std::max(naturalDocY, stickY), naturalDocY, maxDocY);
            } else if (s.hasBottom) {
                float minDocY = s.parentAbsTop;
                float stickY = static_cast<float>(scrollY + viewportH) - s.bottomOffsetPx - s.itemBoxH;
                targetDocY = std::clamp(std::min(naturalDocY, stickY), minDocY, naturalDocY);
            }
            ri->pos().y = litehtml::pixel_t(targetDocY - s.parentAbsTop);
        }
    }

    // CSS filter stack (grayscale / brightness / invert / opacity)
    std::vector<ActiveFilter> filterStack;
    bool hasActiveFilter() const { return !filterStack.empty(); }
    void applyActiveFilters(RGBColor& c, uint8_t& a) const {
        for (const auto& f : filterStack) {
            f.apply(c, a);
        }
    }

    // CSS clip-path stack (inset / circle / ellipse)
    struct ActiveClipPathInst {
        ActiveClipPath shape;
        float bx = 0.0f, by = 0.0f, bw = 0.0f, bh = 0.0f;
        size_t opacityDepth = 0;

        float sample(int gx, int gy) const {
            if (bw <= 0.0f || bh <= 0.0f) return 0.0f;
            float fx = static_cast<float>(gx) + 0.5f;
            float fy = static_cast<float>(gy) + 0.5f;
            if (shape.kind == ActiveClipPath::Kind::Inset) {
                float t = shape.top.resolve(bh);
                float r = shape.right.resolve(bw);
                float b = shape.bottom.resolve(bh);
                float l = shape.left.resolve(bw);
                float ix = bx + l;
                float iy = by + t;
                float iw = std::max(0.0f, bw - l - r);
                float ih = std::max(0.0f, bh - t - b);
                if (iw <= 0.0f || ih <= 0.0f) return 0.0f;
                float rr = shape.roundR.resolve(std::min(iw, ih));
                if (rr > 0.1f) {
                    litehtml::border_radiuses br;
                    litehtml::pixel_t rp(rr);
                    br.top_left_x = br.top_left_y = br.top_right_x = br.top_right_y =
                    br.bottom_left_x = br.bottom_left_y = br.bottom_right_x = br.bottom_right_y = rp;
                    float sd = roundedRectSDF(fx, fy, ix, iy, iw, ih, br);
                    return std::clamp(0.5f - sd, 0.0f, 1.0f);
                }
                float sd = std::max(std::max(ix - fx, fx - (ix + iw)), std::max(iy - fy, fy - (iy + ih)));
                return std::clamp(0.5f - sd, 0.0f, 1.0f);
            }
            if (shape.kind == ActiveClipPath::Kind::Circle) {
                float cx = bx + shape.cx.resolve(bw);
                float cy = by + shape.cy.resolve(bh);
                float rad = 0.0f;
                if (shape.hasExplicitR) {
                    float ref = std::sqrt((bw * bw + bh * bh) * 0.5f);
                    rad = shape.r.resolve(ref);
                } else {
                    float dx = std::min(std::fabs(cx - bx), std::fabs(bx + bw - cx));
                    float dy = std::min(std::fabs(cy - by), std::fabs(by + bh - cy));
                    rad = std::min(dx, dy);
                }
                float sd = std::hypot(fx - cx, fy - cy) - std::max(0.0f, rad);
                return std::clamp(0.5f - sd, 0.0f, 1.0f);
            }
            if (shape.kind == ActiveClipPath::Kind::Ellipse) {
                float cx = bx + shape.cx.resolve(bw);
                float cy = by + shape.cy.resolve(bh);
                float rx = shape.hasExplicitRx ? shape.rx.resolve(bw)
                                               : std::min(std::fabs(cx - bx), std::fabs(bx + bw - cx));
                float ry = shape.hasExplicitRy ? shape.ry.resolve(bh)
                                               : std::min(std::fabs(cy - by), std::fabs(by + bh - cy));
                rx = std::max(0.5f, rx);
                ry = std::max(0.5f, ry);
                float dx = (fx - cx) / rx;
                float dy = (fy - cy) / ry;
                float k0 = std::sqrt(dx * dx + dy * dy);
                if (k0 < 1e-5f) return 1.0f;
                float gxN = dx / rx, gyN = dy / ry;
                float k1 = std::sqrt(gxN * gxN + gyN * gyN);
                float sd = (k0 - 1.0f) * k0 / std::max(1e-5f, k1);
                return std::clamp(0.5f - sd, 0.0f, 1.0f);
            }
            return 1.0f;
        }
    };
    std::vector<ActiveClipPathInst> clipPathStack;
    bool hasSpatialMask() const { return !maskStack.empty() || !clipPathStack.empty(); }

    std::vector<std::weak_ptr<FormControlElement>> formControls;
    std::vector<std::weak_ptr<ContentEditableElement>> contentEditables;
    std::vector<std::weak_ptr<MediaElement>> mediaElements;
    std::weak_ptr<MediaElement> scrubbingMedia;
    double scrubbingTargetSec = 0.0;
    bool scrubbingDragged = false;
    std::vector<std::weak_ptr<DetailsElement>> detailsElements;
    std::vector<std::weak_ptr<SummaryElement>> summaryElements;
    int nextCanvasIdx = 0;
    int nextDetailsIdx = 0;
    int nextEditableIdx = 0;
    std::unordered_map<int, std::string> editableTexts;
    std::unordered_map<std::string, CanvasSurface> canvasSurfaces;
    std::weak_ptr<FormControlElement> focusedControl;
    std::weak_ptr<ContentEditableElement> focusedEditable;
    std::weak_ptr<FormControlElement> openSelect;
    int openSelectScroll = 0;
    MacRect openSelectMenuVpRect{0, 0, 0, 0};
    int openSelectVisibleRows = 0;
    bool openSelectHasTopArrow = false;
    bool openSelectHasBotArrow = false;
    int datalistSelIdx = -1;
    bool datalistDismissed = false;
    MacRect datalistMenuVpRect{0, 0, 0, 0};
    std::vector<FormControlElement::SelectOption> activeDatalistItems;
    const IWidgetFramework* widgets = nullptr;
    std::function<void(const int16_t*, size_t, int, int)>* onAudioPcmRef = nullptr;

    // Opacity, Masking & full 2D affine CSS transform stacks
    std::vector<float> opacityStack;
    struct ActiveBlendLayer {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        CssBlendMode mode = CssBlendMode::Normal;
        size_t opacityDepth = 0;
        std::vector<uint8_t> backdropRgb;
    };
    std::vector<ActiveBlendLayer> blendStack;

    void pushBlendLayer(int gx0, int gy0, int gx1, int gy1, CssBlendMode mode, size_t opDepth) {
        if (!qd_.colorMode() || mode == CssBlendMode::Normal) return;
        int sw = qd_.screenWidth();
        int sh = qd_.screenHeight();
        int x0 = std::clamp(gx0, 0, sw);
        int y0 = std::clamp(gy0, 0, sh);
        int x1 = std::clamp(gx1, 0, sw);
        int y1 = std::clamp(gy1, 0, sh);
        int w = x1 - x0;
        int h = y1 - y0;
        if (w <= 0 || h <= 0 || w * h > 1024 * 1024) return;
        ActiveBlendLayer bl;
        bl.x0 = x0; bl.y0 = y0; bl.x1 = x1; bl.y1 = y1;
        bl.mode = mode;
        bl.opacityDepth = opDepth;
        bl.backdropRgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3u);
        const uint8_t* cfb = qd_.colorFramebuffer();
        for (int y = 0; y < h; ++y) {
            const uint8_t* row = cfb + static_cast<size_t>((y0 + y) * sw + x0) * 3u;
            uint8_t* dst = bl.backdropRgb.data() + static_cast<size_t>(y * w) * 3u;
            std::memcpy(dst, row, static_cast<size_t>(w) * 3u);
            // Write imperceptible LSB sentinel (r^1, g^2, b^1) so untouched transparent pixels restore bit-for-bit!
            for (int x = 0; x < w; ++x) {
                qd_.setPixelRGBGlobal(x0 + x, y0 + y, {
                    static_cast<uint8_t>(dst[x * 3 + 0] ^ 1u),
                    static_cast<uint8_t>(dst[x * 3 + 1] ^ 2u),
                    static_cast<uint8_t>(dst[x * 3 + 2] ^ 1u)
                });
            }
        }
        blendStack.push_back(std::move(bl));
    }

    void compositeAndPopBlendLayer() {
        if (blendStack.empty()) return;
        ActiveBlendLayer bl = std::move(blendStack.back());
        blendStack.pop_back();
        if (!qd_.colorMode()) return;
        int sw = qd_.screenWidth();
        int w = bl.x1 - bl.x0;
        int h = bl.y1 - bl.y0;
        const uint8_t* cfb = qd_.colorFramebuffer();
        for (int y = 0; y < h; ++y) {
            const uint8_t* curRow = cfb + static_cast<size_t>((bl.y0 + y) * sw + bl.x0) * 3u;
            const uint8_t* bgRow  = bl.backdropRgb.data() + static_cast<size_t>(y * w) * 3u;
            for (int x = 0; x < w; ++x) {
                uint8_t dr = bgRow[x * 3 + 0], dg = bgRow[x * 3 + 1], db = bgRow[x * 3 + 2];
                uint8_t sr = curRow[x * 3 + 0], sg = curRow[x * 3 + 1], sb = curRow[x * 3 + 2];
                if (sr == static_cast<uint8_t>(dr ^ 1u) &&
                    sg == static_cast<uint8_t>(dg ^ 2u) &&
                    sb == static_cast<uint8_t>(db ^ 1u)) {
                    qd_.setPixelRGBGlobal(bl.x0 + x, bl.y0 + y, {dr, dg, db});
                } else {
                    qd_.setPixelRGBGlobal(bl.x0 + x, bl.y0 + y, {
                        blendChannelCss(dr, sr, bl.mode),
                        blendChannelCss(dg, sg, bl.mode),
                        blendChannelCss(db, sb, bl.mode)
                    });
                }
            }
        }
    }
    float currentOpacity() const {
        float a = 1.0f;
        for (float v : opacityStack) a *= v;
        return std::clamp(a, 0.0f, 1.0f);
    }
    std::vector<litehtml::transform_matrix> transformStack;
    litehtml::transform_matrix currentTransform() const {
        litehtml::transform_matrix acc;
        for (const auto& m : transformStack) {
            acc = litehtml::transform_multiply(acc, m);
        }
        return acc;
    }
    static bool hasLinearTransform(const litehtml::transform_matrix& m) {
        return std::fabs(m.xx - 1.0) > 1e-4 || std::fabs(m.yy - 1.0) > 1e-4 ||
               std::fabs(m.xy) > 1e-4 || std::fabs(m.yx) > 1e-4;
    }
    void currentTranslate(int& dx, int& dy) const {
        if (transformStack.empty()) { dx = 0; dy = 0; return; }
        auto m = currentTransform();
        if (!hasLinearTransform(m)) {
            dx = static_cast<int>(std::lround(m.x0));
            dy = static_cast<int>(std::lround(m.y0));
        } else {
            dx = 0;
            dy = 0;
        }
    }
    void currentTranslateForBox(float x, float y, float w, float h, int& dx, int& dy) const {
        if (transformStack.empty()) { dx = 0; dy = 0; return; }
        auto m = currentTransform();
        if (!hasLinearTransform(m)) {
            dx = static_cast<int>(std::lround(m.x0));
            dy = static_cast<int>(std::lround(m.y0));
            return;
        }
        double cx = static_cast<double>(x) + static_cast<double>(w) * 0.5;
        double cy = static_cast<double>(y) + static_cast<double>(h) * 0.5;
        double tx = m.xx * cx + m.xy * cy + m.x0;
        double ty = m.yx * cx + m.yy * cy + m.y0;
        dx = static_cast<int>(std::lround(tx - cx));
        dy = static_cast<int>(std::lround(ty - cy));
    }

    struct ActiveMaskLayer {
        std::shared_ptr<const DecodedImage> img;
        int originX = 0, originY = 0, originW = 0, originH = 0;
        int clipX0 = 0, clipY0 = 0, clipX1 = 0, clipY1 = 0;
        bool noClip = false;
        litehtml::background_repeat repeat = litehtml::background_repeat_no_repeat;
        bool luminance = false;
        bool valid = false;
    };
    std::vector<std::vector<ActiveMaskLayer>> maskStack;

    float sampleMaskStack(int gx, int gy) const {
        float total = 1.0f;
        for (const auto& cp : clipPathStack) {
            total *= cp.sample(gx, gy);
            if (total <= 0.001f) return 0.0f;
        }
        if (maskStack.empty()) return total;
        for (const auto& group : maskStack) {
            float groupA = 0.0f;
            for (const auto& ml : group) {
                if (!ml.valid || !ml.img || !ml.img->ready || ml.originW <= 0 || ml.originH <= 0) continue;
                if (!ml.noClip && (gx < ml.clipX0 || gx >= ml.clipX1 || gy < ml.clipY0 || gy >= ml.clipY1)) continue;
                int rx = gx - ml.originX;
                int ry = gy - ml.originY;
                bool repX = (ml.repeat == litehtml::background_repeat_repeat || ml.repeat == litehtml::background_repeat_repeat_x);
                bool repY = (ml.repeat == litehtml::background_repeat_repeat || ml.repeat == litehtml::background_repeat_repeat_y);
                if (repX) { rx %= ml.originW; if (rx < 0) rx += ml.originW; }
                else if (rx < 0 || rx >= ml.originW) continue;
                if (repY) { ry %= ml.originH; if (ry < 0) ry += ml.originH; }
                else if (ry < 0 || ry >= ml.originH) continue;

                // Exact 1:1 fast path when mask image matches destination box size!
                const DecodedImage& im = *ml.img;
                if (im.width == ml.originW && im.height == ml.originH) {
                    const uint8_t* p = im.rgba.data() + static_cast<size_t>(ry * im.width + rx) * 4;
                    float a = static_cast<float>(p[3]) * (1.0f / 255.0f);
                    float ma = ml.luminance ? ((0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) * (1.0f / 255.0f) * a) : a;
                    groupA = std::min(1.0f, groupA + ma);
                    continue;
                }

                // Bilinear sample mask image alpha (or luminance)
                float fx = (static_cast<float>(rx) + 0.5f) * static_cast<float>(im.width) / static_cast<float>(ml.originW) - 0.5f;
                float fy = (static_cast<float>(ry) + 0.5f) * static_cast<float>(im.height) / static_cast<float>(ml.originH) - 0.5f;
                int sx0 = std::clamp(static_cast<int>(std::floor(fx)), 0, im.width - 1);
                int sy0 = std::clamp(static_cast<int>(std::floor(fy)), 0, im.height - 1);
                int sx1 = std::min(im.width - 1, sx0 + 1);
                int sy1 = std::min(im.height - 1, sy0 + 1);
                float tx = std::clamp(fx - static_cast<float>(sx0), 0.0f, 1.0f);
                float ty = std::clamp(fy - static_cast<float>(sy0), 0.0f, 1.0f);

                auto valAt = [&](int sx, int sy) -> float {
                    const uint8_t* p = im.rgba.data() + static_cast<size_t>(sy * im.width + sx) * 4;
                    float a = static_cast<float>(p[3]) * (1.0f / 255.0f);
                    if (!ml.luminance) return a;
                    float lum = (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) * (1.0f / 255.0f);
                    return lum * a;
                };
                float v00 = valAt(sx0, sy0), v10 = valAt(sx1, sy0);
                float v01 = valAt(sx0, sy1), v11 = valAt(sx1, sy1);
                float ma = v00 * (1 - tx) * (1 - ty) + v10 * tx * (1 - ty) + v01 * (1 - tx) * ty + v11 * tx * ty;
                groupA = std::min(1.0f, groupA + ma);
            }
            total *= groupA;
            if (total <= 0.001f) return 0.0f;
        }
        return total;
    }

    // Zero-copy shared image cache (URL -> shared_ptr<DecodedImage>) + resized SVG/raster image cache!
    mutable sync::mutex imgMutex;
    std::unordered_map<std::string, std::shared_ptr<DecodedImage>> imgCache;
    std::unordered_map<std::string, std::shared_ptr<DecodedImage>> sizedImgCache;
    size_t sizedImgBytes = 0;
    std::unordered_map<std::string, litehtml::uint_ptr> urlToImgId;
    std::unordered_map<litehtml::uint_ptr, std::string> imgIdToUrl;
    litehtml::uint_ptr nextImgId = 1;
    std::function<void(const std::string&)> onRequestImage;
    std::function<void(const std::string&, const std::string&, const HttpResponse&, int)> onNetworkEvent;

    std::shared_ptr<const DecodedImage> getOrResizeImage(
        const std::string& url, const std::shared_ptr<const DecodedImage>& base, int dstW, int dstH) {
        if (!base || !base->ready || (base->width == dstW && base->height == dstH) ||
            dstW <= 0 || dstH <= 0 || dstW > 1024 || dstH > 1024) {
            return base;
        }
        std::string key = url + "#" + std::to_string(dstW) + "x" + std::to_string(dstH);
        {
            sync::lock_guard<sync::mutex> lk(imgMutex);
            auto it = sizedImgCache.find(key);
            if (it != sizedImgCache.end()) return it->second;
        }
        std::shared_ptr<DecodedImage> resized;
        if (base->isSvg && !base->svgSource.empty()) {
            auto crisp = std::make_shared<DecodedImage>();
            svg::RGBA black{0, 0, 0, 255, false, false, false, {}};
            if (svg::rasterizeSvg(base->svgSource, dstW, dstH, black, false, black, *crisp)) {
                resized = std::move(crisp);
            }
        } else if (!base->rgba.empty() && base->width > 0 && base->height > 0) {
            // Pre-scale raster image ONCE using premultiplied bilinear interpolation so every scroll frame is 1:1!
            auto scaled = std::make_shared<DecodedImage>();
            scaled->width = dstW;
            scaled->height = dstH;
            scaled->ready = true;
            scaled->rgba.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u);
            const int sw = base->width;
            const int sh = base->height;
            const uint8_t* src = base->rgba.data();
            uint8_t* dst = scaled->rgba.data();
            std::vector<int> sx0v(static_cast<size_t>(dstW)), sx1v(static_cast<size_t>(dstW));
            std::vector<float> txv(static_cast<size_t>(dstW));
            const float xScale = static_cast<float>(sw) / static_cast<float>(dstW);
            const float yScale = static_cast<float>(sh) / static_cast<float>(dstH);
            for (int x = 0; x < dstW; ++x) {
                float fx = (static_cast<float>(x) + 0.5f) * xScale - 0.5f;
                int s0 = std::clamp(static_cast<int>(std::floor(fx)), 0, sw - 1);
                sx0v[static_cast<size_t>(x)] = s0;
                sx1v[static_cast<size_t>(x)] = std::min(sw - 1, s0 + 1);
                txv[static_cast<size_t>(x)] = std::clamp(fx - static_cast<float>(s0), 0.0f, 1.0f);
            }
            for (int y = 0; y < dstH; ++y) {
                float fy = (static_cast<float>(y) + 0.5f) * yScale - 0.5f;
                int sy0 = std::clamp(static_cast<int>(std::floor(fy)), 0, sh - 1);
                int sy1 = std::min(sh - 1, sy0 + 1);
                float ty = std::clamp(fy - static_cast<float>(sy0), 0.0f, 1.0f);
                const uint8_t* r0 = src + static_cast<size_t>(sy0 * sw) * 4;
                const uint8_t* r1 = src + static_cast<size_t>(sy1 * sw) * 4;
                uint8_t* outRow = dst + static_cast<size_t>(y * dstW) * 4;
                for (int x = 0; x < dstW; ++x) {
                    int s0 = sx0v[static_cast<size_t>(x)] * 4;
                    int s1 = sx1v[static_cast<size_t>(x)] * 4;
                    float tx = txv[static_cast<size_t>(x)];
                    float w00 = (1.0f - tx) * (1.0f - ty);
                    float w10 = tx * (1.0f - ty);
                    float w01 = (1.0f - tx) * ty;
                    float w11 = tx * ty;
                    const uint8_t* p00 = r0 + s0;
                    const uint8_t* p10 = r0 + s1;
                    const uint8_t* p01 = r1 + s0;
                    const uint8_t* p11 = r1 + s1;
                    float fa = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
                    uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(fa + 0.5f), 0, 255));
                    uint8_t* op = outRow + x * 4;
                    if (a == 0) {
                        op[0] = op[1] = op[2] = op[3] = 0;
                    } else {
                        float pa00 = p00[3] * w00, pa10 = p10[3] * w10, pa01 = p01[3] * w01, pa11 = p11[3] * w11;
                        float aSum = pa00 + pa10 + pa01 + pa11;
                        if (aSum > 1e-3f) {
                            float invSum = 1.0f / aSum;
                            op[0] = static_cast<uint8_t>(std::clamp(static_cast<int>((p00[0] * pa00 + p10[0] * pa10 + p01[0] * pa01 + p11[0] * pa11) * invSum + 0.5f), 0, 255));
                            op[1] = static_cast<uint8_t>(std::clamp(static_cast<int>((p00[1] * pa00 + p10[1] * pa10 + p01[1] * pa01 + p11[1] * pa11) * invSum + 0.5f), 0, 255));
                            op[2] = static_cast<uint8_t>(std::clamp(static_cast<int>((p00[2] * pa00 + p10[2] * pa10 + p01[2] * pa01 + p11[2] * pa11) * invSum + 0.5f), 0, 255));
                            op[3] = a;
                        } else {
                            op[0] = op[1] = op[2] = op[3] = 0;
                        }
                    }
                }
            }
            resized = std::move(scaled);
        }
        if (resized) {
            sync::lock_guard<sync::mutex> lk(imgMutex);
            size_t addBytes = resized->rgba.size();
            if (sizedImgCache.size() > 256 || sizedImgBytes + addBytes > 24u * 1024u * 1024u) {
                sizedImgCache.clear();
                sizedImgBytes = 0;
            }
            sizedImgBytes += addBytes;
            sizedImgCache[key] = resized;
            return resized;
        }
        return base;
    }

    // Inline SVG registry
    std::unordered_map<litehtml::uint_ptr, SvgEntry> svgEntries;
    litehtml::uint_ptr nextSvgId = 1;

    // Fonts
    litehtml::uint_ptr create_font(const litehtml::font_description& descr, const litehtml::document*,
                                   litehtml::font_metrics* fm) override {
        auto* fh = new WebFontHandle();
        auto& tt = TrueTypeFonts::instance();
        fh->useTrueType = tt.available();

        float sz = std::clamp(descr.size.value(), 7.0f, 144.0f);
        fh->ttSpec.family = TrueTypeFonts::matchCssFamily(descr.family);
        fh->ttSpec.sizePx = sz;
        fh->ttSpec.bold   = (descr.weight >= 600);
        fh->ttSpec.italic = (descr.style == litehtml::font_style_italic);

        fh->decorationLine = descr.decoration_line;
        fh->decorationStyle = descr.decoration_style;
        fh->decorationColor = descr.decoration_color;
        fh->decorationThickness = std::max(1.0f, sz / 14.0f);

        // Parse CSS letter-spacing / font-variant: small-caps forwarded via text-emphasis-style
        if (descr.emphasis_style == "__mwsc") {
            fh->smallCaps = true;
        } else if (descr.emphasis_style.rfind("__mwls_", 0) == 0) {
            std::string raw = toLowerASCII(descr.emphasis_style.substr(7));
            if (raw != "normal") {
                char* ep = nullptr;
                float v = std::strtof(raw.c_str(), &ep);
                if (ep && ep != raw.c_str()) {
                    std::string u(ep);
                    if (u.empty() || u == "px") fh->ttSpec.letterSpacingPx = v;
                    else if (u == "em")         fh->ttSpec.letterSpacingPx = v * sz;
                    else if (u == "rem")        fh->ttSpec.letterSpacingPx = v * 16.0f;
                    else if (u == "pt")         fh->ttSpec.letterSpacingPx = v * (96.0f / 72.0f);
                }
            }
        }

        // Classic bitmap fallback mapping
        if (fh->ttSpec.family == TTFontFamily::Mono) fh->bmpFontId = FONT_MONACO;
        else if (sz >= 17.0f || fh->ttSpec.bold)     fh->bmpFontId = FONT_CHICAGO;
        else                                         fh->bmpFontId = FONT_GENEVA;
        fh->bmpStyle = STYLE_PLAIN;
        if (fh->ttSpec.bold && fh->bmpFontId != FONT_CHICAGO) fh->bmpStyle |= STYLE_BOLD;
        if (fh->ttSpec.italic) fh->bmpStyle |= STYLE_ITALIC;
        if (fh->decorationLine & litehtml::text_decoration_line_underline) fh->bmpStyle |= STYLE_UNDERLINE;

        fh->cachedMetrics = tt.metrics(fh->ttSpec);

        if (fm) {
            fm->font_size = litehtml::pixel_t(sz);
            fm->ascent    = litehtml::pixel_t(fh->cachedMetrics.ascent);
            fm->descent   = litehtml::pixel_t(fh->cachedMetrics.descent);
            fm->height    = litehtml::pixel_t(fh->cachedMetrics.height);
            fm->x_height  = litehtml::pixel_t(fh->cachedMetrics.xHeight);
            fm->ch_width  = litehtml::pixel_t(tt.measureText(fh->ttSpec, "0", 1));
            fm->draw_spaces = (descr.decoration_line != litehtml::text_decoration_line_none);
        }
        return reinterpret_cast<litehtml::uint_ptr>(fh);
    }

    void delete_font(litehtml::uint_ptr hFont) override {
        delete reinterpret_cast<WebFontHandle*>(hFont);
    }

    static float measureSmallCapsTT(const WebFontHandle& fh, const char* text, size_t len) {
        auto& tt = TrueTypeFonts::instance();
        TTFontSpec scSpec = fh.ttSpec;
        scSpec.sizePx = std::max(6.0f, fh.ttSpec.sizePx * 0.74f);
        float totalW = 0.0f;
        size_t i = 0;
        while (i < len) {
            bool isLower = (text[i] >= 'a' && text[i] <= 'z');
            size_t j = i + 1;
            while (j < len && ((text[j] >= 'a' && text[j] <= 'z') == isLower)) ++j;
            if (isLower) {
                std::string up(text + i, j - i);
                for (char& ch : up) ch = static_cast<char>(ch - 'a' + 'A');
                totalW += tt.measureText(scSpec, up.data(), up.size());
            } else {
                totalW += tt.measureText(fh.ttSpec, text + i, j - i);
            }
            i = j;
        }
        return totalW;
    }

    litehtml::pixel_t text_width(const char* text, litehtml::uint_ptr hFont) override {
        if (!text || !*text) return 0_px;
        auto* fh = reinterpret_cast<WebFontHandle*>(hFont);
        if (!fh) return litehtml::pixel_t(BitmapFonts::stringWidth(FONT_GENEVA, text));
        size_t len = std::strlen(text);
        if (fh->useTrueType) {
            if (fh->smallCaps) return litehtml::pixel_t(measureSmallCapsTT(*fh, text, len));
            return litehtml::pixel_t(TrueTypeFonts::instance().measureText(fh->ttSpec, text, len));
        }
        std::string bmpTxt(text, len);
        if (fh->smallCaps) {
            for (char& ch : bmpTxt) {
                if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
            }
        }
        float w = static_cast<float>(BitmapFonts::stringWidth(fh->bmpFontId, bmpTxt, fh->bmpStyle));
        if (std::fabs(fh->ttSpec.letterSpacingPx) > 0.01f) {
            w = std::max(0.0f, w + fh->ttSpec.letterSpacingPx * static_cast<float>(bmpTxt.size()));
        }
        return litehtml::pixel_t(w);
    }

    void draw_text(litehtml::uint_ptr, const char* text, const litehtml::draw_text_opt& opt) override {
        if (!text || !*text) return;
        auto* fh = reinterpret_cast<WebFontHandle*>(opt.font);
        int tdx = 0, tdy = 0;
        currentTranslateForBox(opt.pos.x.value(), opt.pos.y.value(), opt.pos.width.value(), opt.pos.height.value(), tdx, tdy);

        if (skipPaint) {
            if (!inTextShadow && textRuns.size() < 32768) {
                size_t tlenRec = std::strlen(text);
                float runW = opt.pos.width.value();
                if (runW <= 0.0f) {
                    if (fh && fh->useTrueType) {
                        runW = TrueTypeFonts::instance().measureText(fh->ttSpec, text, tlenRec);
                    } else {
                        runW = static_cast<float>(BitmapFonts::stringWidth(
                            fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA),
                            text, fh ? fh->bmpStyle : static_cast<uint8_t>(STYLE_PLAIN)));
                    }
                }
                float runH = opt.pos.height.value();
                if (runH <= 0.0f) {
                    runH = (fh && fh->useTrueType)
                               ? std::max(10.0f, fh->cachedMetrics.height)
                               : static_cast<float>(std::max(10, BitmapFonts::lineHeight(fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA))));
                }
                RenderedTextRun r;
                r.text.assign(text, tlenRec);
                r.vpX = opt.pos.x.value() + static_cast<float>(tdx);
                r.vpY = opt.pos.y.value() + static_cast<float>(tdy);
                r.docX = r.vpX;
                r.docY = r.vpY + static_cast<float>(currentScrollY);
                r.width = runW;
                r.height = runH;
                r.useTrueType = (fh && fh->useTrueType);
                if (fh) {
                    r.ttSpec = fh->ttSpec;
                    r.bmpFontId = fh->bmpFontId;
                    r.bmpStyle = fh->bmpStyle;
                }
                textRuns.push_back(std::move(r));
            }
            return;
        }

        float op = currentOpacity();
        uint8_t effAlpha = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(opt.color.alpha * op)), 0, 255));
        if (effAlpha == 0) return;

        // Fast viewport reject BEFORE constructing ActiveClipBox or saving GrafState!
        const GrafState& curSt = qd_.state();
        float lx = static_cast<float>(originOffsetX + tdx) + opt.pos.x.value();
        float ly = static_cast<float>(originOffsetY + tdy) + opt.pos.y.value();
        float gTop = static_cast<float>(curSt.origin.v) + ly;
        float gBot = gTop + std::max(opt.pos.height.value(), fh ? fh->cachedMetrics.height * 1.4f : 20.0f);
        float gLeft = static_cast<float>(curSt.origin.h) + lx;
        if (gBot < static_cast<float>(curSt.clipRect.top) ||
            gTop >= static_cast<float>(curSt.clipRect.bottom) ||
            gLeft >= static_cast<float>(curSt.clipRect.right)) {
            return;
        }
        if (opt.pos.width.value() > 0.0f &&
            gLeft + opt.pos.width.value() < static_cast<float>(curSt.clipRect.left)) {
            return;
        }

        RGBColor col = qd_.colorMode() ? RGBColor{opt.color.red, opt.color.green, opt.color.blue} : RGBColor{0, 0, 0};
        if (hasActiveFilter()) {
            applyActiveFilters(col, effAlpha);
            if (effAlpha == 0) return;
        }

        // Record visible non-shadow text runs for character-exact text selection & copy!
        if (!inTextShadow && textRuns.size() < 4096) {
            size_t tlenRec = std::strlen(text);
            float runW = opt.pos.width.value();
            if (runW <= 0.0f) {
                if (fh && fh->useTrueType) {
                    runW = TrueTypeFonts::instance().measureText(fh->ttSpec, text, tlenRec);
                } else {
                    runW = static_cast<float>(BitmapFonts::stringWidth(
                        fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA),
                        text, fh ? fh->bmpStyle : static_cast<uint8_t>(STYLE_PLAIN)));
                }
            }
            float runH = opt.pos.height.value();
            if (runH <= 0.0f) {
                runH = (fh && fh->useTrueType)
                           ? std::max(10.0f, fh->cachedMetrics.height)
                           : static_cast<float>(std::max(10, BitmapFonts::lineHeight(fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA))));
            }
            RenderedTextRun r;
            r.text.assign(text, tlenRec);
            r.vpX = opt.pos.x.value() + static_cast<float>(tdx);
            r.vpY = opt.pos.y.value() + static_cast<float>(tdy);
            r.docX = r.vpX;
            r.docY = r.vpY + static_cast<float>(currentScrollY);
            r.width = runW;
            r.height = runH;
            r.useTrueType = (fh && fh->useTrueType);
            if (fh) {
                r.ttSpec = fh->ttSpec;
                r.bmpFontId = fh->bmpFontId;
                r.bmpStyle = fh->bmpStyle;
            }
            textRuns.push_back(std::move(r));
        }

        if (fh && fh->useTrueType) {
            MacRect prevClip = curSt.clipRect;
            int clipX0 = std::max<int>(0, prevClip.left);
            int clipY0 = std::max<int>(0, prevClip.top);
            int clipX1 = std::min<int>(qd_.screenWidth(), prevClip.right);
            int clipY1 = std::min<int>(qd_.screenHeight(), prevClip.bottom);
            bool modifiedClip = false;
            if (opt.clip) {
                ActiveClipBox clip = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, opt.clip);
                if (clip.x0 >= clip.x1 || clip.y0 >= clip.y1) return;
                clipX0 = clip.x0; clipY0 = clip.y0; clipX1 = clip.x1; clipY1 = clip.y1;
                qd_.setClipRect({static_cast<int16_t>(clipY0), static_cast<int16_t>(clipX0),
                                 static_cast<int16_t>(clipY1), static_cast<int16_t>(clipX1)});
                modifiedClip = true;
            } else if (clipX0 >= clipX1 || clipY0 >= clipY1) {
                return;
            }

            float baselineY = ly + fh->cachedMetrics.ascent;
            size_t tlen = std::strlen(text);
            if (fh->smallCaps) {
                auto& tt = TrueTypeFonts::instance();
                TTFontSpec scSpec = fh->ttSpec;
                scSpec.sizePx = std::max(6.0f, fh->ttSpec.sizePx * 0.74f);
                float curX = lx;
                size_t i = 0;
                while (i < tlen) {
                    bool isLower = (text[i] >= 'a' && text[i] <= 'z');
                    size_t j = i + 1;
                    while (j < tlen && ((text[j] >= 'a' && text[j] <= 'z') == isLower)) ++j;
                    if (isLower) {
                        std::string up(text + i, j - i);
                        for (char& ch : up) ch = static_cast<char>(ch - 'a' + 'A');
                        tt.drawText(qd_, scSpec, up.data(), up.size(), curX, baselineY, col, effAlpha);
                        curX += tt.measureText(scSpec, up.data(), up.size());
                    } else {
                        tt.drawText(qd_, fh->ttSpec, text + i, j - i, curX, baselineY, col, effAlpha);
                        curX += tt.measureText(fh->ttSpec, text + i, j - i);
                    }
                    i = j;
                }
            } else {
                TrueTypeFonts::instance().drawText(qd_, fh->ttSpec, text, tlen, lx, baselineY, col, effAlpha);
            }

            if (fh->decorationLine != litehtml::text_decoration_line_none) {
                float w = opt.pos.width.value();
                if (w <= 0.0f) w = TrueTypeFonts::instance().measureText(fh->ttSpec, text, tlen);
                RGBColor dcol = fh->decorationColor.is_current_color
                                    ? col
                                    : RGBColor{fh->decorationColor.red, fh->decorationColor.green, fh->decorationColor.blue};
                int thick = std::max(1, static_cast<int>(std::lround(fh->decorationThickness)));
                int gx0 = curSt.origin.h + static_cast<int>(std::lround(lx));
                int gx1 = curSt.origin.h + static_cast<int>(std::lround(lx + w));
                auto drawDecoLine = [&](int lineGy) {
                    int a = std::max(gx0, clipX0);
                    int b = std::min(gx1, clipX1);
                    if (a >= b) return;
                    auto putThickPx = [&](int x, int yBase) {
                        for (int dy = 0; dy < thick; ++dy) {
                            int y = yBase + dy;
                            if (y >= clipY0 && y < clipY1) blendPixelFast(qd_, x, y, dcol, effAlpha);
                        }
                    };
                    if (fh->decorationStyle == litehtml::text_decoration_style_dotted) {
                        int step = std::max(2, thick);
                        for (int x = a; x < b; ++x) {
                            if (((x - gx0) / step) % 2 == 0) putThickPx(x, lineGy);
                        }
                    } else if (fh->decorationStyle == litehtml::text_decoration_style_dashed) {
                        int dash = std::max(5, thick * 3);
                        int period = dash + std::max(3, thick * 2);
                        for (int x = a; x < b; ++x) {
                            if (((x - gx0) % period) < dash) putThickPx(x, lineGy);
                        }
                    } else if (fh->decorationStyle == litehtml::text_decoration_style_double) {
                        int gap = std::max(2, thick + 1);
                        for (int x = a; x < b; ++x) {
                            putThickPx(x, lineGy - 1);
                            putThickPx(x, lineGy - 1 + gap);
                        }
                    } else if (fh->decorationStyle == litehtml::text_decoration_style_wavy) {
                        // Smooth crisp triangular/sinusoidal wave for text-decoration-style: wavy
                        constexpr float kWavePeriod = 6.0f;
                        float amp = std::max(1.2f, static_cast<float>(thick) * 1.1f);
                        for (int x = a; x < b; ++x) {
                            float ph = static_cast<float>(x - gx0) * (2.0f * kPi / kWavePeriod);
                            int wy = lineGy + static_cast<int>(std::lround(std::sin(ph) * amp));
                            putThickPx(x, wy);
                        }
                    } else {
                        for (int dy = 0; dy < thick; ++dy) {
                            int y = lineGy + dy;
                            if (y < clipY0 || y >= clipY1) continue;
                            for (int x = a; x < b; ++x) blendPixelFast(qd_, x, y, dcol, effAlpha);
                        }
                    }
                };
                if (fh->decorationLine & litehtml::text_decoration_line_underline) {
                    drawDecoLine(curSt.origin.v + static_cast<int>(std::lround(baselineY + fh->cachedMetrics.underlinePos)));
                }
                if (fh->decorationLine & litehtml::text_decoration_line_line_through) {
                    drawDecoLine(curSt.origin.v + static_cast<int>(std::lround(baselineY - fh->cachedMetrics.xHeight * 0.45f)));
                }
                if (fh->decorationLine & litehtml::text_decoration_line_overline) {
                    drawDecoLine(curSt.origin.v + static_cast<int>(std::lround(ly + 1.0f)));
                }
            }
            if (modifiedClip) qd_.setClipRect(prevClip);
        } else {
            ActiveClipBox clip = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, opt.clip);
            if (clip.x0 >= clip.x1 || clip.y0 >= clip.y1) return;
            GrafState saved = curSt;
            qd_.setClipRect({static_cast<int16_t>(clip.y0), static_cast<int16_t>(clip.x0),
                             static_cast<int16_t>(clip.y1), static_cast<int16_t>(clip.x1)});
            qd_.state().txFont = fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA);
            qd_.state().txFace = fh ? fh->bmpStyle  : static_cast<uint8_t>(STYLE_PLAIN);
            qd_.state().txMode = srcOr;
            qd_.setForeColor(col);
            int asc = BitmapFonts::fontAscent(qd_.state().txFont);
            if (fh && std::fabs(fh->ttSpec.letterSpacingPx) > 0.01f) {
                float px = lx;
                int16_t by = static_cast<int16_t>(std::lround(ly + asc));
                for (const char* p = text; *p; ++p) {
                    uint8_t ch = static_cast<uint8_t>(*p);
                    if (ch < 32u) continue;
                    std::string one(1, static_cast<char>(ch));
                    qd_.drawStringAt(static_cast<int16_t>(std::lround(px)), by, one);
                    px += static_cast<float>(BitmapFonts::charWidth(qd_.state().txFont, ch, qd_.state().txFace))
                        + fh->ttSpec.letterSpacingPx;
                }
            } else {
                qd_.drawStringAt(static_cast<int16_t>(std::lround(lx)),
                                 static_cast<int16_t>(std::lround(ly + asc)), text);
            }
            qd_.state() = saved;
        }
    }

    void draw_text_shadow(litehtml::uint_ptr hdc, const char* text,
                          const litehtml::text_shadow_paint& shadow,
                          const litehtml::draw_text_opt& opt) override {
        bool prevShadow = inTextShadow;
        inTextShadow = true;
        float blur = std::clamp(shadow.blur.value(), 0.0f, 12.0f);
        if (blur <= 0.6f) {
            litehtml::draw_text_opt sh = opt;
            sh.pos.x += shadow.x;
            sh.pos.y += shadow.y;
            sh.color = shadow.color;
            draw_text(hdc, text, sh);
            inTextShadow = prevShadow;
            return;
        }
        // Soft multi-tap Gaussian approximation for blurred CSS text-shadow
        float r = std::max(0.75f, blur * 0.45f);
        static constexpr float kOx[5] = { 0.0f, -1.0f, 1.0f,  0.0f, 0.0f };
        static constexpr float kOy[5] = { 0.0f,  0.0f, 0.0f, -1.0f, 1.0f };
        static constexpr float kW[5]  = { 0.34f, 0.165f, 0.165f, 0.165f, 0.165f };
        for (int k = 0; k < 5; ++k) {
            litehtml::draw_text_opt sh = opt;
            sh.pos.x += shadow.x + litehtml::pixel_t(kOx[k] * r);
            sh.pos.y += shadow.y + litehtml::pixel_t(kOy[k] * r);
            sh.color = shadow.color;
            sh.color.alpha = static_cast<litehtml::byte>(std::clamp(
                static_cast<int>(std::lround(shadow.color.alpha * kW[k])), 6, 255));
            draw_text(hdc, text, sh);
        }
        inTextShadow = prevShadow;
    }

    litehtml::pixel_t pt_to_px(float pt) const override {
        return litehtml::pixel_t(pt * (96.0f / 72.0f));
    }

    litehtml::pixel_t get_default_font_size() const override {
        return TrueTypeFonts::instance().available() ? 16_px : 11_px;
    }

    const char* get_default_font_name() const override {
        return TrueTypeFonts::instance().available() ? "Arial, Liberation Sans, DejaVu Sans, sans-serif" : "Geneva";
    }

    void draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker& marker,
                          const litehtml::clipping* clip) override {
        if (skipPaint) return;
        if (marker.image_id.has_value()) {
            litehtml::background_layer layer;
            layer.border_box = marker.pos;
            layer.clip_box   = marker.pos;
            layer.origin_box = marker.pos;
            layer.repeat     = litehtml::background_repeat_no_repeat;
            draw_image(hdc, layer, *marker.image_id, clip);
            return;
        }
        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

        float gx = static_cast<float>(qd_.state().origin.h + originOffsetX + tdx) + marker.pos.x.value();
        float gy = static_cast<float>(qd_.state().origin.v + originOffsetY + tdy) + marker.pos.y.value();
        float mw = std::max(3.0f, marker.pos.width.value());
        float mh = std::max(3.0f, marker.pos.height.value());
        RGBColor col = qd_.colorMode() ? RGBColor{marker.color.red, marker.color.green, marker.color.blue} : RGBColor{0, 0, 0};
        uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(marker.color.alpha * currentOpacity())), 0, 255));

        if (marker.marker_type == litehtml::list_style_type_disc || marker.marker_type == litehtml::list_style_type_circle) {
            float rad = std::clamp(std::min(mw, mh) * 0.45f, 2.0f, 4.0f);
            float cx = gx + mw * 0.5f;
            float cy = gy + mh * 0.5f;
            int ix0 = std::max(cb.x0, static_cast<int>(std::floor(cx - rad - 1)));
            int ix1 = std::min(cb.x1, static_cast<int>(std::ceil(cx + rad + 1)));
            int iy0 = std::max(cb.y0, static_cast<int>(std::floor(cy - rad - 1)));
            int iy1 = std::min(cb.y1, static_cast<int>(std::ceil(cy + rad + 1)));
            for (int y = iy0; y < iy1; ++y) {
                for (int x = ix0; x < ix1; ++x) {
                    float d = std::hypot(static_cast<float>(x) + 0.5f - cx, static_cast<float>(y) + 0.5f - cy) - rad;
                    float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                    if (marker.marker_type == litehtml::list_style_type_circle) {
                        cov = std::clamp(cov - std::clamp(0.5f - (d + 1.2f), 0.0f, 1.0f), 0.0f, 1.0f);
                    }
                    if (cov > 0.01f) {
                        blendPixelFast(qd_, x, y, col, static_cast<uint8_t>(std::lround(cov * a)));
                    }
                }
            }
        } else if (marker.marker_type == litehtml::list_style_type_square) {
            int ix0 = std::max(cb.x0, static_cast<int>(std::lround(gx)));
            int iy0 = std::max(cb.y0, static_cast<int>(std::lround(gy)));
            int ix1 = std::min(cb.x1, static_cast<int>(std::lround(gx + std::min(mw, 5.0f))));
            int iy1 = std::min(cb.y1, static_cast<int>(std::lround(gy + std::min(mh, 5.0f))));
            for (int y = iy0; y < iy1; ++y)
                for (int x = ix0; x < ix1; ++x)
                    blendPixelFast(qd_, x, y, col, a);
        }
    }

    // Images
    std::string resolveImgUrl(const std::string& src, const std::string& baseurl) const {
        if (src.empty()) return {};
        const std::string& b = !baseurl.empty() ? baseurl : baseUrl;
        return HttpClient::resolveUrl(b, src);
    }

    litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl, bool) override {
        std::string url = resolveImgUrl(src, baseurl);
        if (url.empty()) return 0;

        litehtml::uint_ptr id = 0;
        bool needFetch = false;
        {
            sync::lock_guard<sync::mutex> lk(imgMutex);
            auto itId = urlToImgId.find(url);
            if (itId != urlToImgId.end()) {
                return itId->second;
            }
            id = nextImgId++;
            urlToImgId[url] = id;
            imgIdToUrl[id] = url;

            if (imgCache.find(url) == imgCache.end()) {
                if (imgCache.size() > 320) imgCache.clear();
                imgCache[url] = std::make_shared<DecodedImage>();
                needFetch = true;
            }
        }

        if (needFetch) {
            if (url.rfind("blob:", 0) == 0) {
                std::vector<uint8_t> bdata;
                std::string bmime;
                auto img = std::make_shared<DecodedImage>();
                bool ok = (lookupBlobObjectUrl(url, bdata, bmime) && !bdata.empty() &&
                           decodeImageBytes(bdata.data(), bdata.size(), *img));
                if (!ok) img->failed = true;
                sync::lock_guard<sync::mutex> lk(imgMutex);
                imgCache[url] = std::move(img);
            } else if (url.rfind("data:", 0) == 0) {
                auto img = std::make_shared<DecodedImage>();
                if (decodeDataUriImage(url, *img)) {
                    sync::lock_guard<sync::mutex> lk(imgMutex);
                    imgCache[url] = std::move(img);
                } else {
                    sync::lock_guard<sync::mutex> lk(imgMutex);
                    auto failed = std::make_shared<DecodedImage>();
                    failed->failed = true;
                    imgCache[url] = std::move(failed);
                }
            } else if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) {
                if (onRequestImage) onRequestImage(url);
            }
        }
        return id;
    }

    void get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz) override {
        sz.width = 0_px;
        sz.height = 0_px;
        if (image_id == 0) return;
        sync::lock_guard<sync::mutex> lk(imgMutex);
        auto itUrl = imgIdToUrl.find(image_id);
        if (itUrl == imgIdToUrl.end()) return;
        auto it = imgCache.find(itUrl->second);
        if (it == imgCache.end() || !it->second || !it->second->ready ||
            it->second->width <= 0 || it->second->height <= 0) return;
        sz.width  = litehtml::pixel_t(it->second->width);
        sz.height = litehtml::pixel_t(it->second->height);
    }

    void draw_image(litehtml::uint_ptr, const litehtml::background_layer& layer,
                    litehtml::uint_ptr image_id, const litehtml::clipping* clip) override {
        if (skipPaint || image_id == 0) return;

        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        // Intersect with layer.clip_box BEFORE touching mutex or SVG cache!
        cb.x0 = std::max(cb.x0, gxOff + static_cast<int>(std::floor(layer.clip_box.x.value())));
        cb.y0 = std::max(cb.y0, gyOff + static_cast<int>(std::floor(layer.clip_box.y.value())));
        cb.x1 = std::min(cb.x1, gxOff + static_cast<int>(std::ceil(layer.clip_box.x.value() + layer.clip_box.width.value())));
        cb.y1 = std::min(cb.y1, gyOff + static_cast<int>(std::ceil(layer.clip_box.y.value() + layer.clip_box.height.value())));
        if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

        int dstW = static_cast<int>(std::lround(layer.origin_box.width.value()));
        int dstH = static_cast<int>(std::lround(layer.origin_box.height.value()));
        if (dstW <= 0 || dstH <= 0) return;

        std::string imgUrl;
        std::shared_ptr<const DecodedImage> snap;
        {
            sync::lock_guard<sync::mutex> lk(imgMutex);
            auto itUrl = imgIdToUrl.find(image_id);
            if (itUrl == imgIdToUrl.end()) return;
            imgUrl = itUrl->second;
            auto found = imgCache.find(imgUrl);
            if (found == imgCache.end() || !found->second || !found->second->ready || found->second->rgba.empty()) return;
            snap = found->second;
        }

        // Cached crisp SVG rasterization & pre-scaled bilinear raster cache (computed ONCE, 1:1 on every scroll frame!)
        if (snap->width != dstW || snap->height != dstH) {
            snap = getOrResizeImage(imgUrl, snap, dstW, dstH);
        }

        litehtml::position radBox(
            litehtml::pixel_t(static_cast<float>(gxOff) + layer.border_box.x.value()),
            litehtml::pixel_t(static_cast<float>(gyOff) + layer.border_box.y.value()),
            layer.border_box.width,
            layer.border_box.height
        );

        int ox = gxOff + static_cast<int>(std::lround(layer.origin_box.x.value()));
        int oy = gyOff + static_cast<int>(std::lround(layer.origin_box.y.value()));
        float op = currentOpacity();
        std::function<float(int, int)> maskSampler;
        const std::function<float(int, int)>* maskPtr = nullptr;
        if (hasSpatialMask()) {
            maskSampler = [this](int gx, int gy) { return sampleMaskStack(gx, gy); };
            maskPtr = &maskSampler;
        }
        std::function<void(RGBColor&, uint8_t&)> filterCb;
        const std::function<void(RGBColor&, uint8_t&)>* filterPtr = nullptr;
        if (hasActiveFilter()) {
            filterCb = [this](RGBColor& c, uint8_t& a) { applyActiveFilters(c, a); };
            filterPtr = &filterCb;
        }

        if (layer.repeat == litehtml::background_repeat_no_repeat) {
            blitRgbaBilinear(qd_, *snap, ox, oy, dstW, dstH, cb, &radBox, &layer.border_radius, op, maskPtr, filterPtr);
        } else {
            bool repX = (layer.repeat == litehtml::background_repeat_repeat || layer.repeat == litehtml::background_repeat_repeat_x);
            bool repY = (layer.repeat == litehtml::background_repeat_repeat || layer.repeat == litehtml::background_repeat_repeat_y);
            int drawX0 = repX ? cb.x0 : std::max(cb.x0, ox);
            int drawX1 = repX ? cb.x1 : std::min(cb.x1, ox + dstW);
            int drawY0 = repY ? cb.y0 : std::max(cb.y0, oy);
            int drawY1 = repY ? cb.y1 : std::min(cb.y1, oy + dstH);
            if (drawX0 >= drawX1 || drawY0 >= drawY1) return;

            auto euclidMod = [](int a, int m) -> int {
                int r = a % m;
                return (r < 0) ? (r + m) : r;
            };
            const int sw = snap->width;
            const int sh = snap->height;
            const uint8_t* rgba = snap->rgba.data();
            const bool exactSize = (sw == dstW && sh == dstH);
            const bool rounded = hasAnyRadius(layer.border_radius);
            const bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(drawX0, drawY0, drawX1, drawY1);
            const bool masked = (maskPtr != nullptr);
            const int startSx = euclidMod(drawX0 - ox, dstW);
            const int startSy = euclidMod(drawY0 - oy, dstH);

            // Fast viewport-bounded direct scanline modulo tiling (zero tile cap, handles 8x8 Mac OS 8 patterns at full speed!)
            if (exactSize && !rounded && !needRoundClip && !masked && !filterPtr && op >= 0.995f && qd_.colorMode()) {
                int sy = startSy;
                for (int gy = drawY0; gy < drawY1; ++gy) {
                    const uint8_t* row = rgba + static_cast<size_t>(sy * sw) * 4;
                    int sx = startSx;
                    for (int gx = drawX0; gx < drawX1; ++gx) {
                        const uint8_t* p = row + static_cast<size_t>(sx) * 4;
                        if (p[3] == 255) {
                            qd_.setPixelRGBGlobal(gx, gy, {p[0], p[1], p[2]});
                        } else if (p[3] > 0) {
                            blendPixelFast(qd_, gx, gy, {p[0], p[1], p[2]}, p[3]);
                        }
                        if (++sx == dstW) sx = 0;
                    }
                    if (++sy == dstH) sy = 0;
                }
            } else {
                const float rbx = radBox.x.value();
                const float rby = radBox.y.value();
                const float rbw = radBox.width.value();
                const float rbh = radBox.height.value();
                int sy = startSy;
                for (int gy = drawY0; gy < drawY1; ++gy) {
                    const int srcY = exactSize ? sy : std::clamp((sy * sh) / dstH, 0, sh - 1);
                    const uint8_t* row = rgba + static_cast<size_t>(srcY * sw) * 4;
                    const float fy = static_cast<float>(gy) + 0.5f;
                    int sx = startSx;
                    for (int gx = drawX0; gx < drawX1; ++gx) {
                        const int srcX = exactSize ? sx : std::clamp((sx * sw) / dstW, 0, sw - 1);
                        const uint8_t* p = row + static_cast<size_t>(srcX) * 4;
                        uint8_t a = p[3];
                        if (a > 0) {
                            float cov = op;
                            if (needRoundClip) cov *= cb.coverage(gx, gy);
                            if (rounded && cov > 0.002f) {
                                float sd = roundedRectSDF(static_cast<float>(gx) + 0.5f, fy, rbx, rby, rbw, rbh, layer.border_radius);
                                if (sd >= 0.5f) cov = 0.0f;
                                else if (sd > -0.5f) cov *= std::clamp(0.5f - sd, 0.0f, 1.0f);
                            }
                            if (masked && cov > 0.002f) cov *= (*maskPtr)(gx, gy);
                            if (cov > 0.002f) {
                                RGBColor c{p[0], p[1], p[2]};
                                uint8_t effA = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(a * cov)), 0, 255));
                                if (filterPtr) (*filterPtr)(c, effA);
                                if (effA > 0) blendPixelFast(qd_, gx, gy, c, effA);
                            }
                        }
                        if (++sx == dstW) sx = 0;
                    }
                    if (++sy == dstH) sy = 0;
                }
            }
        }
    }

    void draw_solid_fill(litehtml::uint_ptr, const litehtml::background_layer& layer,
                         const litehtml::web_color& color, const litehtml::clipping* clip) override {
        if (skipPaint) return;
        float op = currentOpacity();
        uint8_t effA = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(color.alpha * op)), 0, 255));
        RGBColor baseRgb{color.red, color.green, color.blue};
        if (hasActiveFilter()) {
            applyActiveFilters(baseRgb, effA);
        }
        if (effA == 0) return;

        auto mat = currentTransform();
        if (hasLinearTransform(mat)) {
            double det = mat.xx * mat.yy - mat.xy * mat.yx;
            if (std::fabs(det) < 1e-8) return;
            ActiveClipBox cb = computeClipBox(qd_, originOffsetX, originOffsetY, clip);
            if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;
            int gxOff = qd_.state().origin.h + originOffsetX;
            int gyOff = qd_.state().origin.v + originOffsetY;
            float rx0 = layer.clip_box.x.value(), ry0 = layer.clip_box.y.value();
            float rw = layer.clip_box.width.value(), rh = layer.clip_box.height.value();
            if (rw <= 0.0f || rh <= 0.0f) return;
            double xs[4] = {rx0, rx0 + rw, rx0 + rw, rx0};
            double ys[4] = {ry0, ry0, ry0 + rh, ry0 + rh};
            double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
            for (int k = 0; k < 4; ++k) {
                double tx = mat.xx * xs[k] + mat.xy * ys[k] + mat.x0;
                double ty = mat.yx * xs[k] + mat.yy * ys[k] + mat.y0;
                minX = std::min(minX, tx); maxX = std::max(maxX, tx);
                minY = std::min(minY, ty); maxY = std::max(maxY, ty);
            }
            int x0 = std::max(cb.x0, gxOff + static_cast<int>(std::floor(minX - 1.0)));
            int y0 = std::max(cb.y0, gyOff + static_cast<int>(std::floor(minY - 1.0)));
            int x1 = std::min(cb.x1, gxOff + static_cast<int>(std::ceil(maxX + 1.0)));
            int y1 = std::min(cb.y1, gyOff + static_cast<int>(std::ceil(maxY + 1.0)));
            RGBColor rgb = baseRgb;
            bool rounded = hasAnyRadius(layer.border_radius);
            bool masked = hasSpatialMask();
            float scaleApprox = std::max(0.25f, static_cast<float>(std::sqrt(std::fabs(det))));
            for (int gy = y0; gy < y1; ++gy) {
                double py = static_cast<double>(gy - gyOff) + 0.5 - mat.y0;
                for (int gx = x0; gx < x1; ++gx) {
                    double px = static_cast<double>(gx - gxOff) + 0.5 - mat.x0;
                    float lx = static_cast<float>((mat.yy * px - mat.xy * py) / det);
                    float ly = static_cast<float>((-mat.yx * px + mat.xx * py) / det);
                    float sd = rounded
                        ? roundedRectSDF(lx, ly, layer.border_box.x.value(), layer.border_box.y.value(),
                                         layer.border_box.width.value(), layer.border_box.height.value(), layer.border_radius)
                        : std::max(std::max(rx0 - lx, lx - (rx0 + rw)), std::max(ry0 - ly, ly - (ry0 + rh)));
                    float cov = std::clamp(0.5f - sd * scaleApprox, 0.0f, 1.0f);
                    if (cov <= 0.004f) continue;
                    if (cb.hasRoundedClips()) cov *= cb.coverage(gx, gy);
                    if (masked) cov *= sampleMaskStack(gx, gy);
                    uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(cov * effA)), 0, 255));
                    if (a > 0) blendPixelFast(qd_, gx, gy, rgb, a);
                }
            }
            return;
        }

        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        const auto& box = layer.clip_box;
        float bx = static_cast<float>(gxOff) + box.x.value();
        float by = static_cast<float>(gyOff) + box.y.value();
        float bw = box.width.value();
        float bh = box.height.value();
        if (bw <= 0.0f || bh <= 0.0f) return;

        int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
        int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
        int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + bw)));
        int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + bh)));
        if (x0 >= x1 || y0 >= y1) return;

        RGBColor rgb = baseRgb;
        bool rounded = hasAnyRadius(layer.border_radius);
        bool masked = hasSpatialMask();
        bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);

        // Ultra-fast path for opaque unrounded unmasked rects (including children fully inside rounded clips!)
        if (!rounded && !masked && !needRoundClip && effA >= 253) {
            MacRect localR{
                static_cast<int16_t>(y0 - qd_.state().origin.v),
                static_cast<int16_t>(x0 - qd_.state().origin.h),
                static_cast<int16_t>(y1 - qd_.state().origin.v),
                static_cast<int16_t>(x1 - qd_.state().origin.h)
            };
            if (qd_.colorMode()) {
                qd_.fillRectRGB(localR, rgb);
            } else {
                int lum = (rgb.r * 3 + rgb.g * 6 + rgb.b) / 10;
                if (lum < 90) qd_.fillRect(localR, QuickDraw::PAT_BLACK);
                else if (lum < 210) qd_.fillRect(localR, QuickDraw::PAT_LTGRAY);
                else qd_.fillRect(localR, QuickDraw::PAT_WHITE);
            }
            return;
        }

        float rbx = static_cast<float>(gxOff) + layer.border_box.x.value();
        float rby = static_cast<float>(gyOff) + layer.border_box.y.value();
        float rbw = layer.border_box.width.value();
        float rbh = layer.border_box.height.value();

        // Fast 3-band fill for opaque unmasked rounded rects (e.g., GitHub 800x4000 cards, pills!):
        // fills straight interior bands with fillRectRGB and runs SDF ONLY on the 4 tiny corner boxes!
        if (rounded && !masked && !needRoundClip && effA >= 253 && qd_.colorMode()) {
            float topR = std::max(layer.border_radius.top_left_y.value(), layer.border_radius.top_right_y.value());
            float botR = std::max(layer.border_radius.bottom_left_y.value(), layer.border_radius.bottom_right_y.value());
            float tlRx = layer.border_radius.top_left_x.value();
            float trRx = layer.border_radius.top_right_x.value();
            float blRx = layer.border_radius.bottom_left_x.value();
            float brRx = layer.border_radius.bottom_right_x.value();

            int midY0 = std::clamp(static_cast<int>(std::ceil(rby + topR)) + 1, y0, y1);
            int midY1 = std::clamp(static_cast<int>(std::floor(rby + rbh - botR)) - 1, midY0, y1);

            auto fillGlobalSpan = [&](int fx0, int fy0, int fx1, int fy1) {
                fx0 = std::max(fx0, x0); fx1 = std::min(fx1, x1);
                fy0 = std::max(fy0, y0); fy1 = std::min(fy1, y1);
                if (fx0 < fx1 && fy0 < fy1) {
                    qd_.fillRectRGB({
                        static_cast<int16_t>(fy0 - qd_.state().origin.v),
                        static_cast<int16_t>(fx0 - qd_.state().origin.h),
                        static_cast<int16_t>(fy1 - qd_.state().origin.v),
                        static_cast<int16_t>(fx1 - qd_.state().origin.h)
                    }, rgb);
                }
            };
            auto fillCornerBand = [&](int cx0, int cy0, int cx1, int cy1) {
                cx0 = std::max(cx0, x0); cx1 = std::min(cx1, x1);
                cy0 = std::max(cy0, y0); cy1 = std::min(cy1, y1);
                for (int gy = cy0; gy < cy1; ++gy) {
                    float fy = static_cast<float>(gy) + 0.5f;
                    for (int gx = cx0; gx < cx1; ++gx) {
                        float sd = roundedRectSDF(static_cast<float>(gx) + 0.5f, fy, rbx, rby, rbw, rbh, layer.border_radius);
                        if (sd >= 0.5f) continue;
                        if (sd <= -0.5f) qd_.setPixelRGBGlobal(gx, gy, rgb);
                        else blendPixelFast(qd_, gx, gy, rgb, static_cast<uint8_t>(std::lround((0.5f - sd) * 255.0f)));
                    }
                }
            };

            // 1. Center horizontal slab (0 SDF calls!)
            fillGlobalSpan(x0, midY0, x1, midY1);
            // 2. Top slab (left corner SDF, straight middle fill, right corner SDF)
            if (midY0 > y0) {
                int topX0 = std::clamp(static_cast<int>(std::ceil(rbx + tlRx)) + 1, x0, x1);
                int topX1 = std::clamp(static_cast<int>(std::floor(rbx + rbw - trRx)) - 1, topX0, x1);
                fillCornerBand(x0, y0, topX0, midY0);
                fillGlobalSpan(topX0, y0, topX1, midY0);
                fillCornerBand(topX1, y0, x1, midY0);
            }
            // 3. Bottom slab (left corner SDF, straight middle fill, right corner SDF)
            if (y1 > midY1) {
                int botX0 = std::clamp(static_cast<int>(std::ceil(rbx + blRx)) + 1, x0, x1);
                int botX1 = std::clamp(static_cast<int>(std::floor(rbx + rbw - brRx)) - 1, botX0, x1);
                fillCornerBand(x0, midY1, botX0, y1);
                fillGlobalSpan(botX0, midY1, botX1, y1);
                fillCornerBand(botX1, midY1, x1, y1);
            }
            return;
        }

        int coreX0 = rounded ? (static_cast<int>(std::ceil(rbx + std::max(layer.border_radius.top_left_x.value(), layer.border_radius.bottom_left_x.value()))) + 1) : x0;
        int coreX1 = rounded ? (static_cast<int>(std::floor(rbx + rbw - std::max(layer.border_radius.top_right_x.value(), layer.border_radius.bottom_right_x.value()))) - 1) : x1;
        int coreY0 = rounded ? (static_cast<int>(std::ceil(rby + std::max(layer.border_radius.top_left_y.value(), layer.border_radius.top_right_y.value()))) + 1) : y0;
        int coreY1 = rounded ? (static_cast<int>(std::floor(rby + rbh - std::max(layer.border_radius.bottom_left_y.value(), layer.border_radius.bottom_right_y.value()))) - 1) : y1;

        for (int gy = y0; gy < y1; ++gy) {
            float fy = static_cast<float>(gy) + 0.5f;
            bool inCoreY = (gy >= coreY0 && gy < coreY1);
            for (int gx = x0; gx < x1; ++gx) {
                float cov = !needRoundClip ? 1.0f : cb.coverage(gx, gy);
                if (cov <= 0.001f) continue;
                if (rounded && !(inCoreY || (gx >= coreX0 && gx < coreX1))) {
                    float sd = roundedRectSDF(static_cast<float>(gx) + 0.5f, fy, rbx, rby, rbw, rbh, layer.border_radius);
                    if (sd >= 0.5f) continue;
                    if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
                }
                if (masked) {
                    cov *= sampleMaskStack(gx, gy);
                    if (cov <= 0.002f) continue;
                }
                blendPixelFast(qd_, gx, gy, rgb, static_cast<uint8_t>(std::lround(cov * effA)));
            }
        }
    }

    void draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer& layer,
                              const litehtml::background_layer::linear_gradient& grad,
                              const litehtml::clipping* clip) override {
        if (skipPaint || grad.color_points.empty()) return;
        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        float bx = static_cast<float>(gxOff) + layer.clip_box.x.value();
        float by = static_cast<float>(gyOff) + layer.clip_box.y.value();
        int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
        int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
        int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + layer.clip_box.width.value())));
        int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + layer.clip_box.height.value())));
        if (x0 >= x1 || y0 >= y1) return;

        float sx = static_cast<float>(gxOff) + grad.start.x;
        float sy = static_cast<float>(gyOff) + grad.start.y;
        float vx = grad.end.x - grad.start.x;
        float vy = grad.end.y - grad.start.y;
        float len2 = vx * vx + vy * vy;
        float rbx = static_cast<float>(gxOff) + layer.border_box.x.value();
        float rby = static_cast<float>(gyOff) + layer.border_box.y.value();
        float rbw = layer.border_box.width.value();
        float rbh = layer.border_box.height.value();
        bool rounded = hasAnyRadius(layer.border_radius);
        bool masked = hasSpatialMask();
        float op = currentOpacity();

        bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);
        for (int gy = y0; gy < y1; ++gy) {
            float fy = static_cast<float>(gy) + 0.5f;
            for (int gx = x0; gx < x1; ++gx) {
                float cov = !needRoundClip ? 1.0f : cb.coverage(gx, gy);
                if (cov <= 0.001f) continue;
                float fx = static_cast<float>(gx) + 0.5f;
                if (rounded) {
                    float sd = roundedRectSDF(fx, fy, rbx, rby, rbw, rbh, layer.border_radius);
                    if (sd >= 0.5f) continue;
                    if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
                }
                if (masked) {
                    cov *= sampleMaskStack(gx, gy);
                    if (cov <= 0.002f) continue;
                }
                float t = (len2 > 1e-6f) ? ((fx - sx) * vx + (fy - sy) * vy) / len2 : 0.0f;
                auto c = sampleGradientStops(grad.color_points, t);
                uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(c.alpha * cov * op)), 0, 255));
                RGBColor gc{c.red, c.green, c.blue};
                if (hasActiveFilter()) applyActiveFilters(gc, a);
                if (a > 0) blendPixelFast(qd_, gx, gy, gc, a);
            }
        }
    }

    void draw_radial_gradient(litehtml::uint_ptr, const litehtml::background_layer& layer,
                              const litehtml::background_layer::radial_gradient& grad,
                              const litehtml::clipping* clip) override {
        if (skipPaint || grad.color_points.empty()) return;
        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        float bx = static_cast<float>(gxOff) + layer.clip_box.x.value();
        float by = static_cast<float>(gyOff) + layer.clip_box.y.value();
        int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
        int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
        int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + layer.clip_box.width.value())));
        int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + layer.clip_box.height.value())));
        if (x0 >= x1 || y0 >= y1) return;

        float cx = static_cast<float>(gxOff) + grad.position.x;
        float cy = static_cast<float>(gyOff) + grad.position.y;
        float rx = std::max(1.0f, grad.radius.x);
        float ry = std::max(1.0f, grad.radius.y);
        float rbx = static_cast<float>(gxOff) + layer.border_box.x.value();
        float rby = static_cast<float>(gyOff) + layer.border_box.y.value();
        float rbw = layer.border_box.width.value();
        float rbh = layer.border_box.height.value();
        bool rounded = hasAnyRadius(layer.border_radius);
        bool masked = hasSpatialMask();
        float op = currentOpacity();
        bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);

        for (int gy = y0; gy < y1; ++gy) {
            float fy = static_cast<float>(gy) + 0.5f;
            for (int gx = x0; gx < x1; ++gx) {
                float cov = !needRoundClip ? 1.0f : cb.coverage(gx, gy);
                if (cov <= 0.001f) continue;
                float fx = static_cast<float>(gx) + 0.5f;
                if (rounded) {
                    float sd = roundedRectSDF(fx, fy, rbx, rby, rbw, rbh, layer.border_radius);
                    if (sd >= 0.5f) continue;
                    if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
                }
                if (masked) {
                    cov *= sampleMaskStack(gx, gy);
                    if (cov <= 0.002f) continue;
                }
                float dxn = (fx - cx) / rx, dyn = (fy - cy) / ry;
                float t = std::sqrt(dxn * dxn + dyn * dyn);
                auto c = sampleGradientStops(grad.color_points, t);
                uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(c.alpha * cov * op)), 0, 255));
                RGBColor gc{c.red, c.green, c.blue};
                if (hasActiveFilter()) applyActiveFilters(gc, a);
                if (a > 0) blendPixelFast(qd_, gx, gy, gc, a);
            }
        }
    }

    void draw_conic_gradient(litehtml::uint_ptr, const litehtml::background_layer& layer,
                             const litehtml::background_layer::conic_gradient& grad,
                             const litehtml::clipping* clip) override {
        if (skipPaint || grad.color_points.empty()) return;
        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        float bx = static_cast<float>(gxOff) + layer.clip_box.x.value();
        float by = static_cast<float>(gyOff) + layer.clip_box.y.value();
        int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
        int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
        int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + layer.clip_box.width.value())));
        int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + layer.clip_box.height.value())));
        if (x0 >= x1 || y0 >= y1) return;

        float cx = static_cast<float>(gxOff) + grad.position.x;
        float cy = static_cast<float>(gyOff) + grad.position.y;
        float startRad = grad.angle * (kPi / 180.0f);
        float rbx = static_cast<float>(gxOff) + layer.border_box.x.value();
        float rby = static_cast<float>(gyOff) + layer.border_box.y.value();
        float rbw = layer.border_box.width.value();
        float rbh = layer.border_box.height.value();
        bool rounded = hasAnyRadius(layer.border_radius);
        float op = currentOpacity();
        bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);

        for (int gy = y0; gy < y1; ++gy) {
            float fy = static_cast<float>(gy) + 0.5f;
            for (int gx = x0; gx < x1; ++gx) {
                float cov = !needRoundClip ? 1.0f : cb.coverage(gx, gy);
                if (cov <= 0.001f) continue;
                float fx = static_cast<float>(gx) + 0.5f;
                if (rounded) {
                    float sd = roundedRectSDF(fx, fy, rbx, rby, rbw, rbh, layer.border_radius);
                    if (sd >= 0.5f) continue;
                    if (sd > -0.5f) cov = std::min(cov, std::clamp(0.5f - sd, 0.0f, 1.0f));
                }
                float ang = std::atan2(fx - cx, -(fy - cy)) - startRad;
                while (ang < 0.0f) ang += 2.0f * kPi;
                while (ang >= 2.0f * kPi) ang -= 2.0f * kPi;
                float t = ang / (2.0f * kPi);
                auto c = sampleGradientStops(grad.color_points, t);
                uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(c.alpha * cov * op)), 0, 255));
                RGBColor gc{c.red, c.green, c.blue};
                if (hasActiveFilter()) applyActiveFilters(gc, a);
                if (a > 0) blendPixelFast(qd_, gx, gy, gc, a);
            }
        }
    }

    void draw_borders(litehtml::uint_ptr, const litehtml::borders& borders,
                      const litehtml::position& draw_pos, bool, const litehtml::clipping* clip) override {
        if (skipPaint || !borders.is_visible()) return;
        float op = currentOpacity();
        auto visibleBorder = [](const litehtml::border& b) {
            return b.width.value() > 0.0f && b.style != litehtml::border_style_none &&
                   b.style != litehtml::border_style_hidden && b.color.alpha > 0;
        };

        // Exact inverse-affine rasterizer when CSS transform includes rotation/scale/skew
        // (e.g. GitHub breadcrumb `/` separator using border-right + transform: rotate(15deg)!)
        auto mat = currentTransform();
        if (hasLinearTransform(mat)) {
            double det = mat.xx * mat.yy - mat.xy * mat.yx;
            if (std::fabs(det) < 1e-8) return;
            ActiveClipBox cb = computeClipBox(qd_, originOffsetX, originOffsetY, clip);
            if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;
            int gxOff = qd_.state().origin.h + originOffsetX;
            int gyOff = qd_.state().origin.v + originOffsetY;
            float rx0 = draw_pos.x.value(), ry0 = draw_pos.y.value();
            float rw = draw_pos.width.value(), rh = draw_pos.height.value();
            if (rw <= 0.0f && rh <= 0.0f) return;
            float scaleApprox = std::max(0.25f, static_cast<float>(std::sqrt(std::fabs(det))));
            auto drawTransformedSide = [&](const litehtml::border& b, float sx0, float sy0, float sx1, float sy1) {
                if (!visibleBorder(b) || sx1 <= sx0 || sy1 <= sy0) return;
                double xs[4] = {sx0, sx1, sx1, sx0};
                double ys[4] = {sy0, sy0, sy1, sy1};
                double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
                for (int k = 0; k < 4; ++k) {
                    double tx = mat.xx * xs[k] + mat.xy * ys[k] + mat.x0;
                    double ty = mat.yx * xs[k] + mat.yy * ys[k] + mat.y0;
                    minX = std::min(minX, tx); maxX = std::max(maxX, tx);
                    minY = std::min(minY, ty); maxY = std::max(maxY, ty);
                }
                int x0 = std::max(cb.x0, gxOff + static_cast<int>(std::floor(minX - 1.0)));
                int y0 = std::max(cb.y0, gyOff + static_cast<int>(std::floor(minY - 1.0)));
                int x1 = std::min(cb.x1, gxOff + static_cast<int>(std::ceil(maxX + 1.0)));
                int y1 = std::min(cb.y1, gyOff + static_cast<int>(std::ceil(maxY + 1.0)));
                RGBColor col = qd_.colorMode() ? RGBColor{b.color.red, b.color.green, b.color.blue} : RGBColor{0, 0, 0};
                float baseA = static_cast<float>(b.color.alpha) * op;
                for (int gy = y0; gy < y1; ++gy) {
                    double py = static_cast<double>(gy - gyOff) + 0.5 - mat.y0;
                    for (int gx = x0; gx < x1; ++gx) {
                        double px = static_cast<double>(gx - gxOff) + 0.5 - mat.x0;
                        float lx = static_cast<float>((mat.yy * px - mat.xy * py) / det);
                        float ly = static_cast<float>((-mat.yx * px + mat.xx * py) / det);
                        float sd = std::max(std::max(sx0 - lx, lx - sx1), std::max(sy0 - ly, ly - sy1));
                        float cov = std::clamp(0.5f - sd * scaleApprox, 0.0f, 1.0f);
                        if (cov <= 0.005f) continue;
                        if (cb.hasRoundedClips()) cov *= cb.coverage(gx, gy);
                        uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(cov * baseA)), 0, 255));
                        if (a > 0) blendPixelFast(qd_, gx, gy, col, a);
                    }
                }
            };
            float tw = std::max(0.0f, borders.top.width.value());
            float bwE = std::max(0.0f, borders.bottom.width.value());
            float lw = std::max(0.0f, borders.left.width.value());
            float rwE = std::max(0.0f, borders.right.width.value());
            drawTransformedSide(borders.top,    rx0, ry0, rx0 + rw, ry0 + tw);
            drawTransformedSide(borders.bottom, rx0, ry0 + rh - bwE, rx0 + rw, ry0 + rh);
            drawTransformedSide(borders.left,   rx0, ry0, rx0 + lw, ry0 + rh);
            drawTransformedSide(borders.right,  rx0 + rw - rwE, ry0, rx0 + rw, ry0 + rh);
            return;
        }

        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;
        float bx = static_cast<float>(gxOff) + draw_pos.x.value();
        float by = static_cast<float>(gyOff) + draw_pos.y.value();
        float bw = draw_pos.width.value();
        float bh = draw_pos.height.value();
        if (bw <= 0.0f || bh <= 0.0f) return;

        bool rounded = hasAnyRadius(borders.radius);
        bool allFour = visibleBorder(borders.top) && visibleBorder(borders.bottom) &&
                       visibleBorder(borders.left) && visibleBorder(borders.right);

        if (rounded && allFour) {
            float tw = borders.top.width.value();
            float bwEdge = borders.bottom.width.value();
            float lw = borders.left.width.value();
            float rw = borders.right.width.value();

            litehtml::border_radiuses innerRad = borders.radius;
            innerRad.top_left_x     = litehtml::pixel_t(std::max(0.0f, innerRad.top_left_x.value() - lw));
            innerRad.top_left_y     = litehtml::pixel_t(std::max(0.0f, innerRad.top_left_y.value() - tw));
            innerRad.top_right_x    = litehtml::pixel_t(std::max(0.0f, innerRad.top_right_x.value() - rw));
            innerRad.top_right_y    = litehtml::pixel_t(std::max(0.0f, innerRad.top_right_y.value() - tw));
            innerRad.bottom_left_x  = litehtml::pixel_t(std::max(0.0f, innerRad.bottom_left_x.value() - lw));
            innerRad.bottom_left_y  = litehtml::pixel_t(std::max(0.0f, innerRad.bottom_left_y.value() - bwEdge));
            innerRad.bottom_right_x = litehtml::pixel_t(std::max(0.0f, innerRad.bottom_right_x.value() - rw));
            innerRad.bottom_right_y = litehtml::pixel_t(std::max(0.0f, innerRad.bottom_right_y.value() - bwEdge));

            float ibx = bx + lw, iby = by + tw;
            float ibw = std::max(0.0f, bw - lw - rw);
            float ibh = std::max(0.0f, bh - tw - bwEdge);

            int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
            int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
            int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + bw)));
            int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + bh)));
            if (x0 >= x1 || y0 >= y1) return;

            int skipX0 = static_cast<int>(std::ceil(bx + lw + std::max(borders.radius.top_left_x.value(), borders.radius.bottom_left_x.value()))) + 1;
            int skipX1 = static_cast<int>(std::floor(bx + bw - rw - std::max(borders.radius.top_right_x.value(), borders.radius.bottom_right_x.value()))) - 1;
            int skipY0 = static_cast<int>(std::ceil(by + tw)) + 1;
            int skipY1 = static_cast<int>(std::floor(by + bh - bwEdge)) - 1;
            int sideSkipX0 = static_cast<int>(std::ceil(bx + lw)) + 1;
            int sideSkipX1 = static_cast<int>(std::floor(bx + bw - rw)) - 1;
            int sideSkipY0 = static_cast<int>(std::ceil(by + tw + std::max(borders.radius.top_left_y.value(), borders.radius.top_right_y.value()))) + 1;
            int sideSkipY1 = static_cast<int>(std::floor(by + bh - bwEdge - std::max(borders.radius.bottom_left_y.value(), borders.radius.bottom_right_y.value()))) - 1;
            bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);

            for (int gy = y0; gy < y1; ++gy) {
                float fy = static_cast<float>(gy) + 0.5f;
                int rowSkipX0 = 1, rowSkipX1 = 0;
                if (gy >= sideSkipY0 && gy < sideSkipY1 && sideSkipX0 < sideSkipX1) {
                    rowSkipX0 = sideSkipX0; rowSkipX1 = sideSkipX1;
                } else if (gy >= skipY0 && gy < skipY1 && skipX0 < skipX1) {
                    rowSkipX0 = skipX0; rowSkipX1 = skipX1;
                }
                for (int gx = x0; gx < x1; ++gx) {
                    // O(1) horizontal scanline jump across the empty interior of large cards AND pills!
                    if (gx >= rowSkipX0 && gx < rowSkipX1) {
                        gx = rowSkipX1 - 1;
                        continue;
                    }
                    float fx = static_cast<float>(gx) + 0.5f;
                    float sdOut = roundedRectSDF(fx, fy, bx, by, bw, bh, borders.radius);
                    if (sdOut >= 0.5f) continue;
                    float covOut = std::clamp(0.5f - sdOut, 0.0f, 1.0f);
                    float covIn = 0.0f;
                    if (ibw > 0.0f && ibh > 0.0f) {
                        float sdIn = roundedRectSDF(fx, fy, ibx, iby, ibw, ibh, innerRad);
                        covIn = std::clamp(0.5f - sdIn, 0.0f, 1.0f);
                    }
                    float ring = std::clamp(covOut - covIn, 0.0f, 1.0f);
                    if (ring <= 0.005f) continue;
                    if (needRoundClip) ring *= cb.coverage(gx, gy);
                    // Pick nearest side color
                    float dTop = fy - by, dBot = (by + bh) - fy, dLeft = fx - bx, dRight = (bx + bw) - fx;
                    const litehtml::border* sb = &borders.top;
                    float best = dTop;
                    if (dBot < best)   { best = dBot;   sb = &borders.bottom; }
                    if (dLeft < best)  { best = dLeft;  sb = &borders.left; }
                    if (dRight < best) { sb = &borders.right; }
                    uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(ring * sb->color.alpha * op)), 0, 255));
                    RGBColor bc{sb->color.red, sb->color.green, sb->color.blue};
                    if (hasActiveFilter()) applyActiveFilters(bc, a);
                    if (a > 0) blendPixelFast(qd_, gx, gy, bc, a);
                }
            }
            return;
        }

        // Straight per-side borders (supports multi-pixel width, dashed, dotted, double!)
        auto drawSideRect = [&](const litehtml::border& b, int sx0, int sy0, int sx1, int sy1, bool horizontal) {
            if (!visibleBorder(b)) return;
            sx0 = std::max(sx0, cb.x0); sy0 = std::max(sy0, cb.y0);
            sx1 = std::min(sx1, cb.x1); sy1 = std::min(sy1, cb.y1);
            if (sx0 >= sx1 || sy0 >= sy1) return;
            RGBColor col = qd_.colorMode() ? RGBColor{b.color.red, b.color.green, b.color.blue} : RGBColor{0, 0, 0};
            uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(b.color.alpha * op)), 0, 255));
            if (hasActiveFilter()) applyActiveFilters(col, a);
            if (a == 0) return;
            int bwPx = std::max(1, static_cast<int>(std::lround(b.width.value())));
            bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(sx0, sy0, sx1, sy1);
            bool masked = hasSpatialMask();
            if (!needRoundClip && !masked && b.style == litehtml::border_style_solid && a >= 253 && qd_.colorMode()) {
                qd_.fillRectRGB({
                    static_cast<int16_t>(sy0 - qd_.state().origin.v),
                    static_cast<int16_t>(sx0 - qd_.state().origin.h),
                    static_cast<int16_t>(sy1 - qd_.state().origin.v),
                    static_cast<int16_t>(sx1 - qd_.state().origin.h)
                }, col);
                return;
            }
            for (int y = sy0; y < sy1; ++y) {
                for (int x = sx0; x < sx1; ++x) {
                    if (b.style == litehtml::border_style_dashed) {
                        int coord = horizontal ? x : y;
                        if (((coord / std::max(3, bwPx * 3)) & 1) != 0) continue;
                    } else if (b.style == litehtml::border_style_dotted) {
                        int coord = horizontal ? x : y;
                        if (((coord / std::max(1, bwPx * 2)) & 1) != 0) continue;
                    } else if (b.style == litehtml::border_style_double && bwPx >= 3) {
                        int rel = horizontal ? (y - sy0) : (x - sx0);
                        int band = std::max(1, bwPx / 3);
                        if (rel >= band && rel < bwPx - band) continue;
                    }
                    float cov = !needRoundClip ? 1.0f : cb.coverage(x, y);
                    if (masked) cov *= sampleMaskStack(x, y);
                    if (cov > 0.01f) blendPixelFast(qd_, x, y, col, static_cast<uint8_t>(std::lround(cov * a)));
                }
            }
        };

        int ix0 = static_cast<int>(std::lround(bx));
        int iy0 = static_cast<int>(std::lround(by));
        int ix1 = static_cast<int>(std::lround(bx + bw));
        int iy1 = static_cast<int>(std::lround(by + bh));
        int tw = static_cast<int>(std::ceil(borders.top.width.value()));
        int bwE = static_cast<int>(std::ceil(borders.bottom.width.value()));
        int lw = static_cast<int>(std::ceil(borders.left.width.value()));
        int rw = static_cast<int>(std::ceil(borders.right.width.value()));
        drawSideRect(borders.top,    ix0, iy0, ix1, iy0 + tw, true);
        drawSideRect(borders.bottom, ix0, iy1 - bwE, ix1, iy1, true);
        drawSideRect(borders.left,   ix0, iy0, ix0 + lw, iy1, false);
        drawSideRect(borders.right,  ix1 - rw, iy0, ix1, iy1, false);
    }

    void draw_box_shadow(litehtml::uint_ptr, const litehtml::position& box,
                         const litehtml::border_radiuses& radius,
                         const litehtml::shadow_paint& shadow,
                         const litehtml::clipping* clip) override {
        if (skipPaint || shadow.color.alpha == 0) return;
        float op = currentOpacity();
        float maxAlpha = (static_cast<float>(shadow.color.alpha) / 255.0f) * op;
        if (maxAlpha <= 0.002f) return;

        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        float bx = static_cast<float>(gxOff) + box.x.value();
        float by = static_cast<float>(gyOff) + box.y.value();
        float bw = box.width.value();
        float bh = box.height.value();
        if (bw <= 0.0f || bh <= 0.0f) return;

        float blur = std::max(0.0f, shadow.blur.value());
        float spread = shadow.spread.value();
        float sigma = std::max(0.5f, blur * 0.55f);
        RGBColor col{shadow.color.red, shadow.color.green, shadow.color.blue};

        if (!shadow.inset) {
            float sx = bx + shadow.x.value() - spread;
            float sy = by + shadow.y.value() - spread;
            float sw = std::max(0.0f, bw + spread * 2.0f);
            float sh = std::max(0.0f, bh + spread * 2.0f);
            litehtml::border_radiuses sRad = radius;
            if (spread != 0.0f && hasAnyRadius(sRad)) {
                auto adj = [spread](litehtml::pixel_t v) { return litehtml::pixel_t(std::max(0.0f, v.value() + spread)); };
                sRad.top_left_x = adj(sRad.top_left_x); sRad.top_left_y = adj(sRad.top_left_y);
                sRad.top_right_x = adj(sRad.top_right_x); sRad.top_right_y = adj(sRad.top_right_y);
                sRad.bottom_left_x = adj(sRad.bottom_left_x); sRad.bottom_left_y = adj(sRad.bottom_left_y);
                sRad.bottom_right_x = adj(sRad.bottom_right_x); sRad.bottom_right_y = adj(sRad.bottom_right_y);
            }

            float pad = blur * 1.4f + 2.0f;
            int x0 = std::max(cb.x0, static_cast<int>(std::floor(sx - pad)));
            int y0 = std::max(cb.y0, static_cast<int>(std::floor(sy - pad)));
            int x1 = std::min(cb.x1, static_cast<int>(std::ceil(sx + sw + pad)));
            int y1 = std::min(cb.y1, static_cast<int>(std::ceil(sy + sh + pad)));
            if (x0 >= x1 || y0 >= y1) return;

            // Precomputed 512-entry 0.5 * erfc(u) LUT over [-3.5, +3.5] (~20x faster than libm std::erfc!)
            static const std::array<float, 512> kErfcHalfLut = []() {
                std::array<float, 512> lut{};
                for (int i = 0; i < 512; ++i) {
                    float u = -3.5f + (7.0f * static_cast<float>(i)) / 511.0f;
                    lut[i] = 0.5f * std::erfc(u);
                }
                return lut;
            }();
            auto fastErfcHalf = [&](float u) -> float {
                if (u <= -3.5f) return 1.0f;
                if (u >= 3.5f)  return 0.0f;
                return kErfcHalfLut[static_cast<size_t>((u + 3.5f) * (511.0f / 7.0f))];
            };
            float invSqrt2Sigma = 1.0f / (1.41421356f * sigma);

            // Pill-safe O(1) scanline skip across the opaque interior of the box + row-constant straight top/bottom shadow spans!
            float bMaxL = std::min(bw * 0.5f, std::max(radius.top_left_x.value(), radius.bottom_left_x.value()));
            float bMaxR = std::min(bw * 0.5f, std::max(radius.top_right_x.value(), radius.bottom_right_x.value()));
            float bMaxT = std::min(bh * 0.5f, std::max(radius.top_left_y.value(), radius.top_right_y.value()));
            float bMaxB = std::min(bh * 0.5f, std::max(radius.bottom_left_y.value(), radius.bottom_right_y.value()));
            int coreX0 = static_cast<int>(std::ceil(bx + bMaxL)) + 1;
            int coreX1 = static_cast<int>(std::floor(bx + bw - bMaxR)) - 1;
            int coreY0 = static_cast<int>(std::ceil(by + bMaxT)) + 1;
            int coreY1 = static_cast<int>(std::floor(by + bh - bMaxB)) - 1;
            int boxInX0 = static_cast<int>(std::ceil(bx)) + 1;
            int boxInX1 = static_cast<int>(std::floor(bx + bw)) - 1;
            int boxInY0 = static_cast<int>(std::ceil(by)) + 1;
            int boxInY1 = static_cast<int>(std::floor(by + bh)) - 1;

            float sMaxL = std::min(sw * 0.5f, std::max(sRad.top_left_x.value(), sRad.bottom_left_x.value()));
            float sMaxR = std::min(sw * 0.5f, std::max(sRad.top_right_x.value(), sRad.bottom_right_x.value()));
            int flatX0 = std::max(x0, std::max(coreX0, static_cast<int>(std::ceil(sx + sMaxL)) + 1));
            int flatX1 = std::min(x1, std::min(coreX1, static_cast<int>(std::floor(sx + sw - sMaxR)) - 1));
            bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);

            for (int gy = y0; gy < y1; ++gy) {
                float fy = static_cast<float>(gy) + 0.5f;
                int skipX0 = 1, skipX1 = 0;
                if (gy >= coreY0 && gy < coreY1 && boxInX0 < boxInX1) {
                    skipX0 = boxInX0; skipX1 = boxInX1;
                } else if (gy >= boxInY0 && gy < boxInY1 && coreX0 < coreX1) {
                    skipX0 = coreX0; skipX1 = coreX1;
                }

                // Above or below the box, the entire straight middle X-interval [flatX0, flatX1) has constant alpha!
                bool hasFlatSpan = (!needRoundClip && flatX0 < flatX1 && (fy <= by - 0.5f || fy >= by + bh + 0.5f));
                uint8_t flatAlpha = 0;
                if (hasFlatSpan) {
                    float sdSh = std::max(sy - fy, fy - (sy + sh));
                    float falloff = (blur < 0.5f)
                                        ? std::clamp(0.5f - sdSh, 0.0f, 1.0f)
                                        : fastErfcHalf(sdSh * invSqrt2Sigma);
                    float fa = falloff * maxAlpha;
                    if (fa > 0.004f) flatAlpha = static_cast<uint8_t>(std::clamp(static_cast<int>(fa * 255.0f + 0.5f), 0, 255));
                }

                for (int gx = x0; gx < x1; ++gx) {
                    if (gx >= skipX0 && gx < skipX1) {
                        gx = skipX1 - 1;
                        continue;
                    }
                    if (hasFlatSpan && gx >= flatX0 && gx < flatX1) {
                        if (flatAlpha > 0) {
                            for (int fxI = flatX0; fxI < flatX1; ++fxI) {
                                blendPixelFast(qd_, fxI, gy, col, flatAlpha);
                            }
                        }
                        gx = flatX1 - 1;
                        continue;
                    }
                    float fx = static_cast<float>(gx) + 0.5f;
                    // Outset shadow paints ONLY outside the element's border box
                    float sdBox = roundedRectSDF(fx, fy, bx, by, bw, bh, radius);
                    if (sdBox <= -0.5f) continue;
                    float outsideMask = (sdBox >= 0.5f) ? 1.0f : (sdBox + 0.5f);

                    float sdSh = roundedRectSDF(fx, fy, sx, sy, sw, sh, sRad);
                    float falloff = (blur < 0.5f)
                                        ? std::clamp(0.5f - sdSh, 0.0f, 1.0f)
                                        : fastErfcHalf(sdSh * invSqrt2Sigma);
                    float a = falloff * outsideMask * maxAlpha;
                    if (a > 0.004f) {
                        if (needRoundClip) a *= cb.coverage(gx, gy);
                        blendPixelFast(qd_, gx, gy, col, static_cast<uint8_t>(std::clamp(static_cast<int>(a * 255.0f + 0.5f), 0, 255)));
                    }
                }
            }
        } else {
            // Inset shadow paints inside the element's border box with shrunk inner radius & fast erfc LUT
            int x0 = std::max(cb.x0, static_cast<int>(std::floor(bx)));
            int y0 = std::max(cb.y0, static_cast<int>(std::floor(by)));
            int x1 = std::min(cb.x1, static_cast<int>(std::ceil(bx + bw)));
            int y1 = std::min(cb.y1, static_cast<int>(std::ceil(by + bh)));
            if (x0 >= x1 || y0 >= y1) return;
            float sx = bx + shadow.x.value() + spread;
            float sy = by + shadow.y.value() + spread;
            float sw = std::max(0.0f, bw - spread * 2.0f);
            float sh = std::max(0.0f, bh - spread * 2.0f);
            litehtml::border_radiuses inRad = radius;
            if (spread != 0.0f && hasAnyRadius(inRad)) {
                auto adj = [spread](litehtml::pixel_t v) { return litehtml::pixel_t(std::max(0.0f, v.value() - spread)); };
                inRad.top_left_x = adj(inRad.top_left_x); inRad.top_left_y = adj(inRad.top_left_y);
                inRad.top_right_x = adj(inRad.top_right_x); inRad.top_right_y = adj(inRad.top_right_y);
                inRad.bottom_left_x = adj(inRad.bottom_left_x); inRad.bottom_left_y = adj(inRad.bottom_left_y);
                inRad.bottom_right_x = adj(inRad.bottom_right_x); inRad.bottom_right_y = adj(inRad.bottom_right_y);
            }
            static const std::array<float, 512> kInsetErfcLut = []() {
                std::array<float, 512> lut{};
                for (int i = 0; i < 512; ++i) {
                    float u = -3.5f + (7.0f * static_cast<float>(i)) / 511.0f;
                    lut[i] = 0.5f * std::erfc(u);
                }
                return lut;
            }();
            auto fastInsetErfc = [&](float u) -> float {
                if (u <= -3.5f) return 1.0f;
                if (u >= 3.5f)  return 0.0f;
                return kInsetErfcLut[static_cast<size_t>((u + 3.5f) * (511.0f / 7.0f))];
            };
            float invSqrt2Sigma = 1.0f / (1.41421356f * sigma);
            bool needRoundClip = cb.hasRoundedClips() && !cb.isRectFullyInsideRoundedClips(x0, y0, x1, y1);
            bool masked = hasSpatialMask();
            bool hasFlt = hasActiveFilter();
            for (int gy = y0; gy < y1; ++gy) {
                float fy = static_cast<float>(gy) + 0.5f;
                for (int gx = x0; gx < x1; ++gx) {
                    float fx = static_cast<float>(gx) + 0.5f;
                    float sdBox = roundedRectSDF(fx, fy, bx, by, bw, bh, radius);
                    if (sdBox >= 0.5f) continue;
                    float insideMask = std::clamp(0.5f - sdBox, 0.0f, 1.0f);
                    float sdIn = (sw <= 0.0f || sh <= 0.0f) ? 100.0f
                                                            : roundedRectSDF(fx, fy, sx, sy, sw, sh, inRad);
                    float falloff = (blur < 0.5f) ? std::clamp(sdIn + 0.5f, 0.0f, 1.0f)
                                                  : fastInsetErfc(-sdIn * invSqrt2Sigma);
                    float a = falloff * insideMask * maxAlpha;
                    if (a > 0.004f) {
                        if (needRoundClip) a *= cb.coverage(gx, gy);
                        if (masked) a *= sampleMaskStack(gx, gy);
                        RGBColor c = col;
                        uint8_t ea = static_cast<uint8_t>(std::clamp(static_cast<int>(a * 255.0f + 0.5f), 0, 255));
                        if (hasFlt) applyActiveFilters(c, ea);
                        if (ea > 0) blendPixelFast(qd_, gx, gy, c, ea);
                    }
                }
            }
        }
    }

    void push_opacity(litehtml::uint_ptr, float opacity) override {
        opacityStack.push_back(std::clamp(opacity, 0.0f, 1.0f));
    }
    void pop_opacity(litehtml::uint_ptr) override {
        size_t depth = opacityStack.size();
        while (!blendStack.empty() && blendStack.back().opacityDepth >= depth) {
            compositeAndPopBlendLayer();
        }
        while (!filterStack.empty() && filterStack.back().opacityDepth >= depth) {
            filterStack.pop_back();
        }
        while (!clipPathStack.empty() && clipPathStack.back().opacityDepth >= depth) {
            clipPathStack.pop_back();
        }
        if (!opacityStack.empty()) opacityStack.pop_back();
    }

    void push_mask(litehtml::uint_ptr, const std::vector<litehtml::mask_layer>& layers) override {
        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        int gxOff = qd_.state().origin.h + originOffsetX + tdx;
        int gyOff = qd_.state().origin.v + originOffsetY + tdy;

        std::vector<ActiveMaskLayer> group;
        group.reserve(layers.size());
        for (const auto& ml : layers) {
            ActiveMaskLayer am;
            am.originX = gxOff + static_cast<int>(std::lround(ml.origin_box.x.value()));
            am.originY = gyOff + static_cast<int>(std::lround(ml.origin_box.y.value()));
            am.originW = std::max(0, static_cast<int>(std::lround(ml.origin_box.width.value())));
            am.originH = std::max(0, static_cast<int>(std::lround(ml.origin_box.height.value())));
            am.clipX0  = gxOff + static_cast<int>(std::floor(ml.clip_box.x.value()));
            am.clipY0  = gyOff + static_cast<int>(std::floor(ml.clip_box.y.value()));
            am.clipX1  = gxOff + static_cast<int>(std::ceil(ml.clip_box.x.value() + ml.clip_box.width.value()));
            am.clipY1  = gyOff + static_cast<int>(std::ceil(ml.clip_box.y.value() + ml.clip_box.height.value()));
            am.noClip  = ml.no_clip;
            am.repeat  = ml.repeat;
            am.luminance = (ml.mode == litehtml::mask_mode_luminance);

            if (ml.source.type == litehtml::image::type_url && ml.source.image_id.has_value()) {
                litehtml::uint_ptr imgId = *ml.source.image_id;
                std::string imgUrl;
                std::shared_ptr<const DecodedImage> snap;
                {
                    sync::lock_guard<sync::mutex> lk(imgMutex);
                    auto itU = imgIdToUrl.find(imgId);
                    if (itU != imgIdToUrl.end()) {
                        imgUrl = itU->second;
                        auto itI = imgCache.find(imgUrl);
                        if (itI != imgCache.end() && itI->second && itI->second->ready) snap = itI->second;
                    }
                }
                if (snap && snap->ready && snap->width > 0 && snap->height > 0) {
                    if (snap->isSvg && am.originW > 0 && am.originH > 0 &&
                        (snap->width != am.originW || snap->height != am.originH) &&
                        am.originW <= 512 && am.originH <= 512) {
                        snap = getOrResizeImage(imgUrl, snap, am.originW, am.originH);
                    }
                    am.img = std::move(snap);
                    am.valid = true;
                }
            }
            group.push_back(std::move(am));
        }
        maskStack.push_back(std::move(group));
    }

    void pop_mask(litehtml::uint_ptr) override {
        if (!maskStack.empty()) maskStack.pop_back();
    }

    void push_transform(litehtml::uint_ptr, const litehtml::transform_matrix& matrix) override {
        transformStack.push_back(matrix);
    }
    void pop_transform(litehtml::uint_ptr) override {
        if (!transformStack.empty()) transformStack.pop_back();
    }

    // Native CSS form control markers (used if litehtml paints built-in controls)
    void draw_combobox_marker(litehtml::uint_ptr, const litehtml::position& pos,
                              const litehtml::web_color& color, const litehtml::clipping* clip) override {
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX, originOffsetY, clip);
        int cx = qd_.state().origin.h + originOffsetX + static_cast<int>(std::lround(pos.x.value() + pos.width.value() * 0.5f));
        int cy = qd_.state().origin.v + originOffsetY + static_cast<int>(std::lround(pos.y.value() + pos.height.value() * 0.5f)) - 2;
        RGBColor c{color.red, color.green, color.blue};
        for (int r = 0; r < 4; ++r) {
            for (int x = cx - (3 - r); x <= cx + (3 - r); ++x) {
                if (x >= cb.x0 && x < cb.x1 && cy + r >= cb.y0 && cy + r < cb.y1)
                    blendPixelFast(qd_, x, cy + r, c, 255);
            }
        }
    }

    void draw_checkbox(litehtml::uint_ptr, const litehtml::position& pos, bool checked, bool,
                       const litehtml::clipping* clip) override {
        litehtml::background_layer layer;
        layer.border_box = layer.clip_box = layer.origin_box = pos;
        layer.border_radius.top_left_x = layer.border_radius.top_left_y =
        layer.border_radius.top_right_x = layer.border_radius.top_right_y =
        layer.border_radius.bottom_left_x = layer.border_radius.bottom_left_y =
        layer.border_radius.bottom_right_x = layer.border_radius.bottom_right_y = 3_px;
        draw_solid_fill(0, layer, checked ? litehtml::web_color(26, 115, 232) : litehtml::web_color::white, clip);
    }

    void draw_radio(litehtml::uint_ptr, const litehtml::position& pos, bool checked, bool,
                    const litehtml::clipping* clip) override {
        litehtml::background_layer layer;
        layer.border_box = layer.clip_box = layer.origin_box = pos;
        litehtml::pixel_t r = pos.width / 2;
        layer.border_radius.top_left_x = layer.border_radius.top_left_y =
        layer.border_radius.top_right_x = layer.border_radius.top_right_y =
        layer.border_radius.bottom_left_x = layer.border_radius.bottom_left_y =
        layer.border_radius.bottom_right_x = layer.border_radius.bottom_right_y = r;
        draw_solid_fill(0, layer, checked ? litehtml::web_color(26, 115, 232) : litehtml::web_color::white, clip);
    }

    // Inline <svg> callbacks (litehtml HEAD first-class SVG support!)
    litehtml::uint_ptr svg_load(const char* svg_code) override {
        if (!svg_code || !*svg_code) return 0;
        SvgEntry entry;
        entry.source = svg_code;
        float vbX, vbY, vbW, vbH;
        bool hasVb = false;
        if (!svg::extractSvgDimensions(entry.source, entry.natW, entry.natH, vbX, vbY, vbW, vbH, hasVb)) {
            return 0;
        }
        litehtml::uint_ptr id = nextSvgId++;
        svgEntries[id] = std::move(entry);
        return id;
    }

    litehtml::size svg_size(litehtml::uint_ptr svg_id) override {
        auto it = svgEntries.find(svg_id);
        if (it == svgEntries.end()) return {0_px, 0_px};
        return {litehtml::pixel_t(it->second.natW), litehtml::pixel_t(it->second.natH)};
    }

    void svg_draw(litehtml::uint_ptr, litehtml::uint_ptr svg_id, const litehtml::position& pos,
                  const litehtml::web_color& current_color, const litehtml::svg_paint& fill,
                  const litehtml::clipping* clip) override {
        if (skipPaint) return;
        auto it = svgEntries.find(svg_id);
        if (it == svgEntries.end()) return;
        int w = std::clamp(static_cast<int>(std::lround(pos.width.value())), 1, 1024);
        int h = std::clamp(static_cast<int>(std::lround(pos.height.value())), 1, 1024);

        svg::RGBA curC{current_color.red, current_color.green, current_color.blue, current_color.alpha, false, false, false, {}};
        bool hasRootFill = false;
        svg::RGBA rootFill = curC;
        if (fill.type == litehtml::svg_paint::paint_none) {
            hasRootFill = true;
            rootFill.none = true;
        } else if (fill.type == litehtml::svg_paint::paint_color) {
            hasRootFill = true;
            rootFill = {fill.color.red, fill.color.green, fill.color.blue, fill.color.alpha, false, false, false, {}};
        }

        uint32_t cKey = (uint32_t(curC.r) << 24) | (uint32_t(curC.g) << 16) | (uint32_t(curC.b) << 8) | curC.a;
        uint32_t fKey = (hasRootFill ? 1u : 0u) ^ (rootFill.none ? 2u : 0u) ^
                        ((uint32_t(rootFill.r) << 24) | (uint32_t(rootFill.g) << 16) | (uint32_t(rootFill.b) << 8) | rootFill.a);

        SvgEntry& entry = it->second;
        if (!entry.raster.ready || entry.lastW != w || entry.lastH != h ||
            entry.lastColorKey != cKey || entry.lastFillKey != fKey) {
            DecodedImage img;
            if (svg::rasterizeSvg(entry.source, w, h, curC, hasRootFill, rootFill, img)) {
                entry.raster = std::move(img);
                entry.lastW = w; entry.lastH = h;
                entry.lastColorKey = cKey; entry.lastFillKey = fKey;
            }
        }
        if (!entry.raster.ready) return;

        int tdx = 0, tdy = 0;
        currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(qd_, originOffsetX + tdx, originOffsetY + tdy, clip);
        int dx = qd_.state().origin.h + originOffsetX + tdx + static_cast<int>(std::lround(pos.x.value()));
        int dy = qd_.state().origin.v + originOffsetY + tdy + static_cast<int>(std::lround(pos.y.value()));
        std::function<float(int, int)> maskSampler;
        const std::function<float(int, int)>* maskPtr = nullptr;
        if (hasSpatialMask()) {
            maskSampler = [this](int gx, int gy) { return sampleMaskStack(gx, gy); };
            maskPtr = &maskSampler;
        }
        std::function<void(RGBColor&, uint8_t&)> filterCb;
        const std::function<void(RGBColor&, uint8_t&)>* filterPtr = nullptr;
        if (hasActiveFilter()) {
            filterCb = [this](RGBColor& c, uint8_t& a) { applyActiveFilters(c, a); };
            filterPtr = &filterCb;
        }
        blitRgbaBilinear(qd_, entry.raster, dx, dy, w, h, cb, nullptr, nullptr, currentOpacity(), maskPtr, filterPtr);
    }

    void set_caption(const char* cap) override {
        // Keep the first non-empty <head><title> so later inline <svg><title> tooltip tags
        // never hijack the document's page title!
        if (cap && *cap && caption.empty()) caption = trimASCII(cap);
    }
    void set_base_url(const char* url) override {
        if (url && *url) baseUrl = HttpClient::resolveUrl(baseUrl, url);
    }
    void link(const std::shared_ptr<litehtml::document>&, const litehtml::element::ptr&) override {}

    void on_anchor_click(const char* url, const litehtml::element::ptr&) override {
        if (url && *url) clickedUrl = url;
    }

    void on_mouse_event(const litehtml::element::ptr&, litehtml::mouse_event) override {}
    void set_cursor(const char*) override {}

    void transform_text(std::string& text, litehtml::text_transform tt) override {
        if (tt == litehtml::text_transform_uppercase) {
            for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else if (tt == litehtml::text_transform_lowercase) {
            for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else if (tt == litehtml::text_transform_capitalize) {
            bool start = true;
            for (char& c : text) {
                if (std::isspace(static_cast<unsigned char>(c))) start = true;
                else if (start) { c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); start = false; }
            }
        }
    }

    void import_css(std::string& text, const std::string& url, std::string& baseurl) override {
        if (url.empty()) return;
        std::string resolved = HttpClient::resolveUrl(!baseurl.empty() ? baseurl : baseUrl, url);
        if (resolved.rfind("http://", 0) != 0 && resolved.rfind("https://", 0) != 0) return;

        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = HttpClient::getCached(resolved, baseUrl, 10);
        int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        if (onNetworkEvent) onNetworkEvent("GET", resolved, resp, durMs);
        if (!resp.ok || resp.body.empty()) return;
        if (resp.body.size() > 2 * 1024 * 1024) return;
        text = preprocessCssForLitehtml(resp.bodyAsString(), clientRect.width(), clientRect.height());
        baseurl = resp.finalUrl.empty() ? resolved : resp.finalUrl;
    }

    void get_viewport(litehtml::position& viewport) const override {
        viewport.x = 0_px;
        viewport.y = 0_px;
        viewport.width  = litehtml::pixel_t(clientRect.width());
        viewport.height = litehtml::pixel_t(clientRect.height());
    }

    litehtml::element::ptr create_element(const char* tag_name, const litehtml::string_map& attributes,
                                          const std::shared_ptr<litehtml::document>& doc) override {
        if (!tag_name) return nullptr;
        std::string t = toLowerASCII(tag_name);
        if (t == "input" || t == "button" || t == "textarea" || t == "select") {
            auto el = std::make_shared<FormControlElement>(doc, this, t);
            formControls.push_back(el);
            return el;
        }
        if (t == "video" || t == "audio") {
            auto el = std::make_shared<MediaElement>(doc, this, t == "audio");
            mediaElements.push_back(el);
            return el;
        }
        if (t == "progress" || t == "meter") {
            return std::make_shared<ProgressMeterElement>(doc, this, t == "meter");
        }
        if (t == "canvas") {
            return std::make_shared<CanvasElement>(doc, this, nextCanvasIdx++);
        }
        if (t == "details") {
            auto el = std::make_shared<DetailsElement>(doc, nextDetailsIdx++);
            detailsElements.push_back(el);
            return el;
        }
        if (t == "summary") {
            auto el = std::make_shared<SummaryElement>(doc, this);
            summaryElements.push_back(el);
            return el;
        }
        if (t == "dialog") {
            return std::make_shared<DialogElement>(doc, this);
        }
        if (t == "iframe") {
            return std::make_shared<IframeElement>(doc, this);
        }
        if (t == "fieldset") {
            return std::make_shared<FieldsetElement>(doc, this);
        }
        auto itCe = attributes.find("contenteditable");
        if (itCe != attributes.end()) {
            std::string ceVal = toLowerASCII(trimASCII(itCe->second));
            if (ceVal.empty() || ceVal == "true" || ceVal == "plaintext-only") {
                auto el = std::make_shared<ContentEditableElement>(doc, this, t, nextEditableIdx++);
                contentEditables.push_back(el);
                return el;
            }
        }
        // Check for CSS `filter:`, `clip-path:`, `backdrop-filter:`, or `mix-blend-mode:`
        bool hasFx = false;
        auto hasAttrNonEmpty = [&](const char* k) {
            auto it = attributes.find(k);
            return it != attributes.end() && !it->second.empty();
        };
        if (hasAttrNonEmpty("data-mw-filter") || hasAttrNonEmpty("data-mw-clip-path") ||
            hasAttrNonEmpty("data-mw-backdrop-filter") || hasAttrNonEmpty("data-mw-mix-blend-mode")) {
            hasFx = true;
        } else {
            auto itSt = attributes.find("style");
            if (itSt != attributes.end() &&
                (!extractInlineFilterValue(itSt->second).empty() ||
                 !extractInlineClipPathValue(itSt->second).empty() ||
                 !extractInlineBackdropFilterValue(itSt->second).empty() ||
                 !extractInlineMixBlendModeValue(itSt->second).empty())) {
                hasFx = true;
            }
        }
        if (hasFx) {
            if (t == "img") {
                return std::make_shared<FilteredImageElement>(doc, this);
            }
            if (t != "svg" && t != "table" && t != "tr" && t != "td" && t != "th" &&
                t != "style" && t != "script" && t != "link" && t != "title" && t != "meta" &&
                t != "head" && t != "html" && t != "br" && t != "hr" && t != "a") {
                return std::make_shared<FilteredElement>(doc, this, t);
            }
        }
        return nullptr;
    }

    void get_media_features(litehtml::media_features& media) const override {
        media.type = litehtml::media_type_screen;
        media.width = litehtml::pixel_t(clientRect.width());
        media.height = litehtml::pixel_t(clientRect.height());
        media.device_width = litehtml::pixel_t(qd_.screenWidth());
        media.device_height = litehtml::pixel_t(qd_.screenHeight());
        media.color = qd_.colorMode() ? 8 : 0;
        media.monochrome = qd_.colorMode() ? 0 : 1;
        media.color_index = 0;
        media.resolution = 96;
    }

    void get_language(std::string& language, std::string& culture) const override {
        language = "en";
        culture = "US";
    }

private:
    QuickDraw& qd_;
};

// =========================================================================
// FormControlElement Measurement & Painting (CSS-Aware + IWidgetFramework)
// =========================================================================

void FormControlElement::get_content_size(litehtml::size& sz, litehtml::pixel_t max_width) {
    if (kind == Kind::Hidden) {
        sz.width = 0_px;
        sz.height = 0_px;
        return;
    }
    int mw = std::max(80, static_cast<int>(max_width.value()));
    if (kind == Kind::Range) {
        sz.width = litehtml::pixel_t(std::min(mw, 140));
        sz.height = 20_px;
        return;
    }
    if (kind == Kind::Color) {
        sz.width = 48_px;
        sz.height = 24_px;
        return;
    }
    if (kind == Kind::Date) {
        sz.width = litehtml::pixel_t(std::min(mw, 136));
        sz.height = 22_px;
        return;
    }
    if (kind == Kind::Number) {
        int wantW = std::clamp(sizeAttr * 7 + 22, 84, 180);
        sz.width = litehtml::pixel_t(std::min(mw, wantW));
        sz.height = 22_px;
        return;
    }
    if ((kind == Kind::Textarea || tagName_ == "textarea") && value.empty()) {
        std::string txt;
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
        owner_->widgets->measureControl(widgetKind(), label, cols, rowsAttr, mw, w, h);
    } else {
        MacToolboxWidgetAdapter fallback;
        fallback.measureControl(widgetKind(), label, cols, rowsAttr, mw, w, h);
    }
    sz.width = litehtml::pixel_t(w);
    sz.height = litehtml::pixel_t(h);
}

void FormControlElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                              const litehtml::position* clip, const litehtml::clipping* clip_chain,
                              const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint || kind == Kind::Hidden) return;
    if (nativeCssButton) {
        if (owner_->currentOpacity() <= 0.02f || css().get_opacity() <= 0.02f ||
            css().get_visibility() != litehtml::visibility_visible) {
            lastDocPos = {0_px, 0_px, 0_px, 0_px};
            return;
        }
        litehtml::position pos = ri->pos();
        pos.x += x - ri->padding_left() - ri->border_left();
        pos.y += y - ri->padding_top() - ri->border_top();
        pos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
        pos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
        lastDocPos = pos;
        lastDocPos.y += litehtml::pixel_t(owner_->currentScrollY);
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
        return;
    }
    if (owner_->currentOpacity() <= 0.02f || css().get_opacity() <= 0.02f ||
        css().get_visibility() != litehtml::visibility_visible) {
        lastDocPos = {0_px, 0_px, 0_px, 0_px};
        return;
    }
    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    lastDocPos = pos;
    lastDocPos.y += litehtml::pixel_t(owner_->currentScrollY);
    if (clip && !pos.does_intersect(clip)) return;
    if (pos.width.value() <= 0.0f || pos.height.value() <= 0.0f) return;

    QuickDraw& qd = owner_->qd();
    GrafState saved = qd.state();
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;
    qd.setClipRect({static_cast<int16_t>(cb.y0), static_cast<int16_t>(cb.x0),
                    static_cast<int16_t>(cb.y1), static_cast<int16_t>(cb.x1)});
    qd.penNormal();

    int lx = owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value()));
    int ly = owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value()));
    int w = std::max(10, static_cast<int>(std::lround(pos.width.value())));
    int h = std::max(10, static_cast<int>(std::lround(pos.height.value())));
    MacRect r = {static_cast<int16_t>(ly), static_cast<int16_t>(lx),
                 static_cast<int16_t>(ly + h), static_cast<int16_t>(lx + w)};

    // Custom HTML5 <input type="range"> horizontal slider
    if (kind == Kind::Range) {
        int gx0 = saved.origin.h + lx;
        int gy0 = saved.origin.v + ly;
        int trackX0 = gx0 + 7;
        int trackX1 = gx0 + w - 7;
        int trackY = gy0 + h / 2;
        double span = rangeMax - rangeMin;
        double frac = (span > 1e-9) ? std::clamp((rangeVal - rangeMin) / span, 0.0, 1.0) : 0.0;
        int thumbX = trackX0 + static_cast<int>(std::lround(frac * static_cast<double>(std::max(1, trackX1 - trackX0))));
        RGBColor trackCol = qd.colorMode() ? RGBColor{206, 212, 222} : RGBColor{180, 180, 180};
        RGBColor fillCol  = qd.colorMode() ? RGBColor{26, 115, 232}  : RGBColor{0, 0, 0};
        RGBColor borderCol = qd.colorMode() ? RGBColor{128, 138, 156} : RGBColor{0, 0, 0};
        for (int gy = trackY - 2; gy <= trackY + 2; ++gy) {
            if (gy < cb.y0 || gy >= cb.y1) continue;
            for (int gx = trackX0; gx <= trackX1; ++gx) {
                if (gx < cb.x0 || gx >= cb.x1) continue;
                bool isEdge = (gy == trackY - 2 || gy == trackY + 2 || gx == trackX0 || gx == trackX1);
                RGBColor c = isEdge ? borderCol : (gx <= thumbX ? fillCol : trackCol);
                blendPixelFast(qd, gx, gy, c, 255);
            }
        }
        float rad = 6.5f;
        int kx0 = std::max(cb.x0, thumbX - 8), kx1 = std::min(cb.x1, thumbX + 9);
        int ky0 = std::max(cb.y0, trackY - 8), ky1 = std::min(cb.y1, trackY + 9);
        RGBColor thumbFill = {255, 255, 255};
        RGBColor thumbRing = qd.colorMode() ? RGBColor{26, 115, 232} : RGBColor{0, 0, 0};
        for (int gy = ky0; gy < ky1; ++gy) {
            for (int gx = kx0; gx < kx1; ++gx) {
                float d = std::hypot(static_cast<float>(gx - thumbX), static_cast<float>(gy - trackY));
                if (d > rad + 0.5f) continue;
                RGBColor c = (d >= rad - 1.6f) ? thumbRing : thumbFill;
                uint8_t a = (d <= rad - 0.5f) ? 255 : static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((rad + 0.5f - d) * 255.0f)), 0, 255));
                if (a > 0) blendPixelFast(qd, gx, gy, c, a);
            }
        }
        qd.state() = saved;
        return;
    }

    // Custom HTML5 <input type="color"> color swatch button
    if (kind == Kind::Color) {
        if (qd.colorMode()) {
            qd.fillRectRGB(r, {236, 238, 244});
            qd.setForeColor({118, 126, 142});
            qd.frameRect(r);
        } else {
            qd.fillRect(r, QuickDraw::PAT_WHITE);
            qd.frameRect(r);
        }
        svg::RGBA parsed{0, 0, 0, 255, false, false, false, {}};
        svg::RGBA fallbackBlack{0, 0, 0, 255, false, false, false, {}};
        svg::parseSvgColor(value, parsed, fallbackBlack);
        MacRect inner = {static_cast<int16_t>(r.top + 4), static_cast<int16_t>(r.left + 4),
                         static_cast<int16_t>(r.bottom - 4), static_cast<int16_t>(r.right - 4)};
        if (inner.right > inner.left && inner.bottom > inner.top) {
            if (qd.colorMode()) {
                qd.fillRectRGB(inner, {parsed.r, parsed.g, parsed.b});
                qd.setForeColor({60, 66, 76});
                qd.frameRect(inner);
            } else {
                int lum = (parsed.r * 3 + parsed.g * 6 + parsed.b) / 10;
                qd.fillRect(inner, lum < 120 ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
                qd.frameRect(inner);
            }
        }
        qd.state() = saved;
        return;
    }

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
    st.selStart = selStart;
    st.selEnd = selEnd;
    st.hasSelectionRange = true;
    st.focused = focused;
    st.checked = checked;

    // Extract author CSS styling so modern pages (Google search bar/buttons, Wikipedia, YouTube)
    // paint with Chromium-accurate backgrounds, rounded borders, transparent inputs, and fonts!
    const auto& c = css();
    const auto* bg = get_background(true);
    const auto& bdr = c.get_borders();
    auto rads = bdr.radius.calc_percents(pos.width, pos.height);
    int radPx = static_cast<int>(std::lround(rads.top_left_x.value()));
    bool borderNone = (bdr.top.style == litehtml::border_style_none || bdr.top.width.val() <= 0.0f);
    bool styledPage = (owner_->baseUrl.rfind("http://", 0) == 0 || owner_->baseUrl.rfind("https://", 0) == 0);
    // Keep Classic Mac OS chrome on about: pages & plain unstyled test forms; use modern CSS styling on live styled web controls!
    if (styledPage && (radPx > 0 || borderNone || (bg && bg->m_color.alpha != 0) ||
                       c.get_color() != litehtml::web_color::black ||
                       get_attr("class") != nullptr || get_attr("style") != nullptr)) {
        st.hasAuthorStyle = true;
        st.borderRadius = std::clamp(radPx, 0, h / 2);
        st.hasBorder = !borderNone;
        st.borderWidth = borderNone ? 0 : std::max(1, static_cast<int>(std::lround(bdr.top.width.val())));
        st.borderColor = {bdr.top.color.red, bdr.top.color.green, bdr.top.color.blue};
        if (bg) {
            st.hasBgColor = true;
            st.bgColor = {bg->m_color.red, bg->m_color.green, bg->m_color.blue};
            st.bgAlpha = bg->m_color.alpha;
        }
        st.hasTextColor = true;
        st.textColor = {c.get_color().red, c.get_color().green, c.get_color().blue};
        st.fontSizePx = std::clamp(c.get_font_size().value(), 10.0f, 24.0f);
    }
    lastHasAuthorStyle = st.hasAuthorStyle;
    lastFontSizePx = st.fontSizePx;

    if (owner_->widgets) {
        owner_->widgets->drawControl(qd, st);
    } else {
        MacToolboxWidgetAdapter fallback;
        fallback.drawControl(qd, st);
    }

    // For HTML5 <input type="number">, paint crisp right-hand up/down spinner buttons!
    if (kind == Kind::Number && w >= 42 && h >= 14) {
        int spinW = 16;
        int sx0 = r.right - spinW;
        int midY = r.top + h / 2;
        MacRect spinR = {static_cast<int16_t>(r.top + 1), static_cast<int16_t>(sx0),
                         static_cast<int16_t>(r.bottom - 1), static_cast<int16_t>(r.right - 1)};
        if (qd.colorMode()) {
            qd.fillRectRGB(spinR, {236, 239, 246});
            qd.setForeColor({132, 140, 156});
            qd.moveTo(sx0, r.top + 1);
            qd.lineTo(sx0, r.bottom - 2);
            qd.moveTo(sx0, midY);
            qd.lineTo(r.right - 2, midY);
        } else {
            qd.fillRect(spinR, QuickDraw::PAT_WHITE);
            qd.moveTo(sx0, r.top + 1);
            qd.lineTo(sx0, r.bottom - 2);
            qd.moveTo(sx0, midY);
            qd.lineTo(r.right - 2, midY);
        }
        int cx = sx0 + spinW / 2;
        int upBaseY = std::max<int>(r.top + 4, midY - 2);
        int dnBaseY = std::min<int>(r.bottom - 4, midY + 2);
        RGBColor arrowCol = qd.colorMode() ? RGBColor{48, 54, 66} : RGBColor{0, 0, 0};
        if (qd.colorMode()) qd.setForeColor(arrowCol);
        for (int k = 0; k < 3; ++k) {
            qd.moveTo(cx - (2 - k), upBaseY - k);
            qd.lineTo(cx + (2 - k), upBaseY - k);
            qd.moveTo(cx - (2 - k), dnBaseY + k);
            qd.lineTo(cx + (2 - k), dnBaseY + k);
        }
    }

    // For HTML5 <input type="date">, paint a crisp mini calendar badge on the right side
    if (kind == Kind::Date && w >= 48 && h >= 14) {
        int bx = r.right - 16;
        int by = r.top + (h - 11) / 2;
        MacRect calR = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                        static_cast<int16_t>(by + 11), static_cast<int16_t>(bx + 11)};
        if (qd.colorMode()) {
            qd.fillRectRGB(calR, {255, 255, 255});
            qd.fillRectRGB({calR.top, calR.left, static_cast<int16_t>(calR.top + 3), calR.right}, {26, 115, 232});
            qd.setForeColor({76, 86, 106});
            qd.frameRect(calR);
        } else {
            qd.fillRect(calR, QuickDraw::PAT_WHITE);
            qd.fillRect({calR.top, calR.left, static_cast<int16_t>(calR.top + 3), calR.right}, QuickDraw::PAT_BLACK);
            qd.frameRect(calR);
        }
    }
    qd.state() = saved;
}

// =========================================================================
// HTML5 <progress>, <meter>, <canvas>, and <summary> Drawing Implementations
// =========================================================================

void ProgressMeterElement::draw(litehtml::uint_ptr, litehtml::pixel_t x, litehtml::pixel_t y,
                                const litehtml::position* clip, const litehtml::clipping* clip_chain,
                                const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint) return;
    float op = owner_->currentOpacity() * css().get_opacity();
    if (op <= 0.02f || css().get_visibility() != litehtml::visibility_visible) return;
    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    if (clip && !pos.does_intersect(clip)) return;
    if (pos.width.value() <= 1.0f || pos.height.value() <= 1.0f) return;

    QuickDraw& qd = owner_->qd();
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    int gx0 = qd.state().origin.h + owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value()));
    int gy0 = qd.state().origin.v + owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value()));
    int w = std::max(8, static_cast<int>(std::lround(pos.width.value())));
    int h = std::max(6, static_cast<int>(std::lround(pos.height.value())));
    int gx1 = gx0 + w;
    int gy1 = gy0 + h;

    uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(op * 255.0f)), 0, 255));
    RGBColor trackBg{232, 236, 244};
    RGBColor borderCol{154, 164, 182};
    RGBColor fillCol{26, 115, 232}; // Progress blue

    double frac = 0.0;
    bool indeterminate = (!isMeter_ && !hasValue_);
    if (isMeter_) {
        double span = max_ - min_;
        double v = std::clamp(value_, min_, max_);
        frac = (span > 1e-9) ? ((v - min_) / span) : 0.0;
        double lo = hasLow_ ? std::clamp(low_, min_, max_) : min_;
        double hi = hasHigh_ ? std::clamp(high_, lo, max_) : max_;
        double opt = hasOptimum_ ? std::clamp(optimum_, min_, max_) : (min_ + span * 0.5);
        int regionV = (v < lo) ? 0 : ((v > hi) ? 2 : 1);
        int regionO = (opt < lo) ? 0 : ((opt > hi) ? 2 : 1);
        int dist = std::abs(regionV - regionO);
        if (dist == 0) fillCol = {46, 158, 79};       // Optimal green
        else if (dist == 1) fillCol = {224, 159, 31}; // Suboptimal amber
        else fillCol = {217, 48, 37};                 // Critical red
    } else if (!indeterminate) {
        frac = (max_ > 1e-9) ? std::clamp(value_ / max_, 0.0, 1.0) : 0.0;
    }

    int fillEnd = gx0 + 1 + static_cast<int>(std::lround(frac * static_cast<double>(std::max(0, w - 2))));
    int rx0 = std::max(gx0, cb.x0), ry0 = std::max(gy0, cb.y0);
    int rx1 = std::min(gx1, cb.x1), ry1 = std::min(gy1, cb.y1);
    for (int gy = ry0; gy < ry1; ++gy) {
        for (int gx = rx0; gx < rx1; ++gx) {
            bool onBorder = (gx == gx0 || gx == gx1 - 1 || gy == gy0 || gy == gy1 - 1);
            RGBColor c = trackBg;
            if (onBorder) {
                c = borderCol;
            } else if (indeterminate) {
                if (((gx + gy) / 6) & 1) c = fillCol;
            } else if (gx < fillEnd) {
                c = fillCol;
            }
            blendPixelFast(qd, gx, gy, c, a);
        }
    }
}

void CanvasElement::draw(litehtml::uint_ptr, litehtml::pixel_t x, litehtml::pixel_t y,
                         const litehtml::position* clip, const litehtml::clipping* clip_chain,
                         const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint) return;
    float op = owner_->currentOpacity() * css().get_opacity();
    if (op <= 0.02f || css().get_visibility() != litehtml::visibility_visible) return;
    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    if (clip && !pos.does_intersect(clip)) return;
    if (pos.width.value() <= 0.0f || pos.height.value() <= 0.0f) return;

    auto it = owner_->canvasSurfaces.find(canvasKey_);
    if (it == owner_->canvasSurfaces.end() || it->second.rgba.empty() ||
        it->second.width <= 0 || it->second.height <= 0) {
        return;
    }
    const CanvasSurface& surf = it->second;
    QuickDraw& qd = owner_->qd();
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    int gx0 = qd.state().origin.h + owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value()));
    int gy0 = qd.state().origin.v + owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value()));
    int dw = std::max(1, static_cast<int>(std::lround(pos.width.value())));
    int dh = std::max(1, static_cast<int>(std::lround(pos.height.value())));

    int rx0 = std::max(gx0, cb.x0), ry0 = std::max(gy0, cb.y0);
    int rx1 = std::min(gx0 + dw, cb.x1), ry1 = std::min(gy0 + dh, cb.y1);
    for (int gy = ry0; gy < ry1; ++gy) {
        int sy = std::clamp(((gy - gy0) * surf.height) / dh, 0, surf.height - 1);
        const uint8_t* sRow = surf.rgba.data() + static_cast<size_t>(sy * surf.width) * 4;
        for (int gx = rx0; gx < rx1; ++gx) {
            int sx = std::clamp(((gx - gx0) * surf.width) / dw, 0, surf.width - 1);
            const uint8_t* sp = sRow + static_cast<size_t>(sx) * 4;
            if (sp[3] == 0) continue;
            uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sp[3] * op)), 0, 255));
            if (a > 0) blendPixelFast(qd, gx, gy, {sp[0], sp[1], sp[2]}, a);
        }
    }
}

void SummaryElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                          const litehtml::position* clip, const litehtml::clipping* clip_chain,
                          const std::shared_ptr<litehtml::render_item>& ri) {
    litehtml::position pos = ri->pos();
    pos.x += x - ri->padding_left() - ri->border_left();
    pos.y += y - ri->padding_top() - ri->border_top();
    pos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
    pos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
    lastDocPos = pos;
    if (owner_) lastDocPos.y += litehtml::pixel_t(owner_->currentScrollY);

    litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
    if (!owner_ || owner_->skipPaint) return;
    if (owner_->currentOpacity() <= 0.02f || css().get_visibility() != litehtml::visibility_visible) return;

    bool isOpen = false;
    if (auto p = parent()) {
        if (auto* det = dynamic_cast<DetailsElement*>(p.get())) isOpen = det->isOpen;
    }
    QuickDraw& qd = owner_->qd();
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    int cx = qd.state().origin.h + owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value())) + 7;
    int cy = qd.state().origin.v + owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value() + std::min(pos.height.value() * 0.5f, 10.0f)));
    auto col = css().get_color();
    RGBColor rgb = qd.colorMode() ? RGBColor{col.red, col.green, col.blue} : RGBColor{0, 0, 0};
    uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(col.alpha * owner_->currentOpacity())), 0, 255));
    if (isOpen) {
        // Downward disclosure triangle ▾
        for (int row = 0; row < 5; ++row) {
            int gy = cy - 2 + row;
            if (gy < cb.y0 || gy >= cb.y1) continue;
            for (int dx = -(4 - row); dx <= (4 - row); ++dx) {
                int gx = cx + dx;
                if (gx >= cb.x0 && gx < cb.x1) blendPixelFast(qd, gx, gy, rgb, a);
            }
        }
    } else {
        // Rightward disclosure triangle ▸
        for (int colOff = 0; colOff < 5; ++colOff) {
            int gx = cx - 2 + colOff;
            if (gx < cb.x0 || gx >= cb.x1) continue;
            for (int dy = -(4 - colOff); dy <= (4 - colOff); ++dy) {
                int gy = cy + dy;
                if (gy >= cb.y0 && gy < cb.y1) blendPixelFast(qd, gx, gy, rgb, a);
            }
        }
    }
}

void DialogElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                         const litehtml::position* clip, const litehtml::clipping* clip_chain,
                         const std::shared_ptr<litehtml::render_item>& ri) {
    if (!isOpen) return;
    if (owner_ && !owner_->skipPaint && isModal && !owner_->modalBackdropDrawn) {
        owner_->modalBackdropDrawn = true;
        QuickDraw& qd = owner_->qd();
        ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, nullptr);
        if (qd.colorMode()) {
            for (int gy = cb.y0; gy < cb.y1; ++gy) {
                for (int gx = cb.x0; gx < cb.x1; ++gx) {
                    blendPixelFast(qd, gx, gy, {16, 24, 40}, 76);
                }
            }
        }
    }
    litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
}

void FilteredElement::draw_background(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                                      const litehtml::position* clip, const litehtml::clipping* clip_chain,
                                      const std::shared_ptr<litehtml::render_item>& ri) {
    if (owner_ && !owner_->skipPaint && ri) {
        int tdx = 0, tdy = 0;
        owner_->currentTranslate(tdx, tdy);
        litehtml::position bpos = ri->pos();
        bpos.x += x - ri->padding_left() - ri->border_left();
        bpos.y += y - ri->padding_top() - ri->border_top();
        bpos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
        bpos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
        int gxOff = owner_->qd().state().origin.h + owner_->originOffsetX + tdx;
        int gyOff = owner_->qd().state().origin.v + owner_->originOffsetY + tdy;
        ActiveClipBox cb = computeClipBox(owner_->qd(), owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
        int bx0 = std::max(cb.x0, gxOff + static_cast<int>(std::floor(bpos.x.value())));
        int by0 = std::max(cb.y0, gyOff + static_cast<int>(std::floor(bpos.y.value())));
        int bx1 = std::min(cb.x1, gxOff + static_cast<int>(std::ceil(bpos.x.value() + bpos.width.value())));
        int by1 = std::min(cb.y1, gyOff + static_cast<int>(std::ceil(bpos.y.value() + bpos.height.value())));

        if (backdropBlurPx_ >= 0.5f && bx0 < bx1 && by0 < by1) {
            applyBackdropBlurRegion(owner_->qd(), bx0, by0, bx1, by1, backdropBlurPx_);
        }
        if (blendMode_ != CssBlendMode::Normal && !owner_->opacityStack.empty() && bx0 < bx1 && by0 < by1) {
            owner_->pushBlendLayer(bx0, by0, bx1, by1, blendMode_, owner_->opacityStack.size());
        }
    }
    litehtml::html_tag::draw_background(hdc, x, y, clip, clip_chain, ri);
}

void FilteredElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                           const litehtml::position* clip, const litehtml::clipping* clip_chain,
                           const std::shared_ptr<litehtml::render_item>& ri) {
    bool hasF = (owner_ && !filter_.isIdentity());
    bool hasCp = (owner_ && clipPath_.isActive());
    if (!owner_ || owner_->skipPaint || (!hasF && !hasCp)) {
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
        return;
    }
    int tdx = 0, tdy = 0;
    owner_->currentTranslate(tdx, tdy);
    litehtml::position bpos = ri->pos();
    bpos.x += x - ri->padding_left() - ri->border_left();
    bpos.y += y - ri->padding_top() - ri->border_top();
    bpos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
    bpos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
    int gxOff = owner_->qd().state().origin.h + owner_->originOffsetX + tdx;
    int gyOff = owner_->qd().state().origin.v + owner_->originOffsetY + tdy;

    QuickDrawHtmlContainer::ActiveClipPathInst cpi;
    cpi.shape = clipPath_;
    cpi.bx = static_cast<float>(gxOff) + bpos.x.value();
    cpi.by = static_cast<float>(gyOff) + bpos.y.value();
    cpi.bw = bpos.width.value();
    cpi.bh = bpos.height.value();

    if (!owner_->opacityStack.empty()) {
        size_t depth = owner_->opacityStack.size();
        if (hasF) {
            ActiveFilter af = filter_;
            af.opacityDepth = depth;
            owner_->filterStack.push_back(af);
        }
        if (hasCp) {
            cpi.opacityDepth = depth;
            owner_->clipPathStack.push_back(cpi);
        }
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
    } else {
        if (hasF) owner_->filterStack.push_back(filter_);
        if (hasCp) owner_->clipPathStack.push_back(cpi);
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
        if (hasCp) owner_->clipPathStack.pop_back();
        if (hasF) owner_->filterStack.pop_back();
    }
}

void FilteredImageElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                                const litehtml::position* clip, const litehtml::clipping* clip_chain,
                                const std::shared_ptr<litehtml::render_item>& ri) {
    bool hasF = (owner_ && !filter_.isIdentity());
    bool hasCp = (owner_ && clipPath_.isActive());
    bool hasBm = (owner_ && blendMode_ != CssBlendMode::Normal);
    if (!owner_ || owner_->skipPaint || (!hasF && !hasCp && !hasBm)) {
        litehtml::el_image::draw(hdc, x, y, clip, clip_chain, ri);
        return;
    }
    int tdx = 0, tdy = 0;
    owner_->currentTranslate(tdx, tdy);
    litehtml::position bpos = ri->pos();
    bpos.x += x;
    bpos.y += y;
    int gxOff = owner_->qd().state().origin.h + owner_->originOffsetX + tdx;
    int gyOff = owner_->qd().state().origin.v + owner_->originOffsetY + tdy;

    QuickDrawHtmlContainer::ActiveClipPathInst cpi;
    cpi.shape = clipPath_;
    cpi.bx = static_cast<float>(gxOff) + bpos.x.value();
    cpi.by = static_cast<float>(gyOff) + bpos.y.value();
    cpi.bw = bpos.width.value();
    cpi.bh = bpos.height.value();

    bool pushedBlend = false;
    if (hasBm) {
        ActiveClipBox cb = computeClipBox(owner_->qd(), owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
        int bx0 = std::max(cb.x0, gxOff + static_cast<int>(std::floor(bpos.x.value())));
        int by0 = std::max(cb.y0, gyOff + static_cast<int>(std::floor(bpos.y.value())));
        int bx1 = std::min(cb.x1, gxOff + static_cast<int>(std::ceil(bpos.x.value() + bpos.width.value())));
        int by1 = std::min(cb.y1, gyOff + static_cast<int>(std::ceil(bpos.y.value() + bpos.height.value())));
        if (bx0 < bx1 && by0 < by1) {
            owner_->pushBlendLayer(bx0, by0, bx1, by1, blendMode_, 0);
            pushedBlend = true;
        }
    }
    if (hasF) owner_->filterStack.push_back(filter_);
    if (hasCp) owner_->clipPathStack.push_back(cpi);
    litehtml::el_image::draw(hdc, x, y, clip, clip_chain, ri);
    if (hasCp) owner_->clipPathStack.pop_back();
    if (hasF) owner_->filterStack.pop_back();
    if (pushedBlend) owner_->compositeAndPopBlendLayer();
}

IframeElement::~IframeElement() = default;

void IframeElement::draw(litehtml::uint_ptr, litehtml::pixel_t x, litehtml::pixel_t y,
                         const litehtml::position* clip, const litehtml::clipping* clip_chain,
                         const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint) return;
    if (owner_->currentOpacity() <= 0.02f || css().get_opacity() <= 0.02f ||
        css().get_visibility() != litehtml::visibility_visible) {
        return;
    }
    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    if (clip && !pos.does_intersect(clip)) return;
    int w = std::max(1, static_cast<int>(std::lround(pos.width.value())));
    int h = std::max(1, static_cast<int>(std::lround(pos.height.value())));

    QuickDraw& qd = owner_->qd();
    GrafState saved = qd.state();
    int tdx = 0, tdy = 0;
    owner_->currentTranslate(tdx, tdy);
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    int lx = owner_->originOffsetX + tdx + static_cast<int>(std::lround(pos.x.value()));
    int ly = owner_->originOffsetY + tdy + static_cast<int>(std::lround(pos.y.value()));
    int gx0 = saved.origin.h + lx;
    int gy0 = saved.origin.v + ly;
    int ix0 = std::max(cb.x0, gx0);
    int iy0 = std::max(cb.y0, gy0);
    int ix1 = std::min(cb.x1, gx0 + w);
    int iy1 = std::min(cb.y1, gy0 + h);
    if (ix0 >= ix1 || iy0 >= iy1) return;

    // Paint iframe background & border box
    litehtml::html_tag::draw_background(0, x, y, clip, clip_chain, ri);
    qd.setClipRect({static_cast<int16_t>(iy0), static_cast<int16_t>(ix0),
                    static_cast<int16_t>(iy1), static_cast<int16_t>(ix1)});
    MacRect localBox{static_cast<int16_t>(ly), static_cast<int16_t>(lx),
                     static_cast<int16_t>(ly + h), static_cast<int16_t>(lx + w)};
    if (qd.colorMode()) qd.fillRectRGB(localBox, {255, 255, 255});
    else qd.fillRect(localBox, QuickDraw::PAT_WHITE);

    static constexpr int kMaxIframeDepth = 3;
    if (!childBuilt_ && owner_->iframeDepth < kMaxIframeDepth) {
        childBuilt_ = true;
        std::string childHtml;
        std::string childBase = owner_->baseUrl;
        if (!srcdoc_.empty()) {
            childHtml = srcdoc_;
        } else if (toLowerASCII(src_).rfind("data:text/html", 0) == 0) {
            size_t comma = src_.find(',');
            if (comma != std::string::npos) {
                std::string meta = toLowerASCII(src_.substr(5, comma - 5));
                std::string payload = src_.substr(comma + 1);
                if (meta.find(";base64") != std::string::npos) {
                    auto bytes = decodeBase64(payload);
                    childHtml.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                } else {
                    childHtml = percentDecode(payload);
                }
            }
        } else if (toLowerASCII(src_) == "about:blank") {
            childHtml = "<html><body style=\"margin:0;background:#ffffff;\"></body></html>";
        } else if (toLowerASCII(src_).rfind("about:", 0) == 0) {
            childHtml = "<html><body style=\"margin:6px;font-family:Arial,sans-serif;font-size:12px;\">"
                        "<b>" + escapeHtml(src_) + "</b></body></html>";
        } else if (!src_.empty()) {
            std::string label = !title_.empty() ? title_ : src_;
            childHtml = "<html><body style=\"margin:8px;font-family:Arial,sans-serif;font-size:12px;color:#445;\">"
                        "<div>Nested frame: " + escapeHtml(label) + "</div></body></html>";
        }
        if (!childHtml.empty()) {
            childContainer_ = std::make_unique<QuickDrawHtmlContainer>(qd);
            childContainer_->iframeDepth = owner_->iframeDepth + 1;
            childContainer_->widgets = owner_->widgets;
            childContainer_->baseUrl = childBase;
            childContainer_->clientRect = {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)};
            std::string prep = preprocessModernHtml(childBase, childHtml, w);
            static const std::string kFrameCss = std::string(litehtml::master_css) + "\n" + kExtraUserAgentCSS;
            childDoc_ = litehtml::document::createFromString(prep, childContainer_.get(), kFrameCss);
            if (childDoc_) {
                childDoc_->render(litehtml::pixel_t(w));
                lastChildW_ = w;
            }
        }
    }

    if (childDoc_ && childContainer_) {
        if (std::abs(lastChildW_ - w) > 2) {
            childContainer_->clientRect = {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)};
            childDoc_->render(litehtml::pixel_t(w));
            lastChildW_ = w;
        }
        childContainer_->originOffsetX = lx;
        childContainer_->originOffsetY = ly;
        childContainer_->currentScrollY = 0;
        childContainer_->opacityStack.clear();
        childContainer_->transformStack.clear();
        childContainer_->maskStack.clear();
        childContainer_->filterStack.clear();
        childContainer_->clipPathStack.clear();
        litehtml::position childClip(0_px, 0_px, litehtml::pixel_t(w), litehtml::pixel_t(h));
        childDoc_->draw(0, 0_px, 0_px, &childClip);
    }

    // Draw outer border cleanly around the iframe
    qd.state() = saved;
    const auto& bdr = css().get_borders();
    if (bdr.is_visible()) {
        litehtml::position borderBox = pos;
        borderBox.x -= ri->padding_left() + ri->border_left();
        borderBox.y -= ri->padding_top() + ri->border_top();
        borderBox.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
        borderBox.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
        owner_->draw_borders(0, bdr, borderBox, false, clip_chain);
    }
}

void FieldsetElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                           const litehtml::position* clip, const litehtml::clipping* clip_chain,
                           const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint) return;
    // Locate first <legend> child's laid-out render box so we can paint an authentic notched top border!
    std::shared_ptr<litehtml::render_item> legendRi;
    for (const auto& ch : ri->children()) {
        if (ch && ch->src_el()) {
            const char* tn = ch->src_el()->get_tagName();
            if (tn && toLowerASCII(tn) == "legend") {
                legendRi = ch;
                break;
            }
        }
    }
    if (!legendRi) {
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
        return;
    }

    // 1. Paint background only (not full un-notched borders)
    draw_background(hdc, x, y, clip, clip_chain, ri);

    // 2. Compute border box and legend notch interval on top edge
    litehtml::position bpos = ri->pos();
    bpos.x += x - ri->padding_left() - ri->border_left();
    bpos.y += y - ri->padding_top() - ri->border_top();
    bpos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
    bpos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();

    int tdx = 0, tdy = 0;
    owner_->currentTranslate(tdx, tdy);
    ActiveClipBox cb = computeClipBox(owner_->qd(), owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    const auto& bdr = css().get_borders();
    if (!bdr.is_visible()) return;
    int gxOff = owner_->qd().state().origin.h + owner_->originOffsetX + tdx;
    int gyOff = owner_->qd().state().origin.v + owner_->originOffsetY + tdy;

    int bx0 = gxOff + static_cast<int>(std::lround(bpos.x.value()));
    int by0 = gyOff + static_cast<int>(std::lround(bpos.y.value()));
    int bx1 = gxOff + static_cast<int>(std::lround(bpos.x.value() + bpos.width.value()));
    int by1 = gyOff + static_cast<int>(std::lround(bpos.y.value() + bpos.height.value()));

    float legVpX = ri->pos().x.value() + x.value() + legendRi->pos().x.value() - legendRi->padding_left().value();
    float legW = legendRi->pos().width.value() + legendRi->padding_left().value() + legendRi->padding_right().value();
    int notchX0 = gxOff + static_cast<int>(std::floor(legVpX)) - 3;
    int notchX1 = gxOff + static_cast<int>(std::ceil(legVpX + legW)) + 3;

    auto paintBar = [&](const litehtml::css_border& b, int thickness, int x0, int y0, int x1, int y1) {
        if (thickness <= 0 || b.style == litehtml::border_style_none ||
            b.style == litehtml::border_style_hidden || b.color.alpha == 0) return;
        x0 = std::max(x0, cb.x0); y0 = std::max(y0, cb.y0);
        x1 = std::min(x1, cb.x1); y1 = std::min(y1, cb.y1);
        if (x0 >= x1 || y0 >= y1) return;
        RGBColor col = owner_->qd().colorMode() ? RGBColor{b.color.red, b.color.green, b.color.blue} : RGBColor{0, 0, 0};
        uint8_t a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(b.color.alpha * owner_->currentOpacity())), 0, 255));
        if (owner_->hasActiveFilter()) owner_->applyActiveFilters(col, a);
        for (int gy = y0; gy < y1; ++gy) {
            for (int gx = x0; gx < x1; ++gx) {
                blendPixelFast(owner_->qd(), gx, gy, col, a);
            }
        }
    };
    int tw = std::max(0, static_cast<int>(std::lround(ri->border_top().value())));
    int bw = std::max(0, static_cast<int>(std::lround(ri->border_bottom().value())));
    int lw = std::max(0, static_cast<int>(std::lround(ri->border_left().value())));
    int rw = std::max(0, static_cast<int>(std::lround(ri->border_right().value())));
    // Top border split cleanly around <legend> notch!
    paintBar(bdr.top,    tw, bx0, by0, std::min(bx1, notchX0), by0 + tw);
    paintBar(bdr.top,    tw, std::max(bx0, notchX1), by0, bx1, by0 + tw);
    paintBar(bdr.bottom, bw, bx0, by1 - bw, bx1, by1);
    paintBar(bdr.left,   lw, bx0, by0, bx0 + lw, by1);
    paintBar(bdr.right,  rw, bx1 - rw, by0, bx1, by1);
}

void ContentEditableElement::ensureTextInitialized() {
    if (textInitialized) return;
    textInitialized = true;
    if (owner_) {
        auto it = owner_->editableTexts.find(editableIdx);
        if (it != owner_->editableTexts.end()) {
            text = it->second;
            edited = true;
            collapseCursor(text.size());
            return;
        }
    }
    std::string raw;
    get_text(raw);
    std::string out;
    bool prevSpace = false;
    for (char c : raw) {
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == ' ') {
            if (!out.empty() && !prevSpace) out.push_back(' ');
            prevSpace = true;
        } else {
            out.push_back(c);
            prevSpace = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    text = std::move(out);
    collapseCursor(text.size());
}

size_t ContentEditableElement::hitTestDocPos(float docX, float docY) {
    ensureTextInitialized();
    if (text.empty()) return 0;
    auto* fh = reinterpret_cast<WebFontHandle*>(css().get_font());
    float lineH = fh ? std::max(14.0f, fh->cachedMetrics.height) : 16.0f;
    std::vector<std::pair<std::string, size_t>> lines;
    size_t i = 0;
    while (i <= text.size()) {
        size_t nl = text.find('\n', i);
        if (nl == std::string::npos) nl = text.size();
        lines.push_back({text.substr(i, nl - i), i});
        if (nl == text.size()) break;
        i = nl + 1;
    }
    if (lines.empty()) return 0;
    float baseX = (lastContentDocX > 0.0f || lastDocPos.x.value() == 0.0f) ? lastContentDocX : (lastDocPos.x.value() + 4.0f);
    float baseY = (lastContentDocY > 0.0f || lastDocPos.y.value() == 0.0f) ? lastContentDocY : (lastDocPos.y.value() + 4.0f);
    int targetLine = 0;
    if (docY <= baseY) {
        targetLine = 0;
    } else {
        targetLine = std::clamp(static_cast<int>((docY - baseY) / lineH), 0, static_cast<int>(lines.size()) - 1);
    }
    const auto& ln = lines[static_cast<size_t>(targetLine)].first;
    size_t startIdx = lines[static_cast<size_t>(targetLine)].second;
    float relX = docX - baseX;
    if (relX <= 0.0f) return startIdx;
    auto& tt = TrueTypeFonts::instance();
    float prevW = 0.0f;
    for (size_t c = 0; c < ln.size(); ++c) {
        float nextW = (fh && fh->useTrueType)
            ? tt.measureText(fh->ttSpec, ln.data(), c + 1)
            : static_cast<float>(BitmapFonts::stringWidth(fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA), ln.substr(0, c + 1)));
        if (relX < (prevW + nextW) * 0.5f) return startIdx + c;
        prevW = nextW;
    }
    return startIdx + ln.size();
}

void ContentEditableElement::draw(litehtml::uint_ptr hdc, litehtml::pixel_t x, litehtml::pixel_t y,
                                  const litehtml::position* clip, const litehtml::clipping* clip_chain,
                                  const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || !ri) return;
    ensureTextInitialized();
    litehtml::position bpos = ri->pos();
    bpos.x += x - ri->padding_left() - ri->border_left();
    bpos.y += y - ri->padding_top() - ri->border_top();
    bpos.width += ri->padding_left() + ri->padding_right() + ri->border_left() + ri->border_right();
    bpos.height += ri->padding_top() + ri->padding_bottom() + ri->border_top() + ri->border_bottom();
    lastDocPos = bpos;
    lastDocPos.y += litehtml::pixel_t(owner_->currentScrollY);
    lastContentDocX = ri->pos().x.value() + x.value();
    lastContentDocY = ri->pos().y.value() + y.value() + static_cast<float>(owner_->currentScrollY);

    if (!edited && !focused && !hasSelectionRange()) {
        litehtml::html_tag::draw(hdc, x, y, clip, clip_chain, ri);
    } else {
        draw_background(hdc, x, y, clip, clip_chain, ri);
        litehtml::borders bdr = css().get_borders();
        if (bdr.is_visible()) {
            owner_->draw_borders(hdc, bdr, bpos, false, clip_chain);
        }
        if (!owner_->skipPaint) {
            int tdx = 0, tdy = 0;
            owner_->currentTranslate(tdx, tdy);
            ActiveClipBox cb = computeClipBox(owner_->qd(), owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
            float cx = static_cast<float>(owner_->originOffsetX + tdx) + ri->pos().x.value() + x.value();
            float cy = static_cast<float>(owner_->originOffsetY + tdy) + ri->pos().y.value() + y.value();
            float cw = std::max(16.0f, ri->pos().width.value());
            float ch = std::max(16.0f, ri->pos().height.value());
            auto colW = css().get_color();
            RGBColor fg = owner_->qd().colorMode() ? RGBColor{colW.red, colW.green, colW.blue} : RGBColor{0, 0, 0};
            auto* fh = reinterpret_cast<WebFontHandle*>(css().get_font());
            float lineH = fh ? std::max(14.0f, fh->cachedMetrics.height) : 16.0f;
            float asc = fh ? fh->cachedMetrics.ascent : 12.0f;
            size_t s0 = std::min(selStart, text.size());
            size_t s1 = std::min(selEnd, text.size());
            bool hasSel = (s1 > s0);

            std::vector<std::pair<std::string, size_t>> lines;
            size_t i = 0;
            while (i <= text.size()) {
                size_t nl = text.find('\n', i);
                if (nl == std::string::npos) nl = text.size();
                lines.push_back({text.substr(i, nl - i), i});
                if (nl == text.size()) break;
                i = nl + 1;
            }

            GrafState saved = owner_->qd().state();
            int gx0 = std::max(cb.x0, saved.origin.h + static_cast<int>(std::floor(cx)));
            int gy0 = std::max(cb.y0, saved.origin.v + static_cast<int>(std::floor(cy)));
            int gx1 = std::min(cb.x1, saved.origin.h + static_cast<int>(std::ceil(cx + cw)));
            int gy1 = std::min(cb.y1, saved.origin.v + static_cast<int>(std::ceil(cy + ch)));
            if (gx0 < gx1 && gy0 < gy1) {
                owner_->qd().setClipRect({static_cast<int16_t>(gy0), static_cast<int16_t>(gx0),
                                          static_cast<int16_t>(gy1), static_cast<int16_t>(gx1)});
                auto& tt = TrueTypeFonts::instance();
                auto measurePrefix = [&](const std::string& ln, size_t count) -> float {
                    if (count == 0) return 0.0f;
                    return (fh && fh->useTrueType)
                        ? tt.measureText(fh->ttSpec, ln.data(), count)
                        : static_cast<float>(BitmapFonts::stringWidth(fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA), ln.substr(0, count)));
                };
                for (size_t li = 0; li < lines.size(); ++li) {
                    const std::string& ln = lines[li].first;
                    size_t lnStart = lines[li].second;
                    size_t lnEnd = lnStart + ln.size();
                    float ly = cy + static_cast<float>(li) * lineH;

                    MacRect monoSelRect{0, 0, 0, 0};
                    if (hasSel && s0 < lnEnd && s1 > lnStart) {
                        size_t hs = std::max(s0, lnStart) - lnStart;
                        size_t he = std::min(s1, lnEnd) - lnStart;
                        float hx0 = cx + measurePrefix(ln, hs);
                        float hx1 = cx + measurePrefix(ln, he);
                        if (hx1 > hx0) {
                            monoSelRect = {static_cast<int16_t>(std::floor(ly)), static_cast<int16_t>(std::floor(hx0)),
                                           static_cast<int16_t>(std::ceil(ly + lineH)), static_cast<int16_t>(std::ceil(hx1))};
                            if (owner_->qd().colorMode()) {
                                owner_->qd().fillRectRGB(monoSelRect, focused ? RGBColor{176, 210, 255} : RGBColor{212, 222, 238});
                            }
                        }
                    }

                    if (!ln.empty()) {
                        if (fh && fh->useTrueType) {
                            tt.drawText(owner_->qd(), fh->ttSpec, ln.data(), ln.size(), cx, ly + asc, fg, 255);
                        } else {
                            owner_->qd().state().txFont = fh ? fh->bmpFontId : static_cast<int16_t>(FONT_GENEVA);
                            owner_->qd().state().txFace = fh ? fh->bmpStyle : static_cast<uint8_t>(STYLE_PLAIN);
                            owner_->qd().state().txMode = srcOr;
                            owner_->qd().setForeColor(fg);
                            owner_->qd().drawStringAt(static_cast<int16_t>(std::lround(cx)),
                                                      static_cast<int16_t>(std::lround(ly + BitmapFonts::fontAscent(owner_->qd().state().txFont))), ln);
                        }
                        if (hasSel && !owner_->qd().colorMode() && !monoSelRect.empty()) {
                            owner_->qd().invertRect(monoSelRect);
                        }
                        if (owner_->textRuns.size() < 4096) {
                            QuickDrawHtmlContainer::RenderedTextRun rr;
                            rr.text = ln;
                            rr.vpX = ri->pos().x.value() + x.value();
                            rr.vpY = ri->pos().y.value() + y.value() + static_cast<float>(li) * lineH;
                            rr.docX = rr.vpX;
                            rr.docY = rr.vpY + static_cast<float>(owner_->currentScrollY);
                            rr.width = measurePrefix(ln, ln.size());
                            rr.height = lineH;
                            rr.useTrueType = (fh && fh->useTrueType);
                            if (fh) { rr.ttSpec = fh->ttSpec; rr.bmpFontId = fh->bmpFontId; rr.bmpStyle = fh->bmpStyle; }
                            owner_->textRuns.push_back(std::move(rr));
                        }
                    }
                    if (focused && !hasSel && cursor >= lnStart && cursor <= lnEnd) {
                        size_t colOff = cursor - lnStart;
                        float caretOff = measurePrefix(ln, colOff);
                        int cgx = saved.origin.h + static_cast<int>(std::lround(cx + caretOff));
                        int cgy0 = saved.origin.v + static_cast<int>(std::lround(ly));
                        int cgy1 = std::min(gy1, cgy0 + static_cast<int>(std::lround(lineH)));
                        for (int py = std::max(gy0, cgy0); py < cgy1; ++py) {
                            if (cgx >= gx0 && cgx < gx1) blendPixelFast(owner_->qd(), cgx, py, {26, 115, 232}, 255);
                        }
                    }
                }
            }
            owner_->qd().state() = saved;
        }
    }

    if (focused && !owner_->skipPaint) {
        int tdx = 0, tdy = 0;
        owner_->currentTranslate(tdx, tdy);
        ActiveClipBox cb = computeClipBox(owner_->qd(), owner_->originOffsetX + tdx, owner_->originOffsetY + tdy, clip_chain);
        int gxOff = owner_->qd().state().origin.h + owner_->originOffsetX + tdx;
        int gyOff = owner_->qd().state().origin.v + owner_->originOffsetY + tdy;
        int rx0 = gxOff + static_cast<int>(std::lround(bpos.x.value())) - 1;
        int ry0 = gyOff + static_cast<int>(std::lround(bpos.y.value())) - 1;
        int rx1 = gxOff + static_cast<int>(std::lround(bpos.x.value() + bpos.width.value())) + 1;
        int ry1 = gyOff + static_cast<int>(std::lround(bpos.y.value() + bpos.height.value())) + 1;
        RGBColor fcol = owner_->qd().colorMode() ? RGBColor{26, 115, 232} : RGBColor{0, 0, 0};
        for (int gx = std::max(cb.x0, rx0); gx < std::min(cb.x1, rx1); ++gx) {
            if (ry0 >= cb.y0 && ry0 < cb.y1) blendPixelFast(owner_->qd(), gx, ry0, fcol, 255);
            if (ry1 - 1 >= cb.y0 && ry1 - 1 < cb.y1) blendPixelFast(owner_->qd(), gx, ry1 - 1, fcol, 255);
        }
        for (int gy = std::max(cb.y0, ry0); gy < std::min(cb.y1, ry1); ++gy) {
            if (rx0 >= cb.x0 && rx0 < cb.x1) blendPixelFast(owner_->qd(), rx0, gy, fcol, 255);
            if (rx1 - 1 >= cb.x0 && rx1 - 1 < cb.x1) blendPixelFast(owner_->qd(), rx1 - 1, gy, fcol, 255);
        }
    }
}

// =========================================================================
// MediaElement (<video> / <audio>) Implementation + Live ffmpeg Decoding
// =========================================================================

void MediaElement::ensureSourcesParsed() {
    if (sourcesParsed) return;
    sourcesParsed = true;

    std::string bestUrl = mediaUrl;
    int bestScore = bestUrl.empty() ? -1 : 50;

    auto scoreSource = [](const std::string& url, const std::string& type) -> int {
        std::string lu = toLowerASCII(url);
        std::string lt = toLowerASCII(type);
        if (lu.find(".mpd") != std::string::npos || lt.find("dash+xml") != std::string::npos) return 5;
        if (lu.find(".mp4") != std::string::npos || lt.find("video/mp4") != std::string::npos) return 100;
        if (lu.find(".webm") != std::string::npos || lt.find("video/webm") != std::string::npos) return 95;
        if (lu.find(".mov") != std::string::npos || lt.find("quicktime") != std::string::npos) return 90;
        if (lu.find(".ogv") != std::string::npos || lu.find(".ogg") != std::string::npos || lt.find("ogg") != std::string::npos) return 85;
        if (lu.find(".mp3") != std::string::npos || lt.find("audio/mpeg") != std::string::npos) return 95;
        if (lu.find(".wav") != std::string::npos || lt.find("audio/wav") != std::string::npos) return 90;
        if (lu.find(".m3u8") != std::string::npos || lt.find("mpegurl") != std::string::npos) return 70;
        return 40;
    };

    for (const auto& ch : children()) {
        if (!ch) continue;
        const char* tn = ch->get_tagName();
        if (tn && toLowerASCII(tn) == "source") {
            const char* s = ch->get_attr("src");
            const char* t = ch->get_attr("type");
            if (s && *s) {
                int sc = scoreSource(s, t ? t : "");
                if (sc > bestScore) {
                    bestScore = sc;
                    bestUrl = s;
                }
            }
        }
    }

    if (owner_) {
        if (!bestUrl.empty()) mediaUrl = HttpClient::resolveUrl(owner_->baseUrl, bestUrl);
        if (!posterUrl.empty()) {
            posterUrl = HttpClient::resolveUrl(owner_->baseUrl, posterUrl);
            posterImgId = owner_->load_image(posterUrl, owner_->baseUrl, true);
        }
    }
}

// =========================================================================
// 3-Tier Zero-Bloat Cross-Platform Media Engine (No Bundled FFmpeg!)
//   Tier A (Win64): Native Windows Media Foundation via LoadLibraryA
//   Tier B (ALL platforms, incl. Real Classic Mac): Pure-C++ RIFF AVI
//           (MJPEG + PCM), WAV PCM, Raw/Multipart MJPEG, and Animated GIF
//   Tier C (Linux/macOS): Optional runtime-detected PATH `ffmpeg` fallback
// =========================================================================

namespace media_dec {

static uint16_t readLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

static uint32_t readLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static void convertPcmToStereo44100(const uint8_t* raw, size_t len,
                                    int channels, int sampleRate, int bitsPerSample, int formatTag,
                                    std::vector<int16_t>& outStereo) {
    if (!raw || len == 0 || channels <= 0 || channels > 8 || sampleRate < 4000 || sampleRate > 192000) return;
    int bytesPerSample = bitsPerSample / 8;
    if (bytesPerSample <= 0 || bytesPerSample > 4) return;
    size_t frameSize = static_cast<size_t>(channels * bytesPerSample);
    size_t srcFrames = len / frameSize;
    if (srcFrames == 0) return;

    auto readSample = [&](size_t frameIdx, int ch) -> int16_t {
        const uint8_t* p = raw + frameIdx * frameSize + static_cast<size_t>(ch * bytesPerSample);
        if (formatTag == 3 && bitsPerSample == 32) {
            float fv = 0.0f;
            std::memcpy(&fv, p, 4);
            return static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(fv * 32767.0f)), -32768, 32767));
        }
        if (bitsPerSample == 8) {
            return static_cast<int16_t>((static_cast<int>(p[0]) - 128) << 8);
        }
        if (bitsPerSample == 16) {
            return static_cast<int16_t>(readLE16(p));
        }
        if (bitsPerSample == 24) {
            int32_t v = static_cast<int32_t>(p[0]) | (static_cast<int32_t>(p[1]) << 8) |
                        (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
            return static_cast<int16_t>(v >> 8);
        }
        if (bitsPerSample == 32) {
            int32_t v = static_cast<int32_t>(readLE32(p));
            return static_cast<int16_t>(v >> 16);
        }
        return 0;
    };

    constexpr double kDstRate = 44100.0;
    size_t dstFrames = static_cast<size_t>(std::llround(static_cast<double>(srcFrames) * kDstRate / static_cast<double>(sampleRate)));
    dstFrames = std::min<size_t>(dstFrames, 44100u * 180u); // Cap at 3 min in RAM
    if (dstFrames == 0) return;

    size_t prevSize = outStereo.size();
    outStereo.resize(prevSize + dstFrames * 2u);
    int16_t* dst = outStereo.data() + prevSize;
    double step = static_cast<double>(sampleRate) / kDstRate;
    for (size_t i = 0; i < dstFrames; ++i) {
        double srcPos = static_cast<double>(i) * step;
        size_t i0 = std::min(srcFrames - 1, static_cast<size_t>(srcPos));
        size_t i1 = std::min(srcFrames - 1, i0 + 1);
        double frac = srcPos - static_cast<double>(i0);
        int16_t l0 = readSample(i0, 0), l1 = readSample(i1, 0);
        int16_t r0 = (channels >= 2) ? readSample(i0, 1) : l0;
        int16_t r1 = (channels >= 2) ? readSample(i1, 1) : l1;
        dst[i * 2 + 0] = static_cast<int16_t>(std::lround(l0 + (l1 - l0) * frac));
        dst[i * 2 + 1] = static_cast<int16_t>(std::lround(r0 + (r1 - r0) * frac));
    }
}

static bool parseWavPcm(const uint8_t* data, size_t len, std::vector<int16_t>& outStereo, double& outDurationSec) {
    if (!data || len < 44) return false;
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) return false;
    int fmtTag = 1, channels = 0, sampleRate = 0, bitsPerSample = 0;
    bool haveFmt = false;
    outStereo.clear();
    size_t pos = 12;
    while (pos + 8 <= len) {
        uint32_t ckSize = readLE32(data + pos + 4);
        size_t payload = pos + 8;
        if (payload > len) break;
        size_t avail = std::min<size_t>(ckSize, len - payload);
        if (std::memcmp(data + pos, "fmt ", 4) == 0 && avail >= 16) {
            fmtTag        = readLE16(data + payload + 0);
            channels      = readLE16(data + payload + 2);
            sampleRate    = static_cast<int>(readLE32(data + payload + 4));
            bitsPerSample = readLE16(data + payload + 14);
            haveFmt = (fmtTag == 1 || fmtTag == 3) && channels > 0 && sampleRate > 0 && bitsPerSample >= 8;
        } else if (std::memcmp(data + pos, "data", 4) == 0 && haveFmt && avail > 0) {
            convertPcmToStereo44100(data + payload, avail, channels, sampleRate, bitsPerSample, fmtTag, outStereo);
        }
        size_t advance = 8u + static_cast<size_t>(ckSize) + (ckSize & 1u);
        if (advance == 0 || pos + advance <= pos) break;
        pos += advance;
    }
    if (outStereo.empty()) return false;
    outDurationSec = static_cast<double>(outStereo.size() / 2u) / 44100.0;
    return true;
}

static bool parseAviMjpegPcm(const std::vector<uint8_t>& bytes,
                             std::vector<MediaElement::BuiltInVideoFrame>& outFrames,
                             std::vector<int16_t>& outStereoPcm,
                             double& outDurationSec) {
    const uint8_t* d = bytes.data();
    size_t n = bytes.size();
    if (n < 64 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "AVI ", 4) != 0) return false;

    double fps = 15.0;
    int audFmt = 1, audCh = 0, audRate = 0, audBits = 0;
    bool haveAudFmt = false;
    std::string curStreamType;
    outFrames.clear();
    outStereoPcm.clear();

    std::function<void(size_t, size_t, int)> walkChunks;
    walkChunks = [&](size_t start, size_t end, int depth) {
        if (depth > 8) return;
        size_t pos = start;
        while (pos + 8 <= end) {
            const uint8_t* id = d + pos;
            uint32_t ckSize = readLE32(d + pos + 4);
            size_t payload = pos + 8;
            if (payload > end) break;
            size_t avail = std::min<size_t>(ckSize, end - payload);

            if (std::memcmp(id, "LIST", 4) == 0 && avail >= 4) {
                walkChunks(payload + 4, payload + avail, depth + 1);
            } else if (std::memcmp(id, "avih", 4) == 0 && avail >= 4) {
                uint32_t usecPerFrame = readLE32(d + payload);
                if (usecPerFrame >= 10000 && usecPerFrame <= 2000000) {
                    fps = 1000000.0 / static_cast<double>(usecPerFrame);
                }
            } else if (std::memcmp(id, "strh", 4) == 0 && avail >= 28) {
                curStreamType.assign(reinterpret_cast<const char*>(d + payload), 4);
                if (curStreamType == "vids") {
                    uint32_t scale = readLE32(d + payload + 20);
                    uint32_t rate  = readLE32(d + payload + 24);
                    if (scale > 0 && rate > 0) {
                        double sfps = static_cast<double>(rate) / static_cast<double>(scale);
                        if (sfps >= 1.0 && sfps <= 120.0) fps = sfps;
                    }
                }
            } else if (std::memcmp(id, "strf", 4) == 0 && curStreamType == "auds" && avail >= 16) {
                audFmt  = readLE16(d + payload + 0);
                audCh   = readLE16(d + payload + 2);
                audRate = static_cast<int>(readLE32(d + payload + 4));
                audBits = readLE16(d + payload + 14);
                haveAudFmt = (audFmt == 1 || audFmt == 3) && audCh > 0 && audRate > 0 && audBits >= 8;
            } else if (avail > 0 && ((id[2] == 'd' && (id[3] == 'c' || id[3] == 'b')))) {
                // Video frame chunk (MJPEG / PNG / BMP)
                if (outFrames.size() < 600) {
                    MediaElement::BuiltInVideoFrame vf;
                    vf.offset = payload;
                    vf.size = avail;
                    vf.delayMs = std::clamp(static_cast<int>(std::lround(1000.0 / fps)), 16, 1000);
                    outFrames.push_back(std::move(vf));
                }
            } else if (avail > 0 && id[2] == 'w' && id[3] == 'b' && haveAudFmt) {
                // Audio PCM chunk
                convertPcmToStereo44100(d + payload, avail, audCh, audRate, audBits, audFmt, outStereoPcm);
            }

            size_t advance = 8u + static_cast<size_t>(ckSize) + (ckSize & 1u);
            if (advance == 0 || pos + advance <= pos) break;
            pos += advance;
        }
    };

    walkChunks(12, n, 0);
    if (outFrames.empty() && outStereoPcm.empty()) return false;
    double vidDur = static_cast<double>(outFrames.size()) / std::max(1.0, fps);
    double audDur = static_cast<double>(outStereoPcm.size() / 2u) / 44100.0;
    outDurationSec = std::max(vidDur, audDur);
    return true;
}

static bool parseRawMjpeg(const std::vector<uint8_t>& bytes,
                          std::vector<MediaElement::BuiltInVideoFrame>& outFrames,
                          double& outDurationSec) {
    const uint8_t* d = bytes.data();
    size_t n = bytes.size();
    outFrames.clear();
    size_t i = 0;
    while (i + 4 < n && outFrames.size() < 300) {
        if (d[i] == 0xFF && d[i + 1] == 0xD8 && d[i + 2] == 0xFF) {
            size_t start = i;
            i += 3;
            size_t end = n;
            while (i + 1 < n) {
                if (d[i] == 0xFF && d[i + 1] == 0xD9) { end = i + 2; i = end; break; }
                ++i;
            }
            if (end > start + 16) {
                MediaElement::BuiltInVideoFrame vf;
                vf.offset = start;
                vf.size = end - start;
                vf.delayMs = 67; // 15 fps default
                outFrames.push_back(std::move(vf));
            }
        } else {
            ++i;
        }
    }
    if (outFrames.empty()) return false;
    outDurationSec = static_cast<double>(outFrames.size()) * 0.067;
    return true;
}

static bool parseAnimatedGifVideo(const std::vector<uint8_t>& bytes,
                                  std::vector<MediaElement::BuiltInVideoFrame>& outFrames,
                                  double& outDurationSec) {
    if (bytes.size() < 6 ||
        (std::memcmp(bytes.data(), "GIF87a", 6) != 0 && std::memcmp(bytes.data(), "GIF89a", 6) != 0)) {
        return false;
    }
    int* delays = nullptr;
    int w = 0, h = 0, z = 0, comp = 0;
    unsigned char* raw = stbi_load_gif_from_memory(bytes.data(), static_cast<int>(bytes.size()), &delays, &w, &h, &z, &comp, 4);
    if (!raw || w <= 0 || h <= 0 || z <= 0) {
        if (delays) stbi_image_free(delays);
        if (raw) stbi_image_free(raw);
        return false;
    }
    outFrames.clear();
    int maxF = std::min(z, 120);
    size_t stride = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    int totalMs = 0;
    for (int fi = 0; fi < maxF; ++fi) {
        MediaElement::BuiltInVideoFrame vf;
        vf.isPredecoded = true;
        vf.delayMs = std::clamp((delays && delays[fi] > 0) ? delays[fi] : 100, 20, 5000);
        downscaleRgbaIfLarge(raw + static_cast<size_t>(fi) * stride, w, h, vf.predecoded);
        vf.predecoded.ready = true;
        totalMs += vf.delayMs;
        outFrames.push_back(std::move(vf));
    }
    if (delays) stbi_image_free(delays);
    stbi_image_free(raw);
    outDurationSec = static_cast<double>(totalMs) / 1000.0;
    return !outFrames.empty();
}

static bool loadMediaPayload(const std::string& url, std::vector<uint8_t>& outBytes, std::string& outContentType) {
    outBytes.clear();
    outContentType.clear();
    if (url.rfind("blob:", 0) == 0) {
        return lookupBlobObjectUrl(url, outBytes, outContentType) && !outBytes.empty();
    }
    if (url.rfind("data:", 0) == 0) {
        size_t comma = url.find(',');
        if (comma == std::string::npos) return false;
        std::string meta = toLowerASCII(url.substr(5, comma - 5));
        size_t semi = meta.find(';');
        outContentType = (semi == std::string::npos) ? meta : meta.substr(0, semi);
        std::string payload = url.substr(comma + 1);
        if (meta.find(";base64") != std::string::npos) {
            outBytes = decodeBase64(payload);
        } else {
            std::string dec = percentDecode(payload);
            outBytes.assign(dec.begin(), dec.end());
        }
        return !outBytes.empty();
    }
    if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) {
        HttpResponse resp = HttpClient::get(url, 15);
        if (!resp.ok || resp.body.empty()) return false;
        outContentType = resp.contentType;
        outBytes = std::move(resp.body);
        return true;
    }
    return false;
}

#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS)
static bool isLikelyBuiltInMediaUrl(const std::string& url) {
    if (url.rfind("data:", 0) == 0) return true;
    std::string lu = toLowerASCII(url);
    size_t q = lu.find_first_of("?#");
    if (q != std::string::npos) lu.resize(q);
    auto endsWith = [&](const char* ext) {
        size_t el = std::strlen(ext);
        return lu.size() >= el && lu.compare(lu.size() - el, el, ext) == 0;
    };
    return endsWith(".avi") || endsWith(".wav") || endsWith(".gif") || endsWith(".mjpg") || endsWith(".mjpeg");
}
#endif

#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS) && !defined(_WIN32)
static bool hasSystemFfmpeg() {
    static int cached = -1;
    if (cached >= 0) return cached == 1;
    const char* pathEnv = std::getenv("PATH");
    if (pathEnv) {
        std::string p(pathEnv);
        size_t i = 0;
        while (i <= p.size()) {
            size_t col = p.find(':', i);
            std::string dir = (col == std::string::npos) ? p.substr(i) : p.substr(i, col - i);
            if (!dir.empty()) {
                std::string cand = dir + "/ffmpeg";
                if (::access(cand.c_str(), X_OK) == 0) { cached = 1; return true; }
            }
            if (col == std::string::npos) break;
            i = col + 1;
        }
    }
    cached = 0;
    return false;
}
#endif

#if defined(_WIN32)
// Dynamic Windows Media Foundation loader (ZERO extra link libraries, works on MinGW-w64 & MSVC!)
struct DynMediaFoundation {
    using PFN_CoInitializeEx = HRESULT (WINAPI *)(LPVOID, DWORD);
    using PFN_CoUninitialize = void (WINAPI *)(void);
    using PFN_PropVariantClear = HRESULT (WINAPI *)(PROPVARIANT*);
    using PFN_MFStartup  = HRESULT (WINAPI *)(ULONG, DWORD);
    using PFN_MFShutdown = HRESULT (WINAPI *)(void);
    using PFN_MFCreateMediaType = HRESULT (WINAPI *)(IMFMediaType**);
    using PFN_MFCreateAttributes = HRESULT (WINAPI *)(IMFAttributes**, UINT32);
    using PFN_MFCreateSourceReaderFromURL = HRESULT (WINAPI *)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

    sync::mutex mu;
    HMODULE hOle32 = nullptr;
    HMODULE hMfPlat = nullptr;
    HMODULE hMfReadWrite = nullptr;
    PFN_CoInitializeEx coInitEx = nullptr;
    PFN_CoUninitialize coUninit = nullptr;
    PFN_PropVariantClear propVariantClear = nullptr;
    PFN_MFStartup startup = nullptr;
    PFN_MFShutdown shutdown = nullptr;
    PFN_MFCreateMediaType createMediaType = nullptr;
    PFN_MFCreateAttributes createAttributes = nullptr;
    PFN_MFCreateSourceReaderFromURL createReaderFromURL = nullptr;
    bool tried = false;
    bool ready = false;

    bool load() {
        sync::lock_guard<sync::mutex> lk(mu);
        if (tried) return ready;
        tried = true;
        hOle32 = LoadLibraryA("ole32.dll");
        hMfPlat = LoadLibraryA("mfplat.dll");
        hMfReadWrite = LoadLibraryA("mfreadwrite.dll");
        if (!hOle32 || !hMfPlat || !hMfReadWrite) return false;
        coInitEx = reinterpret_cast<PFN_CoInitializeEx>(reinterpret_cast<void*>(GetProcAddress(hOle32, "CoInitializeEx")));
        coUninit = reinterpret_cast<PFN_CoUninitialize>(reinterpret_cast<void*>(GetProcAddress(hOle32, "CoUninitialize")));
        propVariantClear = reinterpret_cast<PFN_PropVariantClear>(reinterpret_cast<void*>(GetProcAddress(hOle32, "PropVariantClear")));
        startup = reinterpret_cast<PFN_MFStartup>(reinterpret_cast<void*>(GetProcAddress(hMfPlat, "MFStartup")));
        shutdown = reinterpret_cast<PFN_MFShutdown>(reinterpret_cast<void*>(GetProcAddress(hMfPlat, "MFShutdown")));
        createMediaType = reinterpret_cast<PFN_MFCreateMediaType>(reinterpret_cast<void*>(GetProcAddress(hMfPlat, "MFCreateMediaType")));
        createAttributes = reinterpret_cast<PFN_MFCreateAttributes>(reinterpret_cast<void*>(GetProcAddress(hMfPlat, "MFCreateAttributes")));
        createReaderFromURL = reinterpret_cast<PFN_MFCreateSourceReaderFromURL>(reinterpret_cast<void*>(GetProcAddress(hMfReadWrite, "MFCreateSourceReaderFromURL")));
        if (!coInitEx || !coUninit || !startup || !createMediaType || !createAttributes || !createReaderFromURL) return false;
        ready = true;
        return true;
    }
};

static DynMediaFoundation gWinMF;

static bool runWinMediaFoundationPlayback(MediaElement* elem, const std::string& url, double seekSec,
                                          bool isAudioOnly,
                                          std::function<void(const int16_t*, size_t, int, int)>* audioCbPtr) {
    if (!gWinMF.load()) return false;

    static const GUID kMT_MajorType = {0x48eba18e, 0xf8c9, 0x4687, {0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f}};
    static const GUID kMT_SubType   = {0xf7e34c9a, 0x42e8, 0x4714, {0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5}};
    static const GUID kMT_FrameSize = {0x1652c33d, 0xd6b2, 0x4012, {0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d}};
    static const GUID kMT_DefStride = {0x644b4e48, 0x1e02, 0x4516, {0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6}};
    static const GUID kMT_AudCh     = {0x37e48bf5, 0x645e, 0x4c5b, {0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a}};
    static const GUID kMT_AudRate   = {0x5faeeae7, 0x0290, 0x4c31, {0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba}};
    static const GUID kMT_AudBits   = {0xf2deb57f, 0x40fa, 0x4764, {0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69}};
    static const GUID kMedia_Video  = {0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
    static const GUID kMedia_Audio  = {0x73647561, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
    static const GUID kFmt_RGB32    = {0x00000016, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
    static const GUID kFmt_PCM      = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
    static const GUID kPD_Duration  = {0x6c990d33, 0xbb8e, 0x477a, {0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a}};
    static const GUID kEnableVidProc = {0xfb394f3d, 0xccf1, 0x42ee, {0xbb, 0xb3, 0xf9, 0xb8, 0x45, 0xd5, 0x68, 0x1d}};

    HRESULT hrCom = gWinMF.coInitEx(nullptr, COINIT_MULTITHREADED);
    bool didCom = SUCCEEDED(hrCom);
    if (FAILED(gWinMF.startup(MF_VERSION, MFSTARTUP_NOSOCKET))) {
        if (didCom) gWinMF.coUninit();
        return false;
    }

    IMFAttributes* attrs = nullptr;
    if (SUCCEEDED(gWinMF.createAttributes(&attrs, 1)) && attrs) {
        attrs->SetUINT32(kEnableVidProc, 1);
    }

    auto toWide = [](const std::string& utf8) -> std::wstring {
        int wl = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
        std::wstring ws(static_cast<size_t>(std::max(1, wl)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, ws.data(), wl);
        return ws;
    };

    auto ensureLocalCacheFile = [&]() -> bool {
        if (!elem->cachedMediaFile.empty()) {
            DWORD fa = GetFileAttributesA(elem->cachedMediaFile.c_str());
            if (fa != INVALID_FILE_ATTRIBUTES) return true;
            elem->cachedMediaFile.clear();
        }
        std::vector<uint8_t> fetched;
        std::string ct;
        if (!loadMediaPayload(url, fetched, ct) || fetched.empty() || fetched.size() > 64u * 1024u * 1024u) {
            return false;
        }
        char tmpDir[MAX_PATH] = {};
        DWORD tdLen = GetTempPathA(MAX_PATH, tmpDir);
        if (tdLen == 0 || tdLen >= MAX_PATH) return false;
        static std::atomic<uint32_t> sTmpSeq{1};
        std::string ext = ".mp4";
        std::string lct = toLowerASCII(ct);
        std::string lu = toLowerASCII(url);
        if (lct.find("mpeg") != std::string::npos || lu.find(".mp3") != std::string::npos) ext = ".mp3";
        else if (lct.find("wav") != std::string::npos || lu.find(".wav") != std::string::npos) ext = ".wav";
        else if (lct.find("m4a") != std::string::npos || lu.find(".m4a") != std::string::npos) ext = ".m4a";
        else if (lct.find("quicktime") != std::string::npos || lu.find(".mov") != std::string::npos) ext = ".mov";
        else if (lct.find("webm") != std::string::npos || lu.find(".webm") != std::string::npos) ext = ".webm";
        std::string path = std::string(tmpDir) + "macweb_mf_" +
                           std::to_string(GetCurrentProcessId()) + "_" +
                           std::to_string(sTmpSeq.fetch_add(1)) + ext;
        FILE* tf = std::fopen(path.c_str(), "wb");
        if (!tf) return false;
        size_t written = std::fwrite(fetched.data(), 1, fetched.size(), tf);
        std::fclose(tf);
        if (written != fetched.size()) {
            DeleteFileA(path.c_str());
            return false;
        }
        elem->cachedMediaFile = std::move(path);
        return true;
    };

    bool usingLocalFile = false;
    auto openAndConfigureReader = [&](bool forceLocal, IMFSourceReader*& outReader,
                                      bool& outHasVideo, int& outVidW, int& outVidH, int32_t& outVidStride,
                                      bool& outHasAudio) -> bool {
        outReader = nullptr;
        outHasVideo = false; outVidW = 0; outVidH = 0; outVidStride = 0; outHasAudio = false;
        HRESULT hrOpen = E_FAIL;
        if (!forceLocal && !elem->cachedMediaFile.empty()) {
            DWORD fa = GetFileAttributesA(elem->cachedMediaFile.c_str());
            if (fa != INVALID_FILE_ATTRIBUTES) {
                std::wstring tw = toWide(elem->cachedMediaFile);
                hrOpen = gWinMF.createReaderFromURL(tw.c_str(), attrs, &outReader);
                if (SUCCEEDED(hrOpen) && outReader) usingLocalFile = true;
            }
        }
        if ((FAILED(hrOpen) || !outReader) && !forceLocal && url.rfind("blob:", 0) != 0) {
            std::wstring wu = toWide(url);
            hrOpen = gWinMF.createReaderFromURL(wu.c_str(), attrs, &outReader);
            if (SUCCEEDED(hrOpen) && outReader) usingLocalFile = false;
        }
        if ((FAILED(hrOpen) || !outReader) && !elem->stopFlag.load()) {
            if (ensureLocalCacheFile()) {
                std::wstring tw = toWide(elem->cachedMediaFile);
                hrOpen = gWinMF.createReaderFromURL(tw.c_str(), attrs, &outReader);
                if (SUCCEEDED(hrOpen) && outReader) usingLocalFile = true;
            }
        }
        if (FAILED(hrOpen) || !outReader) return false;

        // Query real presentation duration from Media Foundation!
        PROPVARIANT pvDur{};
        if (SUCCEEDED(outReader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), kPD_Duration, &pvDur))) {
            if (pvDur.vt == VT_UI8 && pvDur.uhVal.QuadPart > 0) {
                elem->durationSec = static_cast<double>(pvDur.uhVal.QuadPart) / 10000000.0;
                if (usingLocalFile) elem->bufferedSec = elem->durationSec;
            }
            if (gWinMF.propVariantClear) gWinMF.propVariantClear(&pvDur);
        }

        if (!isAudioOnly) {
            IMFMediaType* vType = nullptr;
            if (SUCCEEDED(gWinMF.createMediaType(&vType)) && vType) {
                vType->SetGUID(kMT_MajorType, kMedia_Video);
                vType->SetGUID(kMT_SubType, kFmt_RGB32);
                if (SUCCEEDED(outReader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, vType))) {
                    IMFMediaType* curV = nullptr;
                    if (SUCCEEDED(outReader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &curV)) && curV) {
                        UINT64 fsz = 0;
                        if (SUCCEEDED(curV->GetUINT64(kMT_FrameSize, &fsz))) {
                            outVidW = static_cast<int>(fsz >> 32);
                            outVidH = static_cast<int>(fsz & 0xFFFFFFFFu);
                        }
                        UINT32 stVal = 0;
                        if (SUCCEEDED(curV->GetUINT32(kMT_DefStride, &stVal))) {
                            outVidStride = static_cast<int32_t>(stVal);
                        } else {
                            outVidStride = outVidW * 4;
                        }
                        curV->Release();
                    }
                    outHasVideo = (outVidW > 0 && outVidH > 0);
                }
                vType->Release();
            }
        }

        if (audioCbPtr || isAudioOnly) {
            IMFMediaType* aType = nullptr;
            if (SUCCEEDED(gWinMF.createMediaType(&aType)) && aType) {
                aType->SetGUID(kMT_MajorType, kMedia_Audio);
                aType->SetGUID(kMT_SubType, kFmt_PCM);
                aType->SetUINT32(kMT_AudCh, 2);
                aType->SetUINT32(kMT_AudRate, 44100);
                aType->SetUINT32(kMT_AudBits, 16);
                if (SUCCEEDED(outReader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, aType))) {
                    outHasAudio = true;
                }
                aType->Release();
            }
        }

        if (!outHasVideo && !outHasAudio) {
            outReader->Release();
            outReader = nullptr;
            return false;
        }
        return true;
    };

    IMFSourceReader* reader = nullptr;
    bool hasVideo = false, hasAudio = false;
    int vidW = 0, vidH = 0;
    int32_t vidStride = 0;
    if (!openAndConfigureReader(false, reader, hasVideo, vidW, vidH, vidStride, hasAudio)) {
        if (attrs) attrs->Release();
        if (gWinMF.shutdown) gWinMF.shutdown();
        if (didCom) gWinMF.coUninit();
        return false;
    }

    elem->codecEverWorked = true;
    double safeSeek = elem->clampSeekSec(seekSec);
    if (safeSeek > 0.05) {
        PROPVARIANT pvPos{};
        pvPos.vt = VT_I8;
        pvPos.hVal.QuadPart = static_cast<LONGLONG>(safeSeek * 10000000.0);
        HRESULT hrSeek = reader->SetCurrentPosition(GUID_NULL, pvPos);
        if (FAILED(hrSeek) && !usingLocalFile && !elem->stopFlag.load()) {
            // Seeking past the unbuffered HTTP window: cache locally once & reopen so any scrub succeeds!
            reader->Release();
            reader = nullptr;
            if (openAndConfigureReader(true, reader, hasVideo, vidW, vidH, vidStride, hasAudio)) {
                safeSeek = elem->clampSeekSec(safeSeek);
                pvPos.hVal.QuadPart = static_cast<LONGLONG>(safeSeek * 10000000.0);
                hrSeek = reader->SetCurrentPosition(GUID_NULL, pvPos);
            } else {
                // Reopen remote stream at 0.0 rather than wedging!
                if (!openAndConfigureReader(false, reader, hasVideo, vidW, vidH, vidStride, hasAudio)) {
                    if (attrs) attrs->Release();
                    if (gWinMF.shutdown) gWinMF.shutdown();
                    if (didCom) gWinMF.coUninit();
                    return true;
                }
                safeSeek = 0.0;
                hrSeek = S_OK;
            }
        }
        if (FAILED(hrSeek)) {
            // Non-seekable stream fallback: reset cleanly to 0.0 instead of failing!
            pvPos.hVal.QuadPart = 0;
            reader->SetCurrentPosition(GUID_NULL, pvPos);
            safeSeek = 0.0;
        }
        elem->currentTimeMs.store(static_cast<uint32_t>(safeSeek * 1000.0));
    }
    if (attrs) { attrs->Release(); attrs = nullptr; }

    auto wallStart = std::chrono::steady_clock::now();
    LONGLONG firstPts = -1;
    bool gotAnySample = false;

    while (!elem->stopFlag.load()) {
        DWORD streamIdx = 0, flags = 0;
        LONGLONG pts = 0;
        IMFSample* sample = nullptr;
        DWORD reqStream = hasVideo ? static_cast<DWORD>(MF_SOURCE_READER_ANY_STREAM)
                                   : static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        HRESULT hr = reader->ReadSample(reqStream, 0, &streamIdx, &flags, &pts, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            if (sample) sample->Release();
            if (!gotAnySample && safeSeek > 0.05 && !elem->stopFlag.load()) {
                // Seek landed past stream buffer/EOF: recover cleanly to start instead of wedging!
                PROPVARIANT pvZero{};
                pvZero.vt = VT_I8;
                pvZero.hVal.QuadPart = 0;
                if (SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, pvZero))) {
                    safeSeek = 0.0;
                    firstPts = -1;
                    wallStart = std::chrono::steady_clock::now();
                    elem->currentTimeMs.store(0);
                    continue;
                }
            }
            break;
        }
        if (!sample) continue;
        gotAnySample = true;
        if (firstPts < 0) firstPts = pts;
        double ptsSec = static_cast<double>(std::max<LONGLONG>(0, pts)) / 10000000.0;
        if (ptsSec > elem->bufferedSec) elem->bufferedSec = ptsSec;

        IMFMediaBuffer* buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
            BYTE* ptr = nullptr;
            DWORD curLen = 0;
            if (SUCCEEDED(buf->Lock(&ptr, nullptr, &curLen)) && ptr && curLen > 0) {
                // Detect whether this sample belongs to video or audio by querying current media type major type
                GUID maj = GUID_NULL;
                IMFMediaType* stMt = nullptr;
                if (SUCCEEDED(reader->GetCurrentMediaType(streamIdx, &stMt)) && stMt) {
                    stMt->GetGUID(kMT_MajorType, &maj);
                    stMt->Release();
                }
                if (hasVideo && std::memcmp(&maj, &kMedia_Video, sizeof(GUID)) == 0 && vidW > 0 && vidH > 0) {
                    int absStride = (vidStride < 0) ? -vidStride : (vidStride > 0 ? vidStride : vidW * 4);
                    bool flipY = (vidStride < 0);
                    if (static_cast<DWORD>(absStride * vidH) <= curLen) {
                        std::vector<uint8_t> rgba(static_cast<size_t>(vidW * vidH) * 4u);
                        for (int y = 0; y < vidH; ++y) {
                            const uint8_t* srcRow = ptr + static_cast<size_t>((flipY ? (vidH - 1 - y) : y) * absStride);
                            uint8_t* dstRow = rgba.data() + static_cast<size_t>(y * vidW) * 4u;
                            for (int x = 0; x < vidW; ++x) {
                                dstRow[x * 4 + 0] = srcRow[x * 4 + 2]; // R
                                dstRow[x * 4 + 1] = srcRow[x * 4 + 1]; // G
                                dstRow[x * 4 + 2] = srcRow[x * 4 + 0]; // B
                                dstRow[x * 4 + 3] = 255;
                            }
                        }
                        DecodedImage scaled;
                        downscaleRgbaIfLarge(rgba.data(), vidW, vidH, scaled);
                        {
                            sync::lock_guard<sync::mutex> lk(elem->frameMutex);
                            elem->liveFrame = std::move(scaled);
                            elem->liveFrame.ready = true;
                            elem->statusNote.clear();
                        }
                        elem->currentTimeMs.store(static_cast<uint32_t>(std::max<LONGLONG>(0, pts / 10000)));
                        elem->frameDirty.store(true);
                    }
                } else if (hasAudio && std::memcmp(&maj, &kMedia_Audio, sizeof(GUID)) == 0) {
                    size_t sampleCount = curLen / sizeof(int16_t);
                    if (sampleCount > 0 && !elem->muted && audioCbPtr && *audioCbPtr) {
                        float vol = std::clamp(elem->volume, 0.0f, 1.0f);
                        if (vol >= 0.99f) {
                            (*audioCbPtr)(reinterpret_cast<const int16_t*>(ptr), sampleCount, 44100, 2);
                        } else if (vol > 0.001f) {
                            const auto* srcPcm = reinterpret_cast<const int16_t*>(ptr);
                            std::vector<int16_t> scaled(sampleCount);
                            for (size_t si = 0; si < sampleCount; ++si) {
                                scaled[si] = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(srcPcm[si] * vol)), -32768, 32767));
                            }
                            (*audioCbPtr)(scaled.data(), sampleCount, 44100, 2);
                        }
                    }
                    if (!hasVideo) {
                        elem->currentTimeMs.store(static_cast<uint32_t>(std::max<LONGLONG>(0, pts / 10000)));
                        elem->frameDirty.store(true);
                    }
                }
                buf->Unlock();
            }
            buf->Release();
        }
        sample->Release();

        // Pace cleanly to presentation timestamps
        double relSec = static_cast<double>(pts - firstPts) / 10000000.0;
        if (relSec > 0.0) {
            auto target = wallStart + std::chrono::milliseconds(static_cast<int64_t>(relSec * 1000.0));
            auto now = std::chrono::steady_clock::now();
            if (target > now && !elem->stopFlag.load()) {
                auto waitDur = std::chrono::duration_cast<std::chrono::milliseconds>(target - now);
                if (waitDur.count() > 60) waitDur = std::chrono::milliseconds(60);
                if (waitDur.count() > 0) std::this_thread::sleep_for(waitDur);
            }
        }
    }

    if (!elem->stopFlag.load()) {
        elem->ended.store(true);
    }
    reader->Release();
    if (gWinMF.shutdown) gWinMF.shutdown();
    if (didCom) gWinMF.coUninit();
    return true;
}
#endif

} // namespace media_dec

void MediaElement::stopPlayback() {
    stopFlag.store(true);
    playing.store(false);
    builtinActive = false;
#if !defined(MACWEB_NO_THREADS) && !defined(MACWEB_REAL_MACOS)
    if (videoThread.joinable()) videoThread.join();
    if (audioThread.joinable()) audioThread.join();
#endif
}

void MediaElement::togglePlayback() {
    if (playing.load()) {
        stopPlayback();
    } else {
        startPlayback(static_cast<double>(currentTimeMs.load()) / 1000.0);
    }
}

bool MediaElement::tickBuiltinPlayback() {
    if (!builtinActive || !playing.load() || stopFlag.load()) return false;
    auto now = std::chrono::steady_clock::now();
    double elapsed = builtinSeekBase + std::chrono::duration<double>(now - builtinStartWall).count();
    uint32_t newMs = static_cast<uint32_t>(std::max(0.0, elapsed) * 1000.0);
    bool changed = false;

    // 1. Feed synchronized stereo 44.1kHz PCM audio chunks into onAudioPcm
    auto* audioCbPtr = owner_ ? owner_->onAudioPcmRef : nullptr;
    if (!builtinPcm.empty() && audioCbPtr && *audioCbPtr) {
        size_t targetSamples = static_cast<size_t>(std::max(0.0, elapsed) * 44100.0) * 2u;
        targetSamples = std::min(targetSamples, builtinPcm.size());
        if (builtinPcmPos == 0 && targetSamples == 0) {
            // Prime first audio buffer immediately on start so playback starts with zero latency
            targetSamples = std::min<size_t>(2048u, builtinPcm.size());
        }
        while (builtinPcmPos < targetSamples) {
            size_t chunk = std::min<size_t>(4096u, targetSamples - builtinPcmPos);
            if (!muted) {
                float vol = std::clamp(volume, 0.0f, 1.0f);
                if (vol >= 0.99f) {
                    (*audioCbPtr)(builtinPcm.data() + builtinPcmPos, chunk, 44100, 2);
                } else if (vol > 0.001f) {
                    std::vector<int16_t> scaled(chunk);
                    for (size_t si = 0; si < chunk; ++si) {
                        scaled[si] = static_cast<int16_t>(std::clamp(static_cast<int>(std::lround(builtinPcm[builtinPcmPos + si] * vol)), -32768, 32767));
                    }
                    (*audioCbPtr)(scaled.data(), chunk, 44100, 2);
                }
            }
            builtinPcmPos += chunk;
        }
    }

    // 2. Advance video frame based on accumulated per-frame delays
    if (!builtinFrames.empty()) {
        int totalMs = 0;
        for (const auto& f : builtinFrames) totalMs += std::max(16, f.delayMs);
        int curPosMs = (totalMs > 0) ? (static_cast<int>(newMs) % totalMs) : 0;
        int acc = 0;
        int wantIdx = 0;
        for (int fi = 0; fi < static_cast<int>(builtinFrames.size()); ++fi) {
            acc += std::max(16, builtinFrames[static_cast<size_t>(fi)].delayMs);
            if (curPosMs < acc) { wantIdx = fi; break; }
        }
        if (wantIdx != builtinCurFrame) {
            const auto& vf = builtinFrames[static_cast<size_t>(wantIdx)];
            DecodedImage decoded;
            bool ok = false;
            if (vf.isPredecoded && vf.predecoded.ready) {
                decoded = vf.predecoded;
                ok = true;
            } else if (vf.offset + vf.size <= builtinRaw.size() && vf.size > 0) {
                ok = decodeImageBytes(builtinRaw.data() + vf.offset, vf.size, decoded);
            }
            if (ok) {
                sync::lock_guard<sync::mutex> lk(frameMutex);
                liveFrame = std::move(decoded);
                liveFrame.ready = true;
                statusNote.clear();
            }
            builtinCurFrame = wantIdx;
            changed = true;
        }
    }

    if (currentTimeMs.exchange(newMs) != newMs && isAudio_) {
        changed = true;
    }

    if (durationSec > 0.05 && elapsed >= durationSec) {
        if (loopAttr) {
            builtinSeekBase = 0.0;
            builtinStartWall = now;
            builtinPcmPos = 0;
            builtinCurFrame = -1;
        } else {
            builtinActive = false;
            playing.store(false);
            ended.store(true);
            currentTimeMs.store(static_cast<uint32_t>(durationSec * 1000.0));
            changed = true;
        }
    }
    return changed;
}

bool MediaElement::initBuiltinFromBytes(std::vector<uint8_t>&& payload, double seekSec) {
    if (payload.empty()) return false;
    std::vector<BuiltInVideoFrame> frames;
    std::vector<int16_t> pcm;
    double dur = 0.0;
    bool ok = false;
    if (media_dec::parseAviMjpegPcm(payload, frames, pcm, dur)) {
        ok = true;
    } else if (media_dec::parseWavPcm(payload.data(), payload.size(), pcm, dur)) {
        ok = true;
    } else if (!isAudio_ && media_dec::parseAnimatedGifVideo(payload, frames, dur)) {
        ok = true;
    } else if (!isAudio_ && media_dec::parseRawMjpeg(payload, frames, dur)) {
        ok = true;
    }
    if (!ok) return false;
    builtinRaw = std::move(payload);
    builtinFrames = std::move(frames);
    builtinPcm = std::move(pcm);
    if (dur > 0.01) {
        durationSec = dur;
        bufferedSec = dur;
    }
    codecEverWorked = true;
    double clamped = clampSeekSec(seekSec);
    builtinSeekBase = clamped;
    builtinPcmPos = std::min(builtinPcm.size(), static_cast<size_t>(clamped * 44100.0) * 2u);
    builtinStartWall = std::chrono::steady_clock::now();
    builtinCurFrame = -1;
    builtinLoaded = true;
    builtinActive = true;
    {
        sync::lock_guard<sync::mutex> lk(frameMutex);
        statusNote = isAudio_ ? "Playing WAV" : "";
    }
    tickBuiltinPlayback();
    frameDirty.store(true);
    return true;
}

void MediaElement::startPlayback(double seekSec) {
    ensureSourcesParsed();
    stopPlayback();

    std::string playUrl = mediaUrl;
    std::string ytUrl = ytWatchUrl;
    if (playUrl.empty() && ytUrl.empty()) {
        statusNote = "No playable media source";
        return;
    }

    seekSec = clampSeekSec(seekSec);
    stopFlag.store(false);
    ended.store(false);
    endedDispatchedForJs = false;
    playing.store(true);
    currentTimeMs.store(static_cast<uint32_t>(std::max(0.0, seekSec) * 1000.0));
    statusNote = "Buffering...";

    // Fast path: already loaded into built-in decoder (instant seek / resume on ALL platforms!)
    if (builtinLoaded && (!builtinFrames.empty() || !builtinPcm.empty())) {
        double clamped = clampSeekSec(seekSec);
        builtinSeekBase = clamped;
        builtinPcmPos = std::min(builtinPcm.size(), static_cast<size_t>(clamped * 44100.0) * 2u);
        builtinStartWall = std::chrono::steady_clock::now();
        builtinCurFrame = -1;
        builtinActive = true;
        {
            sync::lock_guard<sync::mutex> lk(frameMutex);
            statusNote = isAudio_ ? "Playing WAV" : "";
        }
        tickBuiltinPlayback();
        frameDirty.store(true);
        return;
    }

    // Tier B Synchronous Fast Path for data: URIs (and MACWEB_NO_THREADS / Classic Mac builds!)
#if defined(MACWEB_NO_THREADS) || defined(MACWEB_REAL_MACOS)
    {
        std::vector<uint8_t> bytes;
        std::string ct;
        if (media_dec::loadMediaPayload(playUrl, bytes, ct) && initBuiltinFromBytes(std::move(bytes), seekSec)) {
            return;
        }
        if (!codecEverWorked) {
            statusNote = "Unsupported media format (AVI-MJPEG/WAV/GIF supported)";
        }
        playing.store(false);
        return;
    }
#else
    bool isInlineOrBlob = (playUrl.rfind("data:", 0) == 0 || playUrl.rfind("blob:", 0) == 0);
    if (isInlineOrBlob) {
        std::vector<uint8_t> bytes;
        std::string ct;
        if (media_dec::loadMediaPayload(playUrl, bytes, ct) && initBuiltinFromBytes(std::move(bytes), seekSec)) {
            return;
        }
#if !defined(_WIN32)
        if (!codecEverWorked) statusNote = "Unsupported inline media format";
        playing.store(false);
        return;
#endif
    }

    int targetW = std::clamp(attrWidth > 0 ? attrWidth : 640, 160, 720);
    int targetH = std::clamp(attrHeight > 0 ? attrHeight : 360, 90, 400);
    targetW &= ~1;
    targetH &= ~1;
    bool isAudioOnly = isAudio_;
    auto* audioCbPtr = owner_ ? owner_->onAudioPcmRef : nullptr;

#if defined(_WIN32)
    // Tier A (Windows): Built-in decoder for AVI/WAV/GIF, then Native Windows Media Foundation (mfplat.dll + mfreadwrite.dll)
    videoThread = std::thread([this, playUrl, seekSec, isAudioOnly, audioCbPtr]() {
        if (media_dec::isLikelyBuiltInMediaUrl(playUrl)) {
            std::vector<uint8_t> bytes;
            std::string ct;
            if (media_dec::loadMediaPayload(playUrl, bytes, ct) && initBuiltinFromBytes(std::move(bytes), seekSec)) {
                return;
            }
        }
        if (media_dec::runWinMediaFoundationPlayback(this, playUrl, seekSec, isAudioOnly, audioCbPtr)) {
            playing.store(false);
            frameDirty.store(true);
            return;
        }
        // Final Windows fallback: try built-in decoder on fetched payload
        std::vector<uint8_t> bytes;
        std::string ct;
        if (media_dec::loadMediaPayload(playUrl, bytes, ct) && initBuiltinFromBytes(std::move(bytes), seekSec)) {
            return;
        }
        {
            sync::lock_guard<sync::mutex> lk(frameMutex);
            if (!codecEverWorked) {
                statusNote = "Codec unavailable on host";
            } else {
                statusNote.clear();
            }
        }
        playing.store(false);
        frameDirty.store(true);
    });
#else
    // Tier C (Linux/macOS): Built-in decoder for AVI/WAV/GIF or when ffmpeg absent; optional runtime PATH ffmpeg for H.264/VP9/MP3!
    if (media_dec::isLikelyBuiltInMediaUrl(playUrl) || !media_dec::hasSystemFfmpeg()) {
        videoThread = std::thread([this, playUrl, seekSec]() {
            std::vector<uint8_t> bytes;
            std::string ct;
            if (media_dec::loadMediaPayload(playUrl, bytes, ct) && initBuiltinFromBytes(std::move(bytes), seekSec)) {
                return;
            }
            {
                sync::lock_guard<sync::mutex> lk(frameMutex);
                if (!codecEverWorked) {
                    statusNote = media_dec::hasSystemFfmpeg() ? "Media decode failed" : "Install ffmpeg for MP4/WebM (AVI/WAV/GIF built-in)";
                } else {
                    statusNote.clear();
                }
            }
            playing.store(false);
            frameDirty.store(true);
        });
        return;
    }

    videoThread = std::thread([this, playUrl, ytUrl, seekSec, targetW, targetH, isAudioOnly]() {
        std::string resolvedStream = playUrl;
        if (resolvedStream.empty() && !ytUrl.empty()) {
            std::string cmd = "yt-dlp --no-warnings -g -f 'best[height<=480]/best' " + shellSingleQuote(ytUrl) + " 2>/dev/null";
            FILE* yp = popen(cmd.c_str(), "r");
            if (yp) {
                char line[2048] = {};
                if (std::fgets(line, sizeof(line), yp)) {
                    resolvedStream = trimASCII(line);
                }
                pclose(yp);
            }
            if (resolvedStream.empty()) {
                sync::lock_guard<sync::mutex> lk(frameMutex);
                statusNote = "Stream unavailable without sign-in";
                playing.store(false);
                frameDirty.store(true);
                return;
            }
        }

        if (durationSec <= 0.1) {
            std::string pcmd = "ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 " +
                               shellSingleQuote(resolvedStream) + " 2>/dev/null";
            FILE* pp = popen(pcmd.c_str(), "r");
            if (pp) {
                char buf[128] = {};
                if (std::fgets(buf, sizeof(buf), pp)) {
                    double d = std::atof(buf);
                    if (d > 0.0 && d < 86400.0) durationSec = d;
                }
                pclose(pp);
            }
        }

        if (isAudioOnly) {
            {
                sync::lock_guard<sync::mutex> lk(frameMutex);
                statusNote = "Playing audio";
                frameDirty.store(true);
            }
            auto t0 = std::chrono::steady_clock::now();
            while (!stopFlag.load()) {
                double el = seekSec + std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                currentTimeMs.store(static_cast<uint32_t>(std::max(0.0, el) * 1000.0));
                frameDirty.store(true);
                if (durationSec > 0.5 && el >= durationSec) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            playing.store(false);
            return;
        }

        constexpr int kFps = 15;
        char seekArg[64] = {};
        if (seekSec > 0.1) std::snprintf(seekArg, sizeof(seekArg), "-ss %.2f ", seekSec);
        char vfArg[160];
        std::snprintf(vfArg, sizeof(vfArg),
                      "fps=%d,scale=%d:%d:force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black",
                      kFps, targetW, targetH, targetW, targetH);

        std::string cmd = "ffmpeg -nostdin -loglevel error " + std::string(seekArg) +
                          "-user_agent " + shellSingleQuote(HttpClient::userAgent()) + " " +
                          "-i " + shellSingleQuote(resolvedStream) + " " +
                          "-an -vf " + shellSingleQuote(vfArg) + " " +
                          "-f rawvideo -pix_fmt rgb24 - 2>/dev/null";

        FILE* fp = popen(cmd.c_str(), "r");
        if (!fp) {
            sync::lock_guard<sync::mutex> lk(frameMutex);
            statusNote = "ffmpeg failed to start";
            playing.store(false);
            frameDirty.store(true);
            return;
        }

        const size_t frameBytes = static_cast<size_t>(targetW) * targetH * 3;
        std::vector<uint8_t> rgb(frameBytes);
        std::vector<uint8_t> rgba(static_cast<size_t>(targetW) * targetH * 4);
        int frameCount = 0;
        auto startTime = std::chrono::steady_clock::now();

        while (!stopFlag.load()) {
            size_t got = 0;
            while (got < frameBytes && !stopFlag.load()) {
                size_t n = std::fread(rgb.data() + got, 1, frameBytes - got, fp);
                if (n == 0) break;
                got += n;
            }
            if (got < frameBytes) break;

            for (int i = 0, n = targetW * targetH; i < n; ++i) {
                rgba[i * 4 + 0] = rgb[i * 3 + 0];
                rgba[i * 4 + 1] = rgb[i * 3 + 1];
                rgba[i * 4 + 2] = rgb[i * 3 + 2];
                rgba[i * 4 + 3] = 255;
            }

            {
                sync::lock_guard<sync::mutex> lk(frameMutex);
                liveFrame.width = targetW;
                liveFrame.height = targetH;
                liveFrame.rgba = rgba;
                liveFrame.ready = true;
                statusNote.clear();
            }
            ++frameCount;
            double pts = seekSec + static_cast<double>(frameCount) / static_cast<double>(kFps);
            currentTimeMs.store(static_cast<uint32_t>(std::max(0.0, pts) * 1000.0));
            frameDirty.store(true);

            auto targetTime = startTime + std::chrono::milliseconds((frameCount * 1000) / kFps);
            auto now = std::chrono::steady_clock::now();
            if (targetTime > now && !stopFlag.load()) {
                auto waitDur = std::chrono::duration_cast<std::chrono::milliseconds>(targetTime - now);
                if (waitDur.count() > 80) waitDur = std::chrono::milliseconds(80);
                if (waitDur.count() > 0) std::this_thread::sleep_for(waitDur);
            }
        }

        pclose(fp);
        playing.store(false);
        frameDirty.store(true);
    });

    if (audioCbPtr && *audioCbPtr && !playUrl.empty()) {
        audioThread = std::thread([this, playUrl, seekSec, audioCbPtr]() {
            char seekArg[64] = {};
            if (seekSec > 0.1) std::snprintf(seekArg, sizeof(seekArg), "-ss %.2f ", seekSec);
            std::string acmd = "ffmpeg -nostdin -loglevel error " + std::string(seekArg) +
                               "-user_agent " + shellSingleQuote(HttpClient::userAgent()) + " " +
                               "-i " + shellSingleQuote(playUrl) + " " +
                               "-vn -ac 2 -ar 44100 -f s16le - 2>/dev/null";
            FILE* ap = popen(acmd.c_str(), "r");
            if (!ap) return;
            std::vector<int16_t> pcm(4096);
            while (!stopFlag.load()) {
                size_t got = std::fread(pcm.data(), sizeof(int16_t), pcm.size(), ap);
                if (got == 0) break;
                if (!muted && audioCbPtr && *audioCbPtr) {
                    (*audioCbPtr)(pcm.data(), got, 44100, 2);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(35));
            }
            pclose(ap);
        });
    }
#endif
#endif
}

void MediaElement::draw(litehtml::uint_ptr, litehtml::pixel_t x, litehtml::pixel_t y,
                        const litehtml::position* clip, const litehtml::clipping* clip_chain,
                        const std::shared_ptr<litehtml::render_item>& ri) {
    if (!owner_ || owner_->skipPaint) return;
    ensureSourcesParsed();

    litehtml::position pos = ri->pos();
    pos.x += x;
    pos.y += y;
    lastDocPos = pos;
    lastDocPos.y += litehtml::pixel_t(owner_->currentScrollY);
    if (clip && !pos.does_intersect(clip)) return;
    int w = static_cast<int>(std::lround(pos.width.value()));
    int h = static_cast<int>(std::lround(pos.height.value()));
    if (w <= 0 || h <= 0) return;

    QuickDraw& qd = owner_->qd();
    GrafState saved = qd.state();
    ActiveClipBox cb = computeClipBox(qd, owner_->originOffsetX, owner_->originOffsetY, clip_chain);
    if (cb.x0 >= cb.x1 || cb.y0 >= cb.y1) return;

    int gx0 = saved.origin.h + owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value()));
    int gy0 = saved.origin.v + owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value()));
    int lx0 = owner_->originOffsetX + static_cast<int>(std::lround(pos.x.value()));
    int ly0 = owner_->originOffsetY + static_cast<int>(std::lround(pos.y.value()));

    auto& tt = TrueTypeFonts::instance();
    bool isPlaying = playing.load();
    double curT = static_cast<double>(currentTimeMs.load()) / 1000.0;
    double durT = durationSec;

    if (isAudio_) {
        // Chromium-style pill <audio> player bar
        litehtml::background_layer pill;
        pill.border_box = pill.clip_box = pill.origin_box = pos;
        litehtml::pixel_t rad(static_cast<float>(h) * 0.5f);
        pill.border_radius.top_left_x = pill.border_radius.top_left_y =
        pill.border_radius.top_right_x = pill.border_radius.top_right_y =
        pill.border_radius.bottom_left_x = pill.border_radius.bottom_left_y =
        pill.border_radius.bottom_right_x = pill.border_radius.bottom_right_y = rad;
        owner_->draw_solid_fill(0, pill, litehtml::web_color(241, 243, 244, 255), clip_chain);

        // Play / Pause icon on left
        int px = gx0 + 18, py = gy0 + h / 2;
        if (isPlaying) {
            for (int dy = -6; dy <= 6; ++dy) {
                for (int dx = -4; dx <= -2; ++dx) blendPixelFast(qd, px + dx, py + dy, {32, 33, 36}, 255);
                for (int dx = 2; dx <= 4; ++dx)   blendPixelFast(qd, px + dx, py + dy, {32, 33, 36}, 255);
            }
        } else {
            for (int dy = -6; dy <= 6; ++dy) {
                int span = (6 - std::abs(dy)) * 10 / 6;
                for (int dx = 0; dx <= span; ++dx) blendPixelFast(qd, px - 3 + dx, py + dy, {32, 33, 36}, 255);
            }
        }

        // Timestamp + Scrubber + Mute speaker icon
        std::string ts = formatTimestamp(curT) + " / " + formatTimestamp(std::max(durT, curT));
        if (tt.available()) {
            qd.setClipRect({static_cast<int16_t>(cb.y0), static_cast<int16_t>(cb.x0),
                            static_cast<int16_t>(cb.y1), static_cast<int16_t>(cb.x1)});
            tt.drawText(qd, {TTFontFamily::Sans, 12.0f, false, false}, ts.data(), ts.size(),
                        static_cast<float>(lx0 + 34), static_cast<float>(ly0 + h / 2 + 4), {32, 33, 36}, 255);
        } else {
            qd.state().txFont = FONT_GENEVA;
            qd.state().txFace = STYLE_PLAIN;
            qd.state().txMode = srcOr;
            qd.setForeColor({32, 33, 36});
            qd.drawStringAt(static_cast<int16_t>(lx0 + 34), static_cast<int16_t>(ly0 + h / 2 + 4), ts);
        }
        int barX0 = gx0 + 114, barX1 = gx0 + w - 36, barY = gy0 + h / 2;
        if (barX1 > barX0 + 16) {
            for (int bx = barX0; bx < barX1; ++bx) {
                for (int by = barY - 2; by <= barY + 1; ++by) {
                    if (bx >= cb.x0 && bx < cb.x1 && by >= cb.y0 && by < cb.y1)
                        blendPixelFast(qd, bx, by, {189, 193, 198}, 255);
                }
            }
            float frac = (durT > 0.05) ? static_cast<float>(std::clamp(curT / durT, 0.0, 1.0)) : 0.0f;
            int fillX = barX0 + static_cast<int>(frac * (barX1 - barX0));
            for (int bx = barX0; bx < fillX; ++bx) {
                for (int by = barY - 2; by <= barY + 1; ++by) {
                    if (bx >= cb.x0 && bx < cb.x1 && by >= cb.y0 && by < cb.y1)
                        blendPixelFast(qd, bx, by, {26, 115, 232}, 255);
                }
            }
            // Scrubber knob
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    if (dx * dx + dy * dy <= 16) {
                        int px2 = fillX + dx, py2 = barY + dy;
                        if (px2 >= cb.x0 && px2 < cb.x1 && py2 >= cb.y0 && py2 < cb.y1)
                            blendPixelFast(qd, px2, py2, {26, 115, 232}, 255);
                    }
                }
            }
        }
        // Right-side Mute / Speaker icon button
        if (w >= 140) {
            int mx = gx0 + w - 20, my = gy0 + h / 2;
            RGBColor spkCol = muted ? RGBColor{180, 36, 36} : RGBColor{48, 52, 60};
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -5; dx <= -2; ++dx)
                    if (mx + dx >= cb.x0 && mx + dx < cb.x1 && my + dy >= cb.y0 && my + dy < cb.y1)
                        blendPixelFast(qd, mx + dx, my + dy, spkCol, 255);
            for (int dy = -5; dy <= 5; ++dy)
                for (int dx = -1; dx <= 2; ++dx)
                    if (std::abs(dy) <= 2 + (dx + 1) && mx + dx >= cb.x0 && mx + dx < cb.x1 && my + dy >= cb.y0 && my + dy < cb.y1)
                        blendPixelFast(qd, mx + dx, my + dy, spkCol, 255);
            if (muted) {
                for (int d = -5; d <= 5; ++d) {
                    int px2 = mx + d, py2 = my + d;
                    if (px2 >= cb.x0 && px2 < cb.x1 && py2 >= cb.y0 && py2 < cb.y1)
                        blendPixelFast(qd, px2, py2, {210, 28, 28}, 255);
                }
            } else {
                for (int dy = -3; dy <= 3; ++dy) {
                    int px2 = mx + 5, py2 = my + dy;
                    if (px2 >= cb.x0 && px2 < cb.x1 && py2 >= cb.y0 && py2 < cb.y1)
                        blendPixelFast(qd, px2, py2, spkCol, 255);
                }
            }
        }
        qd.state() = saved;
        return;
    }

    // 1. Video black backdrop
    litehtml::background_layer bgL;
    bgL.border_box = bgL.clip_box = bgL.origin_box = pos;
    owner_->draw_solid_fill(0, bgL, litehtml::web_color(15, 15, 15, 255), clip_chain);

    // 2. Render live decoded ffmpeg video frame OR poster image!
    DecodedImage frameSnap;
    bool hasLiveFrame = false;
    std::string note;
    {
        sync::lock_guard<sync::mutex> lk(frameMutex);
        if (liveFrame.ready && !liveFrame.rgba.empty()) {
            frameSnap = liveFrame;
            hasLiveFrame = true;
        }
        note = statusNote;
    }

    if (hasLiveFrame) {
        blitRgbaBilinear(qd, frameSnap, gx0, gy0, w, h, cb, nullptr, nullptr, 1.0f);
    } else if (posterImgId != 0) {
        std::shared_ptr<const DecodedImage> posterSnap;
        {
            sync::lock_guard<sync::mutex> lk(owner_->imgMutex);
            auto itU = owner_->imgIdToUrl.find(posterImgId);
            if (itU != owner_->imgIdToUrl.end()) {
                auto itI = owner_->imgCache.find(itU->second);
                if (itI != owner_->imgCache.end() && itI->second && itI->second->ready) posterSnap = itI->second;
            }
        }
        if (posterSnap && posterSnap->ready && posterSnap->width > 0 && posterSnap->height > 0) {
            // Aspect-ratio preserving fit inside video frame
            float scale = std::min(static_cast<float>(w) / posterSnap->width, static_cast<float>(h) / posterSnap->height);
            int dw = std::max(1, static_cast<int>(std::lround(posterSnap->width * scale)));
            int dh = std::max(1, static_cast<int>(std::lround(posterSnap->height * scale)));
            int dx = gx0 + (w - dw) / 2;
            int dy = gy0 + (h - dh) / 2;
            blitRgbaBilinear(qd, *posterSnap, dx, dy, dw, dh, cb, nullptr, nullptr, 1.0f);
        }
    }

    // 3. Centered Chromium / Wikimedia circular Play overlay when paused
    if (!isPlaying && w >= 90 && h >= 60) {
        float cx = static_cast<float>(gx0) + w * 0.5f;
        float cy = static_cast<float>(gy0) + h * 0.5f;
        float rad = std::clamp(std::min(w, h) * 0.08f, 18.0f, 34.0f);
        int ix0 = std::max(cb.x0, static_cast<int>(std::floor(cx - rad - 1)));
        int ix1 = std::min(cb.x1, static_cast<int>(std::ceil(cx + rad + 1)));
        int iy0 = std::max(cb.y0, static_cast<int>(std::floor(cy - rad - 1)));
        int iy1 = std::min(cb.y1, static_cast<int>(std::ceil(cy + rad + 1)));
        for (int py = iy0; py < iy1; ++py) {
            for (int px = ix0; px < ix1; ++px) {
                float d = std::hypot(static_cast<float>(px) + 0.5f - cx, static_cast<float>(py) + 0.5f - cy) - rad;
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                if (cov > 0.01f) {
                    blendPixelFast(qd, px, py, {20, 20, 24}, static_cast<uint8_t>(std::lround(cov * 204.0f)));
                }
            }
        }
        // Crisp white play triangle
        int triR = std::max(6, static_cast<int>(rad * 0.38f));
        int tcx = static_cast<int>(std::lround(cx)) - triR / 2 + 2;
        int tcy = static_cast<int>(std::lround(cy));
        for (int dy = -triR; dy <= triR; ++dy) {
            int span = ((triR - std::abs(dy)) * triR * 17) / (triR * 10);
            for (int dx = 0; dx <= span; ++dx) {
                int px = tcx + dx, py = tcy + dy;
                if (px >= cb.x0 && px < cb.x1 && py >= cb.y0 && py < cb.y1)
                    blendPixelFast(qd, px, py, {255, 255, 255}, 255);
            }
        }
    }

    // 4. Bottom Chromium-style dark gradient player control bar
    if (w >= 120 && h >= 80) {
        int barH = 36;
        int by0 = gy0 + h - barH;
        for (int py = std::max(cb.y0, by0); py < std::min(cb.y1, gy0 + h); ++py) {
            float t = static_cast<float>(py - by0) / static_cast<float>(barH);
            uint8_t a = static_cast<uint8_t>(std::lround(t * 195.0f));
            for (int px = std::max(cb.x0, gx0); px < std::min(cb.x1, gx0 + w); ++px) {
                blendPixelFast(qd, px, py, {0, 0, 0}, a);
            }
        }

        // Bottom-left Play/Pause mini icon
        int ipx = gx0 + 18, ipy = gy0 + h - 14;
        if (isPlaying) {
            for (int dy = -5; dy <= 5; ++dy) {
                for (int dx = -4; dx <= -2; ++dx) if (ipx + dx >= cb.x0 && ipx + dx < cb.x1 && ipy + dy >= cb.y0 && ipy + dy < cb.y1) blendPixelFast(qd, ipx + dx, ipy + dy, {255, 255, 255}, 255);
                for (int dx = 2; dx <= 4; ++dx)   if (ipx + dx >= cb.x0 && ipx + dx < cb.x1 && ipy + dy >= cb.y0 && ipy + dy < cb.y1) blendPixelFast(qd, ipx + dx, ipy + dy, {255, 255, 255}, 255);
            }
        } else {
            for (int dy = -5; dy <= 5; ++dy) {
                int span = (5 - std::abs(dy)) * 9 / 5;
                for (int dx = 0; dx <= span; ++dx) {
                    int px = ipx - 3 + dx, py = ipy + dy;
                    if (px >= cb.x0 && px < cb.x1 && py >= cb.y0 && py < cb.y1) blendPixelFast(qd, px, py, {255, 255, 255}, 255);
                }
            }
        }

        // Scrubber bar across top of control strip
        int sx0 = gx0 + 12, sx1 = gx0 + w - 12, sy = gy0 + h - 29;
        if (sx1 > sx0 + 20) {
            float frac = (durT > 0.5) ? static_cast<float>(std::clamp(curT / durT, 0.0, 1.0)) : (isPlaying ? 0.15f : 0.0f);
            int fillX = sx0 + static_cast<int>(frac * (sx1 - sx0));
            for (int px = std::max(cb.x0, sx0); px < std::min(cb.x1, sx1); ++px) {
                RGBColor barC = (px <= fillX) ? RGBColor{255, 42, 42} : RGBColor{255, 255, 255};
                uint8_t barA  = (px <= fillX) ? 245 : 95;
                for (int py = sy; py < sy + 3; ++py) {
                    if (py >= cb.y0 && py < cb.y1) blendPixelFast(qd, px, py, barC, barA);
                }
            }
            // Scrubber circular thumb
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    if (dx * dx + dy * dy <= 16) {
                        int px = fillX + dx, py = sy + 1 + dy;
                        if (px >= cb.x0 && px < cb.x1 && py >= cb.y0 && py < cb.y1)
                            blendPixelFast(qd, px, py, {255, 255, 255}, 255);
                    }
                }
            }
        }

        // Timestamp + optional status note
        std::string label = formatTimestamp(curT);
        if (durT > 0.5) label += " / " + formatTimestamp(durT);
        if (!note.empty()) label += "  (" + note + ")";
        if (tt.available()) {
            qd.setClipRect({static_cast<int16_t>(cb.y0), static_cast<int16_t>(cb.x0),
                            static_cast<int16_t>(cb.y1), static_cast<int16_t>(cb.x1)});
            tt.drawText(qd, {TTFontFamily::Sans, 12.0f, false, false}, label.data(), label.size(),
                        static_cast<float>(lx0 + 34), static_cast<float>(ly0 + h - 10), {255, 255, 255}, 240);
        }
        // Bottom-right Mute speaker icon button inside video bar
        if (w >= 160) {
            int mx = gx0 + w - 18, my = gy0 + h - 14;
            RGBColor mc = muted ? RGBColor{255, 110, 110} : RGBColor{255, 255, 255};
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -4; dx <= -2; ++dx)
                    if (mx + dx >= cb.x0 && mx + dx < cb.x1 && my + dy >= cb.y0 && my + dy < cb.y1)
                        blendPixelFast(qd, mx + dx, my + dy, mc, 235);
            for (int dy = -4; dy <= 4; ++dy)
                for (int dx = -1; dx <= 2; ++dx)
                    if (std::abs(dy) <= 2 + (dx + 1) && mx + dx >= cb.x0 && mx + dx < cb.x1 && my + dy >= cb.y0 && my + dy < cb.y1)
                        blendPixelFast(qd, mx + dx, my + dy, mc, 235);
            if (muted) {
                for (int d = -4; d <= 4; ++d) {
                    int px2 = mx + d, py2 = my + d;
                    if (px2 >= cb.x0 && px2 < cb.x1 && py2 >= cb.y0 && py2 < cb.y1)
                        blendPixelFast(qd, px2, py2, {255, 80, 80}, 255);
                }
            }
        }
    }

    qd.state() = saved;
}

// =========================================================================
// Embedded QuickJS DOM & Web API Sandbox Bridge
// =========================================================================

namespace {

struct JsExecContext {
    std::chrono::steady_clock::time_point deadline;
    std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
    std::string writtenHtml;
    std::string newTitle;
    std::string pageUrl;
    std::vector<std::string>* consoleLog = nullptr;
    std::vector<WebEngine::ConsoleEntry>* consoleEntries = nullptr;
    std::function<void(const std::string&, const std::string&, const HttpResponse&, int)> onNetwork;
    std::function<void(const std::string&, bool)> onHistoryState;
    std::function<int(int, bool)> onScroll;
    std::function<int()> getScrollY;
    std::function<void(const std::string&)> onClipboardWrite;
    std::shared_ptr<litehtml::document> liveDoc;
    QuickDrawHtmlContainer* container = nullptr;
    std::unordered_map<std::string, CanvasSurface>* canvasSurfaces = nullptr;
    bool canvasDirty = false;
};

// Self-contained RFC 2083 PNG encoder (zero external deps, 100% valid RGBA PNG for canvas.toDataURL)
static std::string encodeRgbaToPngBase64(const uint8_t* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return {};
    static uint32_t crcTab[256];
    static bool crcReady = false;
    if (!crcReady) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            crcTab[n] = c;
        }
        crcReady = true;
    }
    auto crc32 = [](const uint8_t* data, size_t len) -> uint32_t {
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < len; ++i) c = crcTab[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
        return c ^ 0xFFFFFFFFu;
    };
    auto pushU32BE = [](std::vector<uint8_t>& out, uint32_t v) {
        out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto pushChunk = [&](std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload) {
        pushU32BE(out, static_cast<uint32_t>(payload.size()));
        size_t typePos = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), payload.begin(), payload.end());
        uint32_t c = crc32(out.data() + typePos, 4 + payload.size());
        pushU32BE(out, c);
    };

    // Uncompressed scanlines: 1 filter byte (0=None) + w*4 RGBA bytes per row
    const size_t rowBytes = 1u + static_cast<size_t>(w) * 4u;
    std::vector<uint8_t> raw;
    raw.reserve(rowBytes * static_cast<size_t>(h));
    uint32_t s1 = 1, s2 = 0;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        s1 = (s1 + 0) % 65521u; s2 = (s2 + s1) % 65521u;
        const uint8_t* src = rgba + static_cast<size_t>(y * w) * 4u;
        for (int x = 0; x < w * 4; ++x) {
            uint8_t b = src[x];
            raw.push_back(b);
            s1 = (s1 + b) % 65521u; s2 = (s2 + s1) % 65521u;
        }
    }

    // Wrap raw scanlines in valid zlib stored blocks (max 65535 bytes per block)
    std::vector<uint8_t> zdat;
    zdat.reserve(raw.size() + (raw.size() / 65535u + 2u) * 5u + 8u);
    zdat.push_back(0x78); // CMF: deflate, 32K window
    zdat.push_back(0x01); // FLG: no dict, check bits valid (0x7801 % 31 == 0)
    size_t off = 0;
    while (off < raw.size()) {
        size_t chunk = std::min<size_t>(65535u, raw.size() - off);
        bool last = (off + chunk >= raw.size());
        zdat.push_back(last ? 0x01 : 0x00);
        uint16_t len = static_cast<uint16_t>(chunk);
        uint16_t nlen = static_cast<uint16_t>(~len);
        zdat.push_back(static_cast<uint8_t>(len & 0xFF));
        zdat.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        zdat.push_back(static_cast<uint8_t>(nlen & 0xFF));
        zdat.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
        zdat.insert(zdat.end(), raw.begin() + static_cast<ptrdiff_t>(off),
                    raw.begin() + static_cast<ptrdiff_t>(off + chunk));
        off += chunk;
    }
    pushU32BE(zdat, (s2 << 16) | s1); // Adler-32

    std::vector<uint8_t> png;
    static const uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), kSig, kSig + 8);
    std::vector<uint8_t> ihdr;
    pushU32BE(ihdr, static_cast<uint32_t>(w));
    pushU32BE(ihdr, static_cast<uint32_t>(h));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    pushChunk(png, "IHDR", ihdr);
    pushChunk(png, "IDAT", zdat);
    pushChunk(png, "IEND", {});

    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string b64;
    b64.reserve(((png.size() + 2) / 3) * 4);
    int val = 0, valb = -6;
    for (uint8_t c : png) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) { b64.push_back(kB64[(val >> valb) & 0x3F]); valb -= 6; }
    }
    if (valb > -6) b64.push_back(kB64[((val << 8) >> (valb + 8)) & 0x3F]);
    while (b64.size() % 4) b64.push_back('=');
    return b64;
}

struct WebClipboardStore {
    sync::mutex mu;
    std::string text;
};

static WebClipboardStore& webClipboardStore() {
    static WebClipboardStore store;
    return store;
}

struct WebStorageStore {
    sync::mutex mu;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> local;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> session;
};

static WebStorageStore& webStorageStore() {
    static WebStorageStore store;
    return store;
}

static std::string extractOriginKey(const std::string& url) {
    size_t sep = url.find("://");
    if (sep != std::string::npos) {
        size_t slash = url.find('/', sep + 3);
        std::string orig = (slash == std::string::npos) ? url : url.substr(0, slash);
        return toLowerASCII(orig);
    }
    if (url.rfind("about:", 0) == 0) return "about:";
    return "null";
}

static std::string encodeBase64(const std::string& in) {
    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kB64[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kB64[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

static int jsInterruptHandler(JSRuntime*, void* opaque) {
    auto* jctx = static_cast<JsExecContext*>(opaque);
    return (std::chrono::steady_clock::now() > jctx->deadline) ? 1 : 0;
}

static void drainJsJobs(JSRuntime* rt, JsExecContext& jctx) {
    if (!rt) return;
    for (int i = 0; i < 64 && std::chrono::steady_clock::now() < jctx.deadline; ++i) {
        JSContext* pctx = nullptr;
        int rc = JS_ExecutePendingJob(rt, &pctx);
        if (rc <= 0) break;
    }
}

static void pushJsConsoleEntry(JsExecContext* jctx, WebEngine::ConsoleEntry::Level level, const std::string& line) {
    if (!jctx) return;
    if (jctx->consoleLog && jctx->consoleLog->size() < 64) {
        jctx->consoleLog->push_back(line);
    }
    if (jctx->consoleEntries) {
        if (jctx->consoleEntries->size() >= 256) {
            jctx->consoleEntries->erase(jctx->consoleEntries->begin());
        }
        jctx->consoleEntries->push_back({level, line});
    }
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

static JSValue jsConsoleMagic(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx) return JS_UNDEFINED;
    std::string line;
    for (int i = 0; i < argc; ++i) {
        const char* s = JS_ToCString(ctx, argv[i]);
        if (s) {
            if (!line.empty()) line += " ";
            line += s;
            JS_FreeCString(ctx, s);
        }
    }
    WebEngine::ConsoleEntry::Level lvl = WebEngine::ConsoleEntry::Level::Log;
    if (magic == 1) lvl = WebEngine::ConsoleEntry::Level::Info;
    else if (magic == 2) lvl = WebEngine::ConsoleEntry::Level::Warn;
    else if (magic == 3) lvl = WebEngine::ConsoleEntry::Level::Error;
    pushJsConsoleEntry(jctx, lvl, line);
    return JS_UNDEFINED;
}

static JSValue jsConsoleLog(JSContext* ctx, JSValueConst thisVal, int argc, JSValueConst* argv) {
    return jsConsoleMagic(ctx, thisVal, argc, argv, 0);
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

static JSValue jsPerfNow(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    auto now = std::chrono::steady_clock::now();
    auto ref = jctx ? jctx->startTime : now;
    double ms = std::chrono::duration<double, std::milli>(now - ref).count();
    return JS_NewFloat64(ctx, std::max(0.0, ms));
}

static JSValue jsBtoa(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_NewString(ctx, "");
    size_t len = 0;
    const char* s = JS_ToCStringLen(ctx, &len, argv[0]);
    if (!s) return JS_NewString(ctx, "");
    std::string enc = encodeBase64(std::string(s, len));
    JS_FreeCString(ctx, s);
    return JS_NewStringLen(ctx, enc.data(), enc.size());
}

static JSValue jsAtob(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_NewString(ctx, "");
    const char* s = JS_ToCString(ctx, argv[0]);
    if (!s) return JS_NewString(ctx, "");
    std::vector<uint8_t> dec = decodeBase64(s);
    JS_FreeCString(ctx, s);
    return JS_NewStringLen(ctx, reinterpret_cast<const char*>(dec.data()), dec.size());
}

static JSValue jsStorageOp(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx || argc < 2) return JS_NULL;
    bool isSession = JS_ToBool(ctx, argv[0]) > 0;
    const char* opStr = JS_ToCString(ctx, argv[1]);
    if (!opStr) return JS_NULL;
    std::string op(opStr);
    JS_FreeCString(ctx, opStr);

    std::string origin = extractOriginKey(jctx->pageUrl);
    auto& st = webStorageStore();
    sync::lock_guard<sync::mutex> lk(st.mu);
    auto& originMap = isSession ? st.session[origin] : st.local[origin];

    if (op == "get" && argc >= 3) {
        const char* k = JS_ToCString(ctx, argv[2]);
        if (!k) return JS_NULL;
        auto it = originMap.find(k);
        JS_FreeCString(ctx, k);
        if (it == originMap.end()) return JS_NULL;
        return JS_NewStringLen(ctx, it->second.data(), it->second.size());
    }
    if (op == "set" && argc >= 4) {
        const char* k = JS_ToCString(ctx, argv[2]);
        const char* v = JS_ToCString(ctx, argv[3]);
        if (k && v && originMap.size() < 256) {
            originMap[k] = v;
        }
        if (k) JS_FreeCString(ctx, k);
        if (v) JS_FreeCString(ctx, v);
        return JS_UNDEFINED;
    }
    if (op == "remove" && argc >= 3) {
        const char* k = JS_ToCString(ctx, argv[2]);
        if (k) { originMap.erase(k); JS_FreeCString(ctx, k); }
        return JS_UNDEFINED;
    }
    if (op == "clear") {
        originMap.clear();
        return JS_UNDEFINED;
    }
    if (op == "keys") {
        JSValue arr = JS_NewArray(ctx);
        uint32_t idx = 0;
        for (const auto& kv : originMap) {
            JS_SetPropertyUint32(ctx, arr, idx++, JS_NewString(ctx, kv.first.c_str()));
        }
        return arr;
    }
    return JS_NULL;
}

static JSValue jsNativeFetchSync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (argc < 1) return JS_NULL;
    const char* raw = JS_ToCString(ctx, argv[0]);
    if (!raw) return JS_NULL;
    std::string resolved = HttpClient::resolveUrl(jctx ? jctx->pageUrl : "", raw);
    JS_FreeCString(ctx, raw);

    std::string method = "GET";
    std::string reqBody;
    std::string reqContentType;
    std::vector<std::pair<std::string, std::string>> reqHeaders;
    if (argc >= 2 && JS_IsString(argv[1])) {
        const char* m = JS_ToCString(ctx, argv[1]);
        if (m && *m) {
            method = m;
            for (char& ch : method) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
        if (m) JS_FreeCString(ctx, m);
    }
    if (argc >= 3 && JS_IsString(argv[2])) {
        size_t blen = 0;
        const char* b = JS_ToCStringLen(ctx, &blen, argv[2]);
        if (b) { reqBody.assign(b, blen); JS_FreeCString(ctx, b); }
    }
    if (argc >= 4 && JS_IsObject(argv[3])) {
        JSPropertyEnum* ptab = nullptr;
        uint32_t plen = 0;
        if (JS_GetOwnPropertyNames(ctx, &ptab, &plen, argv[3], JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
            for (uint32_t i = 0; i < plen && i < 64; ++i) {
                const char* hk = JS_AtomToCString(ctx, ptab[i].atom);
                JSValue hv = JS_GetProperty(ctx, argv[3], ptab[i].atom);
                if (hk && JS_IsString(hv)) {
                    const char* vs = JS_ToCString(ctx, hv);
                    if (vs) {
                        std::string k(hk), v(vs);
                        if (toLowerASCII(k) == "content-type") reqContentType = v;
                        reqHeaders.push_back({std::move(k), std::move(v)});
                        JS_FreeCString(ctx, vs);
                    }
                }
                JS_FreeValue(ctx, hv);
                if (hk) JS_FreeCString(ctx, hk);
                JS_FreeAtom(ctx, ptab[i].atom);
            }
            js_free(ctx, ptab);
        }
    }

    auto t0 = std::chrono::steady_clock::now();
    HttpResponse resp;
    if (resolved.rfind("blob:", 0) == 0) {
        std::vector<uint8_t> bbytes;
        std::string bmime;
        if (lookupBlobObjectUrl(resolved, bbytes, bmime)) {
            resp.ok = true;
            resp.statusCode = 200;
            resp.finalUrl = resolved;
            resp.contentType = bmime;
            resp.body = std::move(bbytes);
            if (!resp.contentType.empty()) resp.responseHeaders["content-type"] = resp.contentType;
        } else {
            resp.ok = false;
            resp.statusCode = 404;
            resp.error = "Blob URL not found";
        }
    } else if (resolved.rfind("data:", 0) == 0) {
        size_t comma = resolved.find(',');
        if (comma != std::string::npos) {
            std::string meta = resolved.substr(5, comma - 5);
            std::string payload = resolved.substr(comma + 1);
            if (toLowerASCII(meta).find(";base64") != std::string::npos) {
                resp.body = decodeBase64(payload);
            } else {
                std::string dec = percentDecode(payload);
                resp.body.assign(dec.begin(), dec.end());
            }
            resp.ok = true;
            resp.statusCode = 200;
            resp.finalUrl = resolved;
            size_t semi = meta.find(';');
            resp.contentType = (semi == std::string::npos) ? meta : meta.substr(0, semi);
            if (!resp.contentType.empty()) resp.responseHeaders["content-type"] = resp.contentType;
        }
    } else if (method != "GET" || !reqHeaders.empty()) {
        resp = HttpClient::request(method, resolved, reqBody, reqContentType, reqHeaders, 8);
    } else {
        resp = HttpClient::getCached(resolved, jctx ? jctx->pageUrl : "", 5);
    }
    int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count());
    if (jctx && jctx->onNetwork) jctx->onNetwork(method, resolved, resp, durMs);
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "ok", JS_NewBool(ctx, resp.ok));
    JS_SetPropertyStr(ctx, obj, "status", JS_NewInt32(ctx, resp.statusCode));
    JS_SetPropertyStr(ctx, obj, "statusText", JS_NewString(ctx, resp.ok ? "OK" : resp.error.c_str()));
    JS_SetPropertyStr(ctx, obj, "url", JS_NewString(ctx, resp.finalUrl.c_str()));
    JS_SetPropertyStr(ctx, obj, "contentType", JS_NewString(ctx, resp.contentType.c_str()));
    JSValue hdrObj = JS_NewObject(ctx);
    if (!resp.contentType.empty()) {
        JS_SetPropertyStr(ctx, hdrObj, "content-type", JS_NewString(ctx, resp.contentType.c_str()));
    }
    for (const auto& kv : resp.responseHeaders) {
        JS_SetPropertyStr(ctx, hdrObj, kv.first.c_str(), JS_NewString(ctx, kv.second.c_str()));
    }
    JS_SetPropertyStr(ctx, obj, "headers", hdrObj);
    std::string body = resp.bodyAsString();
    JS_SetPropertyStr(ctx, obj, "bodyText", JS_NewStringLen(ctx, body.data(), body.size()));
    std::string bodyB64 = encodeBase64(body);
    JS_SetPropertyStr(ctx, obj, "bodyBase64", JS_NewStringLen(ctx, bodyB64.data(), bodyB64.size()));
    return obj;
}

static JSValue jsBlobCreate(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    std::string b64, mime;
    if (argc >= 1) {
        const char* s = JS_ToCString(ctx, argv[0]);
        if (s) { b64 = s; JS_FreeCString(ctx, s); }
    }
    if (argc >= 2) {
        const char* s = JS_ToCString(ctx, argv[1]);
        if (s) { mime = s; JS_FreeCString(ctx, s); }
    }
    std::vector<uint8_t> bytes = b64.empty() ? std::vector<uint8_t>{} : decodeBase64(b64);
    std::string origin = extractOriginKey(jctx ? jctx->pageUrl : "");
    std::string url = createBlobObjectUrl(std::move(bytes), mime, origin);
    return JS_NewStringLen(ctx, url.data(), url.size());
}

static JSValue jsBlobRevoke(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc >= 1) {
        const char* s = JS_ToCString(ctx, argv[0]);
        if (s) {
            revokeBlobObjectUrl(s);
            JS_FreeCString(ctx, s);
        }
    }
    return JS_UNDEFINED;
}

static JSValue jsBlobRead(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "ok", JS_NewBool(ctx, 0));
    if (argc < 1) return obj;
    const char* s = JS_ToCString(ctx, argv[0]);
    if (!s) return obj;
    std::string url(s);
    JS_FreeCString(ctx, s);
    std::vector<uint8_t> bytes;
    std::string mime;
    if (lookupBlobObjectUrl(url, bytes, mime)) {
        std::string raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        std::string b64 = encodeBase64(raw);
        JS_SetPropertyStr(ctx, obj, "ok", JS_NewBool(ctx, 1));
        JS_SetPropertyStr(ctx, obj, "mimeType", JS_NewString(ctx, mime.c_str()));
        JS_SetPropertyStr(ctx, obj, "base64", JS_NewStringLen(ctx, b64.data(), b64.size()));
    }
    return obj;
}

static JSValue jsMediaOp(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    JSValue res = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, res, "found", JS_NewBool(ctx, 0));
    if (!jctx || !jctx->container || argc < 3) return res;

    std::string elId, op;
    int32_t mediaIdx = -1;
    if (const char* s = JS_ToCString(ctx, argv[0])) { elId = s; JS_FreeCString(ctx, s); }
    JS_ToInt32(ctx, &mediaIdx, argv[1]);
    if (const char* s = JS_ToCString(ctx, argv[2])) { op = s; JS_FreeCString(ctx, s); }

    std::shared_ptr<MediaElement> target;
    int curIdx = 0;
    for (const auto& wp : jctx->container->mediaElements) {
        auto m = wp.lock();
        if (!m) continue;
        const char* mid = m->get_attr("id");
        if (!elId.empty() && mid && elId == mid) {
            target = m;
            break;
        }
        if (elId.empty() && mediaIdx >= 0 && curIdx == mediaIdx) {
            target = m;
            break;
        }
        ++curIdx;
    }
    if (!target && !elId.empty() && mediaIdx >= 0) {
        int i = 0;
        for (const auto& wp : jctx->container->mediaElements) {
            auto m = wp.lock();
            if (!m) continue;
            if (i == mediaIdx) { target = m; break; }
            ++i;
        }
    }
    if (!target) return res;

    if (op == "setSrc" && argc >= 4) {
        if (const char* s = JS_ToCString(ctx, argv[3])) {
            std::string newUrl = trimASCII(s);
            JS_FreeCString(ctx, s);
            if (!newUrl.empty()) {
                target->stopPlayback();
                target->mediaUrl = HttpClient::resolveUrl(jctx->pageUrl, newUrl);
                target->sourcesParsed = true;
                target->builtinLoaded = false;
                target->builtinFrames.clear();
                target->builtinPcm.clear();
                target->ended.store(false);
                target->currentTimeMs.store(0);
            }
        }
    } else if (op == "play") {
        double seek = target->ended.load() ? 0.0 : (static_cast<double>(target->currentTimeMs.load()) / 1000.0);
        target->startPlayback(seek);
    } else if (op == "pause") {
        target->stopPlayback();
    } else if (op == "setCurrentTime" && argc >= 4) {
        double t = 0.0;
        JS_ToFloat64(ctx, &t, argv[3]);
        t = target->clampSeekSec(t);
        target->currentTimeMs.store(static_cast<uint32_t>(t * 1000.0));
        if (target->playing.load()) {
            target->startPlayback(t);
        } else {
            target->ended.store(false);
        }
    } else if (op == "setMuted" && argc >= 4) {
        target->muted = (JS_ToBool(ctx, argv[3]) > 0);
    } else if (op == "setVolume" && argc >= 4) {
        double v = 1.0;
        JS_ToFloat64(ctx, &v, argv[3]);
        if (std::isfinite(v)) target->volume = std::clamp(static_cast<float>(v), 0.0f, 1.0f);
    }

    JS_SetPropertyStr(ctx, res, "found", JS_NewBool(ctx, 1));
    JS_SetPropertyStr(ctx, res, "currentTime", JS_NewFloat64(ctx, static_cast<double>(target->currentTimeMs.load()) / 1000.0));
    JS_SetPropertyStr(ctx, res, "duration", JS_NewFloat64(ctx, target->durationSec));
    JS_SetPropertyStr(ctx, res, "paused", JS_NewBool(ctx, target->playing.load() ? 0 : 1));
    JS_SetPropertyStr(ctx, res, "ended", JS_NewBool(ctx, target->ended.load() ? 1 : 0));
    JS_SetPropertyStr(ctx, res, "muted", JS_NewBool(ctx, target->muted ? 1 : 0));
    JS_SetPropertyStr(ctx, res, "volume", JS_NewFloat64(ctx, static_cast<double>(target->volume)));
    return res;
}

static TTFontSpec parseCanvasFontSpec(const std::string& cssFont) {
    TTFontSpec spec;
    spec.family = TTFontFamily::Sans;
    spec.sizePx = 12.0f;
    std::string low = toLowerASCII(cssFont);
    if (low.find("bold") != std::string::npos) spec.bold = true;
    if (low.find("italic") != std::string::npos || low.find("oblique") != std::string::npos) spec.italic = true;
    if (low.find("mono") != std::string::npos || low.find("courier") != std::string::npos) spec.family = TTFontFamily::Mono;
    else if (low.find("serif") != std::string::npos && low.find("sans-serif") == std::string::npos) spec.family = TTFontFamily::Serif;
    size_t pxPos = low.find("px");
    if (pxPos != std::string::npos && pxPos > 0) {
        size_t s = pxPos;
        while (s > 0 && (std::isdigit(static_cast<unsigned char>(low[s - 1])) || low[s - 1] == '.')) --s;
        if (s < pxPos) {
            float sz = std::strtof(low.substr(s, pxPos - s).c_str(), nullptr);
            if (sz >= 6.0f && sz <= 128.0f) spec.sizePx = sz;
        }
    }
    return spec;
}

static JSValue jsCanvasOp(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx || !jctx->canvasSurfaces || argc < 4) return JS_UNDEFINED;

    const char* keyS = JS_ToCString(ctx, argv[0]);
    int32_t cw = 300, ch = 150;
    JS_ToInt32(ctx, &cw, argv[1]);
    JS_ToInt32(ctx, &ch, argv[2]);
    const char* opS = JS_ToCString(ctx, argv[3]);
    if (!keyS || !opS) {
        if (keyS) JS_FreeCString(ctx, keyS);
        if (opS) JS_FreeCString(ctx, opS);
        return JS_UNDEFINED;
    }
    std::string key(keyS), op(opS);
    JS_FreeCString(ctx, keyS);
    JS_FreeCString(ctx, opS);

    auto& surf = (*jctx->canvasSurfaces)[key];
    surf.ensureSize(cw, ch);

    auto readDouble = [&](int idx, double def = 0.0) -> double {
        if (idx >= argc) return def;
        double d = def;
        if (JS_ToFloat64(ctx, &d, argv[idx]) != 0 || !std::isfinite(d)) return def;
        return d;
    };
    auto readStr = [&](int idx) -> std::string {
        if (idx >= argc) return {};
        const char* s = JS_ToCString(ctx, argv[idx]);
        std::string r = s ? s : "";
        if (s) JS_FreeCString(ctx, s);
        return r;
    };
    auto readMat = [&](int idx) -> svg::Mat2D {
        svg::Mat2D m;
        if (idx < argc && JS_IsObject(argv[idx])) {
            double vals[6] = {1, 0, 0, 1, 0, 0};
            for (int i = 0; i < 6; ++i) {
                JSValue v = JS_GetPropertyUint32(ctx, argv[idx], static_cast<uint32_t>(i));
                JS_ToFloat64(ctx, &vals[i], v);
                JS_FreeValue(ctx, v);
            }
            m.a = static_cast<float>(vals[0]); m.b = static_cast<float>(vals[1]);
            m.c = static_cast<float>(vals[2]); m.d = static_cast<float>(vals[3]);
            m.e = static_cast<float>(vals[4]); m.f = static_cast<float>(vals[5]);
        }
        return m;
    };

    svg::RGBA black{0, 0, 0, 255, false, false, false, {}};

    auto readStyleColorOrGrad = [&](int idx, const svg::Mat2D& mat, svg::RGBA& outCol,
                                    svg::LinearGrad& outGrad, bool& hasGrad) {
        hasGrad = false;
        outCol = black;
        if (idx >= argc) return;
        if (JS_IsObject(argv[idx])) {
            JSValue isG = JS_GetPropertyStr(ctx, argv[idx], "__isGradient");
            bool gFlag = JS_ToBool(ctx, isG) > 0;
            JS_FreeValue(ctx, isG);
            if (gFlag) {
                auto propD = [&](const char* nm) -> float {
                    JSValue v = JS_GetPropertyStr(ctx, argv[idx], nm);
                    double d = 0.0;
                    JS_ToFloat64(ctx, &d, v);
                    JS_FreeValue(ctx, v);
                    return static_cast<float>(d);
                };
                outGrad.isRadial = false;
                outGrad.objectBoundingBox = false;
                float x0 = propD("x0"), y0 = propD("y0"), x1 = propD("x1"), y1 = propD("y1");
                mat.apply(x0, y0, outGrad.x1, outGrad.y1);
                mat.apply(x1, y1, outGrad.x2, outGrad.y2);
                outGrad.stops.clear();
                JSValue stArr = JS_GetPropertyStr(ctx, argv[idx], "stops");
                if (JS_IsObject(stArr)) {
                    JSValue lenV = JS_GetPropertyStr(ctx, stArr, "length");
                    uint32_t slen = 0;
                    JS_ToUint32(ctx, &slen, lenV);
                    JS_FreeValue(ctx, lenV);
                    for (uint32_t i = 0; i < slen && i < 32; ++i) {
                        JSValue sObj = JS_GetPropertyUint32(ctx, stArr, i);
                        if (JS_IsObject(sObj)) {
                            JSValue ov = JS_GetPropertyStr(ctx, sObj, "o");
                            JSValue cv = JS_GetPropertyStr(ctx, sObj, "c");
                            double off = 0.0;
                            JS_ToFloat64(ctx, &off, ov);
                            const char* cs = JS_ToCString(ctx, cv);
                            svg::GradStop gs;
                            gs.offset = std::clamp(static_cast<float>(off), 0.0f, 1.0f);
                            svg::parseSvgColor(cs ? cs : "#000000", gs.color, black);
                            if (cs) JS_FreeCString(ctx, cs);
                            JS_FreeValue(ctx, ov);
                            JS_FreeValue(ctx, cv);
                            outGrad.stops.push_back(gs);
                        }
                        JS_FreeValue(ctx, sObj);
                    }
                    std::sort(outGrad.stops.begin(), outGrad.stops.end(),
                              [](const svg::GradStop& a, const svg::GradStop& b) { return a.offset < b.offset; });
                }
                JS_FreeValue(ctx, stArr);
                if (!outGrad.stops.empty()) { hasGrad = true; return; }
            }
        }
        svg::parseSvgColor(readStr(idx), outCol, black);
    };

    auto readDashArray = [&](int idx) -> std::vector<float> {
        std::vector<float> out;
        if (idx < argc && JS_IsObject(argv[idx])) {
            JSValue lenV = JS_GetPropertyStr(ctx, argv[idx], "length");
            uint32_t len = 0;
            JS_ToUint32(ctx, &len, lenV);
            JS_FreeValue(ctx, lenV);
            for (uint32_t i = 0; i < len && i < 32; ++i) {
                JSValue dv = JS_GetPropertyUint32(ctx, argv[idx], i);
                double d = 0.0;
                if (JS_ToFloat64(ctx, &d, dv) == 0 && std::isfinite(d) && d >= 0.0) {
                    out.push_back(static_cast<float>(d));
                }
                JS_FreeValue(ctx, dv);
            }
        }
        return out;
    };

    if (op == "getImageData" && argc >= 8) {
        int sx = static_cast<int>(std::floor(readDouble(4)));
        int sy = static_cast<int>(std::floor(readDouble(5)));
        int sw = static_cast<int>(std::trunc(readDouble(6)));
        int sh = static_cast<int>(std::trunc(readDouble(7)));
        if (sw < 0) { sx += sw; sw = -sw; }
        if (sh < 0) { sy += sh; sh = -sh; }
        sw = std::clamp(sw, 1, 1024);
        sh = std::clamp(sh, 1, 1024);
        std::vector<uint8_t> outBuf(static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4u, 0);
        for (int y = 0; y < sh; ++y) {
            int cy = sy + y;
            if (cy < 0 || cy >= surf.height) continue;
            for (int x = 0; x < sw; ++x) {
                int cx = sx + x;
                if (cx < 0 || cx >= surf.width) continue;
                const uint8_t* sp = surf.rgba.data() + static_cast<size_t>(cy * surf.width + cx) * 4u;
                uint8_t* dp = outBuf.data() + static_cast<size_t>(y * sw + x) * 4u;
                dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = sp[3];
            }
        }
        return JS_NewArrayBufferCopy(ctx, outBuf.data(), outBuf.size());
    }

    if (op == "putImageData" && argc >= 9) {
        int dx = static_cast<int>(std::floor(readDouble(4)));
        int dy = static_cast<int>(std::floor(readDouble(5)));
        int iw = static_cast<int>(std::trunc(readDouble(6)));
        int ih = static_cast<int>(std::trunc(readDouble(7)));
        if (iw <= 0 || ih <= 0) return JS_UNDEFINED;
        std::vector<uint8_t> tmpBytes;
        const uint8_t* srcBytes = nullptr;
        size_t srcLen = 0;
        size_t abOff = 0, abLen = 0, abBpe = 0;
        JSValue abVal = JS_GetTypedArrayBuffer(ctx, argv[8], &abOff, &abLen, &abBpe);
        if (!JS_IsException(abVal)) {
            size_t totalLen = 0;
            uint8_t* ptr = JS_GetArrayBuffer(ctx, &totalLen, abVal);
            if (ptr && abOff + abLen <= totalLen) {
                srcBytes = ptr + abOff;
                srcLen = abLen;
            }
            JS_FreeValue(ctx, abVal);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
            size_t totalLen = 0;
            uint8_t* ptr = JS_GetArrayBuffer(ctx, &totalLen, argv[8]);
            if (ptr && totalLen > 0) {
                srcBytes = ptr;
                srcLen = totalLen;
            } else if (JS_IsObject(argv[8])) {
                size_t want = static_cast<size_t>(iw) * static_cast<size_t>(ih) * 4u;
                tmpBytes.assign(want, 0);
                JSValue lv = JS_GetPropertyStr(ctx, argv[8], "length");
                uint32_t plen = 0;
                JS_ToUint32(ctx, &plen, lv);
                JS_FreeValue(ctx, lv);
                size_t copyN = std::min<size_t>(want, plen);
                for (size_t i = 0; i < copyN; ++i) {
                    JSValue v = JS_GetPropertyUint32(ctx, argv[8], static_cast<uint32_t>(i));
                    int32_t iv = 0;
                    JS_ToInt32(ctx, &iv, v);
                    JS_FreeValue(ctx, v);
                    tmpBytes[i] = static_cast<uint8_t>(std::clamp(iv, 0, 255));
                }
                srcBytes = tmpBytes.data();
                srcLen = tmpBytes.size();
            }
        }
        if (!srcBytes || srcLen < 4u) return JS_UNDEFINED;
        for (int y = 0; y < ih; ++y) {
            int ty = dy + y;
            if (ty < 0 || ty >= surf.height) continue;
            for (int x = 0; x < iw; ++x) {
                int tx = dx + x;
                if (tx < 0 || tx >= surf.width) continue;
                size_t si = static_cast<size_t>(y * iw + x) * 4u;
                if (si + 4u > srcLen) continue;
                uint8_t* dp = surf.rgba.data() + static_cast<size_t>(ty * surf.width + tx) * 4u;
                dp[0] = srcBytes[si + 0];
                dp[1] = srcBytes[si + 1];
                dp[2] = srcBytes[si + 2];
                dp[3] = srcBytes[si + 3];
            }
        }
        jctx->canvasDirty = true;
        return JS_UNDEFINED;
    }

    if (op == "toDataURL") {
        std::string b64 = encodeRgbaToPngBase64(surf.rgba.data(), surf.width, surf.height);
        std::string uri = "data:image/png;base64," + b64;
        return JS_NewStringLen(ctx, uri.data(), uri.size());
    }

    if (op == "drawImage" && argc >= 14) {
        // argv: [4]=srcKind ('canvas'|'img'), [5]=srcKeyOrUrl, [6]=sx, [7]=sy, [8]=sw, [9]=sh,
        //       [10]=dx, [11]=dy, [12]=dw, [13]=dh, [14]=alpha, [15]=mat
        std::string srcKind = readStr(4);
        std::string srcId = readStr(5);
        const uint8_t* srcRgba = nullptr;
        int imgW = 0, imgH = 0;
        std::shared_ptr<const DecodedImage> decodedHold;
        std::vector<uint8_t> selfCopy;

        if (srcKind == "canvas") {
            auto it = jctx->canvasSurfaces->find(srcId);
            if (it != jctx->canvasSurfaces->end() && !it->second.rgba.empty()) {
                imgW = it->second.width;
                imgH = it->second.height;
                if (srcId == key) {
                    selfCopy = it->second.rgba;
                    srcRgba = selfCopy.data();
                } else {
                    srcRgba = it->second.rgba.data();
                }
            }
        } else if (!srcId.empty()) {
            if (srcId.rfind("blob:", 0) == 0) {
                std::vector<uint8_t> bdata;
                std::string bmime;
                auto dec = std::make_shared<DecodedImage>();
                if (lookupBlobObjectUrl(srcId, bdata, bmime) && !bdata.empty() &&
                    decodeImageBytes(bdata.data(), bdata.size(), *dec) && dec->ready && !dec->rgba.empty()) {
                    imgW = dec->width;
                    imgH = dec->height;
                    srcRgba = dec->rgba.data();
                    decodedHold = std::move(dec);
                }
            } else if (srcId.rfind("data:", 0) == 0) {
                auto dec = std::make_shared<DecodedImage>();
                if (decodeDataUriImage(srcId, *dec) && dec->ready && !dec->rgba.empty()) {
                    imgW = dec->width;
                    imgH = dec->height;
                    srcRgba = dec->rgba.data();
                    decodedHold = std::move(dec);
                }
            } else if (jctx->container) {
                std::string resolved = HttpClient::resolveUrl(jctx->pageUrl, srcId);
                sync::lock_guard<sync::mutex> lk(jctx->container->imgMutex);
                auto it = jctx->container->imgCache.find(resolved);
                if (it != jctx->container->imgCache.end() && it->second && it->second->ready && !it->second->rgba.empty()) {
                    decodedHold = it->second;
                    imgW = decodedHold->width;
                    imgH = decodedHold->height;
                    srcRgba = decodedHold->rgba.data();
                }
            }
        }
        if (!srcRgba || imgW <= 0 || imgH <= 0) return JS_UNDEFINED;

        float sx = static_cast<float>(readDouble(6, 0.0));
        float sy = static_cast<float>(readDouble(7, 0.0));
        float sw = static_cast<float>(readDouble(8, -1.0));
        float sh = static_cast<float>(readDouble(9, -1.0));
        if (sw < 0.0f) sw = static_cast<float>(imgW);
        if (sh < 0.0f) sh = static_cast<float>(imgH);
        float dx = static_cast<float>(readDouble(10, 0.0));
        float dy = static_cast<float>(readDouble(11, 0.0));
        float dw = static_cast<float>(readDouble(12, -1.0));
        float dh = static_cast<float>(readDouble(13, -1.0));
        if (dw < 0.0f) dw = sw;
        if (dh < 0.0f) dh = sh;
        float alpha = std::clamp(static_cast<float>(readDouble(14, 1.0)), 0.0f, 1.0f);
        svg::Mat2D mat = readMat(15);
        if (dw <= 0.0f || dh <= 0.0f || sw <= 0.0f || sh <= 0.0f || alpha <= 0.001f) return JS_UNDEFINED;

        float det = mat.a * mat.d - mat.b * mat.c;
        if (std::fabs(det) < 1e-6f) return JS_UNDEFINED;
        float xs[4] = {dx, dx + dw, dx + dw, dx};
        float ys[4] = {dy, dy, dy + dh, dy + dh};
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (int k = 0; k < 4; ++k) {
            float tx, ty;
            mat.apply(xs[k], ys[k], tx, ty);
            minX = std::min(minX, tx); maxX = std::max(maxX, tx);
            minY = std::min(minY, ty); maxY = std::max(maxY, ty);
        }
        int x0 = std::max(0, static_cast<int>(std::floor(minX)));
        int y0 = std::max(0, static_cast<int>(std::floor(minY)));
        int x1 = std::min(surf.width, static_cast<int>(std::ceil(maxX)));
        int y1 = std::min(surf.height, static_cast<int>(std::ceil(maxY)));
        for (int py = y0; py < y1; ++py) {
            uint8_t* dstRow = surf.rgba.data() + static_cast<size_t>(py * surf.width) * 4u;
            float qy = static_cast<float>(py) + 0.5f - mat.f;
            for (int px = x0; px < x1; ++px) {
                float qx = static_cast<float>(px) + 0.5f - mat.e;
                float lx = (mat.d * qx - mat.c * qy) / det;
                float ly = (-mat.b * qx + mat.a * qy) / det;
                if (lx < dx || lx >= dx + dw || ly < dy || ly >= dy + dh) continue;
                float u = (lx - dx) / dw;
                float v = (ly - dy) / dh;
                int ix = std::clamp(static_cast<int>(std::floor(sx + u * sw)), 0, imgW - 1);
                int iy = std::clamp(static_cast<int>(std::floor(sy + v * sh)), 0, imgH - 1);
                const uint8_t* sp = srcRgba + static_cast<size_t>(iy * imgW + ix) * 4u;
                float sa = (static_cast<float>(sp[3]) / 255.0f) * alpha;
                if (sa <= 0.001f) continue;
                uint8_t* dp = dstRow + static_cast<size_t>(px) * 4u;
                float da = static_cast<float>(dp[3]) / 255.0f;
                float outA = sa + da * (1.0f - sa);
                if (outA > 1e-4f) {
                    dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((sp[0] * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((sp[1] * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((sp[2] * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
                }
            }
        }
        jctx->canvasDirty = true;
        return JS_UNDEFINED;
    }

    if (op == "clearRect" && argc >= 8) {
        int x0 = std::max(0, static_cast<int>(std::floor(readDouble(4))));
        int y0 = std::max(0, static_cast<int>(std::floor(readDouble(5))));
        int x1 = std::min(surf.width, static_cast<int>(std::ceil(readDouble(4) + readDouble(6))));
        int y1 = std::min(surf.height, static_cast<int>(std::ceil(readDouble(5) + readDouble(7))));
        for (int y = y0; y < y1; ++y) {
            uint8_t* row = surf.rgba.data() + static_cast<size_t>(y * surf.width) * 4;
            for (int x = x0; x < x1; ++x) {
                uint8_t* p = row + static_cast<size_t>(x) * 4;
                p[0] = p[1] = p[2] = p[3] = 0;
            }
        }
        jctx->canvasDirty = true;
        return JS_UNDEFINED;
    }

    if ((op == "fillRect" || op == "strokeRect") && argc >= 11) {
        float x = static_cast<float>(readDouble(4));
        float y = static_cast<float>(readDouble(5));
        float w = static_cast<float>(readDouble(6));
        float h = static_cast<float>(readDouble(7));
        if (w < 0.0f) { x += w; w = -w; }
        if (h < 0.0f) { y += h; h = -h; }
        float alpha = std::clamp(static_cast<float>(readDouble(9, 1.0)), 0.0f, 1.0f);
        float lineW = std::max(0.5f, static_cast<float>(readDouble(10, 1.0)));
        svg::Mat2D mat = readMat(11);
        svg::RGBA col = black;
        svg::LinearGrad grad;
        bool hasGrad = false;
        readStyleColorOrGrad(8, mat, col, grad, hasGrad);
        svg::SubPath sp;
        sp.closed = true;
        sp.pts.reserve(4);
        sp.pts.push_back({x, y});
        sp.pts.push_back({x + w, y});
        sp.pts.push_back({x + w, y + h});
        sp.pts.push_back({x, y + h});
        std::vector<svg::SubPath> subs;
        subs.push_back(std::move(sp));
        if (op == "fillRect") {
            svg::rasterizeSubpaths(surf.rgba, surf.width, surf.height, subs, mat, col, alpha, false,
                                   hasGrad ? &grad : nullptr);
        } else {
            auto dashes = readDashArray(12);
            float dashOff = static_cast<float>(readDouble(13, 0.0));
            svg::strokeSubpaths(surf.rgba, surf.width, surf.height, subs, mat,
                                hasGrad ? grad.stops.front().color : col, lineW, alpha,
                                nullptr, dashes.empty() ? nullptr : &dashes, dashOff);
        }
        jctx->canvasDirty = true;
        return JS_UNDEFINED;
    }

    if ((op == "fillPath" || op == "strokePath") && argc >= 9) {
        JSValue pathArr = argv[4];
        float alpha = std::clamp(static_cast<float>(readDouble(6, 1.0)), 0.0f, 1.0f);
        float lineW = std::max(0.5f, static_cast<float>(readDouble(7, 1.0)));
        svg::Mat2D mat = readMat(8);
        svg::RGBA col = black;
        svg::LinearGrad grad;
        bool hasGrad = false;
        readStyleColorOrGrad(5, mat, col, grad, hasGrad);

        std::vector<svg::SubPath> subs;
        if (JS_IsObject(pathArr)) {
            JSValue lenV = JS_GetPropertyStr(ctx, pathArr, "length");
            uint32_t len = 0;
            JS_ToUint32(ctx, &len, lenV);
            JS_FreeValue(ctx, lenV);
            for (uint32_t i = 0; i < len && i < 256; ++i) {
                JSValue subObj = JS_GetPropertyUint32(ctx, pathArr, i);
                if (JS_IsObject(subObj)) {
                    svg::SubPath sp;
                    JSValue clV = JS_GetPropertyStr(ctx, subObj, "closed");
                    sp.closed = JS_ToBool(ctx, clV) > 0;
                    JS_FreeValue(ctx, clV);
                    JSValue ptsArr = JS_GetPropertyStr(ctx, subObj, "pts");
                    if (JS_IsObject(ptsArr)) {
                        JSValue plV = JS_GetPropertyStr(ctx, ptsArr, "length");
                        uint32_t plen = 0;
                        JS_ToUint32(ctx, &plen, plV);
                        JS_FreeValue(ctx, plV);
                        for (uint32_t j = 0; j + 1 < plen && j < 4096; j += 2) {
                            JSValue xv = JS_GetPropertyUint32(ctx, ptsArr, j);
                            JSValue yv = JS_GetPropertyUint32(ctx, ptsArr, j + 1);
                            double px = 0, py = 0;
                            JS_ToFloat64(ctx, &px, xv);
                            JS_ToFloat64(ctx, &py, yv);
                            JS_FreeValue(ctx, xv);
                            JS_FreeValue(ctx, yv);
                            sp.pts.push_back({static_cast<float>(px), static_cast<float>(py)});
                        }
                    }
                    JS_FreeValue(ctx, ptsArr);
                    if (sp.pts.size() >= 2) subs.push_back(std::move(sp));
                }
                JS_FreeValue(ctx, subObj);
            }
        }
        if (!subs.empty()) {
            if (op == "fillPath") {
                svg::rasterizeSubpaths(surf.rgba, surf.width, surf.height, subs, mat, col, alpha, false,
                                       hasGrad ? &grad : nullptr);
            } else {
                auto dashes = readDashArray(9);
                float dashOff = static_cast<float>(readDouble(10, 0.0));
                svg::strokeSubpaths(surf.rgba, surf.width, surf.height, subs, mat,
                                    hasGrad ? grad.stops.front().color : col, lineW, alpha,
                                    nullptr, dashes.empty() ? nullptr : &dashes, dashOff);
            }
            jctx->canvasDirty = true;
        }
        return JS_UNDEFINED;
    }

    if (op == "measureText" && argc >= 6) {
        std::string txt = readStr(4);
        TTFontSpec spec = parseCanvasFontSpec(readStr(5));
        float w = TrueTypeFonts::instance().measureText(spec, txt);
        return JS_NewFloat64(ctx, static_cast<double>(w));
    }

    if ((op == "fillText" || op == "strokeText") && argc >= 12) {
        std::string txt = readStr(4);
        float x = static_cast<float>(readDouble(5));
        float y = static_cast<float>(readDouble(6));
        svg::RGBA col = black;
        svg::parseSvgColor(readStr(7), col, black);
        float alpha = std::clamp(static_cast<float>(readDouble(8, 1.0)), 0.0f, 1.0f);
        TTFontSpec spec = parseCanvasFontSpec(readStr(9));
        std::string align = toLowerASCII(readStr(10));
        std::string baseline = toLowerASCII(readStr(11));
        svg::Mat2D mat = readMat(12);

        float tx, ty;
        mat.apply(x, y, tx, ty);
        float tw = TrueTypeFonts::instance().measureText(spec, txt);
        if (align == "center") tx -= tw * 0.5f;
        else if (align == "right" || align == "end") tx -= tw;
        auto m = TrueTypeFonts::instance().metrics(spec);
        if (baseline == "top" || baseline == "hanging") ty += m.ascent;
        else if (baseline == "middle") ty += (m.ascent - m.descent) * 0.5f;
        else if (baseline == "bottom") ty -= m.descent;

        uint8_t effA = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((col.a / 255.0f) * alpha * 255.0f)), 0, 255));
        if (op == "strokeText") {
            // Render glyph alpha silhouette into temp buffer and extract crisp 1px outer contour!
            std::vector<uint8_t> glyphBuf(static_cast<size_t>(surf.width) * static_cast<size_t>(surf.height) * 4u, 0);
            TrueTypeFonts::instance().drawTextToRgba(glyphBuf.data(), surf.width, surf.height,
                                                     spec, txt.data(), txt.size(),
                                                     tx, ty, {col.r, col.g, col.b}, 255);
            std::vector<uint8_t> outlineBuf(glyphBuf.size(), 0);
            for (int py = 0; py < surf.height; ++py) {
                for (int px = 0; px < surf.width; ++px) {
                    size_t idx = static_cast<size_t>(py * surf.width + px);
                    uint8_t cA = glyphBuf[idx * 4u + 3u];
                    uint8_t maxN = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        int ny = py + dy;
                        if (ny < 0 || ny >= surf.height) continue;
                        for (int dx = -1; dx <= 1; ++dx) {
                            int nx = px + dx;
                            if (nx < 0 || nx >= surf.width) continue;
                            maxN = std::max(maxN, glyphBuf[static_cast<size_t>(ny * surf.width + nx) * 4u + 3u]);
                        }
                    }
                    int edgeA = static_cast<int>(maxN) - static_cast<int>(cA);
                    if (edgeA < 48 && cA > 0 && cA < 220) edgeA = static_cast<int>(cA);
                    if (edgeA > 0) {
                        outlineBuf[idx * 4u + 0u] = col.r;
                        outlineBuf[idx * 4u + 1u] = col.g;
                        outlineBuf[idx * 4u + 2u] = col.b;
                        outlineBuf[idx * 4u + 3u] = static_cast<uint8_t>(std::clamp((edgeA * static_cast<int>(effA)) / 255, 0, 255));
                    }
                }
            }
            svg::compositeRgbaOver(surf.rgba, outlineBuf);
        } else {
            TrueTypeFonts::instance().drawTextToRgba(surf.rgba.data(), surf.width, surf.height,
                                                     spec, txt.data(), txt.size(),
                                                     tx, ty, {col.r, col.g, col.b}, effA);
        }
        jctx->canvasDirty = true;
        return JS_UNDEFINED;
    }

    return JS_UNDEFINED;
}

static JSValue jsCssSupports(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1) return JS_NewBool(ctx, 0);
    const char* a = JS_ToCString(ctx, argv[0]);
    if (!a) return JS_NewBool(ctx, 0);
    std::string sa(a);
    JS_FreeCString(ctx, a);
    bool res = false;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        const char* b = JS_ToCString(ctx, argv[1]);
        std::string sb = b ? b : "";
        if (b) JS_FreeCString(ctx, b);
        res = evaluateCssSupportsDeclaration(sa, sb);
    } else {
        res = evaluateCssSupportsCondition(sa);
    }
    return JS_NewBool(ctx, res ? 1 : 0);
}

static JSValue jsMakeLiveDomWrapper(JSContext* ctx, const std::shared_ptr<litehtml::element>& el) {
    if (!el) return JS_NULL;
    JSValue obj = JS_NewObject(ctx);
    const char* tn = el->get_tagName();
    std::string upperTag = tn ? std::string(tn) : "DIV";
    for (char& c : upperTag) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    JS_SetPropertyStr(ctx, obj, "tagName", JS_NewString(ctx, upperTag.c_str()));
    JS_SetPropertyStr(ctx, obj, "nodeName", JS_NewString(ctx, upperTag.c_str()));
    JS_SetPropertyStr(ctx, obj, "nodeType", JS_NewInt32(ctx, 1));
    const char* id = el->get_attr("id");
    const char* cls = el->get_attr("class");
    const char* href = el->get_attr("href");
    const char* src = el->get_attr("src");
    JS_SetPropertyStr(ctx, obj, "id", JS_NewString(ctx, id ? id : ""));
    JS_SetPropertyStr(ctx, obj, "className", JS_NewString(ctx, cls ? cls : ""));
    if (href) JS_SetPropertyStr(ctx, obj, "href", JS_NewString(ctx, href));
    if (src) JS_SetPropertyStr(ctx, obj, "src", JS_NewString(ctx, src));
    std::string txt;
    el->get_text(txt);
    JS_SetPropertyStr(ctx, obj, "textContent", JS_NewString(ctx, trimASCII(txt).c_str()));
    return obj;
}

static JSValue jsLiveQuery(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    bool wantAll = (argc >= 2 && JS_ToBool(ctx, argv[1]) > 0);
    if (!jctx || !jctx->liveDoc || !jctx->liveDoc->root() || argc < 1) {
        return wantAll ? JS_NewArray(ctx) : JS_NULL;
    }
    const char* sel = JS_ToCString(ctx, argv[0]);
    if (!sel || !*sel) {
        if (sel) JS_FreeCString(ctx, sel);
        return wantAll ? JS_NewArray(ctx) : JS_NULL;
    }
    std::string s(sel);
    JS_FreeCString(ctx, sel);
    if (!wantAll) {
        auto found = jctx->liveDoc->root()->select_one(s);
        return jsMakeLiveDomWrapper(ctx, found);
    }
    auto list = jctx->liveDoc->root()->select_all(s);
    JSValue arr = JS_NewArray(ctx);
    uint32_t idx = 0;
    for (const auto& item : list) {
        if (!item) continue;
        JS_SetPropertyUint32(ctx, arr, idx++, jsMakeLiveDomWrapper(ctx, item));
        if (idx >= 512) break;
    }
    return arr;
}

static JSValue jsHistoryState(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx || argc < 1) return JS_UNDEFINED;
    const char* u = JS_ToCString(ctx, argv[0]);
    bool replace = (argc >= 2 && JS_ToBool(ctx, argv[1]) > 0);
    if (u) {
        std::string url(u);
        JS_FreeCString(ctx, u);
        std::string resolved = HttpClient::resolveUrl(jctx->pageUrl, url);
        jctx->pageUrl = resolved;
        if (jctx->onHistoryState) jctx->onHistoryState(resolved, replace);
        return JS_NewString(ctx, resolved.c_str());
    }
    return JS_UNDEFINED;
}

static JSValue jsScrollOp(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    if (!jctx || argc < 1) return JS_NewInt32(ctx, 0);
    double dy = 0.0;
    JS_ToFloat64(ctx, &dy, argv[0]);
    bool relative = (argc >= 2 && JS_ToBool(ctx, argv[1]) > 0);
    int newY = 0;
    if (jctx->onScroll) {
        newY = jctx->onScroll(static_cast<int>(std::lround(dy)), relative);
    }
    return JS_NewInt32(ctx, newY);
}

static JSValue jsGetScrollY(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    int y = (jctx && jctx->getScrollY) ? jctx->getScrollY() : 0;
    return JS_NewInt32(ctx, y);
}

static JSValue jsRandomBytes(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    int32_t count = 0;
    if (argc >= 1) JS_ToInt32(ctx, &count, argv[0]);
    count = std::clamp<int32_t>(count, 0, 65536);
    JSValue arr = JS_NewArray(ctx);
    static std::atomic<uint64_t> sCounter{1};
    uint64_t state = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    state ^= sCounter.fetch_add(0x9E3779B97F4A7C15ULL) * 0xBF58476D1CE4E5B9ULL;
    state ^= reinterpret_cast<uintptr_t>(ctx);
#if !defined(MACWEB_REAL_MACOS)
    try {
        std::random_device rd;
        state ^= (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    } catch (...) {}
#endif
    auto nextByte = [&]() -> uint8_t {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z = z ^ (z >> 31);
        return static_cast<uint8_t>(z & 0xFFu);
    };
    for (int32_t i = 0; i < count; ++i) {
        JS_SetPropertyUint32(ctx, arr, static_cast<uint32_t>(i), JS_NewInt32(ctx, nextByte()));
    }
    return arr;
}

static JSValue jsClipboardWrite(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx));
    std::string txt;
    if (argc >= 1) {
        size_t len = 0;
        const char* s = JS_ToCStringLen(ctx, &len, argv[0]);
        if (s) { txt.assign(s, len); JS_FreeCString(ctx, s); }
    }
    {
        auto& cb = webClipboardStore();
        sync::lock_guard<sync::mutex> lk(cb.mu);
        cb.text = txt;
    }
    if (jctx && jctx->onClipboardWrite) {
        jctx->onClipboardWrite(txt);
    }
    return JS_UNDEFINED;
}

static JSValue jsClipboardRead(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    std::string txt;
    {
        auto& cb = webClipboardStore();
        sync::lock_guard<sync::mutex> lk(cb.mu);
        txt = cb.text;
    }
    return JS_NewStringLen(ctx, txt.data(), txt.size());
}

// Web Platform APIs (EventTarget, localStorage/sessionStorage per-origin, URL/URLSearchParams,
// atob/btoa, performance.now, setTimeout/rAF pump, fetch/XHR, classList, dataset, Canvas 2D,
// history, scrollTo/scrollBy, TextEncoder/TextDecoder, AbortController, crypto, clipboard, Observers!)
static const char* kWebApiPolyfillJS = R"JS(
(function(g) {
  function makeStorage(isSession) {
    return {
      getItem: function(k) { return g.__macweb_storage_op(isSession, 'get', String(k)); },
      setItem: function(k, v) { g.__macweb_storage_op(isSession, 'set', String(k), String(v)); },
      removeItem: function(k) { g.__macweb_storage_op(isSession, 'remove', String(k)); },
      clear: function() { g.__macweb_storage_op(isSession, 'clear'); },
      key: function(i) { var ks = g.__macweb_storage_op(isSession, 'keys') || []; return ks[i] || null; },
      get length() { var ks = g.__macweb_storage_op(isSession, 'keys') || []; return ks.length; }
    };
  }
  g.localStorage = makeStorage(false);
  g.sessionStorage = makeStorage(true);
  g.btoa = function(s) { return g.__macweb_btoa(String(s)); };
  g.atob = function(s) { return g.__macweb_atob(String(s)); };
  g.performance = { now: function() { return g.__macweb_perf_now(); } };
  g.queueMicrotask = function(fn) {
    if (typeof fn !== 'function') throw new TypeError('queueMicrotask callback must be a function');
    Promise.resolve().then(fn);
  };
  g.structuredClone = function(val) {
    var seenK = [], seenV = [];
    function clone(x) {
      if (x === null || typeof x !== 'object') return x;
      var idx = seenK.indexOf(x);
      if (idx >= 0) return seenV[idx];
      if (x instanceof Date) return new Date(x.getTime());
      if (x instanceof RegExp) return new RegExp(x.source, x.flags);
      if (x instanceof ArrayBuffer) {
        var ab = new ArrayBuffer(x.byteLength);
        new Uint8Array(ab).set(new Uint8Array(x));
        return ab;
      }
      if (ArrayBuffer.isView(x)) {
        var cAb = clone(x.buffer);
        return new x.constructor(cAb, x.byteOffset, x.length);
      }
      if (Array.isArray(x)) {
        var arr = [];
        seenK.push(x); seenV.push(arr);
        for (var i = 0; i < x.length; i++) arr[i] = clone(x[i]);
        return arr;
      }
      if (typeof Map === 'function' && x instanceof Map) {
        var mp = new Map();
        seenK.push(x); seenV.push(mp);
        x.forEach(function(v, k) { mp.set(clone(k), clone(v)); });
        return mp;
      }
      if (typeof Set === 'function' && x instanceof Set) {
        var st = new Set();
        seenK.push(x); seenV.push(st);
        x.forEach(function(v) { st.add(clone(v)); });
        return st;
      }
      var obj = {};
      seenK.push(x); seenV.push(obj);
      var ks = Object.keys(x);
      for (var j = 0; j < ks.length; j++) obj[ks[j]] = clone(x[ks[j]]);
      return obj;
    }
    return clone(val);
  };

  function URLSearchParams(init, onChange) {
    this._pairs = [];
    this._onChange = typeof onChange === 'function' ? onChange : null;
    if (typeof init === 'string') {
      var s = init.charAt(0) === '?' ? init.slice(1) : init;
      if (s) s.split('&').forEach(function(p) {
        if (!p) return;
        var idx = p.indexOf('=');
        var k = idx >= 0 ? decodeURIComponent(p.slice(0, idx).replace(/\+/g, ' ')) : decodeURIComponent(p.replace(/\+/g, ' '));
        var v = idx >= 0 ? decodeURIComponent(p.slice(idx + 1).replace(/\+/g, ' ')) : '';
        this._pairs.push([k, v]);
      }, this);
    } else if (init instanceof URLSearchParams) {
      for (var i = 0; i < init._pairs.length; i++) this._pairs.push([init._pairs[i][0], init._pairs[i][1]]);
    } else if (Array.isArray(init)) {
      for (var j = 0; j < init.length; j++) if (init[j] && init[j].length >= 2) this._pairs.push([String(init[j][0]), String(init[j][1])]);
    } else if (init && typeof init === 'object') {
      var ks = Object.keys(init);
      for (var m = 0; m < ks.length; m++) this._pairs.push([ks[m], String(init[ks[m]])]);
    }
  }
  URLSearchParams.prototype._notify = function() { if (this._onChange) this._onChange(); };
  URLSearchParams.prototype.get = function(k) {
    var sk = String(k);
    for (var i = 0; i < this._pairs.length; i++) if (this._pairs[i][0] === sk) return this._pairs[i][1];
    return null;
  };
  URLSearchParams.prototype.getAll = function(k) {
    var out = [], sk = String(k);
    for (var i = 0; i < this._pairs.length; i++) if (this._pairs[i][0] === sk) out.push(this._pairs[i][1]);
    return out;
  };
  URLSearchParams.prototype.set = function(k, v) {
    var sk = String(k), sv = String(v), found = false, next = [];
    for (var i = 0; i < this._pairs.length; i++) {
      if (this._pairs[i][0] === sk) {
        if (!found) { next.push([sk, sv]); found = true; }
      } else {
        next.push(this._pairs[i]);
      }
    }
    if (!found) next.push([sk, sv]);
    this._pairs = next;
    this._notify();
  };
  URLSearchParams.prototype.append = function(k, v) { this._pairs.push([String(k), String(v)]); this._notify(); };
  URLSearchParams.prototype.delete = function(k, val) {
    var sk = String(k);
    this._pairs = this._pairs.filter(function(p) {
      if (p[0] !== sk) return true;
      return val !== undefined ? (p[1] !== String(val)) : false;
    });
    this._notify();
  };
  URLSearchParams.prototype.has = function(k, val) {
    var sk = String(k);
    for (var i = 0; i < this._pairs.length; i++) {
      if (this._pairs[i][0] === sk && (val === undefined || this._pairs[i][1] === String(val))) return true;
    }
    return false;
  };
  URLSearchParams.prototype.keys = function() { return this._pairs.map(function(p) { return p[0]; }); };
  URLSearchParams.prototype.values = function() { return this._pairs.map(function(p) { return p[1]; }); };
  URLSearchParams.prototype.entries = function() { return this._pairs.map(function(p) { return [p[0], p[1]]; }); };
  URLSearchParams.prototype.forEach = function(cb) {
    for (var i = 0; i < this._pairs.length; i++) cb(this._pairs[i][1], this._pairs[i][0], this);
  };
  URLSearchParams.prototype.sort = function() {
    this._pairs.sort(function(a, b) { return a[0] < b[0] ? -1 : (a[0] > b[0] ? 1 : 0); });
    this._notify();
  };
  URLSearchParams.prototype.toString = function() {
    return this._pairs.map(function(p) {
      return encodeURIComponent(p[0]).replace(/%20/g, '+') + '=' + encodeURIComponent(p[1]).replace(/%20/g, '+');
    }).join('&');
  };
  Object.defineProperty(URLSearchParams.prototype, 'size', { get: function() { return this._pairs.length; } });
  g.URLSearchParams = URLSearchParams;

  function normalizePathSegments(p) {
    var segs = p.split('/');
    var out = [];
    for (var i = 0; i < segs.length; i++) {
      var seg = segs[i];
      if (seg === '' && i === 0) continue;
      if (seg === '.') continue;
      if (seg === '..') { if (out.length > 0) out.pop(); continue; }
      out.push(seg);
    }
    return '/' + out.join('/');
  }

  g.URL = function(href, base) {
    var self = this;
    var s = String(href === undefined ? '' : href).trim();
    if (base !== undefined && base !== null && !/^[a-z][a-z0-9+.-]*:/i.test(s)) {
      var b = (base instanceof g.URL) ? base : new g.URL(String(base));
      if (s.indexOf('//') === 0) {
        s = b.protocol + s;
      } else if (s.charAt(0) === '/') {
        s = b.origin + s;
      } else if (s.charAt(0) === '?') {
        s = b.origin + b.pathname + s;
      } else if (s.charAt(0) === '#') {
        s = b.origin + b.pathname + b.search + s;
      } else if (s === '') {
        s = b.href;
      } else {
        var dir = b.pathname.replace(/[^\/]*$/, '');
        s = b.origin + normalizePathSegments(dir + s);
      }
    }
    var m = s.match(/^([a-z][a-z0-9+.-]*:)(?:\/\/(?:([^:@\/?#]*)(?::([^@\/?#]*))?@)?([^\/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i);
    if (!m) throw new TypeError('Invalid URL: ' + s);
    var _protocol = m[1].toLowerCase();
    var _username = m[2] || '';
    var _password = m[3] || '';
    var _hostPort = m[4] || '';
    var hpIdx = _hostPort.lastIndexOf(':');
    var _hostname = (hpIdx >= 0) ? _hostPort.slice(0, hpIdx).toLowerCase() : _hostPort.toLowerCase();
    var _port = (hpIdx >= 0) ? _hostPort.slice(hpIdx + 1) : '';
    if ((_protocol === 'http:' && _port === '80') || (_protocol === 'https:' && _port === '443')) _port = '';
    var _pathname = m[5] || (_hostPort ? '/' : '');
    if (_hostPort && _pathname.indexOf('/.') >= 0) _pathname = normalizePathSegments(_pathname);
    var _search = m[6] || '';
    var _hash = m[7] || '';
    var _sp = new URLSearchParams(_search, function() {
      var q = _sp.toString();
      _search = q ? ('?' + q) : '';
    });
    function buildHref() {
      var auth = _username ? (_username + (_password ? ':' + _password : '') + '@') : '';
      var hostPart = _hostname ? ('//' + auth + _hostname + (_port ? ':' + _port : '')) : '';
      return _protocol + hostPart + _pathname + _search + _hash;
    }
    Object.defineProperties(self, {
      protocol: { enumerable: true, get: function() { return _protocol; }, set: function(v) { var sv = String(v).toLowerCase(); _protocol = sv.slice(-1) === ':' ? sv : (sv + ':'); } },
      username: { enumerable: true, get: function() { return _username; }, set: function(v) { _username = String(v); } },
      password: { enumerable: true, get: function() { return _password; }, set: function(v) { _password = String(v); } },
      hostname: { enumerable: true, get: function() { return _hostname; }, set: function(v) { _hostname = String(v).toLowerCase(); } },
      port:     { enumerable: true, get: function() { return _port; }, set: function(v) { _port = String(v).replace(/[^0-9]/g, ''); } },
      host:     { enumerable: true, get: function() { return _hostname + (_port ? ':' + _port : ''); }, set: function(v) { var sv = String(v); var i = sv.lastIndexOf(':'); _hostname = (i >= 0 ? sv.slice(0, i) : sv).toLowerCase(); _port = i >= 0 ? sv.slice(i + 1) : ''; } },
      pathname: { enumerable: true, get: function() { return _pathname; }, set: function(v) { var sv = String(v); _pathname = sv.charAt(0) === '/' ? sv : ('/' + sv); } },
      search:   { enumerable: true, get: function() { return _search; }, set: function(v) { var sv = String(v || ''); _search = sv ? (sv.charAt(0) === '?' ? sv : ('?' + sv)) : ''; _sp._pairs = new URLSearchParams(_search)._pairs; } },
      hash:     { enumerable: true, get: function() { return _hash; }, set: function(v) { var sv = String(v || ''); _hash = sv ? (sv.charAt(0) === '#' ? sv : ('#' + sv)) : ''; } },
      origin:   { enumerable: true, get: function() { return _hostname ? (_protocol + '//' + _hostname + (_port ? ':' + _port : '')) : 'null'; } },
      searchParams: { enumerable: true, get: function() { return _sp; } },
      href:     { enumerable: true, get: buildHref, set: function(v) { var nu = new g.URL(v); _protocol = nu.protocol; _username = nu.username; _password = nu.password; _hostname = nu.hostname; _port = nu.port; _pathname = nu.pathname; _search = nu.search; _hash = nu.hash; _sp._pairs = new URLSearchParams(_search)._pairs; } }
    });
    self.toString = buildHref;
    self.toJSON = buildHref;
  };

  // Blob, File, FileReader & URL.createObjectURL / revokeObjectURL backed by C++ BlobStore!
  function utf8EncodeStr(str) {
    var out = [];
    var s = String(str);
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c < 0x80) {
        out.push(c);
      } else if (c < 0x800) {
        out.push(0xC0 | (c >> 6), 0x80 | (c & 0x3F));
      } else if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.length) {
        var c2 = s.charCodeAt(++i);
        var cp = 0x10000 + (((c & 0x3FF) << 10) | (c2 & 0x3FF));
        out.push(0xF0 | (cp >> 18), 0x80 | ((cp >> 12) & 0x3F), 0x80 | ((cp >> 6) & 0x3F), 0x80 | (cp & 0x3F));
      } else {
        out.push(0xE0 | (c >> 12), 0x80 | ((c >> 6) & 0x3F), 0x80 | (c & 0x3F));
      }
    }
    return new Uint8Array(out);
  }
  function utf8DecodeBytes(u8) {
    var out = '';
    var i = 0;
    while (i < u8.length) {
      var b = u8[i++];
      if (b < 0x80) { out += String.fromCharCode(b); }
      else if ((b & 0xE0) === 0xC0 && i < u8.length) {
        out += String.fromCharCode(((b & 0x1F) << 6) | (u8[i++] & 0x3F));
      } else if ((b & 0xF0) === 0xE0 && i + 1 < u8.length) {
        out += String.fromCharCode(((b & 0x0F) << 12) | ((u8[i++] & 0x3F) << 6) | (u8[i++] & 0x3F));
      } else if ((b & 0xF8) === 0xF0 && i + 2 < u8.length) {
        var cp = ((b & 0x07) << 18) | ((u8[i++] & 0x3F) << 12) | ((u8[i++] & 0x3F) << 6) | (u8[i++] & 0x3F);
        cp -= 0x10000;
        out += String.fromCharCode(0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
      } else {
        out += String.fromCharCode(b);
      }
    }
    return out;
  }
  var _b64Chars = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  function bytesToBase64(u8) {
    var out = '';
    for (var i = 0; i < u8.length; i += 3) {
      var b0 = u8[i];
      var b1 = (i + 1 < u8.length) ? u8[i + 1] : 0;
      var b2 = (i + 2 < u8.length) ? u8[i + 2] : 0;
      var tri = (b0 << 16) | (b1 << 8) | b2;
      out += _b64Chars[(tri >> 18) & 63];
      out += _b64Chars[(tri >> 12) & 63];
      out += (i + 1 < u8.length) ? _b64Chars[(tri >> 6) & 63] : '=';
      out += (i + 2 < u8.length) ? _b64Chars[tri & 63] : '=';
    }
    return out;
  }
  function base64ToBytes(b64) {
    var bin = g.atob(String(b64 || ''));
    var u8 = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) u8[i] = bin.charCodeAt(i) & 0xFF;
    return u8;
  }

  function Blob(parts, opts) {
    var chunks = [];
    var total = 0;
    if (parts && typeof parts.length === 'number') {
      for (var i = 0; i < parts.length; i++) {
        var p = parts[i];
        var arr = null;
        if (p instanceof Blob) {
          arr = p._bytes;
        } else if (p instanceof ArrayBuffer) {
          arr = new Uint8Array(p);
        } else if (ArrayBuffer.isView(p)) {
          arr = new Uint8Array(p.buffer, p.byteOffset, p.byteLength);
        } else {
          arr = utf8EncodeStr(p === undefined || p === null ? '' : String(p));
        }
        chunks.push(arr);
        total += arr.length;
      }
    }
    var merged = new Uint8Array(total);
    var off = 0;
    for (var ci = 0; ci < chunks.length; ci++) {
      merged.set(chunks[ci], off);
      off += chunks[ci].length;
    }
    this._bytes = merged;
    this.size = merged.length;
    this.type = (opts && opts.type !== undefined) ? String(opts.type).toLowerCase() : '';
  }
  Blob.prototype.slice = function(start, end, contentType) {
    var sz = this._bytes.length;
    var s = (start === undefined) ? 0 : Number(start);
    var e = (end === undefined) ? sz : Number(end);
    if (s < 0) s = Math.max(0, sz + s); else s = Math.min(sz, s);
    if (e < 0) e = Math.max(0, sz + e); else e = Math.min(sz, e);
    var sub = (e > s) ? this._bytes.slice(s, e) : new Uint8Array(0);
    return new Blob([sub], { type: contentType !== undefined ? String(contentType) : '' });
  };
  Blob.prototype.text = function() { return Promise.resolve(utf8DecodeBytes(this._bytes)); };
  Blob.prototype.arrayBuffer = function() {
    var copy = new Uint8Array(this._bytes.length);
    copy.set(this._bytes);
    return Promise.resolve(copy.buffer);
  };
  g.Blob = Blob;

  function File(parts, name, opts) {
    Blob.call(this, parts, opts);
    this.name = String(name || '');
    this.lastModified = (opts && opts.lastModified !== undefined) ? Number(opts.lastModified) : Date.now();
  }
  File.prototype = Object.create(Blob.prototype);
  File.prototype.constructor = File;
  g.File = File;

  function FileReader() {
    this.readyState = 0;
    this.result = null;
    this.error = null;
    this.onload = null;
    this.onloadend = null;
    this.onerror = null;
    attachEventTarget(this);
  }
  FileReader.EMPTY = 0; FileReader.LOADING = 1; FileReader.DONE = 2;
  FileReader.prototype._finish = function(resVal) {
    this.result = resVal;
    this.readyState = 2;
    var ev = new g.Event('load', { bubbles: false });
    ev.target = this;
    this.dispatchEvent(ev);
    var evEnd = new g.Event('loadend', { bubbles: false });
    evEnd.target = this;
    this.dispatchEvent(evEnd);
  };
  FileReader.prototype.readAsText = function(blob) {
    this.readyState = 1;
    var u8 = (blob && blob._bytes) ? blob._bytes : new Uint8Array(0);
    this._finish(utf8DecodeBytes(u8));
  };
  FileReader.prototype.readAsDataURL = function(blob) {
    this.readyState = 1;
    var u8 = (blob && blob._bytes) ? blob._bytes : new Uint8Array(0);
    var mime = (blob && blob.type) ? blob.type : 'application/octet-stream';
    this._finish('data:' + mime + ';base64,' + bytesToBase64(u8));
  };
  FileReader.prototype.readAsArrayBuffer = function(blob) {
    this.readyState = 1;
    var u8 = (blob && blob._bytes) ? blob._bytes : new Uint8Array(0);
    var copy = new Uint8Array(u8.length);
    copy.set(u8);
    this._finish(copy.buffer);
  };
  g.FileReader = FileReader;

  g.URL.createObjectURL = function(blob) {
    if (!blob || !blob._bytes) return '';
    return g.__macweb_blob_create(bytesToBase64(blob._bytes), String(blob.type || ''));
  };
  g.URL.revokeObjectURL = function(url) {
    g.__macweb_blob_revoke(String(url || ''));
  };

  if (g.location && g.location.href) {
    function syncLocationFields(hrefStr) {
      var parsedLoc = new g.URL(hrefStr);
      g.location.href = parsedLoc.href;
      g.location.protocol = parsedLoc.protocol;
      g.location.host = parsedLoc.host;
      g.location.hostname = parsedLoc.hostname;
      g.location.port = parsedLoc.port;
      g.location.pathname = parsedLoc.pathname;
      g.location.search = parsedLoc.search;
      g.location.hash = parsedLoc.hash;
      g.location.origin = parsedLoc.origin;
    }
    syncLocationFields(g.location.href);
    g.location.assign = function(u) { g.location.href = String(u); };
    g.location.replace = function(u) { g.location.href = String(u); };
    g.__macweb_sync_location = syncLocationFields;
  }

  // History API (pushState / replaceState)
  g.history = {
    state: null,
    length: 1,
    pushState: function(state, title, url) {
      this.state = state !== undefined ? state : null;
      this.length += 1;
      if (url !== undefined && url !== null && String(url).length > 0) {
        var resolved = g.__macweb_history_state(String(url), false);
        if (resolved && g.__macweb_sync_location) g.__macweb_sync_location(resolved);
        if (g.document) g.document.URL = g.location.href;
      }
    },
    replaceState: function(state, title, url) {
      this.state = state !== undefined ? state : null;
      if (url !== undefined && url !== null && String(url).length > 0) {
        var resolved = g.__macweb_history_state(String(url), true);
        if (resolved && g.__macweb_sync_location) g.__macweb_sync_location(resolved);
        if (g.document) g.document.URL = g.location.href;
      }
    },
    back: function() {},
    forward: function() {},
    go: function() {}
  };

  // Window Scroll API (scrollTo / scrollBy / scrollY / pageYOffset)
  Object.defineProperty(g, 'scrollY', { enumerable: true, configurable: true, get: function() { return g.__macweb_get_scroll_y(); } });
  Object.defineProperty(g, 'pageYOffset', { enumerable: true, configurable: true, get: function() { return g.__macweb_get_scroll_y(); } });
  Object.defineProperty(g, 'scrollX', { enumerable: true, configurable: true, get: function() { return 0; } });
  Object.defineProperty(g, 'pageXOffset', { enumerable: true, configurable: true, get: function() { return 0; } });
  g.scrollTo = function(xOrOpts, y) {
    var top = (typeof xOrOpts === 'object' && xOrOpts !== null) ? (Number(xOrOpts.top) || 0) : (Number(y) || 0);
    g.__macweb_scroll(top, false);
    if (g.dispatchEvent) g.dispatchEvent(new g.Event('scroll'));
  };
  g.scroll = g.scrollTo;
  g.scrollBy = function(dxOrOpts, dy) {
    var delta = (typeof dxOrOpts === 'object' && dxOrOpts !== null) ? (Number(dxOrOpts.top) || 0) : (Number(dy) || 0);
    g.__macweb_scroll(delta, true);
    if (g.dispatchEvent) g.dispatchEvent(new g.Event('scroll'));
  };

  // Web Crypto API (getRandomValues / randomUUID)
  g.crypto = {
    getRandomValues: function(typedArray) {
      if (!typedArray || !typedArray.buffer || typeof typedArray.byteLength !== 'number') {
        throw new TypeError('Expected TypedArray');
      }
      var bytes = g.__macweb_random_bytes(typedArray.byteLength);
      var view = new Uint8Array(typedArray.buffer, typedArray.byteOffset, typedArray.byteLength);
      for (var i = 0; i < view.length; i++) view[i] = bytes[i] & 255;
      return typedArray;
    },
    randomUUID: function() {
      var b = new Uint8Array(16);
      this.getRandomValues(b);
      b[6] = (b[6] & 0x0f) | 0x40;
      b[8] = (b[8] & 0x3f) | 0x80;
      var hex = [];
      for (var i = 0; i < 16; i++) hex.push((b[i] < 16 ? '0' : '') + b[i].toString(16));
      return hex.slice(0,4).join('') + '-' + hex.slice(4,6).join('') + '-' +
             hex.slice(6,8).join('') + '-' + hex.slice(8,10).join('') + '-' + hex.slice(10,16).join('');
    }
  };

  // Clipboard API (navigator.clipboard.writeText / readText)
  if (g.navigator) {
    g.navigator.clipboard = {
      writeText: function(txt) {
        g.__macweb_clipboard_write(String(txt === undefined || txt === null ? '' : txt));
        return Promise.resolve();
      },
      readText: function() {
        return Promise.resolve(g.__macweb_clipboard_read());
      }
    };
  }

  // Encoding API (TextEncoder / TextDecoder)
  function TextEncoder() {
    this.encoding = 'utf-8';
  }
  TextEncoder.prototype.encode = function(str) {
    var s = String(str === undefined || str === null ? '' : str);
    var out = [];
    for (var i = 0; i < s.length; i++) {
      var cp = s.charCodeAt(i);
      if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.length) {
        var lo = s.charCodeAt(i + 1);
        if (lo >= 0xDC00 && lo <= 0xDFFF) {
          cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          i++;
        }
      }
      if (cp < 0x80) {
        out.push(cp);
      } else if (cp < 0x800) {
        out.push(0xC0 | (cp >> 6), 0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
        out.push(0xE0 | (cp >> 12), 0x80 | ((cp >> 6) & 0x3F), 0x80 | (cp & 0x3F));
      } else {
        out.push(0xF0 | (cp >> 18), 0x80 | ((cp >> 12) & 0x3F), 0x80 | ((cp >> 6) & 0x3F), 0x80 | (cp & 0x3F));
      }
    }
    return new Uint8Array(out);
  };
  TextEncoder.prototype.encodeInto = function(str, dest) {
    var encoded = this.encode(str);
    var n = Math.min(encoded.length, dest.length);
    for (var i = 0; i < n; i++) dest[i] = encoded[i];
    return { read: String(str || '').length, written: n };
  };
  g.TextEncoder = TextEncoder;

  function TextDecoder(label, opts) {
    var enc = String(label || 'utf-8').trim().toLowerCase();
    if (enc === 'latin1' || enc === 'iso-8859-1' || enc === 'windows-1252' || enc === 'ascii') {
      this.encoding = enc;
    } else {
      this.encoding = 'utf-8';
    }
    this.fatal = !!(opts && opts.fatal);
    this.ignoreBOM = !!(opts && opts.ignoreBOM);
  }
  TextDecoder.prototype.decode = function(input) {
    if (!input) return '';
    var bytes;
    if (input instanceof Uint8Array) bytes = input;
    else if (input instanceof ArrayBuffer) bytes = new Uint8Array(input);
    else if (input.buffer instanceof ArrayBuffer) bytes = new Uint8Array(input.buffer, input.byteOffset || 0, input.byteLength || input.buffer.byteLength);
    else return '';
    if (this.encoding !== 'utf-8') {
      var s1 = '';
      for (var k = 0; k < bytes.length; k++) s1 += String.fromCharCode(bytes[k]);
      return s1;
    }
    var i = 0;
    if (!this.ignoreBOM && bytes.length >= 3 && bytes[0] === 0xEF && bytes[1] === 0xBB && bytes[2] === 0xBF) i = 3;
    var out = '';
    while (i < bytes.length) {
      var b0 = bytes[i++];
      if (b0 < 0x80) {
        out += String.fromCharCode(b0);
      } else if ((b0 & 0xE0) === 0xC0 && i < bytes.length) {
        var b1 = bytes[i++];
        out += String.fromCharCode(((b0 & 0x1F) << 6) | (b1 & 0x3F));
      } else if ((b0 & 0xF0) === 0xE0 && i + 1 < bytes.length) {
        var b1b = bytes[i++], b2 = bytes[i++];
        out += String.fromCharCode(((b0 & 0x0F) << 12) | ((b1b & 0x3F) << 6) | (b2 & 0x3F));
      } else if ((b0 & 0xF8) === 0xF0 && i + 2 < bytes.length) {
        var c1 = bytes[i++], c2 = bytes[i++], c3 = bytes[i++];
        var cp = ((b0 & 0x07) << 18) | ((c1 & 0x3F) << 12) | ((c2 & 0x3F) << 6) | (c3 & 0x3F);
        cp -= 0x10000;
        out += String.fromCharCode(0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
      } else {
        out += '\uFFFD';
      }
    }
    return out;
  };
  g.TextDecoder = TextDecoder;

  // Real Event / CustomEvent + EventTarget mixin (addEventListener / removeEventListener / dispatchEvent bubbling!)
  g.Event = function(type, opts) {
    this.type = String(type || '');
    this.bubbles = !!(opts && opts.bubbles);
    this.cancelable = !!(opts && opts.cancelable);
    this.defaultPrevented = false;
    this._stopped = false;
    this._stoppedImmediate = false;
    this.target = null;
    this.currentTarget = null;
    this.eventPhase = 0;
    this.timeStamp = g.performance.now();
    this.preventDefault = function() { if (this.cancelable) this.defaultPrevented = true; };
    this.stopPropagation = function() { this._stopped = true; };
    this.stopImmediatePropagation = function() { this._stopped = true; this._stoppedImmediate = true; };
  };
  g.CustomEvent = function(type, opts) {
    g.Event.call(this, type, opts);
    this.detail = opts ? opts.detail : null;
  };
  g.CustomEvent.prototype = Object.create(g.Event.prototype);
  g.CustomEvent.prototype.constructor = g.CustomEvent;

  function attachEventTarget(obj) {
    obj.__listeners = Object.create(null);
    obj.addEventListener = function(type, fn) {
      if (typeof fn !== 'function') return;
      var t = String(type || '').toLowerCase();
      if (!this.__listeners[t]) this.__listeners[t] = [];
      if (this.__listeners[t].indexOf(fn) < 0) this.__listeners[t].push(fn);
    };
    obj.removeEventListener = function(type, fn) {
      var t = String(type || '').toLowerCase();
      var arr = this.__listeners[t];
      if (!arr) return;
      var i = arr.indexOf(fn);
      if (i >= 0) arr.splice(i, 1);
    };
    obj.dispatchEvent = function(ev) {
      if (!ev || !ev.type) return true;
      var t = String(ev.type).toLowerCase();
      if (!ev.target) ev.target = this;
      var cur = this;
      var depth = 0;
      while (cur && depth < 32) {
        ev.currentTarget = cur;
        ev.eventPhase = (cur === ev.target) ? 2 : 3;
        var onProp = cur['on' + t];
        if (typeof onProp === 'function') {
          try { onProp.call(cur, ev); } catch (e) { g.console.error('[Event] ' + e); }
        }
        var arr = cur.__listeners && cur.__listeners[t] ? cur.__listeners[t].slice() : null;
        if (arr && !ev._stoppedImmediate) {
          for (var i = 0; i < arr.length; i++) {
            try { arr[i].call(cur, ev); } catch (e) { g.console.error('[Event] ' + e); }
            if (ev._stoppedImmediate) break;
          }
        }
        if (ev._stopped || ev._stoppedImmediate || !ev.bubbles) break;
        if (cur === g) break;
        cur = cur.parentNode || (cur === g.document ? g : g.document);
        depth++;
      }
      ev.eventPhase = 0;
      return !ev.defaultPrevented;
    };
  }

  attachEventTarget(g);

  // AbortSignal & AbortController
  function AbortSignal() {
    this.aborted = false;
    this.reason = undefined;
    this.onabort = null;
    attachEventTarget(this);
  }
  AbortSignal.prototype.throwIfAborted = function() {
    if (this.aborted) throw this.reason;
  };
  AbortSignal.abort = function(reason) {
    var s = new AbortSignal();
    s.aborted = true;
    s.reason = reason !== undefined ? reason : { name: 'AbortError', message: 'The operation was aborted.' };
    return s;
  };
  g.AbortSignal = AbortSignal;

  function AbortController() {
    this.signal = new AbortSignal();
  }
  AbortController.prototype.abort = function(reason) {
    if (this.signal.aborted) return;
    this.signal.aborted = true;
    this.signal.reason = reason !== undefined ? reason : { name: 'AbortError', message: 'The operation was aborted.' };
    this.signal.dispatchEvent(new g.Event('abort', { bubbles: false }));
  };
  g.AbortController = AbortController;

  // Real setTimeout + dedicated requestAnimationFrame/cancelAnimationFrame queue (pumped via WebEngine::poll!)
  var __timers = [];
  var __nextTimerId = 1;
  var __rafQueue = [];
  var __nextRafId = 1;
  g.setTimeout = function(fn, delay) {
    var id = __nextTimerId++;
    var d = Number(delay) || 0;
    var cb = (typeof fn === 'function') ? fn : (typeof fn === 'string' ? function() { (0, eval)(fn); } : null);
    if (cb && __timers.length < 64) {
      __timers.push({ id: id, fn: cb, delay: d });
    }
    return id;
  };
  g.clearTimeout = function(id) {
    __timers = __timers.filter(function(t) { return t.id !== id; });
  };
  g.setInterval = function() { return __nextTimerId++; };
  g.clearInterval = function() {};
  g.requestAnimationFrame = function(cb) {
    var id = __nextRafId++;
    if (typeof cb === 'function' && __rafQueue.length < 64) {
      __rafQueue.push({ id: id, cb: cb });
    }
    return id;
  };
  g.cancelAnimationFrame = function(id) {
    __rafQueue = __rafQueue.filter(function(r) { return r.id !== id; });
  };
  g.__macweb_has_raf = function() { return __rafQueue.length > 0; };
  g.__macweb_pump_raf = function() {
    if (__rafQueue.length === 0) return 0;
    var batch = __rafQueue.slice();
    __rafQueue.length = 0;
    var ts = g.performance.now();
    for (var i = 0; i < batch.length; i++) {
      try { batch[i].cb(ts); } catch (e) { g.console.error('[rAF] ' + e); }
    }
    return batch.length;
  };
  g.__macweb_pump_timers = function() {
    var steps = 0;
    while (__timers.length > 0 && steps < 24) {
      var batch = [];
      var rest = [];
      for (var i = 0; i < __timers.length; i++) {
        if (__timers[i].delay <= 250) batch.push(__timers[i]);
        else rest.push(__timers[i]);
      }
      __timers = rest;
      if (batch.length === 0) break;
      batch.sort(function(a, b) { return a.delay - b.delay; });
      for (var j = 0; j < batch.length; j++) {
        try { batch[j].fn(); } catch (e) { g.console.error('[Timer] ' + e); }
        steps++;
      }
    }
  };

  function makeClassList(el) {
    function list() { return (el.className || '').trim().split(/\s+/).filter(Boolean); }
    return {
      add: function() {
        var cur = list();
        for (var i = 0; i < arguments.length; i++) if (cur.indexOf(arguments[i]) < 0) cur.push(arguments[i]);
        el.className = cur.join(' ');
      },
      remove: function() {
        var rem = Array.prototype.slice.call(arguments);
        el.className = list().filter(function(c) { return rem.indexOf(c) < 0; }).join(' ');
      },
      contains: function(c) { return list().indexOf(c) >= 0; },
      toggle: function(c, force) {
        var has = this.contains(c);
        var want = (force === undefined) ? !has : !!force;
        if (want) this.add(c); else this.remove(c);
        return want;
      }
    };
  }

  function cssPropToCamel(prop) {
    var s = String(prop || '').trim();
    if (s.indexOf('--') === 0) return s; // Preserve CSS custom properties verbatim!
    return s.toLowerCase().replace(/-([a-z])/g, function(_, ch) { return ch.toUpperCase(); });
  }

  function makeStyleObj(el) {
    var st = {};
    Object.defineProperty(st, 'setProperty', {
      enumerable: false,
      value: function(k, v) { st[cssPropToCamel(k)] = String(v); if (el) el.__dirtyStyle = true; }
    });
    Object.defineProperty(st, 'getPropertyValue', {
      enumerable: false,
      value: function(k) { var v = st[cssPropToCamel(k)]; return v !== undefined ? String(v) : ''; }
    });
    Object.defineProperty(st, 'removeProperty', {
      enumerable: false,
      value: function(k) { var ck = cssPropToCamel(k); var old = st[ck] || ''; delete st[ck]; if (el) el.__dirtyStyle = true; return old; }
    });
    return st;
  }

  function applyInlineStyleString(styleObj, cssText) {
    if (!cssText) return;
    String(cssText).split(';').forEach(function(decl) {
      var colon = decl.indexOf(':');
      if (colon <= 0) return;
      var k = cssPropToCamel(decl.slice(0, colon));
      var v = decl.slice(colon + 1).trim();
      if (k) styleObj[k] = v;
    });
  }

  function makeCanvas2DContext(el) {
    var curX = 0, curY = 0, startX = 0, startY = 0;
    var subpaths = [];
    var curSub = null;
    var stateStack = [];
    function mulMat(m1, m2) {
      return [
        m1[0]*m2[0] + m1[2]*m2[1], m1[1]*m2[0] + m1[3]*m2[1],
        m1[0]*m2[2] + m1[2]*m2[3], m1[1]*m2[2] + m1[3]*m2[3],
        m1[0]*m2[4] + m1[2]*m2[5] + m1[4], m1[1]*m2[4] + m1[3]*m2[5] + m1[5]
      ];
    }
    var ctx = {
      canvas: el,
      fillStyle: '#000000',
      strokeStyle: '#000000',
      lineWidth: 1,
      lineDashOffset: 0,
      _lineDash: [],
      globalAlpha: 1,
      font: '12px sans-serif',
      textAlign: 'left',
      textBaseline: 'alphabetic',
      _mat: [1, 0, 0, 1, 0, 0],
      _key: function() { return el.id || el.__canvasKey || '__canvas_0'; },
      _w: function() { return Number(el.width) || 300; },
      _h: function() { return Number(el.height) || 150; },
      save: function() {
        stateStack.push({
          fillStyle: this.fillStyle, strokeStyle: this.strokeStyle,
          lineWidth: this.lineWidth, lineDashOffset: this.lineDashOffset,
          lineDash: this._lineDash.slice(), globalAlpha: this.globalAlpha,
          font: this.font, textAlign: this.textAlign, textBaseline: this.textBaseline,
          mat: this._mat.slice()
        });
      },
      restore: function() {
        var s = stateStack.pop();
        if (!s) return;
        this.fillStyle = s.fillStyle; this.strokeStyle = s.strokeStyle;
        this.lineWidth = s.lineWidth; this.lineDashOffset = s.lineDashOffset;
        this._lineDash = s.lineDash; this.globalAlpha = s.globalAlpha;
        this.font = s.font; this.textAlign = s.textAlign; this.textBaseline = s.textBaseline;
        this._mat = s.mat;
      },
      setLineDash: function(segs) {
        if (!Array.isArray(segs)) return;
        var clean = [];
        for (var i = 0; i < segs.length; i++) {
          var v = Number(segs[i]);
          if (!isFinite(v) || v < 0) return;
          clean.push(v);
        }
        if ((clean.length & 1) === 1) clean = clean.concat(clean);
        this._lineDash = clean;
      },
      getLineDash: function() { return this._lineDash.slice(); },
      createImageData: function(a, b) {
        var iw = (a && typeof a === 'object') ? (Number(a.width) || 1) : (Number(a) || 1);
        var ih = (a && typeof a === 'object') ? (Number(a.height) || 1) : (Number(b) || 1);
        iw = Math.max(1, Math.floor(Math.abs(iw)));
        ih = Math.max(1, Math.floor(Math.abs(ih)));
        return { width: iw, height: ih, data: new Uint8ClampedArray(iw * ih * 4) };
      },
      getImageData: function(sx, sy, sw, sh) {
        var rw = Math.max(1, Math.floor(Math.abs(Number(sw) || 0)));
        var rh = Math.max(1, Math.floor(Math.abs(Number(sh) || 0)));
        var ab = g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'getImageData',
                                      Number(sx) || 0, Number(sy) || 0, Number(sw) || 0, Number(sh) || 0);
        return { width: rw, height: rh, data: ab ? new Uint8ClampedArray(ab) : new Uint8ClampedArray(rw * rh * 4) };
      },
      putImageData: function(imgData, dx, dy) {
        if (!imgData || !imgData.data) return;
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'putImageData',
                             Number(dx) || 0, Number(dy) || 0, Number(imgData.width) || 0, Number(imgData.height) || 0,
                             imgData.data);
      },
      translate: function(x, y) { this._mat = mulMat(this._mat, [1, 0, 0, 1, Number(x)||0, Number(y)||0]); },
      scale: function(x, y) { this._mat = mulMat(this._mat, [Number(x)||1, 0, 0, Number(y)||1, 0, 0]); },
      rotate: function(a) { var c = Math.cos(a), s = Math.sin(a); this._mat = mulMat(this._mat, [c, s, -s, c, 0, 0]); },
      setTransform: function(a, b, c, d, e, f) { this._mat = [a, b, c, d, e, f]; },
      resetTransform: function() { this._mat = [1, 0, 0, 1, 0, 0]; },
      createLinearGradient: function(x0, y0, x1, y1) {
        return {
          __isGradient: true,
          x0: Number(x0) || 0, y0: Number(y0) || 0,
          x1: Number(x1) || 0, y1: Number(y1) || 0,
          stops: [],
          addColorStop: function(offset, color) {
            this.stops.push({ o: Number(offset) || 0, c: String(color || '#000000') });
          }
        };
      },
      clearRect: function(x, y, w, h) {
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'clearRect', x, y, w, h);
      },
      fillRect: function(x, y, w, h) {
        var fs = (this.fillStyle && this.fillStyle.__isGradient) ? this.fillStyle : String(this.fillStyle);
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'fillRect', x, y, w, h, fs, this.globalAlpha, this.lineWidth, this._mat);
      },
      strokeRect: function(x, y, w, h) {
        var ss = (this.strokeStyle && this.strokeStyle.__isGradient) ? this.strokeStyle : String(this.strokeStyle);
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'strokeRect', x, y, w, h, ss, this.globalAlpha, this.lineWidth, this._mat, this._lineDash, this.lineDashOffset);
      },
      drawImage: function(src) {
        if (!src) return;
        var kind = (src.tagName === 'CANVAS') ? 'canvas' : 'img';
        var idOrUrl = (kind === 'canvas') ? (src.id || src.__canvasKey || '__canvas_0') : String(src.src || (src.getAttribute && src.getAttribute('src')) || '');
        var sx = 0, sy = 0, sw = -1, sh = -1, dx = 0, dy = 0, dw = -1, dh = -1;
        if (arguments.length === 3) {
          dx = Number(arguments[1]) || 0; dy = Number(arguments[2]) || 0;
        } else if (arguments.length === 5) {
          dx = Number(arguments[1]) || 0; dy = Number(arguments[2]) || 0;
          dw = Number(arguments[3]) || 0; dh = Number(arguments[4]) || 0;
        } else if (arguments.length >= 9) {
          sx = Number(arguments[1]) || 0; sy = Number(arguments[2]) || 0;
          sw = Number(arguments[3]) || 0; sh = Number(arguments[4]) || 0;
          dx = Number(arguments[5]) || 0; dy = Number(arguments[6]) || 0;
          dw = Number(arguments[7]) || 0; dh = Number(arguments[8]) || 0;
        }
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'drawImage',
                             kind, idOrUrl, sx, sy, sw, sh, dx, dy, dw, dh, this.globalAlpha, this._mat);
      },
      beginPath: function() { subpaths = []; curSub = null; },
      moveTo: function(x, y) {
        curX = startX = Number(x) || 0; curY = startY = Number(y) || 0;
        curSub = { closed: false, pts: [curX, curY] };
        subpaths.push(curSub);
      },
      lineTo: function(x, y) {
        var nx = Number(x) || 0, ny = Number(y) || 0;
        if (!curSub) { this.moveTo(nx, ny); return; }
        curSub.pts.push(nx, ny); curX = nx; curY = ny;
      },
      closePath: function() {
        if (curSub) { curSub.closed = true; curX = startX; curY = startY; }
      },
      rect: function(x, y, w, h) {
        this.moveTo(x, y); this.lineTo(x + w, y); this.lineTo(x + w, y + h); this.lineTo(x, y + h); this.closePath();
      },
      arc: function(cx, cy, r, sa, ea, ccw) {
        r = Math.max(0, Number(r) || 0);
        var diff = ea - sa;
        if (ccw) {
          if (diff >= 0) diff = diff - Math.PI * 2 * (Math.floor(diff / (Math.PI * 2)) + 1);
          if (diff < -Math.PI * 2) diff = -Math.PI * 2;
        } else {
          if (diff <= 0) diff = diff + Math.PI * 2 * (Math.floor(-diff / (Math.PI * 2)) + 1);
          if (diff > Math.PI * 2) diff = Math.PI * 2;
        }
        var steps = Math.max(8, Math.min(72, Math.ceil(Math.abs(diff) * Math.max(6, r * 0.4))));
        for (var i = 0; i <= steps; i++) {
          var a = sa + (diff * i) / steps;
          var px = cx + Math.cos(a) * r, py = cy + Math.sin(a) * r;
          if (i === 0 && !curSub) this.moveTo(px, py);
          else this.lineTo(px, py);
        }
      },
      arcTo: function(x1, y1, x2, y2, r) {
        x1 = Number(x1) || 0; y1 = Number(y1) || 0;
        x2 = Number(x2) || 0; y2 = Number(y2) || 0;
        r = Number(r) || 0;
        if (r < 0) return;
        if (!curSub) { this.moveTo(x1, y1); return; }
        var x0 = curX, y0 = curY;
        var dx0 = x0 - x1, dy0 = y0 - y1;
        var dx2 = x2 - x1, dy2 = y2 - y1;
        var l0 = Math.hypot(dx0, dy0), l2 = Math.hypot(dx2, dy2);
        if (r === 0 || l0 < 1e-6 || l2 < 1e-6) { this.lineTo(x1, y1); return; }
        var u0x = dx0 / l0, u0y = dy0 / l0;
        var u2x = dx2 / l2, u2y = dy2 / l2;
        var cross = u0x * u2y - u0y * u2x;
        if (Math.abs(cross) < 1e-6) { this.lineTo(x1, y1); return; }
        var dot = Math.max(-1, Math.min(1, u0x * u2x + u0y * u2y));
        var halfAngle = Math.acos(dot) * 0.5;
        var tanDist = r / Math.tan(halfAngle);
        var t1x = x1 + u0x * tanDist, t1y = y1 + u0y * tanDist;
        var t2x = x1 + u2x * tanDist, t2y = y1 + u2y * tanDist;
        var sign = cross > 0 ? 1 : -1;
        var cx = t1x - u0y * r * sign, cy = t1y + u0x * r * sign;
        var a1 = Math.atan2(t1y - cy, t1x - cx);
        var a2 = Math.atan2(t2y - cy, t2x - cx);
        this.lineTo(t1x, t1y);
        this.arc(cx, cy, r, a1, a2, cross > 0);
      },
      ellipse: function(cx, cy, rx, ry, rot, sa, ea, ccw) {
        cx = Number(cx) || 0; cy = Number(cy) || 0;
        rx = Math.max(0, Number(rx) || 0); ry = Math.max(0, Number(ry) || 0);
        rot = Number(rot) || 0; sa = Number(sa) || 0; ea = Number(ea) || 0;
        var diff = ea - sa;
        if (ccw) {
          if (diff >= 0) diff = diff - Math.PI * 2 * (Math.floor(diff / (Math.PI * 2)) + 1);
          if (diff < -Math.PI * 2) diff = -Math.PI * 2;
        } else {
          if (diff <= 0) diff = diff + Math.PI * 2 * (Math.floor(-diff / (Math.PI * 2)) + 1);
          if (diff > Math.PI * 2) diff = Math.PI * 2;
        }
        var maxR = Math.max(rx, ry);
        var steps = Math.max(12, Math.min(72, Math.ceil(Math.abs(diff) * Math.max(6, maxR * 0.4))));
        var cr = Math.cos(rot), sr = Math.sin(rot);
        for (var i = 0; i <= steps; i++) {
          var a = sa + (diff * i) / steps;
          var ex = rx * Math.cos(a), ey = ry * Math.sin(a);
          var px = cx + ex * cr - ey * sr;
          var py = cy + ex * sr + ey * cr;
          if (i === 0 && !curSub) this.moveTo(px, py);
          else this.lineTo(px, py);
        }
      },
      quadraticCurveTo: function(cpx, cpy, x, y) {
        if (!curSub) this.moveTo(cpx, cpy);
        var x0 = curX, y0 = curY;
        for (var i = 1; i <= 12; i++) {
          var t = i / 12, mt = 1 - t;
          this.lineTo(mt*mt*x0 + 2*mt*t*cpx + t*t*x, mt*mt*y0 + 2*mt*t*cpy + t*t*y);
        }
      },
      bezierCurveTo: function(cp1x, cp1y, cp2x, cp2y, x, y) {
        if (!curSub) this.moveTo(cp1x, cp1y);
        var x0 = curX, y0 = curY;
        for (var i = 1; i <= 16; i++) {
          var t = i / 16, mt = 1 - t;
          this.lineTo(mt*mt*mt*x0 + 3*mt*mt*t*cp1x + 3*mt*t*t*cp2x + t*t*t*x,
                      mt*mt*mt*y0 + 3*mt*mt*t*cp1y + 3*mt*t*t*cp2y + t*t*t*y);
        }
      },
      fill: function() {
        var fs = (this.fillStyle && this.fillStyle.__isGradient) ? this.fillStyle : String(this.fillStyle);
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'fillPath', subpaths, fs, this.globalAlpha, this.lineWidth, this._mat);
      },
      stroke: function() {
        var ss = (this.strokeStyle && this.strokeStyle.__isGradient) ? this.strokeStyle : String(this.strokeStyle);
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'strokePath', subpaths, ss, this.globalAlpha, this.lineWidth, this._mat, this._lineDash, this.lineDashOffset);
      },
      fillText: function(txt, x, y) {
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'fillText', String(txt), x, y, String(this.fillStyle), this.globalAlpha, String(this.font), String(this.textAlign), String(this.textBaseline), this._mat);
      },
      strokeText: function(txt, x, y) {
        g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'strokeText', String(txt), x, y, String(this.strokeStyle), this.globalAlpha, String(this.font), String(this.textAlign), String(this.textBaseline), this._mat);
      },
      measureText: function(txt) {
        var w = g.__macweb_canvas_op(this._key(), this._w(), this._h(), 'measureText', String(txt), String(this.font));
        return { width: Number(w) || 0 };
      }
    };
    return ctx;
  }

  var doc = g.document;
  attachEventTarget(doc);
  doc.__elementsById = Object.create(null);
  doc.__links = [];
  doc.__canvases = [];
  doc.__created = [];

  var __mutObservers = [];
  function notifyMutation(target, type, detail) {
    if (!__mutObservers.length) return;
    for (var i = 0; i < __mutObservers.length; i++) {
      var obs = __mutObservers[i];
      for (var j = 0; j < obs._targets.length; j++) {
        var cfg = obs._targets[j];
        var matches = (cfg.target === target);
        if (!matches && cfg.opts.subtree) {
          var p = target ? target.parentNode : null;
          var depth = 0;
          while (p && depth < 16) {
            if (p === cfg.target) { matches = true; break; }
            p = p.parentNode;
            depth++;
          }
        }
        if (!matches) continue;
        if (type === 'attributes' && !cfg.opts.attributes) continue;
        if (type === 'childList' && !cfg.opts.childList) continue;
        if (type === 'characterData' && !cfg.opts.characterData && !cfg.opts.childList) continue;
        var rec = {
          type: type,
          target: target,
          addedNodes: (detail && detail.addedNodes) || [],
          removedNodes: (detail && detail.removedNodes) || [],
          attributeName: (detail && detail.attributeName) || null,
          oldValue: (detail && detail.oldValue !== undefined) ? detail.oldValue : null
        };
        obs._records.push(rec);
        if (!obs._scheduled) {
          obs._scheduled = true;
          (function(o) {
            Promise.resolve().then(function() {
              o._scheduled = false;
              if (o._records.length > 0 && typeof o._cb === 'function') {
                var batch = o._records.slice();
                o._records.length = 0;
                try { o._cb(batch, o); } catch (e) { g.console.error('[MutationObserver] ' + e); }
              }
            });
          })(obs);
        }
        break;
      }
    }
  }

  function matchCompoundSelector(el, comp) {
    if (!el || el.nodeType !== 1 || !comp) return false;
    var s = comp.trim();
    if (!s || s === '*') return true;
    var idx = 0;
    if (/^[a-z0-9_-]/i.test(s)) {
      var tm = s.match(/^([a-z0-9_-]+)/i);
      if (tm) {
        if (el.tagName !== tm[1].toUpperCase()) return false;
        idx = tm[1].length;
      }
    }
    while (idx < s.length) {
      var ch = s.charAt(idx);
      if (ch === '#') {
        var im = s.slice(idx + 1).match(/^([a-z0-9_-]+)/i);
        if (!im || el.id !== im[1]) return false;
        idx += 1 + im[1].length;
      } else if (ch === '.') {
        var cm = s.slice(idx + 1).match(/^([a-z0-9_-]+)/i);
        if (!cm || !el.classList || !el.classList.contains(cm[1])) return false;
        idx += 1 + cm[1].length;
      } else if (ch === '[') {
        var closeB = s.indexOf(']', idx + 1);
        if (closeB < 0) return false;
        var inside = s.slice(idx + 1, closeB).trim();
        var eq = inside.indexOf('=');
        if (eq < 0) {
          if (!el.hasAttribute || !el.hasAttribute(inside)) return false;
        } else {
          var ak = inside.slice(0, eq).trim();
          var av = inside.slice(eq + 1).trim().replace(/^["']|["']$/g, '');
          if (!el.getAttribute || el.getAttribute(ak) !== av) return false;
        }
        idx = closeB + 1;
      } else {
        idx++;
      }
    }
    return true;
  }

  function matchSingleSelector(el, sel) {
    var tokens = sel.trim().replace(/\s*>\s*/g, ' > ').split(/\s+/).filter(Boolean);
    if (!tokens.length) return false;
    var ti = tokens.length - 1;
    if (!matchCompoundSelector(el, tokens[ti])) return false;
    ti--;
    var cur = el;
    while (ti >= 0) {
      var direct = false;
      if (tokens[ti] === '>') { direct = true; ti--; if (ti < 0) return false; }
      var want = tokens[ti];
      if (direct) {
        cur = cur.parentNode;
        if (!cur || cur.nodeType !== 1 || !matchCompoundSelector(cur, want)) return false;
      } else {
        var found = null;
        var p = cur.parentNode;
        while (p && p.nodeType === 1) {
          if (matchCompoundSelector(p, want)) { found = p; break; }
          p = p.parentNode;
        }
        if (!found) return false;
        cur = found;
      }
      ti--;
    }
    return true;
  }

  function matchSelector(el, selStr) {
    if (!el || el.nodeType !== 1 || typeof selStr !== 'string') return false;
    var parts = selStr.split(',');
    for (var i = 0; i < parts.length; i++) {
      var p = parts[i].trim();
      if (p && matchSingleSelector(el, p)) return true;
    }
    return false;
  }

  function querySubtree(root, sel, all) {
    var out = [];
    function walk(n) {
      if (!n || !n.children) return false;
      for (var i = 0; i < n.children.length; i++) {
        var ch = n.children[i];
        if (matchSelector(ch, sel)) {
          out.push(ch);
          if (!all) return true;
        }
        if (walk(ch) && !all) return true;
      }
      return false;
    }
    walk(root);
    return all ? out : (out[0] || null);
  }

  function makeElement(tag) {
    var upper = String(tag || 'DIV').toUpperCase();
    var _innerHTML = '';
    var _textContent = '';
    var _className = '';
    var el = {
      tagName: upper,
      nodeName: upper,
      nodeType: upper === '#FRAGMENT' ? 11 : 1,
      id: '',
      value: '',
      checked: false,
      open: false,
      returnValue: '',
      width: 300,
      height: 150,
      href: '',
      rel: '',
      type: '',
      media: '',
      src: '',
      parentNode: null,
      parentElement: null,
      dataset: {},
      children: [],
      childNodes: [],
      attributes: {},
      __dirtyHtml: false,
      __dirtyText: false,
      __dirtyClass: false,
      __dirtyStyle: false,
      __dirtyDataset: false,
      __dirtyOpen: false,
      __isModal: false,
      setAttribute: function(k, v) {
        var lk = String(k || '').toLowerCase();
        var oldVal = Object.prototype.hasOwnProperty.call(this.attributes, lk) ? this.attributes[lk] : null;
        var sv = String(v);
        this.attributes[lk] = sv;
        if (lk === 'id') { this.id = sv; if (sv) doc.__elementsById[sv] = this; }
        else if (lk === 'class') this.className = sv;
        else if (lk === 'href') this.href = sv;
        else if (lk === 'rel') this.rel = sv;
        else if (lk === 'type') this.type = sv;
        else if (lk === 'media') this.media = sv;
        else if (lk === 'src') this.src = sv;
        else if (lk === 'open') { this.open = true; this.__dirtyOpen = true; }
        else if (lk === 'width') this.width = parseInt(sv, 10) || this.width;
        else if (lk === 'height') this.height = parseInt(sv, 10) || this.height;
        else if (lk === 'style') { applyInlineStyleString(this.style, sv); this.__dirtyStyle = true; }
        else if (lk.indexOf('data-') === 0) { this.dataset[cssPropToCamel(lk.slice(5))] = sv; this.__dirtyDataset = true; }
        notifyMutation(this, 'attributes', { attributeName: lk, oldValue: oldVal });
      },
      getAttribute: function(k) {
        var lk = String(k || '').toLowerCase();
        if (Object.prototype.hasOwnProperty.call(this.attributes, lk)) return this.attributes[lk];
        if (lk === 'id' && this.id) return this.id;
        if (lk === 'class' && this.className) return this.className;
        if (lk === 'href' && this.href) return this.href;
        if (lk === 'rel' && this.rel) return this.rel;
        if (lk === 'type' && this.type) return this.type;
        if (lk === 'media' && this.media) return this.media;
        if (lk === 'src' && this.src) return this.src;
        if (lk === 'open' && this.open) return '';
        if (lk.indexOf('data-') === 0) {
          var dk = cssPropToCamel(lk.slice(5));
          if (Object.prototype.hasOwnProperty.call(this.dataset, dk)) return this.dataset[dk];
        }
        return null;
      },
      hasAttribute: function(k) { return this.getAttribute(k) !== null; },
      removeAttribute: function(k) {
        var lk = String(k || '').toLowerCase();
        var oldVal = Object.prototype.hasOwnProperty.call(this.attributes, lk) ? this.attributes[lk] : null;
        delete this.attributes[lk];
        if (lk === 'id' && this.id) {
          if (doc.__elementsById[this.id] === this) delete doc.__elementsById[this.id];
          this.id = '';
        } else if (lk === 'class') this.className = '';
        else if (lk === 'href') this.href = '';
        else if (lk === 'rel') this.rel = '';
        else if (lk === 'type') this.type = '';
        else if (lk === 'media') this.media = '';
        else if (lk === 'src') this.src = '';
        else if (lk === 'open') { this.open = false; this.__isModal = false; this.__dirtyOpen = true; }
        else if (lk.indexOf('data-') === 0) { delete this.dataset[cssPropToCamel(lk.slice(5))]; this.__dirtyDataset = true; }
        notifyMutation(this, 'attributes', { attributeName: lk, oldValue: oldVal });
      },
      show: function() {
        this.open = true;
        this.__isModal = false;
        this.attributes['open'] = '';
        this.__dirtyOpen = true;
        notifyMutation(this, 'attributes', { attributeName: 'open', oldValue: null });
      },
      showModal: function() {
        this.open = true;
        this.__isModal = true;
        this.attributes['open'] = '';
        this.__dirtyOpen = true;
        notifyMutation(this, 'attributes', { attributeName: 'open', oldValue: null });
      },
      close: function(retVal) {
        if (retVal !== undefined) this.returnValue = String(retVal);
        this.open = false;
        this.__isModal = false;
        delete this.attributes['open'];
        this.__dirtyOpen = true;
        notifyMutation(this, 'attributes', { attributeName: 'open', oldValue: '' });
        this.dispatchEvent(new g.Event('close', { bubbles: false }));
      },
      appendChild: function(c) {
        if (!c) return c;
        if (c.nodeType === 11 && c.childNodes) {
          var copy = c.childNodes.slice();
          c.childNodes = []; c.children = [];
          for (var i = 0; i < copy.length; i++) this.appendChild(copy[i]);
          return c;
        }
        c.parentNode = this;
        c.parentElement = this;
        this.childNodes.push(c);
        if (c.nodeType === 1) {
          this.children.push(c);
          if (c.id) doc.__elementsById[c.id] = c;
        }
        notifyMutation(this, 'childList', { addedNodes: [c] });
        return c;
      },
      removeChild: function(c) {
        var ci = this.children.indexOf(c);
        if (ci >= 0) this.children.splice(ci, 1);
        var ni = this.childNodes.indexOf(c);
        if (ni >= 0) this.childNodes.splice(ni, 1);
        if (c) { c.parentNode = null; c.parentElement = null; }
        notifyMutation(this, 'childList', { removedNodes: [c] });
        return c;
      },
      insertBefore: function(c, ref) {
        if (!c) return c;
        if (c.nodeType === 11 && c.childNodes) {
          var copy = c.childNodes.slice();
          c.childNodes = []; c.children = [];
          for (var i = 0; i < copy.length; i++) this.insertBefore(copy[i], ref);
          return c;
        }
        c.parentNode = this;
        c.parentElement = this;
        var ni = ref ? this.childNodes.indexOf(ref) : -1;
        if (ni >= 0) this.childNodes.splice(ni, 0, c);
        else this.childNodes.push(c);
        if (c.nodeType === 1) {
          var ci = ref ? this.children.indexOf(ref) : -1;
          if (ci >= 0) this.children.splice(ci, 0, c);
          else this.children.push(c);
          if (c.id) doc.__elementsById[c.id] = c;
        }
        notifyMutation(this, 'childList', { addedNodes: [c] });
        return c;
      },
      append: function() {
        for (var i = 0; i < arguments.length; i++) {
          var a = arguments[i];
          this.appendChild(typeof a === 'string' ? doc.createTextNode(a) : a);
        }
      },
      prepend: function() {
        var first = this.childNodes[0] || null;
        for (var i = 0; i < arguments.length; i++) {
          var a = arguments[i];
          this.insertBefore(typeof a === 'string' ? doc.createTextNode(a) : a, first);
        }
      },
      matches: function(sel) { return matchSelector(this, sel); },
      closest: function(sel) {
        var cur = this;
        var depth = 0;
        while (cur && cur.nodeType === 1 && depth < 64) {
          if (matchSelector(cur, sel)) return cur;
          cur = cur.parentNode;
          depth++;
        }
        return null;
      },
      insertAdjacentHTML: function(position, htmlStr) {
        var pos = String(position || '').toLowerCase();
        var hs = String(htmlStr === undefined || htmlStr === null ? '' : htmlStr);
        if (pos === 'afterbegin') {
          this.innerHTML = hs + this.innerHTML;
        } else if (pos === 'beforeend') {
          this.innerHTML = this.innerHTML + hs;
        } else if (pos === 'beforebegin' && this.parentNode) {
          this.parentNode.innerHTML = hs + this.parentNode.innerHTML;
        } else if (pos === 'afterend' && this.parentNode) {
          this.parentNode.innerHTML = this.parentNode.innerHTML + hs;
        }
      },
      querySelector: function(sel) {
        var sub = querySubtree(this, sel, false);
        return sub || (this === doc.body || this === doc.documentElement ? doc.querySelector(sel) : null);
      },
      querySelectorAll: function(sel) {
        var sub = querySubtree(this, sel, true);
        if (sub.length > 0) return sub;
        return (this === doc.body || this === doc.documentElement) ? doc.querySelectorAll(sel) : [];
      },
      getElementsByClassName: function(cls) {
        var want = String(cls || '').trim();
        return want ? querySubtree(this, '.' + want.split(/\s+/).join('.'), true) : [];
      },
      getElementsByTagName: function(tag) {
        var want = String(tag || '').toUpperCase();
        var out = [];
        function walk(n) {
          if (!n || !n.children) return;
          for (var i = 0; i < n.children.length; i++) {
            var ch = n.children[i];
            if (want === '*' || ch.tagName === want) out.push(ch);
            walk(ch);
          }
        }
        walk(this);
        return out;
      },
      getContext: function(kind) {
        if (this.tagName === 'CANVAS' && String(kind || '').toLowerCase() === '2d') {
          if (!this.__ctx2d) this.__ctx2d = makeCanvas2DContext(this);
          return this.__ctx2d;
        }
        return null;
      },
      toDataURL: function(type) {
        if (this.tagName === 'CANVAS') {
          var key = this.id || this.__canvasKey || '__canvas_0';
          return g.__macweb_canvas_op(key, Number(this.width) || 300, Number(this.height) || 150, 'toDataURL', String(type || 'image/png'));
        }
        return '';
      },
      getBoundingClientRect: function() {
        var bw = parseFloat(this.style && this.style.width) || Number(this.width) || (this === doc.documentElement ? (g.innerWidth || 800) : 100);
        var bh = parseFloat(this.style && this.style.height) || Number(this.height) || (this === doc.documentElement ? (g.innerHeight || 600) : 24);
        return { top: 0, left: 0, x: 0, y: 0, right: bw, bottom: bh, width: bw, height: bh };
      },
      focus: function() {}, blur: function() {},
      click: function() { this.dispatchEvent(new g.Event('click', { bubbles: true, cancelable: true })); }
    };
    el.style = makeStyleObj(el);
    attachEventTarget(el);
    Object.defineProperty(el, 'className', {
      enumerable: true,
      get: function() { return _className; },
      set: function(v) {
        var oldC = _className;
        _className = String(v || '');
        this.attributes['class'] = _className;
        this.__dirtyClass = true;
        if (oldC !== _className) notifyMutation(this, 'attributes', { attributeName: 'class', oldValue: oldC });
      }
    });
    Object.defineProperty(el, 'innerHTML', {
      enumerable: true,
      get: function() { return _innerHTML; },
      set: function(v) {
        _innerHTML = String(v === undefined || v === null ? '' : v);
        _textContent = _innerHTML.replace(/<[^>]*>/g, '');
        this.__dirtyHtml = true; this.__dirtyText = false;
        notifyMutation(this, 'childList', { addedNodes: [] });
      }
    });
    Object.defineProperty(el, 'textContent', {
      enumerable: true,
      get: function() { return _textContent; },
      set: function(v) {
        var oldT = _textContent;
        _textContent = String(v === undefined || v === null ? '' : v);
        _innerHTML = _textContent;
        this.__dirtyText = true; this.__dirtyHtml = false;
        notifyMutation(this, 'characterData', { oldValue: oldT });
      }
    });
    el.classList = makeClassList(el);
    if (upper === 'OUTPUT') {
      var _outVal = '';
      Object.defineProperty(el, 'value', {
        enumerable: true,
        get: function() { return _outVal || _textContent; },
        set: function(v) { _outVal = String(v === undefined || v === null ? '' : v); el.textContent = _outVal; }
      });
    } else if (upper === 'PROGRESS' || upper === 'METER') {
      var _pmVal = 0;
      var _pmMax = 1;
      Object.defineProperty(el, 'value', {
        enumerable: true,
        get: function() { return _pmVal; },
        set: function(v) {
          var n = Number(v);
          _pmVal = isNaN(n) ? 0 : n;
          this.attributes['value'] = String(_pmVal);
          this.__dirtyValue = true;
        }
      });
      Object.defineProperty(el, 'max', {
        enumerable: true,
        get: function() { return _pmMax; },
        set: function(v) {
          var n = Number(v);
          _pmMax = (isNaN(n) || n <= 0) ? 1 : n;
          this.attributes['max'] = String(_pmMax);
          this.__dirtyMax = true;
        }
      });
    } else if (upper === 'DETAILS') {
      var _detOpen = false;
      el.ontoggle = null;
      Object.defineProperty(el, 'open', {
        enumerable: true,
        get: function() { return _detOpen; },
        set: function(v) {
          var nv = !!v;
          if (nv !== _detOpen) {
            _detOpen = nv;
            if (_detOpen) this.attributes['open'] = '';
            else delete this.attributes['open'];
            this.__dirtyOpen = true;
            if (!this.__suppressToggleEvent) {
              var tev = new g.Event('toggle', { bubbles: false });
              this.dispatchEvent(tev);
            }
          }
        }
      });
    } else if (upper === 'A') {
      var _aHref = '';
      Object.defineProperty(el, 'href', {
        enumerable: true,
        get: function() { return _aHref; },
        set: function(v) {
          _aHref = String(v === undefined || v === null ? '' : v);
          this.attributes['href'] = _aHref;
          this.__dirtyHref = true;
        }
      });
    } else if (upper === 'VIDEO' || upper === 'AUDIO') {
      var _mSrc = '';
      var _mCurTime = 0;
      var _mDur = 0;
      var _mPaused = true;
      var _mEnded = false;
      var _mMuted = false;
      var _mVol = 1.0;
      el.__mediaIdx = -1;
      el.onplay = null; el.onpause = null; el.ontimeupdate = null; el.onended = null;
      var _syncFromNative = function() {
        var st = g.__macweb_media_op(el.id || '', el.__mediaIdx, 'getState', 0);
        if (st && st.found) {
          _mCurTime = st.currentTime;
          _mDur = st.duration;
          _mPaused = st.paused;
          _mEnded = st.ended;
          _mMuted = st.muted;
          _mVol = st.volume;
        }
        return st;
      };
      el.play = function() {
        var st = g.__macweb_media_op(this.id || '', this.__mediaIdx, 'play', 0);
        if (st && st.found) {
          _mCurTime = st.currentTime; _mDur = st.duration; _mPaused = st.paused; _mEnded = st.ended;
        } else {
          _mPaused = false; _mEnded = false;
        }
        var ev = new g.Event('play', { bubbles: false });
        this.dispatchEvent(ev);
        return Promise.resolve();
      };
      el.pause = function() {
        var st = g.__macweb_media_op(this.id || '', this.__mediaIdx, 'pause', 0);
        if (st && st.found) {
          _mCurTime = st.currentTime; _mDur = st.duration; _mPaused = st.paused; _mEnded = st.ended;
        } else {
          _mPaused = true;
        }
        var ev = new g.Event('pause', { bubbles: false });
        this.dispatchEvent(ev);
      };
      Object.defineProperties(el, {
        src: {
          enumerable: true,
          get: function() { return _mSrc; },
          set: function(v) {
            _mSrc = String(v === undefined || v === null ? '' : v);
            this.attributes['src'] = _mSrc;
            g.__macweb_media_op(this.id || '', this.__mediaIdx, 'setSrc', _mSrc);
          }
        },
        currentTime: {
          enumerable: true,
          get: function() { _syncFromNative(); return _mCurTime; },
          set: function(v) {
            var t = Number(v);
            _mCurTime = (isNaN(t) || t < 0) ? 0 : t;
            g.__macweb_media_op(this.id || '', this.__mediaIdx, 'setCurrentTime', _mCurTime);
          }
        },
        duration: { enumerable: true, get: function() { _syncFromNative(); return _mDur; } },
        paused:   { enumerable: true, get: function() { _syncFromNative(); return _mPaused; } },
        ended:    { enumerable: true, get: function() { _syncFromNative(); return _mEnded; } },
        muted: {
          enumerable: true,
          get: function() { _syncFromNative(); return _mMuted; },
          set: function(v) {
            _mMuted = !!v;
            g.__macweb_media_op(this.id || '', this.__mediaIdx, 'setMuted', _mMuted ? 1 : 0);
          }
        },
        volume: {
          enumerable: true,
          get: function() { _syncFromNative(); return _mVol; },
          set: function(v) {
            var n = Number(v);
            if (isNaN(n)) return;
            _mVol = Math.max(0, Math.min(1, n));
            g.__macweb_media_op(this.id || '', this.__mediaIdx, 'setVolume', _mVol);
          }
        }
      });
    } else if (upper === 'INPUT' || upper === 'TEXTAREA' || upper === 'SELECT') {
      var _fVal = '';
      var _customValMsg = '';
      el.oninvalid = null;
      el.oninput = null;
      el.onchange = null;
      el.setCustomValidity = function(msg) {
        _customValMsg = String(msg === undefined || msg === null ? '' : msg);
      };
      var _computeValidity = function() {
        var t = (upper === 'INPUT') ? String(el.type || el.attributes['type'] || 'text').toLowerCase()
                                    : (upper === 'TEXTAREA' ? 'textarea' : 'select-one');
        var v = String(_fVal === undefined || _fVal === null ? '' : _fVal);
        var req = Object.prototype.hasOwnProperty.call(el.attributes, 'required');
        var pat = Object.prototype.hasOwnProperty.call(el.attributes, 'pattern') ? String(el.attributes['pattern']) : '';
        var minL = Object.prototype.hasOwnProperty.call(el.attributes, 'minlength') ? parseInt(el.attributes['minlength'], 10) : -1;
        var maxL = Object.prototype.hasOwnProperty.call(el.attributes, 'maxlength') ? parseInt(el.attributes['maxlength'], 10) : -1;
        var minS = Object.prototype.hasOwnProperty.call(el.attributes, 'min') ? String(el.attributes['min']).trim() : '';
        var maxS = Object.prototype.hasOwnProperty.call(el.attributes, 'max') ? String(el.attributes['max']).trim() : '';
        var valueMissing = req && ((t === 'checkbox' || t === 'radio') ? !el.checked : (v === ''));
        var typeMismatch = false;
        var badInput = false;
        var patternMismatch = false;
        var tooShort = false;
        var tooLong = false;
        var rangeUnderflow = false;
        var rangeOverflow = false;
        var stepMismatch = false;
        if (v !== '') {
          if (t === 'email') {
            typeMismatch = !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(v);
          } else if (t === 'url') {
            typeMismatch = !/^[a-z][a-z0-9+.-]*:\/\/[^\s]+$/i.test(v);
          } else if (t === 'time') {
            typeMismatch = !/^([01]\d|2[0-3]):[0-5]\d(:[0-5]\d)?$/.test(v);
          } else if (t === 'number' || t === 'range') {
            var num = Number(v);
            if (isNaN(num) || !isFinite(num)) {
              badInput = true;
            } else {
              if (minS !== '' && !isNaN(Number(minS)) && num < Number(minS)) rangeUnderflow = true;
              if (maxS !== '' && !isNaN(Number(maxS)) && num > Number(maxS)) rangeOverflow = true;
            }
          }
          if (pat !== '') {
            try {
              var re = new RegExp('^(?:' + pat + ')$');
              if (!re.test(v)) patternMismatch = true;
            } catch (e) {}
          }
          if (!isNaN(minL) && minL >= 0 && v.length < minL) tooShort = true;
          if (!isNaN(maxL) && maxL >= 0 && v.length > maxL) tooLong = true;
        }
        var customError = (_customValMsg !== '');
        var valid = !(valueMissing || typeMismatch || badInput || patternMismatch ||
                      tooShort || tooLong || rangeUnderflow || rangeOverflow || stepMismatch || customError);
        return {
          valid: valid,
          valueMissing: valueMissing,
          typeMismatch: typeMismatch,
          patternMismatch: patternMismatch,
          tooShort: tooShort,
          tooLong: tooLong,
          rangeUnderflow: rangeUnderflow,
          rangeOverflow: rangeOverflow,
          stepMismatch: stepMismatch,
          badInput: badInput,
          customError: customError
        };
      };
      Object.defineProperties(el, {
        value: {
          enumerable: true,
          get: function() { return _fVal; },
          set: function(v) {
            _fVal = String(v === undefined || v === null ? '' : v);
            this.attributes['value'] = _fVal;
            this.__dirtyInputValue = true;
          }
        },
        name: {
          enumerable: true,
          get: function() { return this.attributes['name'] || ''; },
          set: function(v) { this.attributes['name'] = String(v || ''); }
        },
        required: {
          enumerable: true,
          get: function() { return Object.prototype.hasOwnProperty.call(this.attributes, 'required'); },
          set: function(v) { if (v) this.attributes['required'] = ''; else delete this.attributes['required']; }
        },
        pattern: {
          enumerable: true,
          get: function() { return this.attributes['pattern'] || ''; },
          set: function(v) { this.attributes['pattern'] = String(v || ''); }
        },
        minLength: {
          enumerable: true,
          get: function() {
            var n = parseInt(this.attributes['minlength'], 10);
            return isNaN(n) ? -1 : n;
          },
          set: function(v) { this.attributes['minlength'] = String(parseInt(v, 10)); }
        },
        maxLength: {
          enumerable: true,
          get: function() {
            var n = parseInt(this.attributes['maxlength'], 10);
            return isNaN(n) ? -1 : n;
          },
          set: function(v) { this.attributes['maxlength'] = String(parseInt(v, 10)); }
        },
        min: {
          enumerable: true,
          get: function() { return this.attributes['min'] || ''; },
          set: function(v) { this.attributes['min'] = String(v); }
        },
        max: {
          enumerable: true,
          get: function() { return this.attributes['max'] || ''; },
          set: function(v) { this.attributes['max'] = String(v); }
        },
        step: {
          enumerable: true,
          get: function() { return this.attributes['step'] || ''; },
          set: function(v) { this.attributes['step'] = String(v); }
        },
        validity: { enumerable: true, get: _computeValidity },
        validationMessage: {
          enumerable: true,
          get: function() {
            var v = _computeValidity();
            if (v.valid) return '';
            if (v.customError) return _customValMsg;
            if (v.valueMissing) return 'Please fill out this field.';
            if (v.typeMismatch) return 'Please enter a valid ' + (this.type || 'value') + '.';
            if (v.badInput) return 'Please enter a number.';
            if (v.patternMismatch) return 'Please match the requested format.';
            if (v.tooShort) return 'Please lengthen this text to ' + this.minLength + ' characters or more.';
            if (v.tooLong) return 'Please shorten this text to ' + this.maxLength + ' characters or less.';
            if (v.rangeUnderflow) return 'Value must be greater than or equal to ' + this.min + '.';
            if (v.rangeOverflow) return 'Value must be less than or equal to ' + this.max + '.';
            return 'Invalid value.';
          }
        }
      });
      el.checkValidity = function() {
        var ok = this.validity.valid;
        if (!ok) this.dispatchEvent(new g.Event('invalid', { bubbles: false, cancelable: true }));
        return ok;
      };
      el.reportValidity = function() { return this.checkValidity(); };
      el.stepUp = function(n) {
        var mult = (n === undefined) ? 1 : (Number(n) || 1);
        var st = parseFloat(this.step);
        if (isNaN(st) || st <= 0) st = 1;
        var cur = parseFloat(this.value);
        if (isNaN(cur)) cur = (this.min !== '' && !isNaN(Number(this.min))) ? Number(this.min) : 0;
        else cur += st * mult;
        if (this.max !== '' && !isNaN(Number(this.max)) && cur > Number(this.max)) cur = Number(this.max);
        if (this.min !== '' && !isNaN(Number(this.min)) && cur < Number(this.min)) cur = Number(this.min);
        this.value = String(cur);
      };
      el.stepDown = function(n) { this.stepUp(-((n === undefined) ? 1 : (Number(n) || 1))); };
    } else if (upper === 'FORM') {
      Object.defineProperty(el, 'elements', {
        enumerable: true,
        get: function() {
          var out = [];
          function walk(node) {
            if (!node || !node.children) return;
            for (var i = 0; i < node.children.length; i++) {
              var ch = node.children[i];
              if (ch.tagName === 'INPUT' || ch.tagName === 'TEXTAREA' || ch.tagName === 'SELECT' || ch.tagName === 'BUTTON') {
                out.push(ch);
              }
              walk(ch);
            }
          }
          walk(this);
          return out;
        }
      });
      el.checkValidity = function() {
        var list = this.elements;
        var allOk = true;
        for (var i = 0; i < list.length; i++) {
          var c = list[i];
          if (c.tagName === 'BUTTON') continue;
          var ct = String(c.type || '').toLowerCase();
          if (ct === 'submit' || ct === 'reset' || ct === 'button' || ct === 'hidden') continue;
          if (typeof c.checkValidity === 'function' && !c.checkValidity()) allOk = false;
        }
        return allOk;
      };
      el.reportValidity = function() { return this.checkValidity(); };
    }
    return el;
  }

  // Real HTML/XML DOMParser (parseFromString) producing full queryable element trees!
  function parseHtmlIntoTree(htmlStr) {
    var root = makeElement('HTML');
    var head = makeElement('HEAD');
    var body = makeElement('BODY');
    root.appendChild(head);
    root.appendChild(body);
    var pDoc = {
      nodeType: 9,
      documentElement: root,
      head: head,
      body: body,
      title: '',
      getElementById: function(id) { return querySubtree(root, '#' + String(id || ''), false); },
      querySelector: function(sel) { return querySubtree(root, sel, false); },
      querySelectorAll: function(sel) { return querySubtree(root, sel, true); },
      getElementsByTagName: function(tag) {
        var t = String(tag || '').toUpperCase();
        if (t === 'HTML') return [root];
        if (t === 'HEAD') return [head];
        if (t === 'BODY') return [body];
        return root.getElementsByTagName(t);
      },
      getElementsByClassName: function(cls) { return root.getElementsByClassName(cls); }
    };
    var voidTags = { AREA:1, BASE:1, BR:1, COL:1, EMBED:1, HR:1, IMG:1, INPUT:1, LINK:1, META:1, PARAM:1, SOURCE:1, TRACK:1, WBR:1 };
    var s = String(htmlStr || '');
    var stack = [body];
    var i = 0;
    function decEnt(t) {
      return t.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'").replace(/&amp;/g, '&');
    }
    function appendText(parent, txt) {
      if (!txt) return;
      var tn = { nodeType: 3, textContent: txt, nodeValue: txt, parentNode: parent };
      parent.childNodes.push(tn);
      var p = parent;
      while (p && p.nodeType === 1) {
        p.textContent = (p.textContent || '') + txt;
        p.__dirtyText = false; p.__dirtyHtml = false;
        p = p.parentNode;
      }
      if (parent.tagName === 'TITLE') pDoc.title += txt;
    }
    while (i < s.length) {
      var lt = s.indexOf('<', i);
      if (lt < 0) { appendText(stack[stack.length - 1], decEnt(s.slice(i))); break; }
      if (lt > i) appendText(stack[stack.length - 1], decEnt(s.slice(i, lt)));
      if (s.slice(lt, lt + 4) === '<!--') {
        var ce = s.indexOf('-->', lt + 4);
        i = ce < 0 ? s.length : ce + 3;
        continue;
      }
      var gt = s.indexOf('>', lt + 1);
      if (gt < 0) break;
      var raw = s.slice(lt + 1, gt).trim();
      i = gt + 1;
      if (!raw || raw.charAt(0) === '!' || raw.charAt(0) === '?') continue;
      if (raw.charAt(0) === '/') {
        var closeName = raw.slice(1).trim().toUpperCase();
        for (var k = stack.length - 1; k >= 1; k--) {
          if (stack[k].tagName === closeName) { stack.length = k; break; }
        }
        continue;
      }
      var selfClose = raw.slice(-1) === '/';
      if (selfClose) raw = raw.slice(0, -1).trim();
      var tm = raw.match(/^([a-z0-9:_-]+)/i);
      if (!tm) continue;
      var tname = tm[1].toUpperCase();
      var attrPart = raw.slice(tm[1].length);
      if (tname === 'HTML') continue;
      if (tname === 'HEAD') { stack = [head]; continue; }
      if (tname === 'BODY') { stack = [body]; continue; }
      var node = makeElement(tname);
      var re = /([a-z0-9:_-]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'=<>`]+)))?/gi;
      var am;
      while ((am = re.exec(attrPart)) !== null) {
        var ak = am[1];
        var av = am[2] !== undefined ? am[2] : (am[3] !== undefined ? am[3] : (am[4] !== undefined ? am[4] : ''));
        node.setAttribute(ak, decEnt(av));
      }
      node.__dirtyClass = false; node.__dirtyStyle = false; node.__dirtyDataset = false; node.__dirtyOpen = false;
      var parent = stack[stack.length - 1];
      parent.appendChild(node);
      if (!selfClose && !voidTags[tname]) stack.push(node);
    }
    return pDoc;
  }

  g.DOMParser = function() {};
  g.DOMParser.prototype.parseFromString = function(str, mimeType) {
    return parseHtmlIntoTree(str);
  };

  // Functional MutationObserver
  g.MutationObserver = function(cb) {
    this._cb = cb;
    this._targets = [];
    this._records = [];
    this._scheduled = false;
    this.observe = function(target, opts) {
      if (!target) return;
      var o = opts || {};
      this._targets.push({
        target: target,
        opts: {
          childList: !!o.childList,
          attributes: !!o.attributes || (!o.childList && !o.characterData),
          characterData: !!o.characterData,
          subtree: !!o.subtree
        }
      });
      if (__mutObservers.indexOf(this) < 0) __mutObservers.push(this);
    };
    this.disconnect = function() {
      this._targets = [];
      this._records = [];
      var idx = __mutObservers.indexOf(this);
      if (idx >= 0) __mutObservers.splice(idx, 1);
    };
    this.takeRecords = function() {
      var r = this._records.slice();
      this._records.length = 0;
      return r;
    };
  };

  // Functional ResizeObserver
  g.ResizeObserver = function(cb) {
    this._cb = cb;
    this._targets = [];
    this.observe = function(target) {
      if (!target || this._targets.indexOf(target) >= 0) return;
      this._targets.push(target);
      var self = this;
      Promise.resolve().then(function() {
        if (self._targets.indexOf(target) < 0 || typeof self._cb !== 'function') return;
        var rect = (typeof target.getBoundingClientRect === 'function')
            ? target.getBoundingClientRect()
            : { x: 0, y: 0, top: 0, left: 0, width: 0, height: 0, right: 0, bottom: 0 };
        try {
          self._cb([{ target: target, contentRect: rect }], self);
        } catch (e) {
          g.console.error('[ResizeObserver] ' + e);
        }
      });
    };
    this.unobserve = function(target) {
      var idx = this._targets.indexOf(target);
      if (idx >= 0) this._targets.splice(idx, 1);
    };
    this.disconnect = function() {
      this._targets = [];
    };
  };
  // Functional IntersectionObserver
  g.IntersectionObserver = function(cb, opts) {
    this._cb = cb;
    this._opts = opts || {};
    this._targets = [];
    this._records = [];
    this.root = (opts && opts.root) || null;
    this.rootMargin = (opts && opts.rootMargin) || '0px 0px 0px 0px';
    this.thresholds = Array.isArray(opts && opts.threshold) ? opts.threshold.slice() : [Number((opts && opts.threshold) || 0)];
    this.observe = function(target) {
      if (!target || this._targets.indexOf(target) >= 0) return;
      this._targets.push(target);
      var self = this;
      Promise.resolve().then(function() {
        if (self._targets.indexOf(target) < 0) return;
        var vw = g.innerWidth || 800, vh = g.innerHeight || 600;
        var rootB = { top: 0, left: 0, x: 0, y: 0, width: vw, height: vh, right: vw, bottom: vh };
        var bcr = (typeof target.getBoundingClientRect === 'function')
            ? target.getBoundingClientRect()
            : { top: 0, left: 0, x: 0, y: 0, width: 100, height: 24, right: 100, bottom: 24 };
        var hidden = (target.style && target.style.display === 'none');
        var ix0 = Math.max(rootB.left, bcr.left), iy0 = Math.max(rootB.top, bcr.top);
        var ix1 = Math.min(rootB.right, bcr.right), iy1 = Math.min(rootB.bottom, bcr.bottom);
        var iw = hidden ? 0 : Math.max(0, ix1 - ix0);
        var ih = hidden ? 0 : Math.max(0, iy1 - iy0);
        var area = Math.max(1, bcr.width * bcr.height);
        var ratio = hidden ? 0 : Math.min(1, (iw * ih) / area);
        var entry = {
          target: target,
          time: g.performance.now(),
          boundingClientRect: bcr,
          rootBounds: rootB,
          intersectionRect: { top: iy0, left: ix0, x: ix0, y: iy0, width: iw, height: ih, right: ix0 + iw, bottom: iy0 + ih },
          intersectionRatio: ratio,
          isIntersecting: !hidden && iw > 0 && ih > 0
        };
        if (typeof self._cb === 'function') {
          try { self._cb([entry], self); } catch (e) { g.console.error('[IntersectionObserver] ' + e); }
        } else {
          self._records.push(entry);
        }
      });
    };
    this.unobserve = function(target) {
      var idx = this._targets.indexOf(target);
      if (idx >= 0) this._targets.splice(idx, 1);
    };
    this.disconnect = function() { this._targets = []; this._records = []; };
    this.takeRecords = function() { var r = this._records.slice(); this._records.length = 0; return r; };
  };
  g.getComputedStyle = function(el) {
    return {
      getPropertyValue: function(k) {
        var key = String(k || '').trim();
        if (!key) return '';
        if (key.indexOf('--') === 0) {
          // Inherit CSS Custom Properties from element -> ancestors -> documentElement (:root)!
          var cur = el;
          var depth = 0;
          while (cur && depth < 32) {
            if (cur.style && cur.style.getPropertyValue) {
              var v = cur.style.getPropertyValue(key);
              if (v !== '') return v;
            }
            cur = cur.parentNode;
            depth++;
          }
          if (doc && doc.documentElement && doc.documentElement.style && doc.documentElement.style.getPropertyValue) {
            var rv = doc.documentElement.style.getPropertyValue(key);
            if (rv !== '') return rv;
          }
          if (doc && doc.__rootCssVars && Object.prototype.hasOwnProperty.call(doc.__rootCssVars, key)) {
            return doc.__rootCssVars[key];
          }
          return '';
        }
        return (el && el.style && el.style.getPropertyValue) ? el.style.getPropertyValue(key) : '';
      }
    };
  };
  g.matchMedia = function(q) { return { matches: false, media: String(q || ''), addListener: function(){}, removeListener: function(){}, addEventListener: function(){}, removeEventListener: function(){} }; };

  // Fetch Headers & FormData classes
  function Headers(init) {
    this._map = Object.create(null);
    if (init instanceof Headers) {
      for (var k in init._map) this._map[k] = init._map[k];
    } else if (Array.isArray(init)) {
      for (var i = 0; i < init.length; i++) if (init[i] && init[i].length >= 2) this.set(init[i][0], init[i][1]);
    } else if (init && typeof init === 'object') {
      var ks = Object.keys(init);
      for (var j = 0; j < ks.length; j++) this.set(ks[j], init[ks[j]]);
    }
  }
  Headers.prototype.set = function(k, v) { this._map[String(k || '').toLowerCase()] = String(v); };
  Headers.prototype.append = function(k, v) {
    var lk = String(k || '').toLowerCase();
    this._map[lk] = this._map[lk] ? (this._map[lk] + ', ' + String(v)) : String(v);
  };
  Headers.prototype.get = function(k) {
    var lk = String(k || '').toLowerCase();
    return Object.prototype.hasOwnProperty.call(this._map, lk) ? this._map[lk] : null;
  };
  Headers.prototype.has = function(k) { return Object.prototype.hasOwnProperty.call(this._map, String(k || '').toLowerCase()); };
  Headers.prototype.delete = function(k) { delete this._map[String(k || '').toLowerCase()]; };
  Headers.prototype.forEach = function(cb) {
    var ks = Object.keys(this._map);
    for (var i = 0; i < ks.length; i++) cb(this._map[ks[i]], ks[i], this);
  };
  g.Headers = Headers;

  function FormData() { this._entries = []; }
  FormData.prototype.append = function(k, v) { this._entries.push([String(k), String(v)]); };
  FormData.prototype.set = function(k, v) {
    var sk = String(k);
    this._entries = this._entries.filter(function(p) { return p[0] !== sk; });
    this._entries.push([sk, String(v)]);
  };
  FormData.prototype.get = function(k) {
    for (var i = 0; i < this._entries.length; i++) if (this._entries[i][0] === String(k)) return this._entries[i][1];
    return null;
  };
  FormData.prototype.getAll = function(k) {
    var out = [], sk = String(k);
    for (var i = 0; i < this._entries.length; i++) if (this._entries[i][0] === sk) out.push(this._entries[i][1]);
    return out;
  };
  FormData.prototype.entries = function() { return this._entries.slice(); };
  FormData.prototype.has = function(k) { return this.get(k) !== null; };
  FormData.prototype.delete = function(k) {
    var sk = String(k);
    this._entries = this._entries.filter(function(p) { return p[0] !== sk; });
  };
  FormData.prototype.forEach = function(cb) {
    for (var i = 0; i < this._entries.length; i++) cb(this._entries[i][1], this._entries[i][0], this);
  };
  g.FormData = FormData;

  g.fetch = function(url, opts) {
    if (opts && opts.signal && opts.signal.aborted) {
      return Promise.reject(opts.signal.reason || new Error('AbortError'));
    }
    var method = (opts && opts.method) ? String(opts.method) : 'GET';
    var reqHdrs = Object.create(null);
    if (opts && opts.headers) {
      var h = opts.headers;
      if (h instanceof Headers) {
        h.forEach(function(v, k) { reqHdrs[k] = v; });
      } else if (typeof h === 'object') {
        var hks = Object.keys(h);
        for (var hi = 0; hi < hks.length; hi++) reqHdrs[hks[hi]] = String(h[hks[hi]]);
      }
    }
    var body = '';
    if (opts && opts.body !== undefined && opts.body !== null) {
      if (opts.body instanceof FormData) {
        var bnd = '----MacWebJSFormBoundary9xK2mQ';
        var mp = '';
        opts.body.forEach(function(v, k) {
          mp += '--' + bnd + '\r\nContent-Disposition: form-data; name="' + k.replace(/"/g, '_') + '"\r\n\r\n' + v + '\r\n';
        });
        mp += '--' + bnd + '--\r\n';
        body = mp;
        if (!reqHdrs['Content-Type'] && !reqHdrs['content-type']) {
          reqHdrs['Content-Type'] = 'multipart/form-data; boundary=' + bnd;
        }
      } else {
        body = String(opts.body);
      }
    }
    var r = g.__macweb_fetch_sync(String(url), method, body, reqHdrs);
    var respHdrs = new Headers(r && r.headers ? r.headers : null);
    if (r && r.contentType && !respHdrs.has('content-type')) respHdrs.set('content-type', r.contentType);
    var resp = {
      ok: !!(r && r.ok),
      status: r ? r.status : 0,
      statusText: r ? (r.statusText || '') : '',
      url: r ? r.url : String(url),
      headers: respHdrs,
      text: function() { return Promise.resolve(r ? r.bodyText : ''); },
      json: function() { return Promise.resolve(JSON.parse(r && r.bodyText ? r.bodyText : '{}')); },
      arrayBuffer: function() {
        var u8 = (r && r.bodyBase64) ? base64ToBytes(r.bodyBase64) : utf8EncodeStr(r ? r.bodyText : '');
        return Promise.resolve(u8.buffer);
      },
      blob: function() {
        var u8 = (r && r.bodyBase64) ? base64ToBytes(r.bodyBase64) : utf8EncodeStr(r ? r.bodyText : '');
        return Promise.resolve(new g.Blob([u8], { type: (r && r.contentType) ? r.contentType : '' }));
      }
    };
    return Promise.resolve(resp);
  };
  // CSS.supports(prop, val) / CSS.supports(conditionText)
  g.CSS = {
    supports: function(a, b) {
      if (typeof g.__macweb_css_supports !== 'function') return false;
      return arguments.length >= 2 ? !!g.__macweb_css_supports(String(a), String(b))
                                   : !!g.__macweb_css_supports(String(a));
    }
  };

  // Full HTML5 XMLHttpRequest (HTTP/HTTPS + data: + blob: + headers + abort + events)
  function XMLHttpRequest() {
    this.UNSENT = 0; this.OPENED = 1; this.HEADERS_RECEIVED = 2; this.LOADING = 3; this.DONE = 4;
    this.readyState = 0;
    this.status = 0;
    this.statusText = '';
    this.responseText = '';
    this.response = '';
    this.responseURL = '';
    this.responseType = '';
    this.onreadystatechange = null;
    this.onload = null;
    this.onerror = null;
    this.onabort = null;
    this.onloadend = null;
    this._method = 'GET';
    this._url = '';
    this._async = true;
    this._aborted = false;
    this._reqHeaders = Object.create(null);
    this._respHeaders = Object.create(null);
    attachEventTarget(this);
  }
  XMLHttpRequest.UNSENT = 0; XMLHttpRequest.OPENED = 1; XMLHttpRequest.HEADERS_RECEIVED = 2;
  XMLHttpRequest.LOADING = 3; XMLHttpRequest.DONE = 4;
  XMLHttpRequest.prototype.open = function(method, url, asyncFlag) {
    this._method = String(method || 'GET').toUpperCase();
    this._url = String(url || '');
    this._async = (asyncFlag === undefined) ? true : !!asyncFlag;
    this._aborted = false;
    this._reqHeaders = Object.create(null);
    this._respHeaders = Object.create(null);
    this.status = 0;
    this.statusText = '';
    this.responseText = '';
    this.response = '';
    this.responseURL = '';
    this.readyState = 1;
    this.dispatchEvent(new g.Event('readystatechange'));
  };
  XMLHttpRequest.prototype.setRequestHeader = function(name, value) {
    var k = String(name || '').trim();
    if (!k) return;
    var lk = k.toLowerCase();
    for (var existing in this._reqHeaders) {
      if (existing.toLowerCase() === lk) {
        this._reqHeaders[existing] = this._reqHeaders[existing] + ', ' + String(value);
        return;
      }
    }
    this._reqHeaders[k] = String(value);
  };
  XMLHttpRequest.prototype.getResponseHeader = function(name) {
    var lk = String(name || '').toLowerCase();
    return Object.prototype.hasOwnProperty.call(this._respHeaders, lk) ? this._respHeaders[lk] : null;
  };
  XMLHttpRequest.prototype.getAllResponseHeaders = function() {
    var keys = Object.keys(this._respHeaders).sort();
    var out = '';
    for (var i = 0; i < keys.length; i++) {
      out += keys[i] + ': ' + this._respHeaders[keys[i]] + '\r\n';
    }
    return out;
  };
  XMLHttpRequest.prototype.abort = function() {
    this._aborted = true;
    this.status = 0;
    this.statusText = '';
    this.responseText = '';
    this.response = '';
    this.readyState = 0;
    this.dispatchEvent(new g.Event('abort'));
    this.dispatchEvent(new g.Event('loadend'));
  };
  XMLHttpRequest.prototype.send = function(body) {
    if (this._aborted || this.readyState < 1) return;
    var bodyStr = '';
    if (body !== undefined && body !== null) {
      if (body instanceof FormData) {
        var bnd = '----MacWebXHRFormBoundary7zP3qW';
        var mp = '';
        body.forEach(function(v, k) {
          mp += '--' + bnd + '\r\nContent-Disposition: form-data; name="' + k.replace(/"/g, '_') + '"\r\n\r\n' + v + '\r\n';
        });
        mp += '--' + bnd + '--\r\n';
        bodyStr = mp;
        var hasCt = false;
        for (var hk in this._reqHeaders) if (hk.toLowerCase() === 'content-type') hasCt = true;
        if (!hasCt) this._reqHeaders['Content-Type'] = 'multipart/form-data; boundary=' + bnd;
      } else {
        bodyStr = String(body);
      }
    }
    var r = g.__macweb_fetch_sync(this._url || '', this._method || 'GET', bodyStr, this._reqHeaders);
    if (this._aborted) return;
    this._respHeaders = Object.create(null);
    if (r && r.headers && typeof r.headers === 'object') {
      var hks = Object.keys(r.headers);
      for (var i = 0; i < hks.length; i++) {
        this._respHeaders[hks[i].toLowerCase()] = String(r.headers[hks[i]]);
      }
    }
    if (r && r.contentType && !this._respHeaders['content-type']) {
      this._respHeaders['content-type'] = String(r.contentType);
    }
    this.status = r ? (Number(r.status) || 0) : 0;
    this.statusText = r ? String(r.statusText || '') : '';
    this.responseURL = (r && r.url) ? String(r.url) : this._url;
    this.responseText = (r && r.bodyText !== undefined) ? String(r.bodyText) : '';
    if (this.responseType === 'json') {
      try { this.response = JSON.parse(this.responseText || 'null'); } catch (e) { this.response = null; }
    } else if (this.responseType === 'arraybuffer') {
      var u8 = (r && r.bodyBase64) ? base64ToBytes(r.bodyBase64) : utf8EncodeStr(this.responseText);
      this.response = u8.buffer;
    } else if (this.responseType === 'blob') {
      var u8b = (r && r.bodyBase64) ? base64ToBytes(r.bodyBase64) : utf8EncodeStr(this.responseText);
      this.response = new g.Blob([u8b], { type: this._respHeaders['content-type'] || '' });
    } else {
      this.response = this.responseText;
    }
    this.readyState = 2;
    this.dispatchEvent(new g.Event('readystatechange'));
    if (this._aborted) return;
    this.readyState = 3;
    this.dispatchEvent(new g.Event('readystatechange'));
    if (this._aborted) return;
    this.readyState = 4;
    this.dispatchEvent(new g.Event('readystatechange'));
    if (r && (r.ok || this.status > 0)) {
      this.dispatchEvent(new g.Event('load'));
    } else {
      this.dispatchEvent(new g.Event('error'));
    }
    this.dispatchEvent(new g.Event('loadend'));
  };
  g.XMLHttpRequest = XMLHttpRequest;

  // Clean-room Intl.NumberFormat & Intl.DateTimeFormat
  (function() {
    function normLocale(loc) {
      if (Array.isArray(loc) && loc.length) loc = loc[0];
      return (typeof loc === 'string' && loc.trim()) ? loc.trim().replace(/_/g, '-') : 'en-US';
    }
    function langOf(loc) { return normLocale(loc).split('-')[0].toLowerCase(); }
    var CURRENCY_SYMS = {
      USD: '$', EUR: '\u20AC', GBP: '\u00A3', JPY: '\u00A5', CAD: 'CA$', AUD: 'A$',
      CHF: 'CHF ', CNY: '\u00A5', KRW: '\u20A9', INR: '\u20B9', BRL: 'R$', MXN: 'MX$'
    };
    function NumberFormat(locales, options) {
      if (!(this instanceof NumberFormat)) return new NumberFormat(locales, options);
      var opts = options || {};
      this._locale = normLocale(locales);
      var lang = langOf(this._locale);
      this._style = String(opts.style || 'decimal');
      this._currency = opts.currency ? String(opts.currency).toUpperCase() : undefined;
      this._currencyDisplay = String(opts.currencyDisplay || 'symbol');
      this._useGrouping = (opts.useGrouping === undefined) ? true : !!opts.useGrouping;
      var defMin = (this._style === 'currency') ? (this._currency === 'JPY' || this._currency === 'KRW' ? 0 : 2) : 0;
      var defMax = (this._style === 'currency') ? defMin : (this._style === 'percent' ? 0 : 3);
      this._minFrac = (opts.minimumFractionDigits !== undefined) ? Math.max(0, Math.min(20, Number(opts.minimumFractionDigits))) : defMin;
      this._maxFrac = (opts.maximumFractionDigits !== undefined) ? Math.max(this._minFrac, Math.min(20, Number(opts.maximumFractionDigits))) : Math.max(this._minFrac, defMax);
      this._minInt = (opts.minimumIntegerDigits !== undefined) ? Math.max(1, Number(opts.minimumIntegerDigits)) : 1;
      this._decSep = (lang === 'de' || lang === 'fr' || lang === 'es' || lang === 'it' || lang === 'pt' || lang === 'nl') ? ',' : '.';
      this._grpSep = (lang === 'de' || lang === 'es' || lang === 'it' || lang === 'pt' || lang === 'nl') ? '.' : (lang === 'fr' ? '\u00A0' : ',');
      var self = this;
      this.format = function(v) { return self._fmt(v); };
    }
    NumberFormat.prototype._fmt = function(raw) {
      var n = Number(raw);
      if (isNaN(n)) return 'NaN';
      if (!isFinite(n)) return n < 0 ? '-\u221E' : '\u221E';
      var neg = (n < 0) || (n === 0 && 1 / n === -Infinity);
      var absVal = Math.abs(n);
      if (this._style === 'percent') absVal *= 100;
      var fixed = absVal.toFixed(this._maxFrac);
      var parts = fixed.split('.');
      var intPart = parts[0];
      var fracPart = parts[1] || '';
      while (fracPart.length > this._minFrac && fracPart.charAt(fracPart.length - 1) === '0') {
        fracPart = fracPart.slice(0, -1);
      }
      while (intPart.length < this._minInt) intPart = '0' + intPart;
      if (this._useGrouping && intPart.length > 3) {
        var grp = '';
        for (var i = 0; i < intPart.length; i++) {
          if (i > 0 && (intPart.length - i) % 3 === 0) grp += this._grpSep;
          grp += intPart.charAt(i);
        }
        intPart = grp;
      }
      var numStr = fracPart ? (intPart + this._decSep + fracPart) : intPart;
      var sign = neg ? '-' : '';
      if (this._style === 'percent') return sign + numStr + '%';
      if (this._style === 'currency' && this._currency) {
        var sym = (this._currencyDisplay === 'code' || this._currencyDisplay === 'name')
            ? (this._currency + ' ')
            : (CURRENCY_SYMS[this._currency] || (this._currency + ' '));
        var lang = langOf(this._locale);
        if (lang === 'de' || lang === 'fr') return sign + numStr + '\u00A0' + sym.trim();
        return sign + sym + numStr;
      }
      return sign + numStr;
    };
    NumberFormat.prototype.resolvedOptions = function() {
      var o = {
        locale: this._locale,
        style: this._style,
        minimumIntegerDigits: this._minInt,
        minimumFractionDigits: this._minFrac,
        maximumFractionDigits: this._maxFrac,
        useGrouping: this._useGrouping
      };
      if (this._currency) o.currency = this._currency;
      return o;
    };

    var MONTHS_LONG = ['January','February','March','April','May','June','July','August','September','October','November','December'];
    var MONTHS_SHORT = ['Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'];
    var DAYS_LONG = ['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'];
    var DAYS_SHORT = ['Sun','Mon','Tue','Wed','Thu','Fri','Sat'];
    function pad2(n) { return (n < 10 ? '0' : '') + n; }

    function DateTimeFormat(locales, options) {
      if (!(this instanceof DateTimeFormat)) return new DateTimeFormat(locales, options);
      var opts = options || {};
      this._locale = normLocale(locales);
      this._opts = {};
      var ks = Object.keys(opts);
      for (var i = 0; i < ks.length; i++) this._opts[ks[i]] = opts[ks[i]];
      if (opts.dateStyle) {
        if (opts.dateStyle === 'full') { this._opts.weekday = 'long'; this._opts.year = 'numeric'; this._opts.month = 'long'; this._opts.day = 'numeric'; }
        else if (opts.dateStyle === 'long') { this._opts.year = 'numeric'; this._opts.month = 'long'; this._opts.day = 'numeric'; }
        else if (opts.dateStyle === 'medium') { this._opts.year = 'numeric'; this._opts.month = 'short'; this._opts.day = 'numeric'; }
        else if (opts.dateStyle === 'short') { this._opts.year = '2-digit'; this._opts.month = 'numeric'; this._opts.day = 'numeric'; }
      }
      if (opts.timeStyle) {
        if (opts.timeStyle === 'short') { this._opts.hour = 'numeric'; this._opts.minute = '2-digit'; }
        else if (opts.timeStyle === 'medium') { this._opts.hour = 'numeric'; this._opts.minute = '2-digit'; this._opts.second = '2-digit'; }
        else { this._opts.hour = 'numeric'; this._opts.minute = '2-digit'; this._opts.second = '2-digit'; this._opts.timeZoneName = 'short'; }
      }
      if (!this._opts.year && !this._opts.month && !this._opts.day && !this._opts.weekday &&
          !this._opts.hour && !this._opts.minute && !this._opts.second) {
        this._opts.year = 'numeric'; this._opts.month = 'numeric'; this._opts.day = 'numeric';
      }
      var self = this;
      this.format = function(d) { return self._fmt(d); };
      this.formatToParts = function(d) { return self._parts(d); };
    }
    DateTimeFormat.prototype._parts = function(input) {
      var d = (input === undefined) ? new Date() : (input instanceof Date ? input : new Date(input));
      if (isNaN(d.getTime())) return [{ type: 'literal', value: 'Invalid Date' }];
      var utc = String(this._opts.timeZone || '').toUpperCase() === 'UTC';
      var yr = utc ? d.getUTCFullYear() : d.getFullYear();
      var mo = utc ? d.getUTCMonth() : d.getMonth();
      var dy = utc ? d.getUTCDate() : d.getDate();
      var wd = utc ? d.getUTCDay() : d.getDay();
      var hr = utc ? d.getUTCHours() : d.getHours();
      var mn = utc ? d.getUTCMinutes() : d.getMinutes();
      var sc = utc ? d.getUTCSeconds() : d.getSeconds();
      var o = this._opts;
      var lang = langOf(this._locale);
      var region = (this._locale.split('-')[1] || '').toUpperCase();
      var parts = [];

      if (o.weekday) {
        var wv = (o.weekday === 'long') ? DAYS_LONG[wd] : (o.weekday === 'narrow' ? DAYS_SHORT[wd].charAt(0) : DAYS_SHORT[wd]);
        parts.push({ type: 'weekday', value: wv });
        if (o.year || o.month || o.day) parts.push({ type: 'literal', value: ', ' });
      }
      var hasDate = !!(o.year || o.month || o.day);
      if (hasDate) {
        var mStr = '';
        if (o.month === 'long') mStr = MONTHS_LONG[mo];
        else if (o.month === 'short') mStr = MONTHS_SHORT[mo];
        else if (o.month === 'narrow') mStr = MONTHS_SHORT[mo].charAt(0);
        else if (o.month === '2-digit') mStr = pad2(mo + 1);
        else if (o.month) mStr = String(mo + 1);
        var dStr = (o.day === '2-digit') ? pad2(dy) : (o.day ? String(dy) : '');
        var yStr = (o.year === '2-digit') ? pad2(yr % 100) : (o.year ? String(yr) : '');
        var textualMonth = (o.month === 'long' || o.month === 'short' || o.month === 'narrow');
        if (textualMonth) {
          if (mStr) parts.push({ type: 'month', value: mStr });
          if (dStr) { if (mStr) parts.push({ type: 'literal', value: ' ' }); parts.push({ type: 'day', value: dStr }); }
          if (yStr) { parts.push({ type: 'literal', value: dStr ? ', ' : ' ' }); parts.push({ type: 'year', value: yStr }); }
        } else if (lang === 'de') {
          if (dStr) parts.push({ type: 'day', value: dStr });
          if (mStr) { if (dStr) parts.push({ type: 'literal', value: '.' }); parts.push({ type: 'month', value: mStr }); }
          if (yStr) { if (dStr || mStr) parts.push({ type: 'literal', value: '.' }); parts.push({ type: 'year', value: yStr }); }
        } else if (lang === 'fr' || region === 'GB') {
          if (dStr) parts.push({ type: 'day', value: dStr });
          if (mStr) { if (dStr) parts.push({ type: 'literal', value: '/' }); parts.push({ type: 'month', value: mStr }); }
          if (yStr) { if (dStr || mStr) parts.push({ type: 'literal', value: '/' }); parts.push({ type: 'year', value: yStr }); }
        } else {
          if (mStr) parts.push({ type: 'month', value: mStr });
          if (dStr) { if (mStr) parts.push({ type: 'literal', value: '/' }); parts.push({ type: 'day', value: dStr }); }
          if (yStr) { if (mStr || dStr) parts.push({ type: 'literal', value: '/' }); parts.push({ type: 'year', value: yStr }); }
        }
      }
      var hasTime = !!(o.hour || o.minute || o.second);
      if (hasTime) {
        if (hasDate || o.weekday) parts.push({ type: 'literal', value: ', ' });
        var h12 = (o.hour12 !== undefined) ? !!o.hour12 : (lang === 'en' && region !== 'GB');
        var dispH = h12 ? ((hr % 12) || 12) : hr;
        if (o.hour) parts.push({ type: 'hour', value: (o.hour === '2-digit') ? pad2(dispH) : String(dispH) });
        if (o.minute) {
          if (o.hour) parts.push({ type: 'literal', value: ':' });
          parts.push({ type: 'minute', value: pad2(mn) });
        }
        if (o.second) {
          if (o.hour || o.minute) parts.push({ type: 'literal', value: ':' });
          parts.push({ type: 'second', value: pad2(sc) });
        }
        if (o.hour && h12) {
          parts.push({ type: 'literal', value: ' ' });
          parts.push({ type: 'dayPeriod', value: hr < 12 ? 'AM' : 'PM' });
        }
        if (o.timeZoneName) {
          parts.push({ type: 'literal', value: ' ' });
          parts.push({ type: 'timeZoneName', value: utc ? 'UTC' : 'Local' });
        }
      }
      return parts;
    };
    DateTimeFormat.prototype._fmt = function(d) {
      var ps = this._parts(d), s = '';
      for (var i = 0; i < ps.length; i++) s += ps[i].value;
      return s;
    };
    DateTimeFormat.prototype.resolvedOptions = function() {
      var o = { locale: this._locale, timeZone: this._opts.timeZone || 'UTC' };
      var ks = Object.keys(this._opts);
      for (var i = 0; i < ks.length; i++) o[ks[i]] = this._opts[ks[i]];
      return o;
    };
    g.Intl = { NumberFormat: NumberFormat, DateTimeFormat: DateTimeFormat };
  })();

  doc.documentElement = makeElement('HTML');
  doc.head = makeElement('HEAD');
  doc.body = makeElement('BODY');
  doc.head.parentNode = doc.documentElement;
  doc.head.parentElement = doc.documentElement;
  doc.body.parentNode = doc.documentElement;
  doc.body.parentElement = doc.documentElement;
  doc.__defaultScript = makeElement('SCRIPT');
  doc.__defaultScript.parentNode = doc.head;
  doc.__defaultScript.parentElement = doc.head;
  doc.readyState = 'loading';
  doc.__applyInlineStyle = function(el, cssText) {
    if (el && el.style) applyInlineStyleString(el.style, cssText);
  };
  doc.__registerPageElement = function(tag, id, cls, styleStr, textVal, valueVal, w, h, canvasKey, isOpen, srcVal, maxVal, hrefVal, mediaIdx) {
    var el = makeElement(tag);
    el.id = String(id || '');
    el.parentNode = doc.body;
    el.parentElement = doc.body;
    if (cls) { el.className = String(cls); el.__dirtyClass = false; }
    if (styleStr) { applyInlineStyleString(el.style, styleStr); el.__dirtyStyle = false; }
    if (textVal) { el.textContent = String(textVal); el.__dirtyText = false; el.__dirtyHtml = false; }
    if (valueVal !== '' && valueVal !== undefined && valueVal !== null) { el.value = String(valueVal); el.__dirtyValue = false; }
    if (maxVal !== '' && maxVal !== undefined && maxVal !== null) { el.max = Number(maxVal); el.__dirtyMax = false; }
    if (hrefVal) { el.href = String(hrefVal); el.attributes['href'] = el.href; el.__dirtyHref = false; }
    if (isOpen) { el.__suppressToggleEvent = true; el.open = true; el.__suppressToggleEvent = false; el.attributes['open'] = ''; el.__dirtyOpen = false; }
    if (srcVal) { el.src = String(srcVal); el.attributes['src'] = el.src; }
    if (mediaIdx >= 0) el.__mediaIdx = mediaIdx;
    if (w > 0) el.width = w;
    if (h > 0) el.height = h;
    if (canvasKey) el.__canvasKey = String(canvasKey);
    el.__trackedPageEl = true;
    if (el.id) doc.__elementsById[el.id] = el;
    if (el.tagName === 'CANVAS') doc.__canvases.push(el);
    if (el.tagName === 'VIDEO' || el.tagName === 'AUDIO') {
      if (!doc.__mediaEls) doc.__mediaEls = [];
      doc.__mediaEls.push(el);
    }
    return el;
  };
  doc.__registerLink = function(idx, id, href, media, rel) {
    var el = makeElement('LINK');
    el.id = String(id || '');
    el.href = String(href || '');
    el.media = String(media || '');
    el.rel = String(rel || '');
    el.sheet = {};
    el.__trackedInitial = true;
    el.parentNode = doc.head;
    el.parentElement = doc.head;
    el.attributes.id = el.id;
    el.attributes.href = el.href;
    el.attributes.media = el.media;
    el.attributes.rel = el.rel;
    doc.__links[idx] = el;
    if (el.id) doc.__elementsById[el.id] = el;
    return el;
  };
  doc.createElement = function(tag) {
    var el = makeElement(tag);
    doc.__created.push(el);
    return el;
  };
  doc.createTextNode = function(t) { return { nodeType: 3, textContent: String(t || ''), nodeValue: String(t || '') }; };
  doc.createDocumentFragment = function() { return makeElement('#fragment'); };
  doc.getElementById = function(id) {
    var k = String(id || '');
    if (doc.__elementsById[k]) return doc.__elementsById[k];
    if (typeof g.__macweb_live_query === 'function') return g.__macweb_live_query('#' + k, false);
    return null;
  };
  doc.getElementsByTagName = function(tag) {
    var t = String(tag || '').toUpperCase();
    if (t === 'HTML') return [doc.documentElement];
    if (t === 'HEAD') return [doc.head];
    if (t === 'BODY') return [doc.body];
    if (t === 'CANVAS') return doc.__canvases.slice();
    if ((t === 'VIDEO' || t === 'AUDIO') && doc.__mediaEls) {
      var ms = [];
      for (var mi = 0; mi < doc.__mediaEls.length; mi++) if (doc.__mediaEls[mi].tagName === t) ms.push(doc.__mediaEls[mi]);
      if (ms.length) return ms;
    }
    if (t === 'SCRIPT') {
      var sc = doc.head.getElementsByTagName('SCRIPT').concat(doc.body.getElementsByTagName('SCRIPT'));
      return sc.length ? sc : [doc.__defaultScript];
    }
    if (t === 'LINK') {
      var res = doc.__links.slice();
      var extra = doc.head.getElementsByTagName('LINK').concat(doc.body.getElementsByTagName('LINK'));
      for (var i = 0; i < extra.length; i++) if (res.indexOf(extra[i]) < 0) res.push(extra[i]);
      return res;
    }
    var found = doc.head.getElementsByTagName(t).concat(doc.body.getElementsByTagName(t));
    if (found.length) return found;
    if (typeof g.__macweb_live_query === 'function') return g.__macweb_live_query(t.toLowerCase(), true);
    return [];
  };
  doc.querySelector = function(sel) {
    if (typeof sel !== 'string') return null;
    var s = sel.trim();
    if (!s) return null;
    if (s.charAt(0) === '#') return doc.getElementById(s.slice(1));
    var low = s.toLowerCase();
    if (low === 'head') return doc.head;
    if (low === 'body') return doc.body;
    if (low === 'html') return doc.documentElement;
    if (low === 'canvas' && doc.__canvases.length) return doc.__canvases[0];
    if (/^[a-z0-9_-]+$/i.test(s)) {
      var arr = doc.getElementsByTagName(s);
      if (arr && arr.length) return arr[0];
    }
    if (typeof g.__macweb_live_query === 'function') return g.__macweb_live_query(s, false);
    return null;
  };
  doc.querySelectorAll = function(sel) {
    if (typeof sel !== 'string') return [];
    var s = sel.trim();
    if (!s) return [];
    if (s.charAt(0) === '#') { var one = doc.getElementById(s.slice(1)); return one ? [one] : []; }
    var low = s.toLowerCase();
    if (low === 'head') return [doc.head];
    if (low === 'body') return [doc.body];
    if (low === 'html') return [doc.documentElement];
    if (low === 'canvas' && doc.__canvases.length) return doc.__canvases.slice();
    if (typeof g.__macweb_live_query === 'function') return g.__macweb_live_query(s, true);
    if (/^[a-z0-9_-]+$/i.test(s)) return doc.getElementsByTagName(s);
    return [];
  };
  doc.getElementsByClassName = function(cls) {
    if (typeof g.__macweb_live_query === 'function') return g.__macweb_live_query('.' + String(cls || '').trim(), true);
    return [];
  };
})(globalThis);
)JS";

static void setupBrowserGlobals(JSContext* ctx, const std::string& url, const std::string& title) {
    if (auto* jctx = static_cast<JsExecContext*>(JS_GetContextOpaque(ctx))) {
        jctx->pageUrl = url;
    }
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "window", JS_DupValue(ctx, global));
    JS_SetPropertyStr(ctx, global, "self",   JS_DupValue(ctx, global));

    JSValue nav = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, nav, "userAgent", JS_NewString(ctx, HttpClient::userAgent().c_str()));
    JS_SetPropertyStr(ctx, nav, "platform",  JS_NewString(ctx, "Linux x86_64"));
    JS_SetPropertyStr(ctx, nav, "language",  JS_NewString(ctx, "en-US"));
    JS_SetPropertyStr(ctx, nav, "appName",   JS_NewString(ctx, "Netscape"));
    JS_SetPropertyStr(ctx, nav, "cookieEnabled", JS_NewBool(ctx, 1));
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
    JSAtom cookieAtom = JS_NewAtom(ctx, "cookie");
    JS_DefinePropertyGetSet(ctx, doc, cookieAtom,
                            JS_NewCFunction(ctx, jsGetCookie, "get cookie", 0),
                            JS_NewCFunction(ctx, jsSetCookie, "set cookie", 1),
                            JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE);
    JS_FreeAtom(ctx, cookieAtom);
    JS_SetPropertyStr(ctx, global, "document", doc);

    JSValue con = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, con, "log",   JS_NewCFunctionMagic(ctx, jsConsoleMagic, "log",   1, JS_CFUNC_generic_magic, 0));
    JS_SetPropertyStr(ctx, con, "info",  JS_NewCFunctionMagic(ctx, jsConsoleMagic, "info",  1, JS_CFUNC_generic_magic, 1));
    JS_SetPropertyStr(ctx, con, "warn",  JS_NewCFunctionMagic(ctx, jsConsoleMagic, "warn",  1, JS_CFUNC_generic_magic, 2));
    JS_SetPropertyStr(ctx, con, "error", JS_NewCFunctionMagic(ctx, jsConsoleMagic, "error", 1, JS_CFUNC_generic_magic, 3));
    JS_SetPropertyStr(ctx, global, "console", con);

    JS_SetPropertyStr(ctx, global, "alert", JS_NewCFunction(ctx, jsConsoleLog, "alert", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_fetch_sync", JS_NewCFunction(ctx, jsNativeFetchSync, "__macweb_fetch_sync", 4));
    JS_SetPropertyStr(ctx, global, "__macweb_storage_op", JS_NewCFunction(ctx, jsStorageOp, "__macweb_storage_op", 4));
    JS_SetPropertyStr(ctx, global, "__macweb_perf_now", JS_NewCFunction(ctx, jsPerfNow, "__macweb_perf_now", 0));
    JS_SetPropertyStr(ctx, global, "__macweb_btoa", JS_NewCFunction(ctx, jsBtoa, "__macweb_btoa", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_atob", JS_NewCFunction(ctx, jsAtob, "__macweb_atob", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_canvas_op", JS_NewCFunction(ctx, jsCanvasOp, "__macweb_canvas_op", 16));
    JS_SetPropertyStr(ctx, global, "__macweb_css_supports", JS_NewCFunction(ctx, jsCssSupports, "__macweb_css_supports", 2));
    JS_SetPropertyStr(ctx, global, "__macweb_live_query", JS_NewCFunction(ctx, jsLiveQuery, "__macweb_live_query", 2));
    JS_SetPropertyStr(ctx, global, "__macweb_history_state", JS_NewCFunction(ctx, jsHistoryState, "__macweb_history_state", 2));
    JS_SetPropertyStr(ctx, global, "__macweb_scroll", JS_NewCFunction(ctx, jsScrollOp, "__macweb_scroll", 2));
    JS_SetPropertyStr(ctx, global, "__macweb_get_scroll_y", JS_NewCFunction(ctx, jsGetScrollY, "__macweb_get_scroll_y", 0));
    JS_SetPropertyStr(ctx, global, "__macweb_random_bytes", JS_NewCFunction(ctx, jsRandomBytes, "__macweb_random_bytes", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_clipboard_write", JS_NewCFunction(ctx, jsClipboardWrite, "__macweb_clipboard_write", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_clipboard_read", JS_NewCFunction(ctx, jsClipboardRead, "__macweb_clipboard_read", 0));
    JS_SetPropertyStr(ctx, global, "__macweb_blob_create", JS_NewCFunction(ctx, jsBlobCreate, "__macweb_blob_create", 2));
    JS_SetPropertyStr(ctx, global, "__macweb_blob_revoke", JS_NewCFunction(ctx, jsBlobRevoke, "__macweb_blob_revoke", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_blob_read", JS_NewCFunction(ctx, jsBlobRead, "__macweb_blob_read", 1));
    JS_SetPropertyStr(ctx, global, "__macweb_media_op", JS_NewCFunction(ctx, jsMediaOp, "__macweb_media_op", 4));
    JS_FreeValue(ctx, global);

    JSValue pf = JS_Eval(ctx, kWebApiPolyfillJS, std::strlen(kWebApiPolyfillJS), "<webapi>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(ctx, pf);
}

static std::string camelToKebabCSS(const std::string& prop) {
    if (prop.rfind("--", 0) == 0) return prop; // Preserve CSS custom property names verbatim!
    std::string out;
    out.reserve(prop.size() + 4);
    for (char c : prop) {
        if (std::isupper(static_cast<unsigned char>(c))) {
            out.push_back('-');
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

static std::vector<std::pair<std::string, std::string>> parseInlineStyleMap(const std::string& cssText) {
    std::vector<std::pair<std::string, std::string>> res;
    size_t pos = 0;
    while (pos < cssText.size()) {
        size_t semi = cssText.find(';', pos);
        if (semi == std::string::npos) semi = cssText.size();
        std::string decl = cssText.substr(pos, semi - pos);
        pos = semi + 1;
        size_t colon = decl.find(':');
        if (colon == std::string::npos) continue;
        std::string k = toLowerASCII(trimASCII(decl.substr(0, colon)));
        std::string v = trimASCII(decl.substr(colon + 1));
        if (k.empty()) continue;
        bool updated = false;
        for (auto& kv : res) {
            if (kv.first == k) { kv.second = v; updated = true; break; }
        }
        if (!updated) res.push_back({k, v});
    }
    return res;
}

static std::string serializeInlineStyleMap(const std::vector<std::pair<std::string, std::string>>& items) {
    std::string out;
    for (const auto& kv : items) {
        if (kv.first.empty() || kv.second.empty()) continue;
        if (!out.empty()) out += ";";
        out += kv.first + ":" + kv.second;
    }
    return out;
}

static std::string jsReadPropOrAttr(JSContext* ctx, JSValueConst el, const char* propName, const char* attrName = nullptr) {
    std::string out;
    JSValue pv = JS_GetPropertyStr(ctx, el, propName);
    if (JS_IsString(pv)) {
        const char* s = JS_ToCString(ctx, pv);
        if (s) { out = s; JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, pv);
    if (!out.empty()) return out;
    JSValue attrs = JS_GetPropertyStr(ctx, el, "attributes");
    if (JS_IsObject(attrs)) {
        JSValue av = JS_GetPropertyStr(ctx, attrs, attrName ? attrName : propName);
        if (JS_IsString(av)) {
            const char* s = JS_ToCString(ctx, av);
            if (s) { out = s; JS_FreeCString(ctx, s); }
        }
        JS_FreeValue(ctx, av);
    }
    JS_FreeValue(ctx, attrs);
    return out;
}

static std::string jsCollectNodeText(JSContext* ctx, JSValueConst el) {
    std::string txt = jsReadPropOrAttr(ctx, el, "textContent");
    if (txt.empty()) txt = jsReadPropOrAttr(ctx, el, "innerHTML");
    if (!txt.empty()) return txt;
    JSValue cn = JS_GetPropertyStr(ctx, el, "childNodes");
    if (JS_IsObject(cn)) {
        JSValue lenV = JS_GetPropertyStr(ctx, cn, "length");
        uint32_t len = 0;
        JS_ToUint32(ctx, &len, lenV);
        JS_FreeValue(ctx, lenV);
        for (uint32_t i = 0; i < len && i < 64; ++i) {
            JSValue ch = JS_GetPropertyUint32(ctx, cn, i);
            if (JS_IsObject(ch)) {
                JSValue tc = JS_GetPropertyStr(ctx, ch, "textContent");
                if (JS_IsString(tc)) {
                    const char* s = JS_ToCString(ctx, tc);
                    if (s) { txt += s; JS_FreeCString(ctx, s); }
                }
                JS_FreeValue(ctx, tc);
            }
            JS_FreeValue(ctx, ch);
        }
    }
    JS_FreeValue(ctx, cn);
    return txt;
}

static void insertIntoHeadHtml(std::string& html, const std::string& snippet) {
    if (snippet.empty()) return;
    std::string low = toLowerASCII(html);
    size_t closeHead = low.find("</head>");
    if (closeHead != std::string::npos) {
        html.insert(closeHead, snippet);
        return;
    }
    size_t openHead = low.find("<head");
    if (openHead != std::string::npos) {
        size_t gt = html.find('>', openHead);
        if (gt != std::string::npos) {
            html.insert(gt + 1, snippet);
            return;
        }
    }
    size_t openBody = low.find("<body");
    if (openBody != std::string::npos) {
        html.insert(openBody, "<head>" + snippet + "</head>");
        return;
    }
    html.insert(0, snippet);
}

static std::string extractQueryParam(const std::string& url, const std::vector<std::string>& keys) {
    size_t qPos = url.find('?');
    if (qPos == std::string::npos) return {};
    size_t endPos = url.find('#', qPos + 1);
    std::string qs = (endPos == std::string::npos) ? url.substr(qPos + 1) : url.substr(qPos + 1, endPos - qPos - 1);
    size_t pos = 0;
    while (pos < qs.size()) {
        size_t amp = qs.find('&', pos);
        if (amp == std::string::npos) amp = qs.size();
        std::string pair = qs.substr(pos, amp - pos);
        pos = amp + 1;
        size_t eq = pair.find('=');
        if (eq == std::string::npos) continue;
        std::string k = toLowerASCII(pair.substr(0, eq));
        std::string v = pair.substr(eq + 1);
        for (char& ch : v) if (ch == '+') ch = ' ';
        for (const auto& want : keys) {
            if (k == want) {
                std::string dec = trimASCII(percentDecode(v));
                if (!dec.empty()) return dec;
            }
        }
    }
    return {};
}

static bool hasNoscriptOrMetaRefresh(const std::string& html) {
    std::string low = toLowerASCII(html);
    if (low.find("<noscript") != std::string::npos) return true;
    size_t mp = 0;
    while ((mp = low.find("<meta", mp)) != std::string::npos) {
        size_t gt = low.find('>', mp);
        if (gt == std::string::npos) break;
        std::string tag = low.substr(mp, gt - mp + 1);
        if (tag.find("http-equiv") != std::string::npos && tag.find("refresh") != std::string::npos) {
            return true;
        }
        mp = gt + 1;
    }
    return false;
}

static bool renderedBodyHasVisibleContent(const std::shared_ptr<litehtml::document>& doc) {
    if (!doc || !doc->root()) return false;
    auto body = doc->root()->select_one("body");
    auto root = body ? body : doc->root();
    size_t visibleTextChars = 0;
    bool foundMediaOrControl = false;

    std::function<void(const std::shared_ptr<litehtml::element>&, int)> walk;
    walk = [&](const std::shared_ptr<litehtml::element>& el, int depth) {
        if (!el || depth > 48 || visibleTextChars >= 8 || foundMediaOrControl) return;
        if (el->is_text()) {
            std::string t;
            el->get_text(t);
            for (unsigned char ch : t) {
                if (!std::isspace(ch)) {
                    ++visibleTextChars;
                    if (visibleTextChars >= 8) return;
                }
            }
            return;
        }
        const char* tn = el->get_tagName();
        std::string lowTag = tn ? toLowerASCII(tn) : "";
        if (lowTag == "script" || lowTag == "style" || lowTag == "noscript" ||
            lowTag == "template" || lowTag == "head" || lowTag == "meta" || lowTag == "link") {
            return;
        }
        if (el->css().get_display() == litehtml::display_none ||
            el->css().get_visibility() != litehtml::visibility_visible) {
            return;
        }
        if (lowTag == "img" || lowTag == "svg" || lowTag == "video" || lowTag == "audio" ||
            lowTag == "canvas" || lowTag == "input" || lowTag == "textarea" || lowTag == "button" ||
            lowTag == "select" || lowTag == "iframe") {
            foundMediaOrControl = true;
            return;
        }
        auto* tag = dynamic_cast<litehtml::html_tag*>(el.get());
        if (tag) {
            for (const auto& ch : tag->children()) {
                walk(ch, depth + 1);
                if (visibleTextChars >= 8 || foundMediaOrControl) return;
            }
        }
    };
    walk(root, 0);
    return foundMediaOrControl || visibleTextChars >= 8;
}

static std::string buildNoscriptFallbackHtml(const std::string& url, const std::string& html) {
    std::string out = html;
    std::string low = toLowerASCII(out);

    // Extract any <meta http-equiv="refresh" content="...;url=..."> URL and clean out
    // destructive display:none styles tucked inside <noscript> blocks (like Google's
    // `<noscript><style>table,div,span,p{display:none}</style>...`).
    std::string refreshUrl;
    {
        size_t pos = 0;
        while ((pos = low.find("<noscript", pos)) != std::string::npos) {
            size_t gt = out.find('>', pos);
            if (gt == std::string::npos) break;
            size_t end = low.find("</noscript>", gt + 1);
            if (end == std::string::npos) break;
            std::string inner = out.substr(gt + 1, end - (gt + 1));
            std::string linner = toLowerASCII(inner);

            // Check for meta refresh URL inside noscript
            if (refreshUrl.empty()) {
                size_t mp = linner.find("<meta");
                while (mp != std::string::npos) {
                    size_t mgt = inner.find('>', mp);
                    if (mgt == std::string::npos) break;
                    svg::SvgAttrMap ma = svg::parseTagAttrs(inner.substr(mp + 1, mgt - mp - 1));
                    if (toLowerASCII(ma.get("http-equiv")) == "refresh") {
                        std::string content = ma.get("content");
                        std::string lcontent = toLowerASCII(content);
                        size_t up = lcontent.find("url=");
                        if (up != std::string::npos) {
                            std::string rawU = trimASCII(content.substr(up + 4));
                            while (!rawU.empty() && (rawU.front() == '\'' || rawU.front() == '"')) rawU.erase(rawU.begin());
                            while (!rawU.empty() && (rawU.back() == '\'' || rawU.back() == '"')) rawU.pop_back();
                            if (!rawU.empty()) refreshUrl = HttpClient::resolveUrl(url, rawU);
                        }
                    }
                    mp = linner.find("<meta", mgt + 1);
                }
            }

            // Strip any <style>...</style> inside <noscript> that hides div/p/span/table
            size_t sp = 0;
            while ((sp = linner.find("<style", sp)) != std::string::npos) {
                size_t se = linner.find("</style>", sp);
                if (se == std::string::npos) break;
                inner.erase(sp, (se + 8) - sp);
                linner.erase(sp, (se + 8) - sp);
            }

            out.replace(gt + 1, end - (gt + 1), inner);
            low = toLowerASCII(out);
            pos = gt + 1 + inner.size() + 11;
        }
    }

    // Also check top-level <meta http-equiv="refresh"> if not found inside <noscript>
    if (refreshUrl.empty()) {
        size_t mp = 0;
        while ((mp = low.find("<meta", mp)) != std::string::npos) {
            size_t mgt = out.find('>', mp);
            if (mgt == std::string::npos) break;
            svg::SvgAttrMap ma = svg::parseTagAttrs(out.substr(mp + 1, mgt - mp - 1));
            if (toLowerASCII(ma.get("http-equiv")) == "refresh") {
                std::string content = ma.get("content");
                std::string lcontent = toLowerASCII(content);
                size_t up = lcontent.find("url=");
                if (up != std::string::npos) {
                    std::string rawU = trimASCII(content.substr(up + 4));
                    while (!rawU.empty() && (rawU.front() == '\'' || rawU.front() == '"')) rawU.erase(rawU.begin());
                    while (!rawU.empty() && (rawU.back() == '\'' || rawU.back() == '"')) rawU.pop_back();
                    if (!rawU.empty()) { refreshUrl = HttpClient::resolveUrl(url, rawU); break; }
                }
            }
            mp = mgt + 1;
        }
    }

    std::string query = extractQueryParam(url, {"q", "query", "search", "s"});
    std::string banner =
        "<div style=\"margin:18px auto;max-width:660px;padding:16px 20px;"
        "background:#f6f8fc;border:1px solid #9ab0d9;border-radius:8px;"
        "font-family:Arial,sans-serif;font-size:14px;line-height:1.5;color:#1f2328;\">"
        "<div style=\"font-size:16px;font-weight:bold;color:#1a3a7a;margin-bottom:8px;\">"
        "MacWeb Notice: JavaScript / Browser Verification Page</div>"
        "<p style=\"margin:0 0 10px 0;\">This page returned no static HTML body and requires a full "
        "browser JavaScript or verification check that MacWeb's lightweight QuickJS engine cannot run.</p>";
    const char* linkStyle = "color:#1a56db;text-decoration:underline;";
    if (!refreshUrl.empty()) {
        banner += "<p style=\"margin:0 0 10px 0;\"><b>Page redirect link:</b> <a style=\"" +
                  std::string(linkStyle) + "\" href=\"" +
                  escapeHtml(refreshUrl) + "\">" + escapeHtml(refreshUrl) + "</a></p>";
    }
    if (!query.empty()) {
        std::string encQ = percentEncodeQuery(query);
        banner += "<div style=\"margin-top:12px;padding-top:10px;border-top:1px solid #d0d7de;\">"
                  "<b>Search for \"" + escapeHtml(query) + "\" on MacWeb-compatible sites:</b>"
                  "<ul style=\"margin:6px 0 4px 18px;padding:0;\">"
                  "<li><a style=\"" + std::string(linkStyle) + "\" href=\"https://en.wikipedia.org/w/index.php?search=" + encQ + "\">Wikipedia Search</a></li>"
                  "<li><a style=\"" + std::string(linkStyle) + "\" href=\"https://www.macintoshrepository.org/software_search.php?s=" + encQ + "\">Macintosh Repository Software Search</a></li>"
                  "<li><a style=\"" + std::string(linkStyle) + "\" href=\"https://archive.org/search?query=" + encQ + "\">Internet Archive Search</a></li>"
                  "<li><a style=\"" + std::string(linkStyle) + "\" href=\"http://frogfind.com/?q=" + encQ + "\">FrogFind</a> (vintage Mac search)</li>"
                  "</ul></div>";
    } else {
        banner += "<p style=\"margin:8px 0 0 0;\"><a style=\"" + std::string(linkStyle) +
                  "\" href=\"about:home\">Return to MacWeb Start Page</a></p>";
    }
    banner += "</div>";

    size_t bodyClose = low.rfind("</body>");
    if (bodyClose != std::string::npos) {
        out.insert(bodyClose, banner);
    } else {
        out += banner;
    }
    return out;
}

} // namespace

// =========================================================================
// WebEngine Implementation
// =========================================================================

struct CssTransitionSpec {
    std::string prop;
    int durationMs = 0;
    int delayMs = 0;
    bool linear = false;
};

struct ActiveCssTransition {
    enum class ValueKind { Number, Length, Color, Transform };
    std::string elId;
    std::string prop;
    ValueKind kind = ValueKind::Number;
    double startNum = 0.0;
    double endNum = 0.0;
    std::string unit = "px";
    svg::RGBA startCol{};
    svg::RGBA endCol{};
    // Transform components: translate(tx, ty), scale(sx), rotate(deg)
    double startTx = 0.0, endTx = 0.0;
    double startTy = 0.0, endTy = 0.0;
    double startScale = 1.0, endScale = 1.0;
    double startRot = 0.0, endRot = 0.0;
    bool hasTx = false, hasTy = false, hasScale = false, hasRot = false;
    std::string finalRawValue;
    std::string lastAppliedValue;
    int durationMs = 0;
    int delayMs = 0;
    bool linear = false;
    std::chrono::steady_clock::time_point startTime{};
};

static bool isAnimatableCssProp(const std::string& prop) {
    return prop == "opacity" || prop == "background-color" || prop == "color" ||
           prop == "width" || prop == "height" || prop == "transform";
}

static int parseCssTimeTokenMs(const std::string& raw) {
    std::string s = toLowerASCII(trimASCII(raw));
    if (s.empty()) return -1;
    char* ep = nullptr;
    double v = std::strtod(s.c_str(), &ep);
    if (!ep || ep == s.c_str() || !std::isfinite(v) || v < 0.0) return -1;
    std::string u = trimASCII(ep);
    if (u == "ms") return static_cast<int>(std::lround(v));
    if (u == "s") return static_cast<int>(std::lround(v * 1000.0));
    if (u.empty() && v == 0.0) return 0;
    return -1;
}

static std::vector<CssTransitionSpec> parseCssTransitionSpecs(
    const std::vector<std::pair<std::string, std::string>>& decls) {
    std::vector<CssTransitionSpec> specs;
    std::vector<std::string> props;
    std::vector<int> durs;
    std::vector<int> delays;
    std::vector<bool> linears;

    auto splitComma = [](const std::string& s) {
        std::vector<std::string> parts;
        size_t pos = 0;
        int paren = 0;
        size_t start = 0;
        while (pos < s.size()) {
            if (s[pos] == '(') ++paren;
            else if (s[pos] == ')') --paren;
            else if (s[pos] == ',' && paren == 0) {
                parts.push_back(trimASCII(s.substr(start, pos - start)));
                start = pos + 1;
            }
            ++pos;
        }
        parts.push_back(trimASCII(s.substr(start)));
        return parts;
    };

    for (const auto& kv : decls) {
        if (kv.first == "transition") {
            for (const auto& item : splitComma(kv.second)) {
                if (item.empty() || toLowerASCII(item) == "none") continue;
                CssTransitionSpec sp;
                sp.prop = "all";
                std::istringstream iss(item);
                std::string tok;
                int timeCount = 0;
                while (iss >> tok) {
                    std::string lt = toLowerASCII(tok);
                    int ms = parseCssTimeTokenMs(lt);
                    if (ms >= 0) {
                        if (timeCount == 0) sp.durationMs = ms;
                        else if (timeCount == 1) sp.delayMs = ms;
                        ++timeCount;
                    } else if (lt == "linear") {
                        sp.linear = true;
                    } else if (lt == "ease" || lt == "ease-in" || lt == "ease-out" ||
                               lt == "ease-in-out" || lt.rfind("cubic-bezier", 0) == 0) {
                        sp.linear = false;
                    } else {
                        sp.prop = lt;
                    }
                }
                if (sp.durationMs > 0 && sp.prop != "none") specs.push_back(std::move(sp));
            }
        } else if (kv.first == "transition-property") {
            props.clear();
            for (const auto& p : splitComma(kv.second)) props.push_back(toLowerASCII(p));
        } else if (kv.first == "transition-duration") {
            durs.clear();
            for (const auto& d : splitComma(kv.second)) {
                int ms = parseCssTimeTokenMs(d);
                durs.push_back(ms > 0 ? ms : 0);
            }
        } else if (kv.first == "transition-delay") {
            delays.clear();
            for (const auto& d : splitComma(kv.second)) {
                int ms = parseCssTimeTokenMs(d);
                delays.push_back(ms > 0 ? ms : 0);
            }
        } else if (kv.first == "transition-timing-function") {
            linears.clear();
            for (const auto& tf : splitComma(kv.second)) {
                linears.push_back(toLowerASCII(tf) == "linear");
            }
        }
    }

    if (!durs.empty()) {
        if (props.empty()) props.push_back("all");
        for (size_t i = 0; i < props.size(); ++i) {
            int dMs = durs[i % durs.size()];
            if (dMs <= 0 || props[i] == "none") continue;
            CssTransitionSpec sp;
            sp.prop = props[i];
            sp.durationMs = dMs;
            if (!delays.empty()) sp.delayMs = delays[i % delays.size()];
            if (!linears.empty()) sp.linear = linears[i % linears.size()];
            specs.push_back(std::move(sp));
        }
    }
    return specs;
}

static void parseSimpleTransformForTransition(const std::string& raw,
                                              double& tx, double& ty, double& sc, double& rot,
                                              bool& hasTx, bool& hasTy, bool& hasScale, bool& hasRot) {
    tx = 0.0; ty = 0.0; sc = 1.0; rot = 0.0;
    hasTx = hasTy = hasScale = hasRot = false;
    std::string low = toLowerASCII(trimASCII(raw));
    if (low.empty() || low == "none") return;
    size_t pos = 0;
    while (pos < low.size()) {
        size_t lp = low.find('(', pos);
        if (lp == std::string::npos) break;
        size_t rp = low.find(')', lp + 1);
        if (rp == std::string::npos) break;
        std::string fn = trimASCII(low.substr(pos, lp - pos));
        // Keep only the function identifier right before '('
        size_t sp = fn.find_last_of(" \t\r\n");
        if (sp != std::string::npos) fn = fn.substr(sp + 1);
        std::string args = trimASCII(low.substr(lp + 1, rp - lp - 1));
        if (fn == "translatex") {
            tx = std::atof(args.c_str()); hasTx = true;
        } else if (fn == "translatey") {
            ty = std::atof(args.c_str()); hasTy = true;
        } else if (fn == "translate") {
            size_t cm = args.find(',');
            tx = std::atof(args.c_str()); hasTx = true;
            if (cm != std::string::npos) { ty = std::atof(args.substr(cm + 1).c_str()); hasTy = true; }
        } else if (fn == "scale" || fn == "scalex" || fn == "scaley") {
            sc = std::atof(args.c_str()); hasScale = true;
        } else if (fn == "rotate") {
            rot = std::atof(args.c_str()); hasRot = true;
        }
        pos = rp + 1;
    }
}

static bool buildActiveCssTransition(const std::string& elId, const std::string& prop,
                                     const std::string& startRaw, const std::string& endRaw,
                                     const CssTransitionSpec& spec,
                                     ActiveCssTransition& out) {
    out = ActiveCssTransition{};
    out.elId = elId;
    out.prop = prop;
    out.finalRawValue = endRaw;
    out.durationMs = std::clamp(spec.durationMs, 1, 30000);
    out.delayMs = std::clamp(spec.delayMs, 0, 10000);
    out.linear = spec.linear;
    out.startTime = std::chrono::steady_clock::now();

    if (prop == "opacity") {
        out.kind = ActiveCssTransition::ValueKind::Number;
        out.startNum = startRaw.empty() ? 1.0 : std::clamp(std::atof(startRaw.c_str()), 0.0, 1.0);
        out.endNum = std::clamp(std::atof(endRaw.c_str()), 0.0, 1.0);
        return std::fabs(out.endNum - out.startNum) > 1e-4;
    }
    if (prop == "width" || prop == "height") {
        auto parseLen = [](const std::string& s, double& v, std::string& u) -> bool {
            std::string t = toLowerASCII(trimASCII(s));
            if (t.empty() || t == "auto") return false;
            char* ep = nullptr;
            v = std::strtod(t.c_str(), &ep);
            if (!ep || ep == t.c_str() || !std::isfinite(v)) return false;
            u = trimASCII(ep);
            if (u.empty()) u = "px";
            return (u == "px" || u == "%");
        };
        std::string u0, u1;
        double v0 = 0.0, v1 = 0.0;
        if (!parseLen(startRaw, v0, u0) || !parseLen(endRaw, v1, u1) || u0 != u1) return false;
        out.kind = ActiveCssTransition::ValueKind::Length;
        out.startNum = v0;
        out.endNum = v1;
        out.unit = u1;
        return std::fabs(v1 - v0) > 0.1;
    }
    if (prop == "background-color" || prop == "color") {
        svg::RGBA black{0, 0, 0, 255, false, false, false, {}};
        svg::RGBA c0{255, 255, 255, 255, false, false, false, {}};
        if (prop == "color") c0 = black;
        svg::RGBA c1 = black;
        if (!startRaw.empty() && !svg::parseSvgColor(startRaw, c0, black)) return false;
        if (!svg::parseSvgColor(endRaw, c1, black)) return false;
        out.kind = ActiveCssTransition::ValueKind::Color;
        out.startCol = c0;
        out.endCol = c1;
        return c0.r != c1.r || c0.g != c1.g || c0.b != c1.b || c0.a != c1.a;
    }
    if (prop == "transform") {
        bool htx0, hty0, hsc0, hrot0;
        bool htx1, hty1, hsc1, hrot1;
        parseSimpleTransformForTransition(startRaw, out.startTx, out.startTy, out.startScale, out.startRot, htx0, hty0, hsc0, hrot0);
        parseSimpleTransformForTransition(endRaw, out.endTx, out.endTy, out.endScale, out.endRot, htx1, hty1, hsc1, hrot1);
        out.kind = ActiveCssTransition::ValueKind::Transform;
        out.hasTx = htx0 || htx1;
        out.hasTy = hty0 || hty1;
        out.hasScale = hsc0 || hsc1;
        out.hasRot = hrot0 || hrot1;
        return out.hasTx || out.hasTy || out.hasScale || out.hasRot;
    }
    return false;
}

static std::string formatInterpolatedTransition(const ActiveCssTransition& tr, double u) {
    u = std::clamp(u, 0.0, 1.0);
    char buf[96];
    switch (tr.kind) {
        case ActiveCssTransition::ValueKind::Number: {
            double v = tr.startNum + (tr.endNum - tr.startNum) * u;
            std::snprintf(buf, sizeof(buf), "%.3f", v);
            return buf;
        }
        case ActiveCssTransition::ValueKind::Length: {
            double v = tr.startNum + (tr.endNum - tr.startNum) * u;
            std::snprintf(buf, sizeof(buf), "%.1f%s", v, tr.unit.c_str());
            return buf;
        }
        case ActiveCssTransition::ValueKind::Color: {
            int r = std::clamp(static_cast<int>(std::lround(tr.startCol.r + (tr.endCol.r - tr.startCol.r) * u)), 0, 255);
            int g = std::clamp(static_cast<int>(std::lround(tr.startCol.g + (tr.endCol.g - tr.startCol.g) * u)), 0, 255);
            int b = std::clamp(static_cast<int>(std::lround(tr.startCol.b + (tr.endCol.b - tr.startCol.b) * u)), 0, 255);
            int a = std::clamp(static_cast<int>(std::lround(tr.startCol.a + (tr.endCol.a - tr.startCol.a) * u)), 0, 255);
            if (a >= 254) {
                std::snprintf(buf, sizeof(buf), "rgb(%d,%d,%d)", r, g, b);
            } else {
                std::snprintf(buf, sizeof(buf), "rgba(%d,%d,%d,%.3f)", r, g, b, static_cast<double>(a) / 255.0);
            }
            return buf;
        }
        case ActiveCssTransition::ValueKind::Transform: {
            std::string res;
            if (tr.hasTx || tr.hasTy) {
                double tx = tr.startTx + (tr.endTx - tr.startTx) * u;
                double ty = tr.startTy + (tr.endTy - tr.startTy) * u;
                std::snprintf(buf, sizeof(buf), "translate(%.1fpx,%.1fpx)", tx, ty);
                res += buf;
            }
            if (tr.hasScale) {
                double sc = tr.startScale + (tr.endScale - tr.startScale) * u;
                std::snprintf(buf, sizeof(buf), "%sscale(%.3f)", res.empty() ? "" : " ", sc);
                res += buf;
            }
            if (tr.hasRot) {
                double rot = tr.startRot + (tr.endRot - tr.startRot) * u;
                std::snprintf(buf, sizeof(buf), "%srotate(%.1fdeg)", res.empty() ? "" : " ", rot);
                res += buf;
            }
            return res.empty() ? "none" : res;
        }
    }
    return tr.finalRawValue;
}

static std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>>
extractCssSelectorRules(const std::string& html) {
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> rules;
    std::string low = toLowerASCII(html);
    size_t sp = 0;
    while ((sp = low.find("<style", sp)) != std::string::npos) {
        size_t gt = html.find('>', sp);
        size_t en = (gt != std::string::npos) ? low.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        std::string css = resolveCssSupportsRules(html.substr(gt + 1, en - (gt + 1)));
        size_t ci = 0;
        while (ci < css.size()) {
            // Skip comments
            while (ci < css.size() && std::isspace(static_cast<unsigned char>(css[ci]))) ++ci;
            if (ci + 1 < css.size() && css[ci] == '/' && css[ci + 1] == '*') {
                size_t ce = css.find("*/", ci + 2);
                ci = (ce == std::string::npos) ? css.size() : ce + 2;
                continue;
            }
            size_t ob = css.find('{', ci);
            if (ob == std::string::npos) break;
            std::string selStr = trimASCII(css.substr(ci, ob - ci));
            if (!selStr.empty() && selStr[0] == '@') {
                // Skip @media/@keyframes block cleanly
                int bd = 1;
                size_t j = ob + 1;
                while (j < css.size() && bd > 0) {
                    if (css[j] == '{') ++bd;
                    else if (css[j] == '}') --bd;
                    ++j;
                }
                ci = j;
                continue;
            }
            size_t cb = css.find('}', ob + 1);
            if (cb == std::string::npos) break;
            auto decls = parseInlineStyleMap(css.substr(ob + 1, cb - (ob + 1)));
            if (!decls.empty()) {
                size_t p = 0;
                while (p <= selStr.size()) {
                    size_t cm = selStr.find(',', p);
                    std::string one = trimASCII(cm == std::string::npos ? selStr.substr(p) : selStr.substr(p, cm - p));
                    if (!one.empty() && (one[0] == '#' || one[0] == '.')) {
                        auto& dst = rules[one];
                        for (const auto& kv : decls) {
                            bool upd = false;
                            for (auto& existing : dst) {
                                if (existing.first == kv.first) { existing.second = kv.second; upd = true; break; }
                            }
                            if (!upd) dst.push_back(kv);
                        }
                    }
                    if (cm == std::string::npos) break;
                    p = cm + 1;
                }
            }
            ci = cb + 1;
        }
        sp = en + 8;
    }
    return rules;
}

struct WebEngine::PageJsState {
    JSRuntime* rt = nullptr;
    JSContext* ctx = nullptr;
    JsExecContext jctx;

    struct TrackedLink {
        std::string id;
        std::string href;
        std::string origMedia;
        std::string rel;
    };
    std::string origHtmlClass;
    std::vector<std::pair<std::string, std::string>> origHtmlStyleMap;
    std::string origBodyClass;
    std::vector<std::pair<std::string, std::string>> origBodyStyleMap;
    std::chrono::steady_clock::time_point lastRafPump{};
    std::chrono::steady_clock::time_point lastTransitionTick{};
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> cssRulesBySelector;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> lastCommittedStyles;
    std::unordered_map<std::string, std::string> lastCommittedClass;
    std::vector<ActiveCssTransition> activeTransitions;
    std::vector<TrackedLink> trackedLinks;
    std::vector<std::string> trackedIds;
    std::vector<std::string> seenInjectedLinks;
    int injectedStyleCount = 0;

    ~PageJsState() {
        if (ctx) JS_FreeContext(ctx);
        if (rt) JS_FreeRuntime(rt);
    }
};

static bool isHtmlVoidTag(const std::string& lowTag) {
    return lowTag == "area" || lowTag == "base" || lowTag == "br" || lowTag == "col" ||
           lowTag == "embed" || lowTag == "hr" || lowTag == "img" || lowTag == "input" ||
           lowTag == "link" || lowTag == "meta" || lowTag == "param" || lowTag == "source" ||
           lowTag == "track" || lowTag == "wbr";
}

static bool findTagRangeById(const std::string& html, const std::string& targetId,
                             size_t& openStart, size_t& openEnd,
                             size_t& closeStart, std::string& outTagName) {
    if (targetId.empty()) return false;
    std::string low = toLowerASCII(html);
    size_t pos = 0;
    while (pos < html.size()) {
        size_t lt = html.find('<', pos);
        if (lt == std::string::npos) return false;
        if (lt + 1 >= html.size() || html[lt + 1] == '/' || html[lt + 1] == '!' || html[lt + 1] == '?') {
            pos = lt + 1;
            continue;
        }
        size_t gt = html.find('>', lt + 1);
        if (gt == std::string::npos) return false;
        std::string rawInner = html.substr(lt + 1, gt - lt - 1);
        std::string linner = low.substr(lt + 1, gt - lt - 1);
        if (linner.find("id") != std::string::npos) {
            svg::SvgAttrMap attrs = svg::parseTagAttrs(rawInner);
            if (attrs.get("id") == targetId) {
                size_t tnEnd = 0;
                while (tnEnd < linner.size() &&
                       (std::isalnum(static_cast<unsigned char>(linner[tnEnd])) || linner[tnEnd] == '-' || linner[tnEnd] == ':')) {
                    ++tnEnd;
                }
                outTagName = linner.substr(0, tnEnd);
                openStart = lt;
                openEnd = gt;
                closeStart = std::string::npos;
                bool selfClose = (gt > lt && html[gt - 1] == '/');
                if (!selfClose && !isHtmlVoidTag(outTagName)) {
                    int depth = 1;
                    size_t scan = gt + 1;
                    std::string openNeedle = "<" + outTagName;
                    std::string closeNeedle = "</" + outTagName;
                    while (scan < low.size() && depth > 0) {
                        size_t nextLt = low.find('<', scan);
                        if (nextLt == std::string::npos) break;
                        if (low.compare(nextLt, closeNeedle.size(), closeNeedle) == 0) {
                            size_t after = nextLt + closeNeedle.size();
                            if (after < low.size() && (low[after] == '>' || std::isspace(static_cast<unsigned char>(low[after])))) {
                                --depth;
                                if (depth == 0) { closeStart = nextLt; break; }
                            }
                        } else if (low.compare(nextLt, openNeedle.size(), openNeedle) == 0) {
                            size_t after = nextLt + openNeedle.size();
                            if (after < low.size() && (low[after] == '>' || low[after] == '/' || std::isspace(static_cast<unsigned char>(low[after])))) {
                                size_t ngt = low.find('>', after);
                                if (ngt != std::string::npos && html[ngt - 1] != '/') ++depth;
                            }
                        }
                        scan = nextLt + 1;
                    }
                }
                return true;
            }
        }
        pos = gt + 1;
    }
    return false;
}

static void removeTagBooleanAttr(std::string& tag, const std::string& attrName) {
    std::string ltag = toLowerASCII(tag);
    std::string lowAttr = toLowerASCII(attrName);
    size_t pos = 0;
    while ((pos = ltag.find(lowAttr, pos)) != std::string::npos) {
        bool prevWs = (pos > 0 && std::isspace(static_cast<unsigned char>(tag[pos - 1])));
        size_t a = pos + lowAttr.size();
        bool nextOk = (a < tag.size() && (tag[a] == '>' || tag[a] == '/' || tag[a] == '=' ||
                                          std::isspace(static_cast<unsigned char>(tag[a]))));
        if (prevWs && nextOk) {
            size_t end = a;
            if (end < tag.size() && tag[end] == '=') {
                ++end;
                if (end < tag.size() && (tag[end] == '"' || tag[end] == '\'')) {
                    char q = tag[end++];
                    size_t eq = tag.find(q, end);
                    end = (eq == std::string::npos) ? tag.size() - 1 : eq + 1;
                } else {
                    while (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])) && tag[end] != '>') ++end;
                }
            }
            tag.erase(pos - 1, end - (pos - 1));
            return;
        }
        pos = a;
    }
}

static bool hasTagBooleanAttr(const std::string& tag, const std::string& attrName) {
    std::string ltag = toLowerASCII(tag);
    std::string lowAttr = toLowerASCII(attrName);
    size_t pos = 0;
    while ((pos = ltag.find(lowAttr, pos)) != std::string::npos) {
        bool prevWs = (pos > 0 && std::isspace(static_cast<unsigned char>(tag[pos - 1])));
        size_t a = pos + lowAttr.size();
        bool nextOk = (a < tag.size() && (tag[a] == '>' || tag[a] == '/' || tag[a] == '=' ||
                                          std::isspace(static_cast<unsigned char>(tag[a]))));
        if (prevWs && nextOk) return true;
        pos = a;
    }
    return false;
}

static void replaceOrInsertTagAttr(std::string& tag, const std::string& attrName, const std::string& newVal) {
    std::string ltag = toLowerASCII(tag);
    std::string needle = toLowerASCII(attrName) + "=";
    size_t searchPos = 0;
    while ((searchPos = ltag.find(needle, searchPos)) != std::string::npos) {
        if (searchPos > 0 && !std::isspace(static_cast<unsigned char>(tag[searchPos - 1]))) {
            searchPos += needle.size();
            continue;
        }
        size_t vs = searchPos + needle.size();
        char q = (vs < tag.size() && (tag[vs] == '"' || tag[vs] == '\'')) ? tag[vs] : 0;
        size_t ve = q ? tag.find(q, vs + 1) : tag.find_first_of(" \t\r\n/>", vs);
        if (ve != std::string::npos) {
            if (q) ++ve;
            tag.replace(searchPos, ve - searchPos, attrName + "=\"" + escapeHtml(newVal) + "\"");
            return;
        }
        break;
    }
    size_t ins = tag.size() - 1;
    if (ins > 0 && tag[ins - 1] == '/') --ins;
    tag.insert(ins, " " + attrName + "=\"" + escapeHtml(newVal) + "\"");
}

static bool toggleDetailsOpenInHtml(std::string& html, int targetIdx, bool wantOpen) {
    std::string low = toLowerASCII(html);
    size_t pos = 0;
    int idx = 0;
    while ((pos = low.find("<details", pos)) != std::string::npos) {
        size_t after = pos + 8;
        if (after < low.size() && !std::isspace(static_cast<unsigned char>(low[after])) && low[after] != '>') {
            pos = after;
            continue;
        }
        size_t gt = html.find('>', after);
        if (gt == std::string::npos) break;
        if (idx == targetIdx) {
            std::string tag = html.substr(pos, gt - pos + 1);
            std::string ltag = toLowerASCII(tag);
            size_t op = ltag.find("open");
            bool hasOpen = false;
            size_t opStart = std::string::npos, opEnd = std::string::npos;
            while (op != std::string::npos) {
                bool prevWs = (op > 0 && std::isspace(static_cast<unsigned char>(tag[op - 1])));
                size_t a = op + 4;
                bool nextOk = (a < tag.size() && (tag[a] == '>' || tag[a] == '=' || std::isspace(static_cast<unsigned char>(tag[a]))));
                if (prevWs && nextOk) {
                    hasOpen = true;
                    opStart = op - 1;
                    opEnd = a;
                    if (opEnd < tag.size() && tag[opEnd] == '=') {
                        ++opEnd;
                        if (opEnd < tag.size() && (tag[opEnd] == '"' || tag[opEnd] == '\'')) {
                            char q = tag[opEnd++];
                            size_t eq = tag.find(q, opEnd);
                            opEnd = (eq == std::string::npos) ? tag.size() - 1 : eq + 1;
                        } else {
                            while (opEnd < tag.size() && !std::isspace(static_cast<unsigned char>(tag[opEnd])) && tag[opEnd] != '>') ++opEnd;
                        }
                    }
                    break;
                }
                op = ltag.find("open", op + 4);
            }
            if (wantOpen && !hasOpen) {
                tag.insert(tag.size() - 1, " open");
                html.replace(pos, gt - pos + 1, tag);
                return true;
            }
            if (!wantOpen && hasOpen) {
                tag.erase(opStart, opEnd - opStart);
                html.replace(pos, gt - pos + 1, tag);
                return true;
            }
            return false;
        }
        ++idx;
        pos = gt + 1;
    }
    return false;
}

void WebEngine::clearWebStorage() {
    auto& st = webStorageStore();
    sync::lock_guard<sync::mutex> lk(st.mu);
    st.local.clear();
    st.session.clear();
}

void WebEngine::resetPageJs() {
    pageJs_.reset();
}

WebEngine::WebEngine(QuickDraw& qd)
    : qd_(qd),
      widgetFw_(createDefaultWidgetFramework()),
      container_(std::make_unique<QuickDrawHtmlContainer>(qd)),
      layoutWidth_(std::max(320, qd.screenWidth())) {
    container_->clientRect = {0, 0,
                              static_cast<int16_t>(std::max(240, qd.screenHeight())),
                              static_cast<int16_t>(layoutWidth_)};
    container_->widgets = widgetFw_.get();
    container_->onAudioPcmRef = &onAudioPcm;
    container_->onRequestImage = [this](const std::string& url) {
        enqueueImageFetch(url);
    };
    container_->onNetworkEvent = [this](const std::string& method, const std::string& url,
                                        const HttpResponse& resp, int durMs) {
        recordNetworkFromResponse(method, url, resp, durMs);
    };
    startImageWorker();
    navigate("about:home", true);
}

void WebEngine::recordConsole(ConsoleEntry::Level level, const std::string& text) {
    if (jsConsole_.size() < 64) jsConsole_.push_back(text);
    if (consoleEntries_.size() >= 256) consoleEntries_.erase(consoleEntries_.begin());
    consoleEntries_.push_back({level, text});
}

void WebEngine::clearConsole() {
    jsConsole_.clear();
    consoleEntries_.clear();
}

void WebEngine::recordNetwork(const NetworkEntry& entry) {
    sync::lock_guard<sync::mutex> lk(netLogMutex_);
    if (networkEntries_.size() >= 256) networkEntries_.erase(networkEntries_.begin());
    networkEntries_.push_back(entry);
}

void WebEngine::recordNetworkFromResponse(const std::string& method, const std::string& reqUrl,
                                          const HttpResponse& resp, int durationMs) {
    NetworkEntry e;
    e.method = method;
    e.url = resp.finalUrl.empty() ? reqUrl : resp.finalUrl;
    e.contentType = resp.contentType;
    e.error = resp.error;
    e.statusCode = resp.statusCode;
    e.bytes = resp.body.size();
    e.durationMs = std::max(0, durationMs);
    e.cached = resp.fromCache;
    recordNetwork(e);
}

std::vector<WebEngine::NetworkEntry> WebEngine::networkEntries() const {
    sync::lock_guard<sync::mutex> lk(netLogMutex_);
    return networkEntries_;
}

void WebEngine::clearNetworkLog() {
    sync::lock_guard<sync::mutex> lk(netLogMutex_);
    networkEntries_.clear();
}

std::string WebEngine::evalConsole(const std::string& expr) {
    std::string trimmed = trimASCII(expr);
    if (trimmed.empty()) return {};
    recordConsole(ConsoleEntry::Level::Input, trimmed);

    JSRuntime* tempRt = nullptr;
    JSContext* tempCtx = nullptr;
    JsExecContext tempJctx;

    JSRuntime* rt = nullptr;
    JSContext* ctx = nullptr;
    JsExecContext* jctxPtr = nullptr;
    bool usingLive = (pageJs_ && pageJs_->rt && pageJs_->ctx);

    if (usingLive) {
        rt = pageJs_->rt;
        ctx = pageJs_->ctx;
        jctxPtr = &pageJs_->jctx;
        jctxPtr->liveDoc = doc_;
        jctxPtr->deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    } else {
        tempRt = JS_NewRuntime();
        if (!tempRt) {
            std::string err = "Error: JS_NewRuntime failed";
            recordConsole(ConsoleEntry::Level::Error, err);
            return err;
        }
        JS_SetMemoryLimit(tempRt, 16 * 1024 * 1024);
        tempCtx = JS_NewContext(tempRt);
        tempJctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        tempJctx.consoleLog = &jsConsole_;
        tempJctx.consoleEntries = &consoleEntries_;
        tempJctx.liveDoc = doc_;
        tempJctx.container = container_.get();
        tempJctx.canvasSurfaces = &container_->canvasSurfaces;
        tempJctx.onNetwork = [this](const std::string& m, const std::string& u, const HttpResponse& r, int d) {
            recordNetworkFromResponse(m, u, r, d);
        };
        tempJctx.onHistoryState = [this](const std::string& newUrl, bool replace) {
            if (newUrl.empty()) return;
            currentUrl_ = newUrl;
            container_->baseUrl = newUrl;
            if (replace && historyIdx_ >= 0 && historyIdx_ < static_cast<int>(history_.size())) {
                history_[historyIdx_] = newUrl;
            } else {
                if (historyIdx_ + 1 < static_cast<int>(history_.size())) {
                    history_.resize(static_cast<size_t>(historyIdx_ + 1));
                }
                history_.push_back(newUrl);
                historyIdx_ = static_cast<int>(history_.size()) - 1;
            }
        };
        tempJctx.onScroll = [this](int val, bool relative) -> int {
            if (relative) scrollBy(val);
            else scrollTo(val);
            return scrollY_;
        };
        tempJctx.getScrollY = [this]() -> int { return scrollY_; };
        tempJctx.onClipboardWrite = [this](const std::string& txt) {
            if (onClipboardWrite_) onClipboardWrite_(txt);
        };
        JS_SetInterruptHandler(tempRt, jsInterruptHandler, &tempJctx);
        JS_SetContextOpaque(tempCtx, &tempJctx);
        setupBrowserGlobals(tempCtx, currentUrl_, pageTitle_);
        rt = tempRt;
        ctx = tempCtx;
        jctxPtr = &tempJctx;
    }

    auto readLocationHref = [&](JSContext* c) -> std::string {
        std::string h;
        JSValue g = JS_GetGlobalObject(c);
        JSValue lv = JS_GetPropertyStr(c, g, "location");
        if (JS_IsString(lv)) {
            const char* s = JS_ToCString(c, lv);
            if (s) { h = s; JS_FreeCString(c, s); }
        } else if (JS_IsObject(lv)) {
            JSValue hv = JS_GetPropertyStr(c, lv, "href");
            if (JS_IsString(hv)) {
                const char* s = JS_ToCString(c, hv);
                if (s) { h = s; JS_FreeCString(c, s); }
            }
            JS_FreeValue(c, hv);
        }
        JS_FreeValue(c, lv);
        JS_FreeValue(c, g);
        return h;
    };
    std::string beforeHref = readLocationHref(ctx);

    JSValue val = JS_Eval(ctx, trimmed.c_str(), trimmed.size(), "<console>", JS_EVAL_TYPE_GLOBAL);
    std::string result;
    bool isErr = false;
    if (JS_IsException(val)) {
        isErr = true;
        JSValue exc = JS_GetException(ctx);
        const char* err = JS_ToCString(ctx, exc);
        result = err ? std::string(err) : "Uncaught JS exception";
        if (err) JS_FreeCString(ctx, err);
        JS_FreeValue(ctx, exc);
    } else if (JS_IsUndefined(val)) {
        result = "undefined";
    } else if (JS_IsNull(val)) {
        result = "null";
    } else if (JS_IsObject(val) && !JS_IsFunction(ctx, val)) {
        JSValue jstr = JS_JSONStringify(ctx, val, JS_UNDEFINED, JS_UNDEFINED);
        if (!JS_IsException(jstr) && JS_IsString(jstr)) {
            const char* s = JS_ToCString(ctx, jstr);
            if (s) { result = s; JS_FreeCString(ctx, s); }
        }
        JS_FreeValue(ctx, jstr);
        if (result.empty()) {
            const char* s = JS_ToCString(ctx, val);
            if (s) { result = s; JS_FreeCString(ctx, s); }
        }
    } else {
        const char* s = JS_ToCString(ctx, val);
        if (s) { result = s; JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, val);

    // Drain microtasks & short timers created in Console REPL
    drainJsJobs(rt, *jctxPtr);
    JSValue pumpFn = JS_Eval(ctx, "if(typeof __macweb_pump_timers==='function')__macweb_pump_timers();", 65, "<pump>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(ctx, pumpFn);
    drainJsJobs(rt, *jctxPtr);

    std::string afterHref = readLocationHref(ctx);
    std::string nextUrl = (!afterHref.empty() && afterHref != beforeHref && afterHref != currentUrl_)
                              ? afterHref : std::string();
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
    if (JS_IsObject(docObj)) {
        JSValue tv = JS_GetPropertyStr(ctx, docObj, "title");
        if (JS_IsString(tv)) {
            const char* ts = JS_ToCString(ctx, tv);
            if (ts && *ts) pageTitle_ = ts;
            if (ts) JS_FreeCString(ctx, ts);
        }
        JS_FreeValue(ctx, tv);
    }
    JS_FreeValue(ctx, docObj);
    JS_FreeValue(ctx, global);

    if (!usingLive) {
        JS_FreeContext(tempCtx);
        JS_FreeRuntime(tempRt);
    }

    recordConsole(isErr ? ConsoleEntry::Level::Error : ConsoleEntry::Level::Result, result);
    if (!nextUrl.empty()) {
        navigate(HttpClient::resolveUrl(currentUrl_, nextUrl), true);
    } else if (usingLive) {
        bool domChanged = syncJsDomMutationsToHtml();
        if (domChanged) {
            int prevScroll = scrollY_;
            rebuildDocument(layoutWidth_);
            scrollTo(prevScroll);
        }
    }
    return result;
}

std::string WebEngine::domTreeSummary(int maxLines) const {
    if (!doc_ || !doc_->root()) return "(empty document)";
    int limit = std::clamp(maxLines, 8, 1000);
    std::ostringstream oss;
    int lines = 0;
    std::function<void(const std::shared_ptr<litehtml::element>&, int)> walk;
    walk = [&](const std::shared_ptr<litehtml::element>& el, int depth) {
        if (!el || lines >= limit) return;
        if (el->is_text()) return;
        const char* tn = el->get_tagName();
        if (!tn || !*tn) return;
        for (int i = 0; i < depth && i < 16; ++i) oss << "  ";
        oss << "<" << tn;
        if (const char* id = el->get_attr("id"); id && *id) {
            oss << " id=\"" << id << "\"";
        }
        if (const char* cls = el->get_attr("class"); cls && *cls) {
            std::string c(cls);
            if (c.size() > 40) c = c.substr(0, 37) + "...";
            oss << " class=\"" << c << "\"";
        }
        if (const char* href = el->get_attr("href"); href && *href) {
            std::string h(href);
            if (h.size() > 48) h = h.substr(0, 45) + "...";
            oss << " href=\"" << h << "\"";
        }
        if (const char* src = el->get_attr("src"); src && *src) {
            std::string s(src);
            if (s.size() > 48) s = s.substr(0, 45) + "...";
            oss << " src=\"" << s << "\"";
        }
        oss << ">";

        auto* tag = dynamic_cast<litehtml::html_tag*>(el.get());
        bool hasElementChildren = false;
        if (tag) {
            for (const auto& ch : tag->children()) {
                if (ch && !ch->is_text()) { hasElementChildren = true; break; }
            }
        }
        if (!hasElementChildren) {
            std::string txt;
            el->get_text(txt);
            txt = trimASCII(txt);
            if (!txt.empty()) {
                for (char& ch : txt) if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
                if (txt.size() > 48) txt = txt.substr(0, 45) + "...";
                oss << " \"" << txt << "\"";
            }
        }
        oss << "\n";
        ++lines;
        if (tag && depth < 14) {
            for (const auto& ch : tag->children()) {
                if (lines >= limit) break;
                if (ch && !ch->is_text()) walk(ch, depth + 1);
            }
        }
    };
    walk(doc_->root(), 0);
    if (lines >= limit) oss << "  ... (truncated at " << limit << " lines)\n";
    return oss.str();
}

WebEngine::~WebEngine() {
    stopAllMedia();
    joinFetchThread();
    stopImageWorker();
    resetPageJs();
}

void WebEngine::startImageWorker() {
    imgStop_.store(false);
#if defined(MACWEB_NO_THREADS)
}

void WebEngine::processOneImageJobSync() {
    if (imgQueue_.empty()) return;
    ImageJob job = std::move(imgQueue_.front());
    imgQueue_.pop_front();
    if (job.generation != pageGen_.load()) return;
    auto t0 = std::chrono::steady_clock::now();
    HttpResponse resp = HttpClient::getCached(job.url, job.referer, 8);
    int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count());
    recordNetworkFromResponse("GET", job.url, resp, durMs);
    auto img = std::make_shared<DecodedImage>();
    bool ok = resp.ok && !resp.body.empty() &&
              decodeImageBytes(resp.body.data(), resp.body.size(), *img);
    if (ok) {
        container_->imgCache[job.url] = std::move(img);
        imagesDirty_.store(true);
    } else {
        img->failed = true;
        container_->imgCache[job.url] = std::move(img);
    }
}
#else
    constexpr int kNumImageWorkers = 4;
    imgWorkers_.reserve(kNumImageWorkers);
    for (int wi = 0; wi < kNumImageWorkers; ++wi) {
        imgWorkers_.emplace_back([this]() {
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
                    auto t0 = std::chrono::steady_clock::now();
                    HttpResponse resp = HttpClient::getCached(job.url, job.referer, 8);
                    int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count());
                    recordNetworkFromResponse("GET", job.url, resp, durMs);
                    auto img = std::make_shared<DecodedImage>();
                    bool ok = resp.ok && !resp.body.empty() &&
                              decodeImageBytes(resp.body.data(), resp.body.size(), *img);
                    {
                        sync::lock_guard<sync::mutex> lk(container_->imgMutex);
                        if (ok) {
                            container_->imgCache[job.url] = std::move(img);
                            imagesDirty_.store(true);
                        } else {
                            img->failed = true;
                            container_->imgCache[job.url] = std::move(img);
                        }
                    }
                }
                imgInFlight_.fetch_sub(1);
            }
        });
    }
}
#endif

void WebEngine::stopImageWorker() {
    imgStop_.store(true);
    imgQueueCv_.notify_all();
#if !defined(MACWEB_NO_THREADS)
    for (auto& t : imgWorkers_) {
        if (t.joinable()) t.join();
    }
    imgWorkers_.clear();
#endif
}

void WebEngine::enqueueImageFetch(const std::string& resolvedUrl) {
    if (pageQueuedImages_ >= 160) return;
    pageQueuedImages_++;
    {
        sync::lock_guard<sync::mutex> lk(imgQueueMutex_);
        imgQueue_.push_back({resolvedUrl, currentUrl_, pageGen_.load()});
    }
    imgQueueCv_.notify_one();
}

void WebEngine::prefetchStylesheets(const std::string& html, const std::string& baseUrl) {
    if (baseUrl.rfind("http://", 0) != 0 && baseUrl.rfind("https://", 0) != 0) return;
    std::string low = toLowerASCII(html);
    std::vector<std::string> urls;
    size_t pos = 0;
    while ((pos = low.find("<link", pos)) != std::string::npos) {
        size_t end = html.find('>', pos);
        if (end == std::string::npos) break;
        std::string rawTag = html.substr(pos + 1, end - pos - 1);
        pos = end + 1;
        svg::SvgAttrMap attrs = svg::parseTagAttrs(rawTag);
        std::string rel = toLowerASCII(attrs.get("rel"));
        if (rel != "stylesheet") continue;
        std::string media = toLowerASCII(attrs.get("media"));
        if (media == "print" || media == "speech") continue;
        std::string href = attrs.get("href");
        if (href.empty()) continue;
        std::string resolved = HttpClient::resolveUrl(baseUrl, href);
        if (resolved.rfind("http://", 0) == 0 || resolved.rfind("https://", 0) == 0) {
            if (std::find(urls.begin(), urls.end(), resolved) == urls.end() && urls.size() < 16) {
                urls.push_back(std::move(resolved));
            }
        }
    }
    if (urls.empty()) return;

#if defined(MACWEB_NO_THREADS)
    for (const auto& u : urls) {
        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = HttpClient::getCached(u, baseUrl, 8);
        int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        recordNetworkFromResponse("GET", u, resp, durMs);
    }
#else
    std::vector<std::thread> workers;
    size_t maxConc = std::min<size_t>(urls.size(), 6);
    std::atomic<size_t> nextIdx{0};
    workers.reserve(maxConc);
    for (size_t i = 0; i < maxConc; ++i) {
        workers.emplace_back([&]() {
            while (true) {
                size_t idx = nextIdx.fetch_add(1);
                if (idx >= urls.size()) break;
                auto t0 = std::chrono::steady_clock::now();
                HttpResponse resp = HttpClient::getCached(urls[idx], baseUrl, 8);
                int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count());
                recordNetworkFromResponse("GET", urls[idx], resp, durMs);
            }
        });
    }
    for (auto& t : workers) {
        if (t.joinable()) t.join();
    }
#endif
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
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
#endif
    }
    poll();
}

int WebEngine::loadedImageCount() const {
    sync::lock_guard<sync::mutex> lk(container_->imgMutex);
    int n = 0;
    for (const auto& kv : container_->imgCache) {
        if (kv.second && kv.second->ready) n++;
    }
    return n;
}

void WebEngine::stopAllMedia() {
    if (!container_) return;
    for (const auto& wp : container_->mediaElements) {
        if (auto m = wp.lock()) m->stopPlayback();
    }
}

bool WebEngine::hasPlayingMedia() const {
    if (!container_) return false;
    for (const auto& wp : container_->mediaElements) {
        if (auto m = wp.lock()) {
            if (m->playing.load()) return true;
        }
    }
    return false;
}

int WebEngine::mediaElementCount() const {
    if (!container_) return 0;
    int n = 0;
    for (const auto& wp : container_->mediaElements) {
        if (!wp.expired()) ++n;
    }
    return n;
}

bool WebEngine::playFirstVideo(int waitFrameMs) {
    if (!container_) return false;
    std::shared_ptr<MediaElement> target;
    for (const auto& wp : container_->mediaElements) {
        auto m = wp.lock();
        if (m && !m->isAudio_) { target = m; break; }
    }
    if (!target) {
        for (const auto& wp : container_->mediaElements) {
            if (auto m = wp.lock()) { target = m; break; }
        }
    }
    if (!target) return false;
    target->startPlayback(0.0);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(100, waitFrameMs));
    while (std::chrono::steady_clock::now() < deadline) {
        poll();
        {
            sync::lock_guard<sync::mutex> lk(target->frameMutex);
            if (target->liveFrame.ready && !target->liveFrame.rgba.empty()) return true;
        }
        if (target->isAudio_ && target->playing.load()) return true;
        if (!target->playing.load()) break;
#if !defined(MACWEB_NO_THREADS)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
#else
        break;
#endif
    }
    sync::lock_guard<sync::mutex> lk(target->frameMutex);
    return target->liveFrame.ready || (target->isAudio_ && target->playing.load());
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
        "<html><head><title>About MacWeb</title><style>"
        "body { font-family: Arial, sans-serif; font-size: 14px; line-height: 1.5; margin: 16px; color: #1f1f1f; }"
        "h1 { color: #1a3a7a; font-size: 22px; margin: 0 0 12px 0; }"
        "table { border-collapse: collapse; margin: 8px 0 14px 0; }"
        "th, td { border: 1px solid #c6cddb; padding: 6px 10px; text-align: left; }"
        "th { background: #eef1f8; }"
        "</style></head><body>"
        "<h1>About MacWeb " + escapeHtml(info.version) + "</h1>"
        "<table border=\"1\">"
        "<tr><th>Build network mode</th><td>" + escapeHtml(info.modeDetailLabel()) + "</td></tr>"
        + proxyRow +
        "<tr><th>Widget framework</th><td>" + escapeHtml(info.activeWidgetBackend) + "</td></tr>"
        "<tr><th>Target</th><td>" + escapeHtml(info.targetArch) + "</td></tr>"
        "<tr><th>Engine</th><td>litehtml (CSS Grid/Flex/var/calc/SVG) + QuickJS + stb_truetype + WebP + HTML5 Media</td></tr>"
        "</table>"
        "<h2>Which version am I running?</h2>"
        "<ul>"
        "<li><b>Mode 1 (Proxy)</b>: built with <code>-DMACWEB_NETWORK_MODE=PROXY</code>. "
        "All traffic goes as plain HTTP through a companion proxy (zero on-device TLS).</li>"
        "<li><b>Mode 3 (Standalone TLS)</b>: built with <code>-DMACWEB_NETWORK_MODE=STANDALONE</code>. "
        "Connects straight to HTTPS sites and performs TLS on-device (WinHTTP, libcurl, or Open Transport + mbedTLS on PowerPC).</li>"
        "</ul>"
        "<p><a href=\"about:home\">Back to Start Page</a></p>"
        "</body></html>";
}

std::string WebEngine::builtinHomeHtml(const MacWebBuildInfo& info) {
    return
        "<html><head><title>MacWeb 7.5 - Start Page</title><style>"
        "body { font-family: Arial, sans-serif; font-size: 14px; line-height: 1.5; margin: 18px; color: #202124; }"
        "h1 { color: #1a3a7a; font-size: 24px; margin: 0 0 8px 0; }"
        "h2 { color: #1a3a7a; font-size: 17px; margin: 14px 0 6px 0; }"
        "a { color: #1a56db; }"
        "</style></head><body>"
        "<h1>MacWeb 7.5 (litehtml + QuickJS)</h1>"
        "<p>Built-in Mac OS 7.5.5 Web Browser running modern <b>litehtml</b> (CSS Grid/Flex/SVG/TrueType/WebP/HTML5 Video) "
        "+ embedded <b>QuickJS</b> JavaScript engine.</p>"
        "<p><b>" + escapeHtml(info.modeShortLabel()) + "</b> | Widgets: " +
        escapeHtml(info.activeWidgetBackend) + " | <a href=\"about:version\">About this build</a></p>"
        "<hr>"
        "<h2>Bookmarks</h2>"
        "<ul>"
        "<li><a href=\"https://www.google.ca/\">Google Search (google.ca)</a></li>"
        "<li><a href=\"https://en.wikipedia.org/wiki/Macintosh\">Wikipedia — Macintosh</a></li>"
        "<li><a href=\"https://news.ycombinator.com/\">Hacker News</a></li>"
        "<li><a href=\"https://commons.wikimedia.org/wiki/File:Big_Buck_Bunny_Trailer_400p.ogv\">Wikimedia Commons HTML5 Video (Big Buck Bunny)</a></li>"
        "<li><a href=\"https://www.macintoshrepository.org/\">Macintosh Repository (macintoshrepository.org)</a></li>"
        "<li><a href=\"about:jstest\">Embedded QuickJS Live Demo (Offline)</a></li>"
        "<li><a href=\"about:console\">Built-in DevTools Console (about:console)</a></li>"
        "</ul>"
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
        "<p><a href=\"about:home\">Back to Start Page</a></p>"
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

std::string WebEngine::builtinConsoleHtml() const {
    std::ostringstream oss;
    oss << "<!DOCTYPE html><html><head><title>MacWeb DevTools Console</title><style>"
        << "body{font-family:Arial,sans-serif;font-size:13px;margin:14px;background:#f7f8fc;color:#1f2328;}"
        << "h1{font-size:18px;color:#1a3a7a;margin:0 0 8px 0;}"
        << "h2{font-size:14px;color:#1a3a7a;margin:14px 0 6px 0;border-bottom:1px solid #cdd5e4;padding-bottom:3px;}"
        << ".box{background:#ffffff;border:1px solid #c6cddb;border-radius:6px;padding:8px 10px;margin-bottom:10px;}"
        << ".log{font-family:monospace;font-size:12px;margin:2px 0;}"
        << ".lvl-info{color:#185cb4;} .lvl-warn{color:#a86600;} .lvl-error{color:#c41c1c;}"
        << ".lvl-in{color:#143480;font-weight:bold;} .lvl-res{color:#10765c;}"
        << "table{border-collapse:collapse;width:100%;font-size:12px;}"
        << "th,td{border:1px solid #d0d7de;padding:4px 6px;text-align:left;}"
        << "th{background:#eef1f8;}"
        << "pre{font-family:monospace;font-size:11px;background:#ffffff;border:1px solid #c6cddb;padding:8px;overflow:auto;}"
        << "</style></head><body>"
        << "<h1>MacWeb DevTools Console (about:console)</h1>"
        << "<p><a href=\"about:home\">Home</a> | <a href=\"about:version\">About</a> | "
        << "<a href=\"about:console?clear=1\">Clear Console</a></p>"
        << "<form action=\"about:console\" method=\"get\" style=\"margin:8px 0 12px 0;\">"
        << "<b>&gt;</b> <input type=\"text\" name=\"eval\" size=\"48\" placeholder=\"Enter JS expression (e.g. 2+2, navigator.userAgent)\"> "
        << "<input type=\"submit\" value=\"Eval\"></form>"
        << "<h2>Console (" << consoleEntries_.size() << " entries)</h2><div class=\"box\">";
    if (consoleEntries_.empty()) {
        oss << "<div class=\"log\">(No console messages yet)</div>";
    } else {
        for (const auto& e : consoleEntries_) {
            const char* cls = "";
            const char* pfx = "  ";
            switch (e.level) {
                case ConsoleEntry::Level::Info:   cls = "lvl-info";  pfx = "[i] "; break;
                case ConsoleEntry::Level::Warn:   cls = "lvl-warn";  pfx = "[!] "; break;
                case ConsoleEntry::Level::Error:  cls = "lvl-error"; pfx = "[x] "; break;
                case ConsoleEntry::Level::Input:  cls = "lvl-in";    pfx = "&gt; "; break;
                case ConsoleEntry::Level::Result: cls = "lvl-res";   pfx = "&lt; "; break;
                default: break;
            }
            oss << "<div class=\"log " << cls << "\">" << pfx << escapeHtml(e.text) << "</div>";
        }
    }
    auto nets = networkEntries();
    oss << "</div><h2>Network (" << nets.size() << " requests)</h2>"
        << "<table><tr><th>Status</th><th>Method</th><th>Bytes</th><th>Time</th><th>Cache</th><th>URL</th></tr>";
    if (nets.empty()) {
        oss << "<tr><td colspan=\"6\">(No HTTP requests recorded)</td></tr>";
    } else {
        for (const auto& n : nets) {
            oss << "<tr><td>" << n.statusCode << "</td><td>" << escapeHtml(n.method)
                << "</td><td>" << n.bytes << "</td><td>" << n.durationMs << " ms</td><td>"
                << (n.cached ? "HIT" : "-") << "</td><td>" << escapeHtml(n.url) << "</td></tr>";
        }
    }
    oss << "</table><h2>DOM Outline</h2><pre>" << escapeHtml(domTreeSummary(120)) << "</pre></body></html>";
    return oss.str();
}

std::string WebEngine::evalJsSnippet(const std::string& code, std::string* errorOut) {
    JSRuntime* rt = JS_NewRuntime();
    if (!rt) {
        if (errorOut) *errorOut = "JS_NewRuntime failed";
        return {};
    }
    JS_SetMemoryLimit(rt, 16 * 1024 * 1024);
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
    JS_SetMemoryLimit(rt, 16 * 1024 * 1024);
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
    consoleEntries_.clear();
    resetPageJs();
    if (!jsEnabled_) return html;

    auto st = std::make_unique<PageJsState>();
    st->rt = JS_NewRuntime();
    if (!st->rt) return html;
#if defined(MACWEB_REAL_MACOS)
    JS_SetMemoryLimit(st->rt, 4 * 1024 * 1024);
#else
    JS_SetMemoryLimit(st->rt, 16 * 1024 * 1024);
#endif
    st->ctx = JS_NewContext(st->rt);

    st->jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    st->jctx.startTime = std::chrono::steady_clock::now();
    st->jctx.consoleLog = &jsConsole_;
    st->jctx.consoleEntries = &consoleEntries_;
    st->jctx.container = container_.get();
    st->jctx.canvasSurfaces = &container_->canvasSurfaces;
    st->jctx.onNetwork = [this](const std::string& m, const std::string& u, const HttpResponse& r, int d) {
        recordNetworkFromResponse(m, u, r, d);
    };
    st->jctx.onHistoryState = [this](const std::string& newUrl, bool replace) {
        if (newUrl.empty()) return;
        currentUrl_ = newUrl;
        container_->baseUrl = newUrl;
        if (replace && historyIdx_ >= 0 && historyIdx_ < static_cast<int>(history_.size())) {
            history_[historyIdx_] = newUrl;
        } else {
            if (historyIdx_ + 1 < static_cast<int>(history_.size())) {
                history_.resize(static_cast<size_t>(historyIdx_ + 1));
            }
            history_.push_back(newUrl);
            historyIdx_ = static_cast<int>(history_.size()) - 1;
        }
    };
    st->jctx.onScroll = [this](int val, bool relative) -> int {
        if (relative) scrollBy(val);
        else scrollTo(val);
        return scrollY_;
    };
    st->jctx.getScrollY = [this]() -> int { return scrollY_; };
    st->jctx.onClipboardWrite = [this](const std::string& txt) {
        if (onClipboardWrite_) onClipboardWrite_(txt);
    };
    JS_SetInterruptHandler(st->rt, jsInterruptHandler, &st->jctx);
    JS_SetContextOpaque(st->ctx, &st->jctx);
    setupBrowserGlobals(st->ctx, currentUrl_, pageTitle_);

    JSContext* ctx = st->ctx;
    JSRuntime* rt = st->rt;
    JsExecContext& jctx = st->jctx;

    // Populate viewport dimensions, <title>, <html class="...">, <body class/style>, <link>, <canvas>, and #id elements into live JS DOM
    std::string low = toLowerASCII(html);
    {
        size_t ts = low.find("<title");
        if (ts != std::string::npos) {
            size_t tgt = html.find('>', ts);
            size_t te = (tgt != std::string::npos) ? low.find("</title>", tgt + 1) : std::string::npos;
            if (tgt != std::string::npos && te != std::string::npos) {
                std::string parsedTitle = trimASCII(decodeHtmlEntitiesSimple(html.substr(tgt + 1, te - (tgt + 1))));
                if (!parsedTitle.empty()) {
                    pageTitle_ = parsedTitle;
                    JSValue global = JS_GetGlobalObject(ctx);
                    JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
                    if (JS_IsObject(docObj)) {
                        JS_SetPropertyStr(ctx, docObj, "title", JS_NewString(ctx, pageTitle_.c_str()));
                    }
                    JS_FreeValue(ctx, docObj);
                    JS_FreeValue(ctx, global);
                }
            }
        }
    }
    std::string origHtmlStyle;
    size_t htmlTagStart = low.find("<html");
    size_t htmlTagEnd = (htmlTagStart != std::string::npos) ? html.find('>', htmlTagStart) : std::string::npos;
    if (htmlTagStart != std::string::npos && htmlTagEnd != std::string::npos) {
        svg::SvgAttrMap ha = svg::parseTagAttrs(html.substr(htmlTagStart + 1, htmlTagEnd - htmlTagStart - 1));
        st->origHtmlClass = ha.get("class");
        origHtmlStyle = ha.get("style");
    }
    st->origHtmlStyleMap = parseInlineStyleMap(origHtmlStyle);

    // Extract :root { --var: val; } declarations & simple #id/.class rules for getComputedStyle() & CSS transitions!
    st->cssRulesBySelector = extractCssSelectorRules(html);
    std::vector<std::pair<std::string, std::string>> rootCssVars;
    {
        size_t sp = 0;
        while ((sp = low.find("<style", sp)) != std::string::npos) {
            size_t gt = html.find('>', sp);
            size_t en = (gt != std::string::npos) ? low.find("</style>", gt + 1) : std::string::npos;
            if (gt == std::string::npos || en == std::string::npos) break;
            std::string cssBlk = html.substr(gt + 1, en - (gt + 1));
            std::string lcssBlk = low.substr(gt + 1, en - (gt + 1));
            size_t rp = 0;
            while ((rp = lcssBlk.find(":root", rp)) != std::string::npos) {
                size_t ob = cssBlk.find('{', rp);
                size_t cb = (ob != std::string::npos) ? cssBlk.find('}', ob + 1) : std::string::npos;
                if (ob == std::string::npos || cb == std::string::npos) break;
                auto decls = parseInlineStyleMap(cssBlk.substr(ob + 1, cb - (ob + 1)));
                for (const auto& kv : decls) {
                    if (kv.first.rfind("--", 0) == 0) rootCssVars.push_back(kv);
                }
                rp = cb + 1;
            }
            sp = en + 8;
        }
    }

    std::string origBodyStyle;
    size_t bodyTagStart = low.find("<body");
    size_t bodyTagEnd = (bodyTagStart != std::string::npos) ? html.find('>', bodyTagStart) : std::string::npos;
    if (bodyTagStart != std::string::npos && bodyTagEnd != std::string::npos) {
        svg::SvgAttrMap ba = svg::parseTagAttrs(html.substr(bodyTagStart + 1, bodyTagEnd - bodyTagStart - 1));
        st->origBodyClass = ba.get("class");
        origBodyStyle = ba.get("style");
    }
    st->origBodyStyleMap = parseInlineStyleMap(origBodyStyle);

    {
        size_t lp = 0;
        while ((lp = low.find("<link", lp)) != std::string::npos) {
            size_t le = html.find('>', lp);
            if (le == std::string::npos) break;
            svg::SvgAttrMap la = svg::parseTagAttrs(html.substr(lp + 1, le - lp - 1));
            std::string lid = la.get("id");
            std::string lrel = la.get("rel");
            if (!lid.empty() || toLowerASCII(lrel) == "stylesheet") {
                st->trackedLinks.push_back({lid, la.get("href"), la.get("media"), lrel});
                if (!la.get("href").empty()) st->seenInjectedLinks.push_back(la.get("href"));
            }
            lp = le + 1;
        }
    }

    // Collect elements with id="...", <canvas>, <video>/<audio>, and form controls inside <form> so JS can inspect/mutate/validate them live!
    struct InitialDomEl {
        std::string tag;
        std::string id;
        std::string parentId;
        std::string cls;
        std::string style;
        std::string text;
        std::string value;
        std::string maxVal;
        std::string href;
        std::string src;
        std::string canvasKey;
        std::string inputType;
        std::string ctrlName;
        std::string patternAttr;
        std::string minAttr;
        std::string stepAttr;
        std::string minLengthAttr;
        std::string maxLengthAttr;
        bool isRequired = false;
        bool isChecked = false;
        bool syntheticId = false;
        int mediaIdx = -1;
        int w = 0, h = 0;
        bool isOpen = false;
        std::vector<std::pair<std::string, std::string>> dataAttrs;
    };
    std::vector<InitialDomEl> initialEls;
    {
        struct OpenTagFrame { std::string tag; std::string id; };
        std::vector<OpenTagFrame> openStack;
        int canvasIdx = 0;
        int mediaIdxCounter = 0;
        int syntheticFormElIdx = 0;
        size_t scan = 0;
        while (scan < html.size() && initialEls.size() < 256) {
            size_t lt = html.find('<', scan);
            if (lt == std::string::npos) break;
            if (lt + 1 >= html.size() || html[lt + 1] == '!' || html[lt + 1] == '?') {
                scan = lt + 1;
                continue;
            }
            size_t gt = html.find('>', lt + 1);
            if (gt == std::string::npos) break;
            if (html[lt + 1] == '/') {
                std::string closeName = trimASCII(low.substr(lt + 2, gt - (lt + 2)));
                for (int si = static_cast<int>(openStack.size()) - 1; si >= 0; --si) {
                    if (openStack[static_cast<size_t>(si)].tag == closeName) {
                        openStack.resize(static_cast<size_t>(si));
                        break;
                    }
                }
                scan = gt + 1;
                continue;
            }
            std::string raw = html.substr(lt + 1, gt - lt - 1);
            std::string lraw = low.substr(lt + 1, gt - lt - 1);
            size_t tnEnd = 0;
            while (tnEnd < lraw.size() && (std::isalnum(static_cast<unsigned char>(lraw[tnEnd])) || lraw[tnEnd] == '-')) ++tnEnd;
            std::string tn = lraw.substr(0, tnEnd);
            if (tn == "script" || tn == "style") {
                size_t ce = low.find("</" + tn + ">", gt + 1);
                scan = (ce == std::string::npos) ? html.size() : ce + tn.size() + 3;
                continue;
            }
            bool selfClosed = isHtmlVoidTag(tn) || (gt > lt && html[gt - 1] == '/');
            bool isCanvas = (tn == "canvas");
            bool isMedia = (tn == "video" || tn == "audio");
            bool isFormCtrl = (tn == "input" || tn == "textarea" || tn == "select");
            bool insideTrackedForm = false;
            if (isFormCtrl) {
                for (int si = static_cast<int>(openStack.size()) - 1; si >= 0; --si) {
                    if (openStack[static_cast<size_t>(si)].tag == "form" && !openStack[static_cast<size_t>(si)].id.empty()) {
                        insideTrackedForm = true;
                        break;
                    }
                }
            }
            bool hasIdToken = (lraw.find("id=") != std::string::npos || lraw.find("id ") != std::string::npos);
            std::string curId;
            if ((isCanvas || isMedia || hasIdToken || insideTrackedForm) && tn != "link" && tn != "html" && tn != "head" && tn != "body") {
                svg::SvgAttrMap a = svg::parseTagAttrs(raw);
                std::string eid = a.get("id");
                bool isSynth = false;
                if (eid.empty() && insideTrackedForm) {
                    eid = "__mw_fctrl_" + std::to_string(syntheticFormElIdx++);
                    isSynth = true;
                }
                if (isCanvas || isMedia || !eid.empty()) {
                    curId = eid;
                    InitialDomEl ide;
                    ide.tag = tn;
                    ide.id = eid;
                    ide.syntheticId = isSynth;
                    for (int si = static_cast<int>(openStack.size()) - 1; si >= 0; --si) {
                        if (!openStack[static_cast<size_t>(si)].id.empty()) {
                            ide.parentId = openStack[static_cast<size_t>(si)].id;
                            break;
                        }
                    }
                    ide.cls = a.get("class");
                    ide.style = a.get("style");
                    ide.value = a.get("value");
                    ide.maxVal = a.get("max");
                    ide.href = a.get("href");
                    ide.src = a.get("src");
                    std::string fullOpenTag = html.substr(lt, gt - lt + 1);
                    ide.isOpen = hasTagBooleanAttr(fullOpenTag, "open");
                    if (isFormCtrl) {
                        ide.inputType = a.get("type");
                        ide.ctrlName = a.get("name");
                        ide.patternAttr = a.get("pattern");
                        ide.minAttr = a.get("min");
                        ide.stepAttr = a.get("step");
                        ide.minLengthAttr = a.get("minlength");
                        ide.maxLengthAttr = a.get("maxlength");
                        ide.isRequired = hasTagBooleanAttr(fullOpenTag, "required");
                        ide.isChecked = hasTagBooleanAttr(fullOpenTag, "checked");
                    }
                    if (isMedia) {
                        ide.mediaIdx = mediaIdxCounter++;
                    }
                    if (isCanvas) {
                        int cw = a.has("width") ? std::clamp(std::atoi(a.get("width").c_str()), 1, 1024) : 300;
                        int ch = a.has("height") ? std::clamp(std::atoi(a.get("height").c_str()), 1, 1024) : 150;
                        ide.w = cw;
                        ide.h = ch;
                        ide.canvasKey = !eid.empty() ? eid : ("__canvas_" + std::to_string(canvasIdx));
                        ++canvasIdx;
                    }
                    for (const auto& kv : a.attrs) {
                        if (kv.first.rfind("data-", 0) == 0) {
                            ide.dataAttrs.push_back(kv);
                        }
                    }
                    if (!selfClosed) {
                        size_t nextTag = html.find('<', gt + 1);
                        if (nextTag != std::string::npos && nextTag > gt + 1 && nextTag - (gt + 1) < 512) {
                            ide.text = decodeHtmlEntitiesSimple(html.substr(gt + 1, nextTag - (gt + 1)));
                        }
                    }
                    if (tn == "textarea" && ide.value.empty() && !ide.text.empty()) {
                        ide.value = ide.text;
                    }
                    if (!eid.empty() && !isSynth &&
                        std::find(st->trackedIds.begin(), st->trackedIds.end(), eid) == st->trackedIds.end()) {
                        st->trackedIds.push_back(eid);
                    }
                    // Snapshot initial CSS values for tracked #id elements so CSS transitions know their starting state!
                    if (!eid.empty() && !isSynth) {
                        auto& snap = st->lastCommittedStyles[eid];
                        st->lastCommittedClass[eid] = ide.cls;
                        auto applyRuleToSnap = [&](const std::string& sel) {
                            auto rit = st->cssRulesBySelector.find(sel);
                            if (rit == st->cssRulesBySelector.end()) return;
                            for (const auto& kv : rit->second) {
                                if (isAnimatableCssProp(kv.first)) snap[kv.first] = kv.second;
                            }
                        };
                        if (!ide.cls.empty()) {
                            std::istringstream ciss(ide.cls);
                            std::string cn;
                            while (ciss >> cn) applyRuleToSnap("." + cn);
                        }
                        applyRuleToSnap("#" + eid);
                        for (const auto& kv : parseInlineStyleMap(ide.style)) {
                            if (isAnimatableCssProp(kv.first)) snap[kv.first] = kv.second;
                        }
                    }
                    initialEls.push_back(std::move(ide));
                }
            }
            if (!selfClosed && !tn.empty() && openStack.size() < 64) {
                openStack.push_back({tn, curId});
            }
            scan = gt + 1;
        }
    }

    {
        int vpW = std::max(320, layoutWidth_);
        int vpH = std::max(240, container_ ? container_->clientRect.height() : 768);
        JSValue global = JS_GetGlobalObject(ctx);
        JS_SetPropertyStr(ctx, global, "innerWidth", JS_NewInt32(ctx, vpW));
        JS_SetPropertyStr(ctx, global, "innerHeight", JS_NewInt32(ctx, vpH));
        JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
        if (JS_IsObject(docObj)) {
            JSValue docEl = JS_GetPropertyStr(ctx, docObj, "documentElement");
            if (JS_IsObject(docEl)) {
                JS_SetPropertyStr(ctx, docEl, "className", JS_NewString(ctx, st->origHtmlClass.c_str()));
                JS_SetPropertyStr(ctx, docEl, "clientWidth", JS_NewInt32(ctx, vpW));
                JS_SetPropertyStr(ctx, docEl, "clientHeight", JS_NewInt32(ctx, vpH));
                JS_SetPropertyStr(ctx, docEl, "__dirtyClass", JS_NewBool(ctx, 0));
                if (!origHtmlStyle.empty()) {
                    JSValue applyFn = JS_GetPropertyStr(ctx, docObj, "__applyInlineStyle");
                    if (JS_IsFunction(ctx, applyFn)) {
                        JSValue argv[2] = { docEl, JS_NewString(ctx, origHtmlStyle.c_str()) };
                        JSValue r = JS_Call(ctx, applyFn, docObj, 2, argv);
                        JS_FreeValue(ctx, argv[1]);
                        JS_FreeValue(ctx, r);
                    }
                    JS_FreeValue(ctx, applyFn);
                }
                JS_SetPropertyStr(ctx, docEl, "__dirtyStyle", JS_NewBool(ctx, 0));
            }
            JS_FreeValue(ctx, docEl);
            if (!rootCssVars.empty()) {
                JSValue rvObj = JS_NewObject(ctx);
                for (const auto& kv : rootCssVars) {
                    JS_SetPropertyStr(ctx, rvObj, kv.first.c_str(), JS_NewString(ctx, kv.second.c_str()));
                }
                JS_SetPropertyStr(ctx, docObj, "__rootCssVars", rvObj);
            }

            JSValue bodyEl = JS_GetPropertyStr(ctx, docObj, "body");
            if (JS_IsObject(bodyEl)) {
                JS_SetPropertyStr(ctx, bodyEl, "className", JS_NewString(ctx, st->origBodyClass.c_str()));
                JS_SetPropertyStr(ctx, bodyEl, "__dirtyClass", JS_NewBool(ctx, 0));
                if (!origBodyStyle.empty()) {
                    JSValue applyFn = JS_GetPropertyStr(ctx, docObj, "__applyInlineStyle");
                    if (JS_IsFunction(ctx, applyFn)) {
                        JSValue argv[2] = { bodyEl, JS_NewString(ctx, origBodyStyle.c_str()) };
                        JSValue r = JS_Call(ctx, applyFn, docObj, 2, argv);
                        JS_FreeValue(ctx, argv[1]);
                        JS_FreeValue(ctx, r);
                    }
                    JS_FreeValue(ctx, applyFn);
                }
                JS_SetPropertyStr(ctx, bodyEl, "__dirtyStyle", JS_NewBool(ctx, 0));
            }
            JS_FreeValue(ctx, bodyEl);

            JSValue regFn = JS_GetPropertyStr(ctx, docObj, "__registerLink");
            if (JS_IsFunction(ctx, regFn)) {
                for (size_t i = 0; i < st->trackedLinks.size(); ++i) {
                    JSValue argv[5] = {
                        JS_NewInt32(ctx, static_cast<int32_t>(i)),
                        JS_NewString(ctx, st->trackedLinks[i].id.c_str()),
                        JS_NewString(ctx, st->trackedLinks[i].href.c_str()),
                        JS_NewString(ctx, st->trackedLinks[i].origMedia.c_str()),
                        JS_NewString(ctx, st->trackedLinks[i].rel.c_str())
                    };
                    JSValue res = JS_Call(ctx, regFn, docObj, 5, argv);
                    for (int k = 0; k < 5; ++k) JS_FreeValue(ctx, argv[k]);
                    JS_FreeValue(ctx, res);
                }
            }
            JS_FreeValue(ctx, regFn);

            JSValue regElFn = JS_GetPropertyStr(ctx, docObj, "__registerPageElement");
            if (JS_IsFunction(ctx, regElFn)) {
                for (const auto& ide : initialEls) {
                    JSValue argv[14] = {
                        JS_NewString(ctx, ide.tag.c_str()),
                        JS_NewString(ctx, ide.id.c_str()),
                        JS_NewString(ctx, ide.cls.c_str()),
                        JS_NewString(ctx, ide.style.c_str()),
                        JS_NewString(ctx, ide.text.c_str()),
                        JS_NewString(ctx, ide.value.c_str()),
                        JS_NewInt32(ctx, ide.w),
                        JS_NewInt32(ctx, ide.h),
                        JS_NewString(ctx, ide.canvasKey.c_str()),
                        JS_NewBool(ctx, ide.isOpen ? 1 : 0),
                        JS_NewString(ctx, ide.src.c_str()),
                        JS_NewString(ctx, ide.maxVal.c_str()),
                        JS_NewString(ctx, ide.href.c_str()),
                        JS_NewInt32(ctx, ide.mediaIdx)
                    };
                    JSValue elVal = JS_Call(ctx, regElFn, docObj, 14, argv);
                    for (int k = 0; k < 14; ++k) JS_FreeValue(ctx, argv[k]);
                    if (JS_IsObject(elVal) && (ide.tag == "input" || ide.tag == "textarea" || ide.tag == "select")) {
                        JSValue attrsObj = JS_GetPropertyStr(ctx, elVal, "attributes");
                        if (!ide.inputType.empty()) {
                            JS_SetPropertyStr(ctx, elVal, "type", JS_NewString(ctx, ide.inputType.c_str()));
                            if (JS_IsObject(attrsObj)) JS_SetPropertyStr(ctx, attrsObj, "type", JS_NewString(ctx, ide.inputType.c_str()));
                        }
                        if (!ide.ctrlName.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "name", JS_NewString(ctx, ide.ctrlName.c_str()));
                        }
                        if (ide.isRequired && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "required", JS_NewString(ctx, ""));
                        }
                        if (ide.isChecked) {
                            JS_SetPropertyStr(ctx, elVal, "checked", JS_NewBool(ctx, 1));
                            if (JS_IsObject(attrsObj)) JS_SetPropertyStr(ctx, attrsObj, "checked", JS_NewString(ctx, ""));
                        }
                        if (!ide.patternAttr.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "pattern", JS_NewString(ctx, ide.patternAttr.c_str()));
                        }
                        if (!ide.minAttr.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "min", JS_NewString(ctx, ide.minAttr.c_str()));
                        }
                        if (!ide.maxVal.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "max", JS_NewString(ctx, ide.maxVal.c_str()));
                        }
                        if (!ide.stepAttr.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "step", JS_NewString(ctx, ide.stepAttr.c_str()));
                        }
                        if (!ide.minLengthAttr.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "minlength", JS_NewString(ctx, ide.minLengthAttr.c_str()));
                        }
                        if (!ide.maxLengthAttr.empty() && JS_IsObject(attrsObj)) {
                            JS_SetPropertyStr(ctx, attrsObj, "maxlength", JS_NewString(ctx, ide.maxLengthAttr.c_str()));
                        }
                        JS_SetPropertyStr(ctx, elVal, "__dirtyValue", JS_NewBool(ctx, 0));
                        JS_SetPropertyStr(ctx, elVal, "__dirtyInputValue", JS_NewBool(ctx, 0));
                        JS_SetPropertyStr(ctx, elVal, "__dirtyMax", JS_NewBool(ctx, 0));
                        JS_FreeValue(ctx, attrsObj);
                    }
                    if (JS_IsObject(elVal) && !ide.dataAttrs.empty()) {
                        JSValue ds = JS_GetPropertyStr(ctx, elVal, "dataset");
                        for (const auto& dk : ide.dataAttrs) {
                            std::string camel;
                            std::string rawK = dk.first.substr(5);
                            bool upNext = false;
                            for (char ch : rawK) {
                                if (ch == '-') upNext = true;
                                else {
                                    camel.push_back(upNext ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch);
                                    upNext = false;
                                }
                            }
                            if (!camel.empty()) {
                                JS_SetPropertyStr(ctx, ds, camel.c_str(), JS_NewString(ctx, dk.second.c_str()));
                            }
                        }
                        JS_FreeValue(ctx, ds);
                    }
                    JS_FreeValue(ctx, elVal);
                }
                // Link nested #id parentNode relationships so closest() and event bubbling match real DOM!
                JSValue byIdObj = JS_GetPropertyStr(ctx, docObj, "__elementsById");
                if (JS_IsObject(byIdObj)) {
                    for (const auto& ide : initialEls) {
                        if (ide.id.empty() || ide.parentId.empty()) continue;
                        JSValue childVal = JS_GetPropertyStr(ctx, byIdObj, ide.id.c_str());
                        JSValue parentVal = JS_GetPropertyStr(ctx, byIdObj, ide.parentId.c_str());
                        if (JS_IsObject(childVal) && JS_IsObject(parentVal)) {
                            JS_SetPropertyStr(ctx, childVal, "parentNode", JS_DupValue(ctx, parentVal));
                            JS_SetPropertyStr(ctx, childVal, "parentElement", JS_DupValue(ctx, parentVal));
                            JSValue chArr = JS_GetPropertyStr(ctx, parentVal, "children");
                            if (JS_IsArray(ctx, chArr)) {
                                JSValue pushFn = JS_GetPropertyStr(ctx, chArr, "push");
                                if (JS_IsFunction(ctx, pushFn)) {
                                    JSValue r = JS_Call(ctx, pushFn, chArr, 1, &childVal);
                                    JS_FreeValue(ctx, r);
                                }
                                JS_FreeValue(ctx, pushFn);
                            }
                            JS_FreeValue(ctx, chArr);
                        }
                        JS_FreeValue(ctx, childVal);
                        JS_FreeValue(ctx, parentVal);
                    }
                }
                JS_FreeValue(ctx, byIdObj);
            }
            JS_FreeValue(ctx, regElFn);
        }
        JS_FreeValue(ctx, docObj);
        JS_FreeValue(ctx, global);
    }

    std::string out;
    out.reserve(html.size() + 256);

    auto pageJsDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    size_t pos = 0;
    int scriptsRun = 0;
    int scriptErrorsLogged = 0;
    while (pos < html.size() && scriptsRun < 48 && std::chrono::steady_clock::now() < pageJsDeadline) {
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

        std::string openTag = low.substr(sStart, tagClose - sStart);
        bool isJsonOrTemplate = (openTag.find("application/ld+json") != std::string::npos ||
                                 openTag.find("application/json") != std::string::npos ||
                                 openTag.find("text/template") != std::string::npos ||
                                 openTag.find("importmap") != std::string::npos);
        if (openTag.find("src=") == std::string::npos && !isJsonOrTemplate) {
            std::string code = html.substr(tagClose + 1, sEnd - (tagClose + 1));
            if (!code.empty() && code.size() < 65536) {
                jctx.writtenHtml.clear();
                jctx.deadline = std::min(pageJsDeadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(120));
                JSValue v = JS_Eval(ctx, code.c_str(), code.size(), "<script>", JS_EVAL_TYPE_GLOBAL);
                if (JS_IsException(v)) {
                    JSValue exc = JS_GetException(ctx);
                    if (scriptErrorsLogged < 12) {
                        const char* err = JS_ToCString(ctx, exc);
                        if (err && *err) {
                            pushJsConsoleEntry(&jctx, ConsoleEntry::Level::Error, std::string("[JS] ") + err);
                            ++scriptErrorsLogged;
                        }
                        if (err) JS_FreeCString(ctx, err);
                    }
                    JS_FreeValue(ctx, exc);
                }
                JS_FreeValue(ctx, v);
                drainJsJobs(rt, jctx);
                if (!jctx.writtenHtml.empty()) {
                    out += jctx.writtenHtml;
                }
                scriptsRun++;
            }
        }
        pos = sEnd + 9;
    }
    if (pos < html.size() && (scriptsRun >= 48 || std::chrono::steady_clock::now() >= pageJsDeadline)) {
        out.append(html, pos, html.size() - pos);
    }

    // Dispatch DOMContentLoaded & load, drain Promises, and pump short setTimeout / rAF callbacks!
    if (std::chrono::steady_clock::now() < pageJsDeadline) {
        jctx.deadline = std::min(pageJsDeadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(120));
        static const char* kLifecycleJS =
            "document.readyState='interactive';"
            "document.dispatchEvent(new Event('DOMContentLoaded',{bubbles:true}));"
            "document.readyState='complete';"
            "window.dispatchEvent(new Event('load',{bubbles:false}));"
            "if(typeof __macweb_pump_timers==='function')__macweb_pump_timers();"
            "if(typeof __macweb_pump_raf==='function')__macweb_pump_raf();";
        JSValue lv = JS_Eval(ctx, kLifecycleJS, std::strlen(kLifecycleJS), "<lifecycle>", JS_EVAL_TYPE_GLOBAL);
        JS_FreeValue(ctx, lv);
        drainJsJobs(rt, jctx);
        JSValue lv2 = JS_Eval(ctx, "if(typeof __macweb_pump_timers==='function')__macweb_pump_timers();", 65, "<pump2>", JS_EVAL_TYPE_GLOBAL);
        JS_FreeValue(ctx, lv2);
        drainJsJobs(rt, jctx);
    }

    // Persist the live QuickJS runtime on WebEngine so interactive clicks & DevTools Console share live state!
    st->lastRafPump = std::chrono::steady_clock::now();
    pageJs_ = std::move(st);
    currentHtml_ = std::move(out);
    syncJsDomMutationsToHtml();
    return currentHtml_;
}

bool WebEngine::syncJsDomMutationsToHtml() {
    if (!pageJs_ || !pageJs_->ctx) return false;
    JSContext* ctx = pageJs_->ctx;
    JsExecContext& jctx = pageJs_->jctx;
    std::string& out = currentHtml_;
    bool changed = jctx.canvasDirty;
    jctx.canvasDirty = false;

    std::string finalHtmlClass = pageJs_->origHtmlClass;
    auto finalHtmlStyleMap = pageJs_->origHtmlStyleMap;
    bool htmlStyleChanged = false;
    std::string finalBodyClass = pageJs_->origBodyClass;
    auto finalBodyStyleMap = pageJs_->origBodyStyleMap;
    bool bodyStyleChanged = false;
    std::string injectedHeadHtml;
    std::vector<std::string> finalLinkMedia(pageJs_->trackedLinks.size());
    for (size_t i = 0; i < pageJs_->trackedLinks.size(); ++i) {
        finalLinkMedia[i] = pageJs_->trackedLinks[i].origMedia;
    }

    struct ElementPatch {
        std::string id;
        bool hasHtml = false;
        std::string newHtml;
        bool hasText = false;
        std::string newText;
        bool hasClass = false;
        std::string newClass;
        bool hasStyle = false;
        std::vector<std::pair<std::string, std::string>> styleEntries;
        bool hasDataset = false;
        std::vector<std::pair<std::string, std::string>> dataEntries;
        bool hasOpen = false;
        bool newOpen = false;
        bool newModal = false;
        bool hasSrc = false;
        std::string newSrc;
        bool hasHref = false;
        std::string newHref;
        bool hasValue = false;
        std::string newValue;
        bool hasMax = false;
        std::string newMax;
    };
    std::vector<ElementPatch> patches;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
    if (JS_IsObject(docObj)) {
        JSValue tval = JS_GetPropertyStr(ctx, docObj, "title");
        const char* ts = JS_ToCString(ctx, tval);
        if (ts && *ts) pageTitle_ = ts;
        if (ts) JS_FreeCString(ctx, ts);
        JS_FreeValue(ctx, tval);

        JSValue docEl = JS_GetPropertyStr(ctx, docObj, "documentElement");
        if (JS_IsObject(docEl)) {
            JSValue cn = JS_GetPropertyStr(ctx, docEl, "className");
            const char* cs = JS_ToCString(ctx, cn);
            if (cs) { finalHtmlClass = cs; JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, cn);
        }

        auto readStyleProps = [&](JSValueConst elObj, std::vector<std::pair<std::string, std::string>>& targetMap, bool& didChange) {
            JSValue stObj = JS_GetPropertyStr(ctx, elObj, "style");
            if (JS_IsObject(stObj)) {
                JSPropertyEnum* ptab = nullptr;
                uint32_t plen = 0;
                if (JS_GetOwnPropertyNames(ctx, &ptab, &plen, stObj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
                    for (uint32_t pi = 0; pi < plen; ++pi) {
                        const char* kstr = JS_AtomToCString(ctx, ptab[pi].atom);
                        JSValue pv = JS_GetProperty(ctx, stObj, ptab[pi].atom);
                        if (kstr && JS_IsString(pv)) {
                            const char* vstr = JS_ToCString(ctx, pv);
                            if (vstr) {
                                std::string cssK = camelToKebabCSS(kstr);
                                std::string cssV = trimASCII(vstr);
                                bool found = false;
                                for (auto& kv : targetMap) {
                                    if (kv.first == cssK) {
                                        if (kv.second != cssV) { kv.second = cssV; didChange = true; }
                                        found = true;
                                        break;
                                    }
                                }
                                if (!found && !cssK.empty() && !cssV.empty()) {
                                    targetMap.push_back({cssK, cssV});
                                    didChange = true;
                                }
                                JS_FreeCString(ctx, vstr);
                            }
                        }
                        JS_FreeValue(ctx, pv);
                        if (kstr) JS_FreeCString(ctx, kstr);
                        JS_FreeAtom(ctx, ptab[pi].atom);
                    }
                    js_free(ctx, ptab);
                }
            }
            JS_FreeValue(ctx, stObj);
        };

        JSValue bodyEl = JS_GetPropertyStr(ctx, docObj, "body");
        if (JS_IsObject(docEl)) {
            readStyleProps(docEl, finalHtmlStyleMap, htmlStyleChanged);
        }
        if (JS_IsObject(bodyEl)) {
            JSValue cn = JS_GetPropertyStr(ctx, bodyEl, "className");
            const char* cs = JS_ToCString(ctx, cn);
            if (cs) { finalBodyClass = cs; JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, cn);
            readStyleProps(bodyEl, finalBodyStyleMap, bodyStyleChanged);
        }

        // Collect dynamically appended <link> and <style> elements from head / documentElement / body
        int seenStyles = 0;
        std::function<void(JSValueConst, int)> collectDynamicHeadNodes;
        collectDynamicHeadNodes = [&](JSValueConst parent, int depth) {
            if (!JS_IsObject(parent) || depth > 4) return;
            JSValue chArr = JS_GetPropertyStr(ctx, parent, "children");
            if (!JS_IsObject(chArr)) { JS_FreeValue(ctx, chArr); return; }
            JSValue lenV = JS_GetPropertyStr(ctx, chArr, "length");
            uint32_t len = 0;
            JS_ToUint32(ctx, &len, lenV);
            JS_FreeValue(ctx, lenV);
            for (uint32_t i = 0; i < len && i < 128; ++i) {
                JSValue ch = JS_GetPropertyUint32(ctx, chArr, i);
                if (JS_IsObject(ch)) {
                    JSValue tracked = JS_GetPropertyStr(ctx, ch, "__trackedInitial");
                    bool isInitial = JS_ToBool(ctx, tracked) > 0;
                    JS_FreeValue(ctx, tracked);
                    std::string tag = toLowerASCII(jsReadPropOrAttr(ctx, ch, "tagName"));
                    if (!isInitial && tag == "link") {
                        std::string href = trimASCII(jsReadPropOrAttr(ctx, ch, "href"));
                        std::string rel = trimASCII(jsReadPropOrAttr(ctx, ch, "rel"));
                        std::string type = trimASCII(jsReadPropOrAttr(ctx, ch, "type"));
                        std::string media = trimASCII(jsReadPropOrAttr(ctx, ch, "media"));
                        std::string lid = trimASCII(jsReadPropOrAttr(ctx, ch, "id"));
                        if (!href.empty() &&
                            std::find(pageJs_->seenInjectedLinks.begin(), pageJs_->seenInjectedLinks.end(), href) == pageJs_->seenInjectedLinks.end()) {
                            pageJs_->seenInjectedLinks.push_back(href);
                            std::string ltag = "<link";
                            if (!lid.empty()) ltag += " id=\"" + escapeHtml(lid) + "\"";
                            if (!rel.empty()) ltag += " rel=\"" + escapeHtml(rel) + "\"";
                            if (!type.empty()) ltag += " type=\"" + escapeHtml(type) + "\"";
                            if (!media.empty()) ltag += " media=\"" + escapeHtml(media) + "\"";
                            ltag += " href=\"" + escapeHtml(href) + "\">\n";
                            injectedHeadHtml += ltag;
                            pushJsConsoleEntry(&jctx, ConsoleEntry::Level::Info,
                                               "[DOM] Injected <link rel=\"" + rel + "\" href=\"" + href + "\">");
                        }
                    } else if (!isInitial && tag == "style") {
                        std::string cssText = jsCollectNodeText(ctx, ch);
                        if (!trimASCII(cssText).empty()) {
                            if (seenStyles >= pageJs_->injectedStyleCount) {
                                injectedHeadHtml += "<style>" + preprocessCssMediaCalc(cssText) + "</style>\n";
                                pushJsConsoleEntry(&jctx, ConsoleEntry::Level::Info,
                                                   "[DOM] Injected <style> (" + std::to_string(cssText.size()) + " bytes)");
                                pageJs_->injectedStyleCount = seenStyles + 1;
                            }
                            ++seenStyles;
                        }
                    } else if (tag != "head" && tag != "body" && tag != "html") {
                        collectDynamicHeadNodes(ch, depth + 1);
                    }
                }
                JS_FreeValue(ctx, ch);
            }
            JS_FreeValue(ctx, chArr);
        };

        JSValue headEl = JS_GetPropertyStr(ctx, docObj, "head");
        collectDynamicHeadNodes(headEl, 0);
        collectDynamicHeadNodes(docEl, 0);
        collectDynamicHeadNodes(bodyEl, 0);
        JS_FreeValue(ctx, headEl);
        JS_FreeValue(ctx, docEl);
        JS_FreeValue(ctx, bodyEl);

        // Fire link.onload handlers & collect media mutations
        JSValue linksArr = JS_GetPropertyStr(ctx, docObj, "__links");
        if (JS_IsObject(linksArr)) {
            for (size_t i = 0; i < pageJs_->trackedLinks.size(); ++i) {
                JSValue lel = JS_GetPropertyUint32(ctx, linksArr, static_cast<uint32_t>(i));
                if (JS_IsObject(lel)) {
                    JSValue mv = JS_GetPropertyStr(ctx, lel, "media");
                    const char* ms = JS_ToCString(ctx, mv);
                    std::string curM = ms ? ms : "";
                    if (ms) JS_FreeCString(ctx, ms);
                    JS_FreeValue(ctx, mv);

                    if (toLowerASCII(curM) == "print") {
                        JSValue onloadFn = JS_GetPropertyStr(ctx, lel, "onload");
                        if (JS_IsFunction(ctx, onloadFn)) {
                            jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(40);
                            JSValue r = JS_Call(ctx, onloadFn, lel, 0, nullptr);
                            JS_FreeValue(ctx, r);
                            JSValue mv2 = JS_GetPropertyStr(ctx, lel, "media");
                            const char* ms2 = JS_ToCString(ctx, mv2);
                            if (ms2) { curM = ms2; JS_FreeCString(ctx, ms2); }
                            JS_FreeValue(ctx, mv2);
                        }
                        JS_FreeValue(ctx, onloadFn);
                    }
                    finalLinkMedia[i] = curM;
                }
                JS_FreeValue(ctx, lel);
            }
        }
        JS_FreeValue(ctx, linksArr);

        // Collect mutated tracked #id elements (innerHTML / textContent / className / style / dataset)!
        JSValue byId = JS_GetPropertyStr(ctx, docObj, "__elementsById");
        if (JS_IsObject(byId)) {
            for (const std::string& eid : pageJs_->trackedIds) {
                JSValue el = JS_GetPropertyStr(ctx, byId, eid.c_str());
                if (JS_IsObject(el)) {
                    auto readBool = [&](const char* prop) -> bool {
                        JSValue v = JS_GetPropertyStr(ctx, el, prop);
                        bool b = JS_ToBool(ctx, v) > 0;
                        JS_FreeValue(ctx, v);
                        return b;
                    };
                    bool dHtml = readBool("__dirtyHtml");
                    bool dText = readBool("__dirtyText");
                    bool dClass = readBool("__dirtyClass");
                    bool dStyle = readBool("__dirtyStyle");
                    bool dData = readBool("__dirtyDataset");
                    bool dOpen = readBool("__dirtyOpen");
                    bool dVal  = readBool("__dirtyValue");
                    bool dInVal = readBool("__dirtyInputValue");
                    bool dMax  = readBool("__dirtyMax");
                    bool dHref = readBool("__dirtyHref");
                    std::string curSrc = jsReadPropOrAttr(ctx, el, "src");
                    bool dSrc = !curSrc.empty();

                    // Also detect direct el.style.color = ... mutations (since style is a plain object)
                    std::vector<std::pair<std::string, std::string>> curStyle;
                    bool styleFoundAny = false;
                    readStyleProps(el, curStyle, styleFoundAny);
                    if (styleFoundAny) dStyle = true;

                    // Also detect direct el.dataset.foo = ... mutations
                    std::vector<std::pair<std::string, std::string>> curData;
                    JSValue dsObj = JS_GetPropertyStr(ctx, el, "dataset");
                    if (JS_IsObject(dsObj)) {
                        JSPropertyEnum* ptab = nullptr;
                        uint32_t plen = 0;
                        if (JS_GetOwnPropertyNames(ctx, &ptab, &plen, dsObj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
                            for (uint32_t pi = 0; pi < plen; ++pi) {
                                const char* kstr = JS_AtomToCString(ctx, ptab[pi].atom);
                                JSValue pv = JS_GetProperty(ctx, dsObj, ptab[pi].atom);
                                if (kstr && JS_IsString(pv)) {
                                    const char* vstr = JS_ToCString(ctx, pv);
                                    if (vstr) {
                                        curData.push_back({"data-" + camelToKebabCSS(kstr), vstr});
                                        JS_FreeCString(ctx, vstr);
                                    }
                                }
                                JS_FreeValue(ctx, pv);
                                if (kstr) JS_FreeCString(ctx, kstr);
                                JS_FreeAtom(ctx, ptab[pi].atom);
                            }
                            js_free(ctx, ptab);
                        }
                    }
                    JS_FreeValue(ctx, dsObj);
                    if (!curData.empty()) dData = true;

                    if (dInVal) {
                        std::string nv = jsReadPropOrAttr(ctx, el, "value");
                        JS_SetPropertyStr(ctx, el, "__dirtyInputValue", JS_NewBool(ctx, 0));
                        // Sync live JS input.value directly into FormControlElement without triggering destructive rebuildDocument()!
                        if (container_) {
                            for (const auto& wp : container_->formControls) {
                                if (auto fc = wp.lock()) {
                                    const char* fid = fc->get_attr("id");
                                    if (fid && eid == fid) {
                                        fc->value = nv;
                                        fc->collapseCursor(fc->value.size());
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    if (dHtml || dText || dClass || dStyle || dData || dOpen || dSrc || dVal || dMax || dHref) {
                        ElementPatch ep;
                        ep.id = eid;
                        if (dSrc) {
                            ep.hasSrc = true;
                            ep.newSrc = std::move(curSrc);
                        }
                        if (dHref) {
                            ep.hasHref = true;
                            ep.newHref = jsReadPropOrAttr(ctx, el, "href");
                            JS_SetPropertyStr(ctx, el, "__dirtyHref", JS_NewBool(ctx, 0));
                        }
                        if (dVal) {
                            ep.hasValue = true;
                            ep.newValue = jsReadPropOrAttr(ctx, el, "value");
                            JS_SetPropertyStr(ctx, el, "__dirtyValue", JS_NewBool(ctx, 0));
                        }
                        if (dMax) {
                            ep.hasMax = true;
                            ep.newMax = jsReadPropOrAttr(ctx, el, "max");
                            JS_SetPropertyStr(ctx, el, "__dirtyMax", JS_NewBool(ctx, 0));
                        }
                        if (dOpen) {
                            ep.hasOpen = true;
                            ep.newOpen = readBool("open");
                            ep.newModal = readBool("__isModal");
                            JS_SetPropertyStr(ctx, el, "__dirtyOpen", JS_NewBool(ctx, 0));
                        }
                        if (dHtml) {
                            ep.hasHtml = true;
                            ep.newHtml = jsReadPropOrAttr(ctx, el, "innerHTML");
                            JS_SetPropertyStr(ctx, el, "__dirtyHtml", JS_NewBool(ctx, 0));
                        } else if (dText) {
                            ep.hasText = true;
                            ep.newText = jsReadPropOrAttr(ctx, el, "textContent");
                            JS_SetPropertyStr(ctx, el, "__dirtyText", JS_NewBool(ctx, 0));
                        }
                        if (dClass) {
                            ep.hasClass = true;
                            ep.newClass = jsReadPropOrAttr(ctx, el, "className");
                            JS_SetPropertyStr(ctx, el, "__dirtyClass", JS_NewBool(ctx, 0));
                        }
                        if (dStyle) {
                            ep.hasStyle = true;
                            ep.styleEntries = std::move(curStyle);
                            JS_SetPropertyStr(ctx, el, "__dirtyStyle", JS_NewBool(ctx, 0));
                        }
                        if (dData) {
                            ep.hasDataset = true;
                            ep.dataEntries = std::move(curData);
                            JS_SetPropertyStr(ctx, el, "__dirtyDataset", JS_NewBool(ctx, 0));
                        }
                        patches.push_back(std::move(ep));
                    }
                }
                JS_FreeValue(ctx, el);
            }
        }
        JS_FreeValue(ctx, byId);
    }
    JS_FreeValue(ctx, docObj);
    JS_FreeValue(ctx, global);

    // 1. Inject dynamically appended <link> / <style> nodes into <head>
    if (!injectedHeadHtml.empty()) {
        insertIntoHeadHtml(out, injectedHeadHtml);
        changed = true;
    }

    // 2. Sync mutated <html class="..."> and <html style="..."> (including :root CSS custom properties!)
    if ((finalHtmlClass != pageJs_->origHtmlClass && !finalHtmlClass.empty()) || htmlStyleChanged) {
        std::string lout = toLowerASCII(out);
        size_t hs = lout.find("<html");
        size_t he = (hs != std::string::npos) ? out.find('>', hs) : std::string::npos;
        if (hs != std::string::npos && he != std::string::npos) {
            std::string tag = out.substr(hs, he - hs + 1);
            if (finalHtmlClass != pageJs_->origHtmlClass && !finalHtmlClass.empty()) {
                replaceOrInsertTagAttr(tag, "class", finalHtmlClass);
                pageJs_->origHtmlClass = finalHtmlClass;
            }
            if (htmlStyleChanged) {
                replaceOrInsertTagAttr(tag, "style", serializeInlineStyleMap(finalHtmlStyleMap));
                pageJs_->origHtmlStyleMap = finalHtmlStyleMap;
            }
            out.replace(hs, he - hs + 1, tag);
            changed = true;
        }
    }

    // 3. Sync mutated <body class="..."> and <body style="...">
    if (finalBodyClass != pageJs_->origBodyClass || bodyStyleChanged) {
        std::string lout = toLowerASCII(out);
        size_t bs = lout.find("<body");
        size_t be = (bs != std::string::npos) ? out.find('>', bs) : std::string::npos;
        if (bs != std::string::npos && be != std::string::npos) {
            std::string tag = out.substr(bs, be - bs + 1);
            if (finalBodyClass != pageJs_->origBodyClass) {
                replaceOrInsertTagAttr(tag, "class", finalBodyClass);
                pageJs_->origBodyClass = finalBodyClass;
            }
            if (bodyStyleChanged) {
                replaceOrInsertTagAttr(tag, "style", serializeInlineStyleMap(finalBodyStyleMap));
                pageJs_->origBodyStyleMap = finalBodyStyleMap;
            }
            out.replace(bs, be - bs + 1, tag);
            changed = true;
        }
    }

    // 4. Sync mutated <link media="...">
    bool anyLinkChanged = false;
    for (size_t i = 0; i < pageJs_->trackedLinks.size(); ++i) {
        if (finalLinkMedia[i] != pageJs_->trackedLinks[i].origMedia) { anyLinkChanged = true; break; }
    }
    if (anyLinkChanged) {
        std::string lout = toLowerASCII(out);
        size_t lp = 0;
        while ((lp = lout.find("<link", lp)) != std::string::npos) {
            size_t le = out.find('>', lp);
            if (le == std::string::npos) break;
            std::string tag = out.substr(lp, le - lp + 1);
            svg::SvgAttrMap la = svg::parseTagAttrs(tag.substr(1, tag.size() - 2));
            std::string tid = la.get("id");
            std::string thref = la.get("href");
            int matchedIdx = -1;
            for (size_t i = 0; i < pageJs_->trackedLinks.size(); ++i) {
                if (finalLinkMedia[i] == pageJs_->trackedLinks[i].origMedia) continue;
                if ((!tid.empty() && tid == pageJs_->trackedLinks[i].id) ||
                    (!thref.empty() && thref == pageJs_->trackedLinks[i].href)) {
                    matchedIdx = static_cast<int>(i);
                    break;
                }
            }
            if (matchedIdx >= 0) {
                replaceOrInsertTagAttr(tag, "media", finalLinkMedia[matchedIdx]);
                out.replace(lp, le - lp + 1, tag);
                pageJs_->trackedLinks[matchedIdx].origMedia = finalLinkMedia[matchedIdx];
                lout = toLowerASCII(out);
                le = lp + tag.size() - 1;
                changed = true;
            }
            lp = le + 1;
        }
    }

    // 5. Patch mutated #id elements (innerHTML / textContent / className / style / dataset) + CSS transition detection!
    for (const auto& ep : patches) {
        size_t oStart = 0, oEnd = 0, cStart = std::string::npos;
        std::string tn;
        if (!findTagRangeById(out, ep.id, oStart, oEnd, cStart, tn)) continue;

        std::string origOpen = out.substr(oStart, oEnd - oStart + 1);
        std::string newOpen = origOpen;
        svg::SvgAttrMap origAttrs = svg::parseTagAttrs(origOpen.substr(1, origOpen.size() - 2));
        std::string effClass = ep.hasClass ? ep.newClass : origAttrs.get("class");
        if (ep.hasClass) replaceOrInsertTagAttr(newOpen, "class", ep.newClass);
        if (ep.hasSrc) {
            if (origAttrs.get("src") != ep.newSrc) {
                replaceOrInsertTagAttr(newOpen, "src", ep.newSrc);
            }
        }
        if (ep.hasHref) {
            if (origAttrs.get("href") != ep.newHref) {
                replaceOrInsertTagAttr(newOpen, "href", ep.newHref);
            }
        }
        if (ep.hasValue) {
            if (origAttrs.get("value") != ep.newValue) {
                replaceOrInsertTagAttr(newOpen, "value", ep.newValue);
            }
        }
        if (ep.hasMax) {
            if (origAttrs.get("max") != ep.newMax) {
                replaceOrInsertTagAttr(newOpen, "max", ep.newMax);
            }
        }
        if (ep.hasStyle || ep.hasClass) {
            auto curStyleMap = parseInlineStyleMap(origAttrs.get("style"));
            // Gather transition specs & target animatable property values from <style> rules + inline styles!
            std::vector<std::pair<std::string, std::string>> mergedDecls;
            auto appendRuleDecls = [&](const std::string& sel) {
                auto rit = pageJs_->cssRulesBySelector.find(sel);
                if (rit == pageJs_->cssRulesBySelector.end()) return;
                for (const auto& kv : rit->second) {
                    bool upd = false;
                    for (auto& m : mergedDecls) {
                        if (m.first == kv.first) { m.second = kv.second; upd = true; break; }
                    }
                    if (!upd) mergedDecls.push_back(kv);
                }
            };
            if (!effClass.empty()) {
                std::istringstream ciss(effClass);
                std::string cn;
                while (ciss >> cn) appendRuleDecls("." + cn);
            }
            appendRuleDecls("#" + ep.id);
            for (const auto& kv : curStyleMap) {
                bool upd = false;
                for (auto& m : mergedDecls) {
                    if (m.first == kv.first) { m.second = kv.second; upd = true; break; }
                }
                if (!upd) mergedDecls.push_back(kv);
            }
            if (ep.hasStyle) {
                for (const auto& kv : ep.styleEntries) {
                    bool upd = false;
                    for (auto& m : mergedDecls) {
                        if (m.first == kv.first) { m.second = kv.second; upd = true; break; }
                    }
                    if (!upd) mergedDecls.push_back(kv);
                }
            }
            auto transSpecs = parseCssTransitionSpecs(mergedDecls);
            auto& committed = pageJs_->lastCommittedStyles[ep.id];
            std::unordered_map<std::string, std::string> holdStartValues;

            if (!transSpecs.empty()) {
                for (const auto& kv : mergedDecls) {
                    if (!isAnimatableCssProp(kv.first)) continue;
                    // Check if a matching transition spec exists for this property
                    const CssTransitionSpec* matchedSpec = nullptr;
                    for (const auto& sp : transSpecs) {
                        if (sp.prop == "all" || sp.prop == kv.first) matchedSpec = &sp;
                    }
                    if (!matchedSpec || matchedSpec->durationMs <= 0) continue;

                    std::string prevVal;
                    auto cit = committed.find(kv.first);
                    if (cit != committed.end()) prevVal = cit->second;
                    if (prevVal == kv.second) continue;

                    // If there is already an in-flight transition for (ep.id, prop), start from its current value
                    std::string startVal = prevVal;
                    for (const auto& atr : pageJs_->activeTransitions) {
                        if (atr.elId == ep.id && atr.prop == kv.first && !atr.lastAppliedValue.empty()) {
                            startVal = atr.lastAppliedValue;
                            break;
                        }
                    }
                    ActiveCssTransition act;
                    if (buildActiveCssTransition(ep.id, kv.first, startVal, kv.second, *matchedSpec, act)) {
                        act.lastAppliedValue = formatInterpolatedTransition(act, 0.0);
                        holdStartValues[kv.first] = act.lastAppliedValue;
                        bool replaced = false;
                        for (auto& existing : pageJs_->activeTransitions) {
                            if (existing.elId == ep.id && existing.prop == kv.first) {
                                existing = std::move(act);
                                replaced = true;
                                break;
                            }
                        }
                        if (!replaced && pageJs_->activeTransitions.size() < 64) {
                            pageJs_->activeTransitions.push_back(std::move(act));
                        }
                    }
                }
            }
            for (const auto& kv : mergedDecls) {
                if (isAnimatableCssProp(kv.first)) committed[kv.first] = kv.second;
            }
            pageJs_->lastCommittedClass[ep.id] = effClass;

            if (ep.hasStyle) {
                for (const auto& kv : ep.styleEntries) {
                    std::string applyV = kv.second;
                    auto hit = holdStartValues.find(kv.first);
                    if (hit != holdStartValues.end()) applyV = hit->second;
                    bool f = false;
                    for (auto& okv : curStyleMap) {
                        if (okv.first == kv.first) { okv.second = applyV; f = true; break; }
                    }
                    if (!f) curStyleMap.push_back({kv.first, applyV});
                }
            }
            for (const auto& hkv : holdStartValues) {
                bool f = false;
                for (auto& okv : curStyleMap) {
                    if (okv.first == hkv.first) { okv.second = hkv.second; f = true; break; }
                }
                if (!f) curStyleMap.push_back(hkv);
            }
            std::string ser = serializeInlineStyleMap(curStyleMap);
            if (!ser.empty() && ser != origAttrs.get("style")) {
                replaceOrInsertTagAttr(newOpen, "style", ser);
            }
        }
        if (ep.hasDataset) {
            for (const auto& dk : ep.dataEntries) {
                if (origAttrs.get(dk.first.c_str()) != dk.second) {
                    replaceOrInsertTagAttr(newOpen, dk.first, dk.second);
                }
            }
        }
        if (ep.hasOpen) {
            if (ep.newOpen) {
                if (!hasTagBooleanAttr(newOpen, "open")) {
                    size_t ins = newOpen.size() - 1;
                    if (ins > 0 && newOpen[ins - 1] == '/') --ins;
                    newOpen.insert(ins, " open");
                }
                if (ep.newModal) replaceOrInsertTagAttr(newOpen, "data-mw-modal", "1");
                else removeTagBooleanAttr(newOpen, "data-mw-modal");
            } else {
                removeTagBooleanAttr(newOpen, "open");
                removeTagBooleanAttr(newOpen, "data-mw-modal");
            }
        }

        if (cStart != std::string::npos && (ep.hasHtml || ep.hasText)) {
            std::string repInner = ep.hasHtml ? ep.newHtml : escapeHtml(ep.newText);
            std::string curInner = out.substr(oEnd + 1, cStart - (oEnd + 1));
            if (repInner != curInner) {
                out.replace(oEnd + 1, cStart - (oEnd + 1), repInner);
                changed = true;
            }
        }
        if (newOpen != origOpen) {
            out.replace(oStart, oEnd - oStart + 1, newOpen);
            changed = true;
        }
    }

    return changed;
}

bool WebEngine::dispatchJsElementEvent(const std::string& elId, const std::string& inlineCode,
                                       const std::string& eventType, const std::string& elValue,
                                       int selectedIndex, bool checked) {
    if (!jsEnabled_ || (elId.empty() && inlineCode.empty())) return false;
    if (!pageJs_ || !pageJs_->ctx) {
        if (!inlineCode.empty()) {
            runElementEventJs(inlineCode, elValue, selectedIndex);
            return true;
        }
        return false;
    }

    JSContext* ctx = pageJs_->ctx;
    JSRuntime* rt = pageJs_->rt;
    JsExecContext& jctx = pageJs_->jctx;
    jctx.liveDoc = doc_;
    jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue docObj = JS_GetPropertyStr(ctx, global, "document");
    JSValue targetEl = JS_UNDEFINED;
    if (!elId.empty() && JS_IsObject(docObj)) {
        JSValue byId = JS_GetPropertyStr(ctx, docObj, "__elementsById");
        if (JS_IsObject(byId)) {
            targetEl = JS_GetPropertyStr(ctx, byId, elId.c_str());
        }
        JS_FreeValue(ctx, byId);
    }
    if (!JS_IsObject(targetEl)) {
        JS_FreeValue(ctx, targetEl);
        targetEl = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, targetEl, "id", JS_NewString(ctx, elId.c_str()));
    }
    if (!elValue.empty() || eventType == "input" || eventType == "change") {
        JS_SetPropertyStr(ctx, targetEl, "value", JS_NewString(ctx, elValue.c_str()));
        JS_SetPropertyStr(ctx, targetEl, "__dirtyValue", JS_NewBool(ctx, 0));
        JS_SetPropertyStr(ctx, targetEl, "__dirtyInputValue", JS_NewBool(ctx, 0));
        JS_SetPropertyStr(ctx, targetEl, "selectedIndex", JS_NewInt32(ctx, selectedIndex));
        JS_SetPropertyStr(ctx, targetEl, "checked", JS_NewBool(ctx, checked ? 1 : 0));
    }
    JS_SetPropertyStr(ctx, global, "__macweb_ev_el", JS_DupValue(ctx, targetEl));

    bool fired = false;
    if (!inlineCode.empty()) {
        std::string wrapped = "(function(event){ " + inlineCode + " }).call(__macweb_ev_el, new Event('" + eventType + "',{bubbles:true,cancelable:true}));";
        JSValue v = JS_Eval(ctx, wrapped.c_str(), wrapped.size(), "<onevent>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(v)) {
            JSValue exc = JS_GetException(ctx);
            const char* err = JS_ToCString(ctx, exc);
            if (err) { pushJsConsoleEntry(&jctx, ConsoleEntry::Level::Error, std::string("[Event] ") + err); JS_FreeCString(ctx, err); }
            JS_FreeValue(ctx, exc);
        }
        JS_FreeValue(ctx, v);
        fired = true;
    }

    // Dispatch EventTarget listeners (dispatchEvent invokes both on<event> property and addEventListener listeners once!)
    if (!elId.empty()) {
        std::string disp = "(function(){var el=__macweb_ev_el;if(!el)return;"
                           "var ev=new Event('" + eventType + "',{bubbles:true,cancelable:true});"
                           "if(typeof el.dispatchEvent==='function')el.dispatchEvent(ev);})();";
        JSValue dv = JS_Eval(ctx, disp.c_str(), disp.size(), "<dispatch>", JS_EVAL_TYPE_GLOBAL);
        JS_FreeValue(ctx, dv);
        fired = true;
    }

    drainJsJobs(rt, jctx);
    JSValue pv = JS_Eval(ctx, "if(typeof __macweb_pump_timers==='function')__macweb_pump_timers();", 65, "<evpump>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(ctx, pv);
    drainJsJobs(rt, jctx);

    std::string nextUrl;
    JSValue locVal = JS_GetPropertyStr(ctx, global, "location");
    if (JS_IsString(locVal)) {
        const char* s = JS_ToCString(ctx, locVal);
        if (s && *s && currentUrl_ != s) nextUrl = s;
        if (s) JS_FreeCString(ctx, s);
    } else if (JS_IsObject(locVal)) {
        JSValue hv = JS_GetPropertyStr(ctx, locVal, "href");
        if (JS_IsString(hv)) {
            const char* s = JS_ToCString(ctx, hv);
            if (s && *s && currentUrl_ != s) nextUrl = s;
            if (s) JS_FreeCString(ctx, s);
        }
        JS_FreeValue(ctx, hv);
    }
    JS_FreeValue(ctx, locVal);
    JS_FreeValue(ctx, targetEl);
    JS_FreeValue(ctx, docObj);
    JS_FreeValue(ctx, global);

    if (!nextUrl.empty()) {
        navigate(HttpClient::resolveUrl(currentUrl_, nextUrl), true);
        return true;
    }

    bool mutated = syncJsDomMutationsToHtml();
    if (mutated) {
        int prevScroll = scrollY_;
        rebuildDocument(layoutWidth_);
        scrollTo(prevScroll);
        return true;
    }
    return fired;
}

void WebEngine::loadHtml(const std::string& url, const std::string& html, bool runScripts) {
    stopAllMedia();
    resetPageJs();
    clearTextSelection();
    clearFind();
    currentUrl_ = url;
    pageTitle_ = url;
    hoveredUrl_.clear();
    overSelectableText_ = false;
    scrollY_ = 0;
    jsFallbackActive_ = false;
    container_->canvasSurfaces.clear();
    container_->textRuns.clear();

    pageGen_.fetch_add(1);
    pageQueuedImages_ = 0;
    {
        sync::lock_guard<sync::mutex> lk(imgQueueMutex_);
        imgQueue_.clear();
    }

    // Decode ISO-8859-1 / Windows-1252 HTML payloads to clean UTF-8 automatically!
    std::vector<uint8_t> rawBytes(html.begin(), html.end());
    std::string utf8Html = HttpClient::decodeHtmlToUtf8(rawBytes);

    std::string processed = preprocessModernHtml(url, utf8Html, layoutWidth_);
    if (runScripts && jsEnabled_) {
        processed = executePageScripts(processed);
    } else if (!jsEnabled_) {
        jsConsole_.clear();
        consoleEntries_.clear();
        // When JS is disabled, prevent `<body style="visibility:hidden">` (which relies on JS/injected CSS
        // to reveal the page, e.g. Macintosh Repository) from rendering a blank white document!
        std::string lproc = toLowerASCII(processed);
        size_t bs = lproc.find("<body");
        size_t be = (bs != std::string::npos) ? processed.find('>', bs) : std::string::npos;
        if (bs != std::string::npos && be != std::string::npos) {
            svg::SvgAttrMap ba = svg::parseTagAttrs(processed.substr(bs + 1, be - bs - 1));
            std::string bstyle = toLowerASCII(ba.get("style"));
            if (bstyle.find("visibility") != std::string::npos && bstyle.find("hidden") != std::string::npos) {
                insertIntoHeadHtml(processed, "<style>body { visibility: visible !important; }</style>\n");
            }
        }
    }
    currentHtml_ = std::move(processed);
    container_->caption.clear();
    container_->baseUrl = url;
    container_->clickedUrl.clear();
    container_->formControls.clear();
    container_->mediaElements.clear();
    container_->scrubbingMedia.reset();
    container_->scrubbingDragged = false;
    container_->contentEditables.clear();
    container_->editableTexts.clear();
    container_->nextEditableIdx = 0;
    container_->focusedEditable.reset();
    container_->datalistSelIdx = -1;
    container_->datalistDismissed = false;
    container_->datalistMenuVpRect = {0, 0, 0, 0};
    container_->activeDatalistItems.clear();

    // Prefetch external <link rel="stylesheet"> in parallel so litehtml::createFromString hits RAM cache!
    prefetchStylesheets(currentHtml_, url);

    rebuildDocument(layoutWidth_);

    // If a JS-enabled page rendered effectively empty (zero static body content, e.g. a JS-gated
    // verification page with `<noscript>` / `<meta http-equiv="refresh">`), NEVER show a silent blank
    // screen — reveal `<noscript>` and display a transparent, helpful fallback notice!
    if (jsEnabled_ && contentHeight_ <= 48 &&
        hasNoscriptOrMetaRefresh(currentHtml_) &&
        !renderedBodyHasVisibleContent(doc_)) {
        jsFallbackActive_ = true;
        currentHtml_ = buildNoscriptFallbackHtml(url, currentHtml_);
        recordConsole(ConsoleEntry::Level::Warn,
                      "Page rendered empty body with <noscript>/refresh; displaying <noscript> fallback.");
        rebuildDocument(layoutWidth_);
    }

    if (!container_->caption.empty()) pageTitle_ = container_->caption;
    statusText_ = "Done (" + std::to_string(currentHtml_.size() / 1024 + 1) + " KB)" +
                  (jsEnabled_ ? " [JS On]" : " [JS Off]") +
                  (HttpClient::networkMode() == MacWebNetMode::Proxy ? " [Mode 1]" : " [Mode 3]");
}

void WebEngine::rebuildDocument(int width) {
    struct SavedMediaState {
        std::string id;
        std::string mediaUrl;
        bool wasPlaying = false;
        double curSec = 0.0;
        bool muted = false;
        float volume = 1.0f;
        bool ended = false;
        bool endedDispatched = false;
        uint32_t lastTuMs = 0;
    };
    std::vector<SavedMediaState> savedMedia;
    for (const auto& wp : container_->mediaElements) {
        if (auto m = wp.lock()) {
            const char* mid = m->get_attr("id");
            savedMedia.push_back({
                mid ? std::string(mid) : std::string(),
                m->mediaUrl,
                m->playing.load(),
                static_cast<double>(m->currentTimeMs.load()) / 1000.0,
                m->muted,
                m->volume,
                m->ended.load(),
                m->endedDispatchedForJs,
                m->lastTimeupdateMs
            });
        }
    }

    stopAllMedia();
    layoutWidth_ = std::max(160, width);
    int vpH = std::max(260, container_->clientRect.height());
    container_->clientRect = {0, 0, static_cast<int16_t>(vpH), static_cast<int16_t>(layoutWidth_)};

    // Preserve live user-edited form control values across same-page reflows / DOM mutations
    // (window resize, <details> toggle, <dialog> showModal/close); fresh loadHtml() clears formControls first.
    struct SavedControlState {
        FormControlElement::Kind kind;
        std::string ctrlName;
        std::string value;
        bool checked = false;
        int selectedIdx = 0;
        double rangeVal = 0.0;
    };
    std::vector<SavedControlState> savedControls;
    for (const auto& wp : container_->formControls) {
        if (auto c = wp.lock()) {
            savedControls.push_back({c->kind, c->ctrlName, c->value, c->checked, c->selectedIdx, c->rangeVal});
        }
    }

    container_->formControls.clear();
    container_->mediaElements.clear();
    container_->scrubbingMedia.reset();
    container_->scrubbingDragged = false;
    container_->contentEditables.clear();
    container_->mediaElements.clear();
    container_->scrubbingMedia.reset();
    container_->scrubbingDragged = false;
    container_->detailsElements.clear();
    container_->summaryElements.clear();
    container_->nextCanvasIdx = 0;
    container_->nextDetailsIdx = 0;
    container_->nextEditableIdx = 0;
    container_->svgEntries.clear();
    container_->nextSvgId = 1;
    container_->focusedControl.reset();
    container_->focusedEditable.reset();
    container_->openSelect.reset();
    container_->openSelectScroll = 0;
    container_->datalistSelIdx = -1;
    container_->datalistMenuVpRect = {0, 0, 0, 0};
    container_->activeDatalistItems.clear();
    container_->opacityStack.clear();
    container_->blendStack.clear();
    container_->transformStack.clear();
    container_->maskStack.clear();
    container_->filterStack.clear();
    container_->clipPathStack.clear();
    container_->stickyItems.clear();
    container_->textRuns.clear();

    static const std::string kCombinedMasterCSS = std::string(litehtml::master_css) + "\n" + kExtraUserAgentCSS;
    static const std::string kCombinedMasterCSSNoScript =
        std::string(litehtml::master_css) + "\n" + kExtraUserAgentCSSNoScriptVisible;
    const std::string& masterCss = (!jsEnabled_ || jsFallbackActive_) ? kCombinedMasterCSSNoScript : kCombinedMasterCSS;
    int cssVpH = std::max(120, container_->clientRect.height() > 0 ? container_->clientRect.height() : qd_.screenHeight());
    std::string renderHtml = preprocessHtmlCssForLitehtml(currentHtml_, layoutWidth_, cssVpH);
    doc_ = litehtml::document::createFromString(renderHtml, container_.get(), masterCss);
    if (doc_) {
        if (!savedControls.empty() && savedControls.size() == container_->formControls.size()) {
            for (size_t i = 0; i < savedControls.size(); ++i) {
                auto nc = container_->formControls[i].lock();
                if (nc && nc->kind == savedControls[i].kind && nc->ctrlName == savedControls[i].ctrlName) {
                    nc->value = savedControls[i].value;
                    nc->checked = savedControls[i].checked;
                    nc->selectedIdx = savedControls[i].selectedIdx;
                    nc->rangeVal = savedControls[i].rangeVal;
                    nc->collapseCursor(nc->value.size());
                }
            }
        }
        if (savedMedia.size() == container_->mediaElements.size()) {
            for (size_t i = 0; i < savedMedia.size(); ++i) {
                auto nm = container_->mediaElements[i].lock();
                if (!nm) continue;
                const auto& sm = savedMedia[i];
                if (!sm.mediaUrl.empty() && nm->mediaUrl.empty()) nm->mediaUrl = sm.mediaUrl;
                nm->muted = sm.muted;
                nm->volume = sm.volume;
                nm->ended.store(sm.ended);
                nm->endedDispatchedForJs = sm.endedDispatched;
                nm->lastTimeupdateMs = sm.lastTuMs;
                nm->currentTimeMs.store(static_cast<uint32_t>(std::max(0.0, sm.curSec) * 1000.0));
                if (sm.wasPlaying) {
                    nm->startPlayback(sm.curSec);
                }
            }
        }
        doc_->render(litehtml::pixel_t(layoutWidth_));
        contentHeight_ = static_cast<int>(std::ceil(doc_->height().value()));
        container_->collectStickyItems(doc_);
    } else {
        contentHeight_ = 0;
    }
    if (pageJs_) pageJs_->jctx.liveDoc = doc_;
    if (!findQuery_.empty() && doc_) {
        std::string savedQ = findQuery_;
        int savedIdx = findCurrentIdx_;
        findInPage(savedQ);
        if (savedIdx >= 0 && savedIdx < findMatchCount()) {
            findCurrentIdx_ = savedIdx;
        }
    }
}

void WebEngine::navigate(const std::string& rawUrl, bool addToHistory) {
    std::string url = trimASCII(rawUrl);
    if (url.empty()) return;
    clearTextSelection();
    clearFind();

    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 &&
        url.rfind("about:", 0) != 0 && url.rfind("blob:", 0) != 0) {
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
    if (url.rfind("blob:", 0) == 0) {
        std::vector<uint8_t> bbytes;
        std::string bmime;
        if (!lookupBlobObjectUrl(url, bbytes, bmime)) {
            loadHtml(url, builtinErrorHtml(url, "Blob object URL not found or revoked"), false);
            return;
        }
        std::string lm = toLowerASCII(bmime);
        if (lm.find("html") != std::string::npos || lm.find("svg") != std::string::npos) {
            loadHtml(url, std::string(reinterpret_cast<const char*>(bbytes.data()), bbytes.size()), true);
        } else if (lm.find("image/") == 0) {
            loadHtml(url, "<!DOCTYPE html><html><body style='margin:0;padding:12px;background:#222;text-align:center;'>"
                          "<img src=\"" + escapeHtml(url) + "\"></body></html>", false);
        } else if (lm.empty() || lm.find("text/") == 0 || lm.find("json") != std::string::npos || lm.find("xml") != std::string::npos) {
            std::string txt(reinterpret_cast<const char*>(bbytes.data()), bbytes.size());
            loadHtml(url, "<!DOCTYPE html><html><head><title>Blob Document</title></head>"
                          "<body style='margin:12px;font-family:Monaco,monospace;white-space:pre-wrap;'>" +
                          escapeHtml(txt) + "</body></html>", false);
        } else if (onDownloadFile) {
            onDownloadFile("blob_download.bin", bbytes);
            statusText_ = "Saved Blob (" + std::to_string(bbytes.size()) + " bytes)";
        } else {
            loadHtml(url, "<!DOCTYPE html><html><body><h2>Blob (" + escapeHtml(bmime) + ", " +
                          std::to_string(bbytes.size()) + " bytes)</h2></body></html>", false);
        }
        return;
    }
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
    if (url == "about:console" || url.rfind("about:console?", 0) == 0) {
        std::string clr = extractQueryParam(url, {"clear"});
        if (clr == "1") clearConsole();
        std::string evalExpr = extractQueryParam(url, {"eval"});
        if (!evalExpr.empty()) evalConsole(evalExpr);
        std::string html = builtinConsoleHtml();
        // Load without wiping console entries!
        auto savedEntries = consoleEntries_;
        auto savedLog = jsConsole_;
        loadHtml("about:console", html, false);
        consoleEntries_ = std::move(savedEntries);
        jsConsole_ = std::move(savedLog);
        return;
    }
    if (url.rfind("about:", 0) == 0) {
        loadHtml(url, "<html><head><title>" + escapeHtml(url) + "</title></head><body>"
                      "<h1>" + escapeHtml(url) + "</h1><p><a href=\"about:home\">Home</a></p></body></html>", false);
        return;
    }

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
#else
    fetchThread_ = std::thread([this, url]() {
        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = HttpClient::get(url, 15);
        int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchDurationMs_ = durMs;
        fetchReady_ = true;
        loading_.store(false);
    });
#endif
}

void WebEngine::navigatePost(const std::string& rawUrl, const std::string& formBody, bool addToHistory) {
    std::string url = trimASCII(rawUrl);
    if (url.empty()) return;
    clearTextSelection();
    clearFind();

    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 && url.rfind("about:", 0) != 0) {
        url = "https://" + url;
    }

    lastPostBody_ = formBody;
    lastPostContentType_ = "application/x-www-form-urlencoded";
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
        fetchPostContentType_ = lastPostContentType_;
        fetchIsPost_ = true;
    }
    loading_.store(true);
    statusText_ = "Posting to " + url + "...";

#if defined(MACWEB_NO_THREADS)
#else
    std::string ct = lastPostContentType_;
    fetchThread_ = std::thread([this, url, formBody, ct]() {
        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = HttpClient::request("POST", url, formBody, ct, {}, 30);
        int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchDurationMs_ = durMs;
        fetchReady_ = true;
        loading_.store(false);
    });
#endif
}

void WebEngine::navigatePostMultipart(const std::string& rawUrl,
                                      const std::vector<std::pair<std::string, std::string>>& fields,
                                      bool addToHistory) {
    std::string url = trimASCII(rawUrl);
    if (url.empty()) return;
    clearTextSelection();
    clearFind();

    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 && url.rfind("about:", 0) != 0) {
        url = "https://" + url;
    }

    std::string boundary;
    std::string mpBody = HttpClient::buildMultipartFormData(fields, boundary);
    lastPostBody_ = mpBody;
    lastPostContentType_ = "multipart/form-data; boundary=" + boundary;

    if (addToHistory) {
        if (historyIdx_ + 1 < static_cast<int>(history_.size())) {
            history_.resize(static_cast<size_t>(historyIdx_ + 1));
        }
        history_.push_back(url);
        historyIdx_ = static_cast<int>(history_.size()) - 1;
    }

    currentUrl_ = url;
    if (url.rfind("about:", 0) == 0) {
        loadHtml(url, "<html><head><title>POST Multipart " + escapeHtml(url) + "</title></head><body>"
                      "<h1>POST Multipart " + escapeHtml(url) + "</h1><pre>" + escapeHtml(mpBody) + "</pre></body></html>", false);
        return;
    }

    joinFetchThread();
    {
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchReady_ = false;
        fetchRequestedUrl_ = url;
        fetchPostBody_ = mpBody;
        fetchPostContentType_ = lastPostContentType_;
        fetchIsPost_ = true;
    }
    loading_.store(true);
    statusText_ = "Uploading to " + url + "...";

#if defined(MACWEB_NO_THREADS)
#else
    std::string ct = lastPostContentType_;
    fetchThread_ = std::thread([this, url, mpBody, ct]() {
        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = HttpClient::request("POST", url, mpBody, ct, {}, 30);
        int durMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        fetchResult_ = std::move(resp);
        fetchDurationMs_ = durMs;
        fetchReady_ = true;
        loading_.store(false);
    });
#endif
}

bool WebEngine::poll() {
    bool updated = false;

#if defined(MACWEB_NO_THREADS)
    if (loading_.load() && !fetchReady_) {
        auto t0 = std::chrono::steady_clock::now();
        fetchResult_ = fetchIsPost_
            ? HttpClient::request("POST", fetchRequestedUrl_, fetchPostBody_, fetchPostContentType_, {}, 30)
            : HttpClient::get(fetchRequestedUrl_, 15);
        fetchDurationMs_ = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
        fetchReady_ = true;
        loading_.store(false);
    } else if (!imgQueue_.empty()) {
        processOneImageJobSync();
    }
#endif

    // Check if any playing <video>/<audio> produced a new frame & dispatch HTMLMediaElement timeupdate/ended JS events!
    std::vector<std::pair<std::string, std::string>> mediaJsEvents;
    for (const auto& wp : container_->mediaElements) {
        if (auto m = wp.lock()) {
            if (m->tickBuiltinPlayback()) updated = true;
            if (m->frameDirty.exchange(false)) updated = true;
            const char* mid = m->get_attr("id");
            if (mid && *mid) {
                uint32_t curMs = m->currentTimeMs.load();
                if (m->playing.load() && (curMs >= m->lastTimeupdateMs + 40u || (m->lastTimeupdateMs == 0 && curMs > 0))) {
                    m->lastTimeupdateMs = curMs;
                    mediaJsEvents.push_back({mid, "timeupdate"});
                }
                if (m->ended.load() && !m->endedDispatchedForJs) {
                    m->endedDispatchedForJs = true;
                    mediaJsEvents.push_back({mid, "ended"});
                }
            }
        }
    }
    if (jsEnabled_ && !mediaJsEvents.empty()) {
        for (const auto& ev : mediaJsEvents) {
            dispatchJsElementEvent(ev.first, "", ev.second);
        }
    }

    // Advance any multi-frame Animated GIFs in image cache whose frame delay elapsed!
    {
        auto now = std::chrono::steady_clock::now();
        sync::lock_guard<sync::mutex> lk(container_->imgMutex);
        for (auto& kv : container_->imgCache) {
            auto& im = kv.second;
            if (!im || !im->ready || im->animFrames.size() <= 1) continue;
            if (now >= im->nextAnimSwap) {
                im->currentAnimFrame = (im->currentAnimFrame + 1) % im->animFrames.size();
                im->rgba = im->animFrames[im->currentAnimFrame].rgba;
                im->nextAnimSwap = now + std::chrono::milliseconds(im->animFrames[im->currentAnimFrame].delayMs);
                // Evict stale resized copies for this animated GIF URL
                std::string pfx = kv.first + "#";
                for (auto sit = container_->sizedImgCache.begin(); sit != container_->sizedImgCache.end(); ) {
                    if (sit->first.rfind(pfx, 0) == 0) {
                        if (sit->second) {
                            size_t b = sit->second->rgba.size();
                            container_->sizedImgBytes = (container_->sizedImgBytes > b) ? (container_->sizedImgBytes - b) : 0;
                        }
                        sit = container_->sizedImgCache.erase(sit);
                    } else {
                        ++sit;
                    }
                }
                updated = true;
            }
        }
    }

    // Smoothly interpolate active CSS transitions at 60 Hz & dispatch 'transitionend' when complete!
    if (jsEnabled_ && pageJs_ && pageJs_->ctx && pageJs_->rt && !pageJs_->activeTransitions.empty()) {
        auto now = std::chrono::steady_clock::now();
        bool anyFinishedSoon = false;
        for (const auto& tr : pageJs_->activeTransitions) {
            auto elMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - tr.startTime).count() - tr.delayMs;
            if (elMs >= tr.durationMs) { anyFinishedSoon = true; break; }
        }
        if (anyFinishedSoon ||
            std::chrono::duration_cast<std::chrono::milliseconds>(now - pageJs_->lastTransitionTick).count() >= 15) {
            pageJs_->lastTransitionTick = now;
            struct FinishedTr { std::string elId; std::string prop; double elapsedSec; };
            std::vector<FinishedTr> finished;
            bool htmlPatched = false;

            for (auto it = pageJs_->activeTransitions.begin(); it != pageJs_->activeTransitions.end(); ) {
                auto& tr = *it;
                double elMs = static_cast<double>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - tr.startTime).count() - tr.delayMs);
                double t = (elMs <= 0.0) ? 0.0 : std::clamp(elMs / static_cast<double>(tr.durationMs), 0.0, 1.0);
                double u = tr.linear ? t
                                     : (t < 0.5 ? (2.0 * t * t) : (1.0 - std::pow(-2.0 * t + 2.0, 2.0) * 0.5));
                std::string curVal = (t >= 1.0) ? tr.finalRawValue : formatInterpolatedTransition(tr, u);
                if (curVal != tr.lastAppliedValue || t >= 1.0) {
                    tr.lastAppliedValue = curVal;
                    size_t oStart = 0, oEnd = 0, cStart = std::string::npos;
                    std::string tn;
                    if (findTagRangeById(currentHtml_, tr.elId, oStart, oEnd, cStart, tn)) {
                        std::string origOpen = currentHtml_.substr(oStart, oEnd - oStart + 1);
                        svg::SvgAttrMap a = svg::parseTagAttrs(origOpen.substr(1, origOpen.size() - 2));
                        auto smap = parseInlineStyleMap(a.get("style"));
                        bool f = false;
                        for (auto& kv : smap) {
                            if (kv.first == tr.prop) { kv.second = curVal; f = true; break; }
                        }
                        if (!f) smap.push_back({tr.prop, curVal});
                        std::string newOpen = origOpen;
                        replaceOrInsertTagAttr(newOpen, "style", serializeInlineStyleMap(smap));
                        if (newOpen != origOpen) {
                            currentHtml_.replace(oStart, oEnd - oStart + 1, newOpen);
                            htmlPatched = true;
                        }
                    }
                }
                if (t >= 1.0) {
                    finished.push_back({tr.elId, tr.prop, static_cast<double>(tr.durationMs) / 1000.0});
                    it = pageJs_->activeTransitions.erase(it);
                } else {
                    ++it;
                }
            }
            if (htmlPatched && doc_) {
                int prevScroll = scrollY_;
                rebuildDocument(layoutWidth_);
                scrollTo(prevScroll);
                updated = true;
            }
            if (!finished.empty() && pageJs_ && pageJs_->ctx && pageJs_->rt) {
                JSContext* ctx = pageJs_->ctx;
                pageJs_->jctx.liveDoc = doc_;
                pageJs_->jctx.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
                JSValue glob = JS_GetGlobalObject(ctx);
                JSValue docObj = JS_GetPropertyStr(ctx, glob, "document");
                JSValue byId = JS_GetPropertyStr(ctx, docObj, "__elementsById");
                for (const auto& fin : finished) {
                    JSValue el = JS_IsObject(byId) ? JS_GetPropertyStr(ctx, byId, fin.elId.c_str()) : JS_UNDEFINED;
                    if (JS_IsObject(el)) {
                        JS_SetPropertyStr(ctx, glob, "__macweb_ev_el", JS_DupValue(ctx, el));
                        char evJs[384];
                        std::snprintf(evJs, sizeof(evJs),
                            "(function(){var el=__macweb_ev_el;if(!el||typeof el.dispatchEvent!=='function')return;"
                            "var ev=new Event('transitionend',{bubbles:true,cancelable:false});"
                            "ev.propertyName='%s';ev.elapsedTime=%.4f;el.dispatchEvent(ev);})();",
                            fin.prop.c_str(), fin.elapsedSec);
                        JSValue r = JS_Eval(ctx, evJs, std::strlen(evJs), "<transitionend>", JS_EVAL_TYPE_GLOBAL);
                        JS_FreeValue(ctx, r);
                    }
                    JS_FreeValue(ctx, el);
                }
                JS_FreeValue(ctx, byId);
                JS_FreeValue(ctx, docObj);
                JS_FreeValue(ctx, glob);
                drainJsJobs(pageJs_->rt, pageJs_->jctx);
                if (syncJsDomMutationsToHtml() && doc_) {
                    int prevScroll = scrollY_;
                    rebuildDocument(layoutWidth_);
                    scrollTo(prevScroll);
                }
                updated = true;
            }
        }
    }

    // Pump live QuickJS requestAnimationFrame() callbacks at ~60 Hz when scheduled!
    if (jsEnabled_ && pageJs_ && pageJs_->ctx && pageJs_->rt && doc_) {
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - pageJs_->lastRafPump).count() >= 15) {
            JSContext* ctx = pageJs_->ctx;
            JSValue glob = JS_GetGlobalObject(ctx);
            JSValue hasFn = JS_GetPropertyStr(ctx, glob, "__macweb_has_raf");
            bool hasRaf = false;
            if (JS_IsFunction(ctx, hasFn)) {
                JSValue r = JS_Call(ctx, hasFn, glob, 0, nullptr);
                hasRaf = JS_ToBool(ctx, r) > 0;
                JS_FreeValue(ctx, r);
            }
            JS_FreeValue(ctx, hasFn);
            if (hasRaf) {
                pageJs_->lastRafPump = now;
                pageJs_->jctx.liveDoc = doc_;
                pageJs_->jctx.deadline = now + std::chrono::milliseconds(40);
                JSValue pumpFn = JS_GetPropertyStr(ctx, glob, "__macweb_pump_raf");
                if (JS_IsFunction(ctx, pumpFn)) {
                    JSValue pr = JS_Call(ctx, pumpFn, glob, 0, nullptr);
                    JS_FreeValue(ctx, pr);
                }
                JS_FreeValue(ctx, pumpFn);
                drainJsJobs(pageJs_->rt, pageJs_->jctx);
                bool canvasOnly = pageJs_->jctx.canvasDirty;
                std::string prevHtml = currentHtml_;
                bool mutated = syncJsDomMutationsToHtml();
                if (mutated) {
                    if (currentHtml_ != prevHtml) {
                        int prevScroll = scrollY_;
                        rebuildDocument(layoutWidth_);
                        scrollTo(prevScroll);
                    }
                    updated = true;
                } else if (canvasOnly) {
                    updated = true;
                }
            }
            JS_FreeValue(ctx, glob);
        }
    }

    // Reflow cleanly when newly fetched background images finish decoding!
    if (imagesDirty_.exchange(false) && doc_) {
        int prevScroll = scrollY_;
        doc_->invalidate_layout_cache();
        doc_->render(litehtml::pixel_t(layoutWidth_));
        contentHeight_ = static_cast<int>(std::ceil(doc_->height().value()));
        container_->collectStickyItems(doc_);
        scrollTo(prevScroll);
        updated = true;
    }

    HttpResponse resp;
    std::string reqUrl;
    bool wasPost = false;
    int durMs = 0;
    {
        sync::lock_guard<sync::mutex> lk(fetchMutex_);
        if (!fetchReady_) return updated;
        fetchReady_ = false;
        resp = std::move(fetchResult_);
        reqUrl = fetchRequestedUrl_;
        wasPost = fetchIsPost_;
        durMs = fetchDurationMs_;
    }

    recordNetworkFromResponse(wasPost ? "POST" : "GET", reqUrl, resp, durMs);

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

    loadHtml(effUrl, HttpClient::decodeHtmlToUtf8(resp.body, resp.contentType), true);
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
    if (doc_) {
        container_->updateStickyPositions(scrollY_, container_->clientRect.height());
    }
}

namespace {

static size_t utf8NextChar(const std::string& s, size_t pos) {
    if (pos >= s.size()) return s.size();
    unsigned char c = static_cast<unsigned char>(s[pos]);
    size_t step = 1;
    if ((c & 0xE0) == 0xC0) step = 2;
    else if ((c & 0xF0) == 0xE0) step = 3;
    else if ((c & 0xF8) == 0xF0) step = 4;
    return std::min(s.size(), pos + step);
}

static size_t utf8PrevChar(const std::string& s, size_t pos) {
    if (pos == 0) return 0;
    size_t p = std::min(pos, s.size()) - 1;
    while (p > 0 && (static_cast<unsigned char>(s[p]) & 0xC0) == 0x80) --p;
    return p;
}

static bool isWordByte(unsigned char c) {
    return std::isalnum(c) != 0 || c == '_' || c == '\'' || c >= 0x80;
}

static float measureTextRunPrefix(const QuickDrawHtmlContainer::RenderedTextRun& run, size_t byteLen) {
    if (byteLen == 0) return 0.0f;
    if (byteLen >= run.text.size()) return run.width;
    if (run.useTrueType) {
        return TrueTypeFonts::instance().measureText(run.ttSpec, run.text.data(), byteLen);
    }
    return static_cast<float>(BitmapFonts::stringWidth(run.bmpFontId, run.text.substr(0, byteLen), run.bmpStyle));
}

static size_t hitTestCharInRun(const QuickDrawHtmlContainer::RenderedTextRun& run, float docX) {
    if (run.text.empty() || docX <= run.docX) return 0;
    if (docX >= run.docX + run.width) return run.text.size();
    float relX = docX - run.docX;
    size_t cur = 0;
    float prevX = 0.0f;
    while (cur < run.text.size()) {
        size_t next = utf8NextChar(run.text, cur);
        float nextX = measureTextRunPrefix(run, next);
        if (relX < (prevX + nextX) * 0.5f) return cur;
        prevX = nextX;
        cur = next;
    }
    return run.text.size();
}

static void sortAndGroupTextRuns(std::vector<QuickDrawHtmlContainer::RenderedTextRun>& runs) {
    if (runs.empty()) return;
    std::stable_sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) {
        if (a.docY != b.docY) return a.docY < b.docY;
        return a.docX < b.docX;
    });
    int grp = 0;
    float curTop = runs[0].docY;
    float curH = runs[0].height;
    runs[0].lineGroup = 0;
    for (size_t i = 1; i < runs.size(); ++i) {
        float tol = std::max(4.0f, std::min(curH, runs[i].height) * 0.48f);
        if (runs[i].docY - curTop > tol) {
            ++grp;
            curTop = runs[i].docY;
            curH = runs[i].height;
        } else {
            curH = std::max(curH, runs[i].height);
        }
        runs[i].lineGroup = grp;
    }
    std::stable_sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) {
        if (a.lineGroup != b.lineGroup) return a.lineGroup < b.lineGroup;
        return a.docX < b.docX;
    });
}

static bool hitTestTextPosition(const std::vector<QuickDrawHtmlContainer::RenderedTextRun>& runs,
                                float docX, float docY,
                                size_t& outRunIdx, size_t& outCharIdx,
                                bool requireNearRun = false) {
    if (runs.empty()) return false;
    // 1. Direct bounding-box hit on a run
    for (size_t i = 0; i < runs.size(); ++i) {
        const auto& r = runs[i];
        if (docY >= r.docY - 2.0f && docY <= r.docY + r.height + 2.0f &&
            docX >= r.docX - 3.0f && docX <= r.docX + r.width + 3.0f) {
            outRunIdx = i;
            outCharIdx = hitTestCharInRun(r, docX);
            return true;
        }
    }
    // 2. Find closest visual line vertically, then nearest horizontal position on that line
    size_t bestIdx = 0;
    float bestVertDist = 1e9f;
    float bestHorizDist = 1e9f;
    for (size_t i = 0; i < runs.size(); ++i) {
        const auto& r = runs[i];
        float vyDist = 0.0f;
        if (docY < r.docY) vyDist = r.docY - docY;
        else if (docY > r.docY + r.height) vyDist = docY - (r.docY + r.height);
        float vxDist = 0.0f;
        if (docX < r.docX) vxDist = r.docX - docX;
        else if (docX > r.docX + r.width) vxDist = docX - (r.docX + r.width);

        if (vyDist + 2.0f < bestVertDist ||
            (std::fabs(vyDist - bestVertDist) <= 2.0f && vxDist < bestHorizDist)) {
            bestVertDist = vyDist;
            bestHorizDist = vxDist;
            bestIdx = i;
        }
    }
    if (requireNearRun && (bestVertDist > 16.0f || bestHorizDist > 48.0f)) {
        return false;
    }
    outRunIdx = bestIdx;
    outCharIdx = hitTestCharInRun(runs[bestIdx], docX);
    return true;
}

static std::string extractVisibleDocumentText(const std::shared_ptr<litehtml::document>& doc, bool hideNoscript) {
    if (!doc || !doc->root()) return {};
    auto body = doc->root()->select_one("body");
    auto root = body ? body : doc->root();
    std::string out;
    bool needSpace = false;
    bool needNewline = false;

    auto isBlockTag = [](const std::string& t) {
        return t == "p" || t == "div" || t == "h1" || t == "h2" || t == "h3" || t == "h4" ||
               t == "h5" || t == "h6" || t == "li" || t == "tr" || t == "blockquote" ||
               t == "pre" || t == "section" || t == "article" || t == "header" || t == "footer" ||
               t == "main" || t == "nav" || t == "aside" || t == "hr" || t == "br" || t == "dialog";
    };

    std::function<void(const std::shared_ptr<litehtml::element>&, int)> walk;
    walk = [&](const std::shared_ptr<litehtml::element>& el, int depth) {
        if (!el || depth > 48 || out.size() > 131072) return;
        if (el->is_text()) {
            std::string t;
            el->get_text(t);
            std::string clean;
            clean.reserve(t.size());
            bool prevSp = false;
            for (unsigned char ch : t) {
                if (std::isspace(ch)) {
                    if (!prevSp) { clean.push_back(' '); prevSp = true; }
                } else {
                    clean.push_back(static_cast<char>(ch));
                    prevSp = false;
                }
            }
            std::string trimmed = trimASCII(clean);
            if (!trimmed.empty()) {
                auto tt = el->css().get_text_transform();
                if (tt != litehtml::text_transform_none && doc->container()) {
                    doc->container()->transform_text(trimmed, tt);
                }
                if (needNewline && !out.empty()) {
                    if (out.back() != '\n') out.push_back('\n');
                } else if (needSpace && !out.empty() && out.back() != ' ' && out.back() != '\n') {
                    out.push_back(' ');
                }
                needNewline = false;
                needSpace = false;
                out += trimmed;
                if (!clean.empty() && clean.back() == ' ') needSpace = true;
            } else if (!clean.empty()) {
                needSpace = true;
            }
            return;
        }
        const char* tn = el->get_tagName();
        std::string low = tn ? toLowerASCII(tn) : "";
        if (low == "script" || low == "style" || low == "template" || low == "head" ||
            low == "meta" || low == "link" || (hideNoscript && low == "noscript")) {
            return;
        }
        if (el->css().get_display() == litehtml::display_none ||
            el->css().get_visibility() != litehtml::visibility_visible) {
            return;
        }
        bool blk = isBlockTag(low);
        if (blk && !out.empty()) needNewline = true;
        if (low == "br") { needNewline = true; return; }
        auto* tag = dynamic_cast<litehtml::html_tag*>(el.get());
        if (tag) {
            for (const auto& ch : tag->children()) {
                walk(ch, depth + 1);
            }
        }
        if (blk && !out.empty()) needNewline = true;
    };
    walk(root, 0);
    return trimASCII(out);
}

} // namespace

void WebEngine::render(const MacRect& viewport, bool drawScrollbar) {
    int sbW = drawScrollbar ? 16 : 0;
    MacRect contentVp = {viewport.top, viewport.left, viewport.bottom,
                         static_cast<int16_t>(std::max<int>(viewport.left + 40, viewport.right - sbW))};
    int vw = std::max(100, contentVp.width());
    int vh = std::max(1, contentVp.height());
    selLastContentW_ = vw;
    selLastViewportH_ = vh;
    bool heightChanged = (std::abs(vh - container_->clientRect.height()) > 4);
    container_->clientRect = {0, 0, static_cast<int16_t>(vh), static_cast<int16_t>(vw)};

    if (!doc_ || std::abs(vw - layoutWidth_) > 4) {
        rebuildDocument(vw);
    } else if (heightChanged && doc_) {
        doc_->media_changed();
        doc_->render(litehtml::pixel_t(layoutWidth_));
        contentHeight_ = static_cast<int>(std::ceil(doc_->height().value()));
        container_->collectStickyItems(doc_);
    }

    GrafState saved = qd_.state();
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
    if (qd_.colorMode()) qd_.fillRectRGB(contentVp, {255, 255, 255});
    else qd_.fillRect(contentVp, QuickDraw::PAT_WHITE);

    if (doc_) {
        // Draw with viewport-anchored origin so `position: fixed` stays locked to (0,0)
        // while normal-flow elements scroll by `-scrollY_` and `position: sticky` clamps cleanly!
        container_->originOffsetX = contentVp.left;
        container_->originOffsetY = contentVp.top;
        container_->currentScrollY = scrollY_;
        container_->modalBackdropDrawn = false;
        container_->textRuns.clear();
        container_->opacityStack.clear();
        container_->transformStack.clear();
        container_->maskStack.clear();
        container_->filterStack.clear();
        container_->clipPathStack.clear();
        container_->updateStickyPositions(scrollY_, vh);

        litehtml::position clipPos(0_px, 0_px, litehtml::pixel_t(vw), litehtml::pixel_t(vh));
        doc_->draw(0, 0_px, litehtml::pixel_t(-scrollY_), &clipPos);
        sortAndGroupTextRuns(container_->textRuns);

        // Render Find-in-Page highlights (soft yellow #FFF176 for all matches, bright orange #FF9800 for active match!)
        if (!container_->findMatches.empty()) {
            int clipX0 = std::max<int>(0, clip.left);
            int clipY0 = std::max<int>(0, clip.top);
            int clipX1 = std::min<int>(qd_.screenWidth(), clip.right);
            int clipY1 = std::min<int>(qd_.screenHeight(), clip.bottom);
            const int sw = qd_.screenWidth();
            const uint8_t* cfb = qd_.colorFramebuffer();
            for (size_t mi = 0; mi < container_->findMatches.size(); ++mi) {
                bool isActive = (static_cast<int>(mi) == findCurrentIdx_);
                const uint32_t hr = isActive ? 255u : 255u;
                const uint32_t hg = isActive ? 152u : 241u;
                const uint32_t hb = isActive ? 0u   : 118u;
                for (const auto& fr : container_->findMatches[mi].rects) {
                    float vpY = fr.docY - static_cast<float>(scrollY_);
                    if (vpY + fr.height < 0.0f || vpY > static_cast<float>(vh)) continue;
                    int gx0 = std::max(clipX0, saved.origin.h + contentVp.left + static_cast<int>(std::floor(fr.docX)));
                    int gx1 = std::min(clipX1, saved.origin.h + contentVp.left + static_cast<int>(std::ceil(fr.docX + fr.width)));
                    int gy0 = std::max(clipY0, saved.origin.v + contentVp.top + static_cast<int>(std::floor(vpY)));
                    int gy1 = std::min(clipY1, saved.origin.v + contentVp.top + static_cast<int>(std::ceil(vpY + fr.height)));
                    if (gx0 >= gx1 || gy0 >= gy1) continue;
                    if (qd_.colorMode()) {
                        for (int gy = gy0; gy < gy1; ++gy) {
                            const uint8_t* row = cfb + static_cast<size_t>(gy * sw) * 3;
                            for (int gx = gx0; gx < gx1; ++gx) {
                                const uint8_t* p = row + static_cast<size_t>(gx) * 3;
                                qd_.setPixelRGBGlobal(gx, gy, {
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * hr + 127u) / 255u),
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * hg + 127u) / 255u),
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * hb + 127u) / 255u)
                                });
                            }
                        }
                        if (isActive) {
                            RGBColor bcol{230, 81, 0};
                            for (int gx = gx0; gx < gx1; ++gx) {
                                qd_.setPixelRGBGlobal(gx, gy0, bcol);
                                qd_.setPixelRGBGlobal(gx, gy1 - 1, bcol);
                            }
                            for (int gy = gy0; gy < gy1; ++gy) {
                                qd_.setPixelRGBGlobal(gx0, gy, bcol);
                                qd_.setPixelRGBGlobal(gx1 - 1, gy, bcol);
                            }
                        }
                    } else {
                        for (int gy = gy0; gy < gy1; ++gy) {
                            for (int gx = gx0; gx < gx1; ++gx) {
                                qd_.setPixelGlobal(gx, gy, !qd_.getPixelGlobal(gx, gy));
                            }
                        }
                        if (isActive) {
                            for (int gx = gx0; gx < gx1; ++gx) {
                                qd_.setPixelGlobal(gx, gy0, true);
                                qd_.setPixelGlobal(gx, gy1 - 1, true);
                            }
                            for (int gy = gy0; gy < gy1; ++gy) {
                                qd_.setPixelGlobal(gx0, gy, true);
                                qd_.setPixelGlobal(gx1 - 1, gy, true);
                            }
                        }
                    }
                }
            }
        }

        // Render soft blue Mac OS 7.5.5 selection highlight ({176, 210, 255}) in color mode
        // or crisp XOR invert in 1-bit monochrome mode!
        if ((hasSelection_ || container_->selectAllActive) && !container_->textRuns.empty()) {
            const auto& runs = container_->textRuns;
            size_t r0 = 0, c0 = 0, r1 = runs.size() - 1, c1 = runs.back().text.size();
            bool validRange = true;
            if (!container_->selectAllActive) {
                size_t ar = selAnchorRun_, ac = selAnchorChar_;
                size_t fr = selFocusRun_, fc = selFocusChar_;
                if (container_->selScrollY != scrollY_ && container_->selHasDocCoords) {
                    hitTestTextPosition(runs, container_->selAnchorDocX, container_->selAnchorDocY, ar, ac, false);
                    hitTestTextPosition(runs, container_->selFocusDocX, container_->selFocusDocY, fr, fc, false);
                } else {
                    ar = std::min(ar, runs.size() - 1);
                    fr = std::min(fr, runs.size() - 1);
                    ac = std::min(ac, runs[ar].text.size());
                    fc = std::min(fc, runs[fr].text.size());
                }
                if (ar < fr || (ar == fr && ac <= fc)) {
                    r0 = ar; c0 = ac; r1 = fr; c1 = fc;
                } else {
                    r0 = fr; c0 = fc; r1 = ar; c1 = ac;
                }
                validRange = (r0 != r1 || c0 != c1);
            }
            if (validRange) {
                int clipX0 = std::max<int>(0, clip.left);
                int clipY0 = std::max<int>(0, clip.top);
                int clipX1 = std::min<int>(qd_.screenWidth(), clip.right);
                int clipY1 = std::min<int>(qd_.screenHeight(), clip.bottom);
                const int sw = qd_.screenWidth();
                const uint8_t* cfb = qd_.colorFramebuffer();
                for (size_t i = r0; i <= r1 && i < runs.size(); ++i) {
                    const auto& run = runs[i];
                    size_t sc = (i == r0) ? std::min(c0, run.text.size()) : 0;
                    size_t ec = (i == r1) ? std::min(c1, run.text.size()) : run.text.size();
                    if (ec <= sc) continue;
                    float x0 = measureTextRunPrefix(run, sc);
                    float x1 = measureTextRunPrefix(run, ec);
                    // Bridge normal inter-word spaces on the same visual line into one seamless Mac highlight ribbon
                    if (i < r1 && ec == run.text.size() && i + 1 < runs.size()) {
                        const auto& next = runs[i + 1];
                        float gap = next.vpX - (run.vpX + x1);
                        if (next.lineGroup == run.lineGroup && gap > 0.0f && gap <= std::max(24.0f, run.height * 1.4f)) {
                            x1 = next.vpX - run.vpX;
                        }
                    }
                    int gx0 = std::max(clipX0, saved.origin.h + contentVp.left + static_cast<int>(std::floor(run.vpX + x0)));
                    int gx1 = std::min(clipX1, saved.origin.h + contentVp.left + static_cast<int>(std::ceil(run.vpX + x1)));
                    int gy0 = std::max(clipY0, saved.origin.v + contentVp.top + static_cast<int>(std::floor(run.vpY)));
                    int gy1 = std::min(clipY1, saved.origin.v + contentVp.top + static_cast<int>(std::ceil(run.vpY + run.height)));
                    if (gx0 >= gx1 || gy0 >= gy1) continue;
                    if (qd_.colorMode()) {
                        for (int gy = gy0; gy < gy1; ++gy) {
                            const uint8_t* row = cfb + static_cast<size_t>(gy * sw) * 3;
                            for (int gx = gx0; gx < gx1; ++gx) {
                                const uint8_t* p = row + static_cast<size_t>(gx) * 3;
                                qd_.setPixelRGBGlobal(gx, gy, {
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * 176u + 127u) / 255u),
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * 210u + 127u) / 255u),
                                    static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * 255u + 127u) / 255u)
                                });
                            }
                        }
                    } else {
                        for (int gy = gy0; gy < gy1; ++gy) {
                            for (int gx = gx0; gx < gx1; ++gx) {
                                qd_.setPixelGlobal(gx, gy, !qd_.getPixelGlobal(gx, gy));
                            }
                        }
                    }
                }
            }
        }
    }

    // Draw any open <select> popup dropdown menu on top of the page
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

            int menuW = std::max(static_cast<int>(sel->lastDocPos.width.value()), 96);
            for (const auto& opt : sel->options) {
                int ow = BitmapFonts::stringWidth(FONT_GENEVA, opt.label) + 22;
                if (ow > menuW) menuW = ow;
            }
            menuW = std::min(menuW, std::max(120, vw - 12));
            int menuH = totalRows * kRowH + 4;

            int anchorVx = static_cast<int>(sel->lastDocPos.x.value());
            int anchorVy = static_cast<int>(sel->lastDocPos.y.value()) - scrollY_;
            int menuVx = std::clamp(anchorVx, 2, std::max(2, vw - menuW - 4));
            int menuVy = anchorVy + static_cast<int>(sel->lastDocPos.height.value()) + 1;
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

    // Draw <datalist> autocomplete suggestion dropdown for focused <input list="...">!
    container_->datalistMenuVpRect = {0, 0, 0, 0};
    container_->activeDatalistItems.clear();
    if (auto fc = container_->focusedControl.lock();
        fc && fc->focused && fc->isTextEditable() && !fc->listId.empty() && !container_->datalistDismissed && doc_) {
        auto sugg = fc->datalistSuggestions(doc_);
        if (!sugg.empty()) {
            constexpr int kRowH = 17;
            int total = static_cast<int>(sugg.size());
            int menuW = std::max(static_cast<int>(fc->lastDocPos.width.value()), 140);
            for (const auto& s : sugg) {
                int sw2 = BitmapFonts::stringWidth(FONT_GENEVA, s.label) + 18;
                if (sw2 > menuW) menuW = sw2;
            }
            menuW = std::min(menuW, std::max(140, vw - 12));
            int menuH = total * kRowH + 4;
            int anchorVx = static_cast<int>(fc->lastDocPos.x.value());
            int anchorVy = static_cast<int>(fc->lastDocPos.y.value()) - scrollY_;
            int menuVx = std::clamp(anchorVx, 2, std::max(2, vw - menuW - 4));
            int menuVy = anchorVy + static_cast<int>(fc->lastDocPos.height.value()) + 1;
            if (menuVy + menuH > vh - 2) {
                int aboveVy = anchorVy - menuH - 1;
                menuVy = (aboveVy >= 2) ? aboveVy : std::max(2, vh - menuH - 2);
            }
            container_->datalistMenuVpRect = {
                static_cast<int16_t>(menuVy), static_cast<int16_t>(menuVx),
                static_cast<int16_t>(menuVy + menuH), static_cast<int16_t>(menuVx + menuW)
            };
            container_->activeDatalistItems = sugg;
            MacRect mr = {
                static_cast<int16_t>(contentVp.top + menuVy),
                static_cast<int16_t>(contentVp.left + menuVx),
                static_cast<int16_t>(contentVp.top + menuVy + menuH),
                static_cast<int16_t>(contentVp.left + menuVx + menuW)
            };
            qd_.penNormal();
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
            for (int r = 0; r < total; ++r) {
                bool isSel = (r == container_->datalistSelIdx);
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
                    qd_.setForeColor({24, 30, 44});
                    qd_.state().txMode = srcOr;
                }
                int textY = curY + BitmapFonts::fontAscent(FONT_GENEVA) + 2;
                qd_.drawStringAt(static_cast<int16_t>(mr.left + 6), static_cast<int16_t>(textY), sugg[static_cast<size_t>(r)].label);
                qd_.setForeColor({0, 0, 0});
                qd_.state().txMode = srcOr;
                curY += kRowH;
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

static std::shared_ptr<litehtml::element> findEnclosingForm(
    const std::shared_ptr<litehtml::element>& el,
    const std::shared_ptr<litehtml::document>& doc = nullptr) {
    if (!el) return nullptr;
    if (const char* formId = el->get_attr("form"); formId && *formId && doc && doc->root()) {
        auto byId = doc->root()->select_one(std::string("#") + formId);
        if (byId) {
            const char* tn = byId->get_tagName();
            if (tn && toLowerASCII(tn) == "form") return byId;
        }
    }
    auto cur = el->parent();
    while (cur) {
        const char* tn = cur->get_tagName();
        if (tn && toLowerASCII(tn) == "form") return cur;
        cur = cur->parent();
    }
    return nullptr;
}

bool WebEngine::hasFocusedInput() const {
    if (!container_->openSelect.expired()) return true;
    if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) return true;
    auto fc = container_->focusedControl.lock();
    return fc && fc->focused;
}

void WebEngine::blurFocusedInput() {
    container_->openSelect.reset();
    container_->datalistSelIdx = -1;
    container_->datalistDismissed = false;
    container_->datalistMenuVpRect = {0, 0, 0, 0};
    selectingInput_ = false;
    container_->activeDatalistItems.clear();
    if (auto fc = container_->focusedControl.lock()) {
        fc->focused = false;
        fc->collapseCursor(fc->cursor);
    }
    container_->focusedControl.reset();
    if (auto ed = container_->focusedEditable.lock()) {
        ed->focused = false;
        ed->collapseCursor(ed->cursor);
    }
    container_->focusedEditable.reset();
}

std::string WebEngine::copyFocusedInput() const {
    if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
        return ed->hasSelectionRange() ? ed->selectedSubstr() : ed->text;
    }
    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused || fc->kind == FormControlElement::Kind::Password) return {};
    return fc->hasSelectionRange() ? fc->selectedSubstr() : fc->value;
}

std::string WebEngine::cutFocusedInput() {
    if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
        std::string out;
        if (ed->hasSelectionRange()) {
            size_t s0 = std::min(ed->selStart, ed->text.size());
            size_t s1 = std::min(ed->selEnd, ed->text.size());
            out = ed->text.substr(s0, s1 - s0);
            ed->text.erase(s0, s1 - s0);
            ed->collapseCursor(s0);
        } else {
            out = ed->text;
            ed->text.clear();
            ed->collapseCursor(0);
        }
        ed->edited = true;
        container_->editableTexts[ed->editableIdx] = ed->text;
        return out;
    }
    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused || fc->kind == FormControlElement::Kind::Password) return {};
    std::string out;
    if (fc->hasSelectionRange()) {
        size_t s0 = std::min(fc->selStart, fc->value.size());
        size_t s1 = std::min(fc->selEnd, fc->value.size());
        out = fc->value.substr(s0, s1 - s0);
        fc->value.erase(s0, s1 - s0);
        fc->collapseCursor(s0);
    } else {
        out = fc->value;
        fc->value.clear();
        fc->collapseCursor(0);
    }
    return out;
}

bool WebEngine::pasteIntoFocusedInput(const std::string& text) {
    if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
        ed->ensureTextInitialized();
        std::string clean;
        clean.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(text[i]);
            if (c == '\r') { if (i + 1 < text.size() && text[i + 1] == '\n') ++i; clean.push_back('\n'); }
            else if (c == '\n') clean.push_back('\n');
            else if (c == '\t') clean.push_back(' ');
            else if (c >= 32 && c < 127) clean.push_back(static_cast<char>(c));
        }
        if (clean.empty()) return false;
        size_t s0 = std::min(ed->selStart, ed->text.size());
        size_t s1 = std::min(ed->selEnd, ed->text.size());
        if (s1 > s0) {
            ed->text.erase(s0, s1 - s0);
        } else {
            s0 = std::min(ed->cursor, ed->text.size());
        }
        ed->text.insert(s0, clean);
        ed->collapseCursor(s0 + clean.size());
        ed->edited = true;
        container_->editableTexts[ed->editableIdx] = ed->text;
        return true;
    }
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
    size_t s0 = std::min(fc->selStart, fc->value.size());
    size_t s1 = std::min(fc->selEnd, fc->value.size());
    if (s1 > s0) {
        fc->value.erase(s0, s1 - s0);
    } else {
        s0 = std::min(fc->cursor, fc->value.size());
    }
    fc->value.insert(s0, clean);
    if (fc->maxLengthAttr >= 0 && static_cast<int>(fc->value.size()) > fc->maxLengthAttr) {
        fc->value.resize(static_cast<size_t>(fc->maxLengthAttr));
    }
    fc->collapseCursor(std::min(s0 + clean.size(), fc->value.size()));
    if (jsEnabled_ && pageJs_ && pageJs_->ctx) {
        const char* cid = fc->get_attr("id");
        if (cid && *cid) {
            JSValue glob = JS_GetGlobalObject(pageJs_->ctx);
            JSValue docObj = JS_GetPropertyStr(pageJs_->ctx, glob, "document");
            JSValue byId = JS_GetPropertyStr(pageJs_->ctx, docObj, "__elementsById");
            JSValue jsEl = JS_GetPropertyStr(pageJs_->ctx, byId, cid);
            if (JS_IsObject(jsEl)) {
                JS_SetPropertyStr(pageJs_->ctx, jsEl, "value", JS_NewString(pageJs_->ctx, fc->value.c_str()));
                JS_SetPropertyStr(pageJs_->ctx, jsEl, "__dirtyValue", JS_NewBool(pageJs_->ctx, 0));
            }
            JS_FreeValue(pageJs_->ctx, jsEl);
            JS_FreeValue(pageJs_->ctx, byId);
            JS_FreeValue(pageJs_->ctx, docObj);
            JS_FreeValue(pageJs_->ctx, glob);
        }
    }
    return true;
}

bool WebEngine::handleKeyDown(uint8_t ascii, bool shift, bool cmd) {
    if (auto sel = container_->openSelect.lock()) {
        sel->ensureSelectOptions();
        int total = static_cast<int>(sel->options.size());
        if (ascii == 27) {
            container_->openSelect.reset();
            return true;
        }
        if (ascii == 30 && total > 0) {
            sel->selectedIdx = std::max(0, sel->selectedIdx - 1);
            sel->value = sel->options[sel->selectedIdx].value;
            if (sel->selectedIdx < container_->openSelectScroll) {
                container_->openSelectScroll = sel->selectedIdx;
            }
            return true;
        }
        if (ascii == 31 && total > 0) {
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
            const char* sid = sel->get_attr("id");
            std::string js = onchange ? onchange : "";
            std::string idStr = sid ? sid : "";
            container_->openSelect.reset();
            if (jsEnabled_ && (!js.empty() || !idStr.empty())) {
                dispatchJsElementEvent(idStr, js, "change", val, idx);
            }
            return true;
        }
        return true;
    }

    // Handle focused contenteditable="true" inline editing
    if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
        ed->ensureTextInitialized();
        if (cmd && (ascii == 'a' || ascii == 'A')) {
            ed->selectAll();
            return true;
        }
        if (ascii == 27) {
            blurFocusedInput();
            return true;
        }
        std::string prevText = ed->text;
        bool handled = widgetFw_->handleTextKeyEx(ed->text, ed->selAnchor, ed->selStart, ed->selEnd, ascii, shift, true);
        if (handled) {
            ed->cursor = (ed->selAnchor == ed->selStart) ? ed->selEnd : ed->selStart;
            if (ed->text != prevText) {
                ed->edited = true;
                container_->editableTexts[ed->editableIdx] = ed->text;
                const char* eid = ed->get_attr("id");
                const char* oin = ed->get_attr("oninput");
                if (jsEnabled_ && pageJs_ && pageJs_->ctx && eid && *eid) {
                    JSValue glob = JS_GetGlobalObject(pageJs_->ctx);
                    JSValue docObj = JS_GetPropertyStr(pageJs_->ctx, glob, "document");
                    JSValue byId = JS_GetPropertyStr(pageJs_->ctx, docObj, "__elementsById");
                    JSValue jsEl = JS_GetPropertyStr(pageJs_->ctx, byId, eid);
                    if (JS_IsObject(jsEl)) {
                        JS_SetPropertyStr(pageJs_->ctx, jsEl, "textContent", JS_NewString(pageJs_->ctx, ed->text.c_str()));
                        JS_SetPropertyStr(pageJs_->ctx, jsEl, "__dirtyText", JS_NewBool(pageJs_->ctx, 0));
                    }
                    JS_FreeValue(pageJs_->ctx, jsEl);
                    JS_FreeValue(pageJs_->ctx, byId);
                    JS_FreeValue(pageJs_->ctx, docObj);
                    JS_FreeValue(pageJs_->ctx, glob);
                }
                if (jsEnabled_ && ((eid && *eid) || (oin && *oin))) {
                    dispatchJsElementEvent(eid ? eid : "", oin ? oin : "", "input", ed->text);
                }
            }
        }
        return handled;
    }

    auto fc = container_->focusedControl.lock();
    if (!fc || !fc->focused) return false;

    if (cmd && (ascii == 'a' || ascii == 'A')) {
        fc->selectAll();
        return true;
    }

    // Handle <datalist> keyboard navigation (Up/Down/Enter/Esc) on focused <input list="...">
    if (!fc->listId.empty() && !container_->datalistDismissed) {
        if (container_->activeDatalistItems.empty() && doc_) {
            container_->activeDatalistItems = fc->datalistSuggestions(doc_);
        }
        int dcnt = static_cast<int>(container_->activeDatalistItems.size());
        if (dcnt > 0) {
            if (ascii == 31) {
                container_->datalistSelIdx = (container_->datalistSelIdx + 1) % dcnt;
                return true;
            }
            if (ascii == 30) {
                container_->datalistSelIdx = (container_->datalistSelIdx <= 0) ? (dcnt - 1) : (container_->datalistSelIdx - 1);
                return true;
            }
            if ((ascii == '\r' || ascii == '\n') && container_->datalistSelIdx >= 0 && container_->datalistSelIdx < dcnt) {
                fc->value = container_->activeDatalistItems[static_cast<size_t>(container_->datalistSelIdx)].value;
                fc->collapseCursor(fc->value.size());
                container_->datalistDismissed = true;
                container_->datalistSelIdx = -1;
                const char* cid = fc->get_attr("id");
                const char* oin = fc->get_attr("oninput");
                const char* och = fc->get_attr("onchange");
                if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                    dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", fc->value);
                    dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", fc->value);
                }
                return true;
            }
            if (ascii == 27) {
                container_->datalistDismissed = true;
                container_->datalistSelIdx = -1;
                return true;
            }
        }
    }

    if (ascii == 27) {
        blurFocusedInput();
        return true;
    }
    if (ascii == 9) {
        std::vector<std::shared_ptr<FormControlElement>> editables;
        for (const auto& wp : container_->formControls) {
            auto c = wp.lock();
            if (c && c->isTextEditable()) editables.push_back(c);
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
            editables[next]->collapseCursor(editables[next]->value.size());
            container_->focusedControl = editables[next];
        }
        return true;
    }
    // Up/Down arrow stepping on HTML5 <input type="number">!
    if (fc->kind == FormControlElement::Kind::Number && (ascii == 30 || ascii == 31)) {
        if (fc->stepNumber(ascii == 30 ? +1 : -1)) {
            const char* cid = fc->get_attr("id");
            const char* oin = fc->get_attr("oninput");
            const char* och = fc->get_attr("onchange");
            if (jsEnabled_ && pageJs_ && pageJs_->ctx && cid && *cid) {
                JSValue glob = JS_GetGlobalObject(pageJs_->ctx);
                JSValue docObj = JS_GetPropertyStr(pageJs_->ctx, glob, "document");
                JSValue byId = JS_GetPropertyStr(pageJs_->ctx, docObj, "__elementsById");
                JSValue jsEl = JS_GetPropertyStr(pageJs_->ctx, byId, cid);
                if (JS_IsObject(jsEl)) {
                    JS_SetPropertyStr(pageJs_->ctx, jsEl, "value", JS_NewString(pageJs_->ctx, fc->value.c_str()));
                    JS_SetPropertyStr(pageJs_->ctx, jsEl, "__dirtyValue", JS_NewBool(pageJs_->ctx, 0));
                }
                JS_FreeValue(pageJs_->ctx, jsEl);
                JS_FreeValue(pageJs_->ctx, byId);
                JS_FreeValue(pageJs_->ctx, docObj);
                JS_FreeValue(pageJs_->ctx, glob);
            }
            if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", fc->value);
                dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", fc->value);
            }
        }
        return true;
    }

    bool isTextareaTag = (fc->tagName() == "textarea");
    bool singleRowSearchTextarea = fc->isSingleRowTextarea();
    bool multiline = (fc->kind == FormControlElement::Kind::Textarea) && !singleRowSearchTextarea;
    if (ascii == '\r' || ascii == '\n') {
        // Multi-line <textarea> (rows > 1 without combobox/searchbox) or Shift+Enter in a <textarea> inserts newline;
        // single-row <textarea rows="1"> / role="combobox" / role="searchbox" and <input> submit the enclosing <form>!
        if (multiline || (shift && isTextareaTag)) {
            bool res = widgetFw_->handleTextKeyEx(fc->value, fc->selAnchor, fc->selStart, fc->selEnd, ascii, false, true);
            if (res) fc->cursor = (fc->selAnchor == fc->selStart) ? fc->selEnd : fc->selStart;
            return res;
        }
        auto form = findEnclosingForm(fc, doc_);
        // Enforce HTML5 constraint validation before submitting (unless <form novalidate>)
        if (!form || form->get_attr("novalidate") == nullptr) {
            for (const auto& wp : container_->formControls) {
                auto c = wp.lock();
                if (!c || (form && findEnclosingForm(c, doc_) != form)) continue;
                std::string verr = c->validateNative();
                if (!verr.empty()) {
                    statusText_ = verr;
                    return true;
                }
            }
        }
        std::string action = form ? form->get_attr("action", "") : "";
        std::string method = form ? toLowerASCII(form->get_attr("method", "get")) : "get";
        std::string enctype = form ? toLowerASCII(form->get_attr("enctype", "")) : "";
        std::string target = action.empty() ? currentUrl_ : HttpClient::resolveUrl(currentUrl_, action);
        std::string payload;
        std::vector<std::pair<std::string, std::string>> fields;
        auto appendField = [&](const std::string& k, const std::string& v) {
            if (k.empty()) return;
            fields.push_back({k, v});
            if (!payload.empty()) payload.push_back('&');
            payload += percentEncodeQuery(k) + "=" + percentEncodeQuery(v);
        };
        for (const auto& wp : container_->formControls) {
            auto c = wp.lock();
            if (!c) continue;
            if (form && findEnclosingForm(c, doc_) != form) continue;
            if (c->kind == FormControlElement::Kind::Hidden ||
                c->kind == FormControlElement::Kind::Text ||
                c->kind == FormControlElement::Kind::Password ||
                c->kind == FormControlElement::Kind::Textarea ||
                c->kind == FormControlElement::Kind::Select ||
                c->kind == FormControlElement::Kind::Range ||
                c->kind == FormControlElement::Kind::Color ||
                c->kind == FormControlElement::Kind::Date ||
                c->kind == FormControlElement::Kind::Number) {
                appendField(c->ctrlName, c->value);
            } else if ((c->kind == FormControlElement::Kind::Checkbox ||
                        c->kind == FormControlElement::Kind::Radio) && c->checked) {
                appendField(c->ctrlName, c->value.empty() ? "on" : c->value);
            }
        }
        blurFocusedInput();
        if (method == "post") {
            if (enctype.find("multipart/form-data") != std::string::npos) {
                navigatePostMultipart(target, fields, true);
            } else {
                navigatePost(target, payload, true);
            }
        } else {
            size_t qPos = target.find('?');
            std::string baseTarget = (qPos == std::string::npos) ? target : target.substr(0, qPos);
            if (!payload.empty()) baseTarget += "?" + payload;
            navigate(baseTarget, true);
        }
        return true;
    }
    std::string beforeVal = fc->value;
    bool keyRes = widgetFw_->handleTextKeyEx(fc->value, fc->selAnchor, fc->selStart, fc->selEnd, ascii, shift, multiline);
    if (keyRes) {
        if (fc->maxLengthAttr >= 0 && static_cast<int>(fc->value.size()) > fc->maxLengthAttr) {
            fc->value.resize(static_cast<size_t>(fc->maxLengthAttr));
            fc->collapseCursor(std::min(fc->cursor, fc->value.size()));
        } else {
            fc->cursor = (fc->selAnchor == fc->selStart) ? fc->selEnd : fc->selStart;
        }
        if (fc->value != beforeVal) {
            if (!fc->listId.empty()) {
                container_->datalistDismissed = false;
                container_->datalistSelIdx = -1;
            }
            if (jsEnabled_ && pageJs_ && pageJs_->ctx) {
                const char* cid = fc->get_attr("id");
                if (cid && *cid) {
                    JSValue glob = JS_GetGlobalObject(pageJs_->ctx);
                    JSValue docObj = JS_GetPropertyStr(pageJs_->ctx, glob, "document");
                    JSValue byId = JS_GetPropertyStr(pageJs_->ctx, docObj, "__elementsById");
                    JSValue jsEl = JS_GetPropertyStr(pageJs_->ctx, byId, cid);
                    if (JS_IsObject(jsEl)) {
                        JS_SetPropertyStr(pageJs_->ctx, jsEl, "value", JS_NewString(pageJs_->ctx, fc->value.c_str()));
                        JS_SetPropertyStr(pageJs_->ctx, jsEl, "__dirtyValue", JS_NewBool(pageJs_->ctx, 0));
                    }
                    JS_FreeValue(pageJs_->ctx, jsEl);
                    JS_FreeValue(pageJs_->ctx, byId);
                    JS_FreeValue(pageJs_->ctx, docObj);
                    JS_FreeValue(pageJs_->ctx, glob);
                }
            }
        }
    }
    return keyRes;
}

bool WebEngine::handleClick(int vx, int vy, const MacRect& viewport, bool hasScrollbar) {
    if (hasScrollbar) {
        int sbW = 16;
        int contentW = std::max(40, viewport.width() - sbW);
        if (vx >= contentW) {
            int vh = std::max(1, viewport.height());
            int maxScroll = std::max(0, contentHeight_ - vh);
            if (maxScroll <= 0) {
                endScrollbarDrag();
                return false;
            }
            // Keep scrollbar geometry synchronized even if viewport resized/moved before next render()
            lastSbPageH_ = vh;
            if (lastGlobalSbRect_.empty() || lastGlobalSbRect_.height() != vh) {
                const GrafState& st = qd_.state();
                lastGlobalSbRect_ = {
                    static_cast<int16_t>(viewport.top + st.origin.v),
                    static_cast<int16_t>(viewport.left + contentW + st.origin.h),
                    static_cast<int16_t>(viewport.bottom + st.origin.v),
                    static_cast<int16_t>(viewport.right + st.origin.h)
                };
            }
            MacRect sbLocal = {0, static_cast<int16_t>(contentW), static_cast<int16_t>(vh),
                               static_cast<int16_t>(viewport.width())};
            auto g = QuickDraw::computeVScrollBar(sbLocal, scrollY_, maxScroll, vh);
            draggingScrollbar_ = false;
            sbHoldPart_ = ScrollbarHoldPart::None;
            sbHoldAccumMs_ = 0;
            sbHoldPastInitialDelay_ = false;
            sbHoldTargetLocalY_ = vy;

            if (g.upBtn.contains(vx, vy)) {
                scrollBy(-32);
                sbHoldPart_ = ScrollbarHoldPart::UpArrow;
            } else if (g.downBtn.contains(vx, vy)) {
                scrollBy(32);
                sbHoldPart_ = ScrollbarHoldPart::DownArrow;
            } else if (!g.thumb.empty() && g.thumb.contains(vx, vy)) {
                draggingScrollbar_ = true;
                sbHoldPart_ = ScrollbarHoldPart::Thumb;
                sbGrabOffsetY_ = vy - g.thumb.top;
            } else if (vy < g.thumb.top) {
                scrollBy(-std::max(32, vh - 24));
                sbHoldPart_ = ScrollbarHoldPart::PageUp;
            } else if (vy >= g.thumb.bottom) {
                scrollBy(std::max(32, vh - 24));
                sbHoldPart_ = ScrollbarHoldPart::PageDown;
            }
            return true;
        }
    }

    if (!doc_) return false;
    int docX = vx;
    int docY = vy + scrollY_;

    // 0. Open <select> popup hit-test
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
                const char* sid = sel->get_attr("id");
                std::string js = onchange ? onchange : "";
                std::string idStr = sid ? sid : "";
                std::string selVal = sel->value;
                container_->openSelect.reset();
                if (jsEnabled_ && (!js.empty() || !idStr.empty())) {
                    dispatchJsElementEvent(idStr, js, "change", selVal, optIdx);
                }
                return true;
            }
        }
        container_->openSelect.reset();
        const auto& sr = sel->lastDocPos;
        if (docX >= sr.x.value() && docX < sr.x.value() + sr.width.value() &&
            docY >= sr.y.value() && docY < sr.y.value() + sr.height.value()) {
            return true;
        }
    }

    // 0b. Open <datalist> autocomplete suggestion click hit-test
    if (!container_->datalistMenuVpRect.empty() && container_->datalistMenuVpRect.contains(vx, vy)) {
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused && !container_->activeDatalistItems.empty()) {
            constexpr int kRowH = 17;
            int row = (vy - (container_->datalistMenuVpRect.top + 2)) / kRowH;
            if (row >= 0 && row < static_cast<int>(container_->activeDatalistItems.size())) {
                fc->value = container_->activeDatalistItems[static_cast<size_t>(row)].value;
                fc->collapseCursor(fc->value.size());
                container_->datalistDismissed = true;
                container_->datalistSelIdx = -1;
                const char* cid = fc->get_attr("id");
                const char* oin = fc->get_attr("oninput");
                const char* och = fc->get_attr("onchange");
                if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                    dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", fc->value);
                    dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", fc->value);
                }
                return true;
            }
        }
    }

    // 1. HTML5 <video> / <audio> player controls hit-test!
    for (const auto& wp : container_->mediaElements) {
        auto m = wp.lock();
        if (!m) continue;
        const auto& r = m->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            blurFocusedInput();
            bool wasPlaying = m->playing.load();
            const char* midC = m->get_attr("id");
            std::string midStr = midC ? midC : "";
            float relX = static_cast<float>(docX) - r.x.value();
            float relY = static_cast<float>(docY) - r.y.value();
            if (m->isAudio_) {
                if (r.width.value() >= 140.0f && relX >= r.width.value() - 34.0f) {
                    m->muted = !m->muted;
                } else if (m->durationSec > 0.1 && relX >= 114.0f && relX <= r.width.value() - 36.0f) {
                    float frac = std::clamp((relX - 114.0f) / std::max(1.0f, r.width.value() - 150.0f), 0.0f, 0.99f);
                    double targetSec = m->clampSeekSec(frac * m->durationSec);
                    container_->scrubbingMedia = m;
                    container_->scrubbingTargetSec = targetSec;
                    container_->scrubbingDragged = false;
                    m->startPlayback(targetSec);
                } else {
                    m->togglePlayback();
                }
            } else if (m->durationSec > 0.05 &&
                       relY >= r.height.value() - 36.0f && relY <= r.height.value() - 20.0f &&
                       relX >= 12.0f && relX <= r.width.value() - 12.0f) {
                float frac = std::clamp((relX - 12.0f) / std::max(1.0f, r.width.value() - 24.0f), 0.0f, 0.99f);
                double targetSec = m->clampSeekSec(frac * m->durationSec);
                container_->scrubbingMedia = m;
                container_->scrubbingTargetSec = targetSec;
                container_->scrubbingDragged = false;
                m->startPlayback(targetSec);
            } else if (r.width.value() >= 160.0f && relY >= r.height.value() - 22.0f && relX >= r.width.value() - 32.0f) {
                m->muted = !m->muted;
            } else {
                m->togglePlayback();
            }
            bool nowPlaying = m->playing.load();
            if (jsEnabled_ && !midStr.empty() && nowPlaying != wasPlaying) {
                const char* attrEvt = nowPlaying ? m->get_attr("onplay") : m->get_attr("onpause");
                dispatchJsElementEvent(midStr, attrEvt ? attrEvt : "", nowPlaying ? "play" : "pause");
            }
            return true;
        }
    }

    // 2. HTML form controls (<input>, <button>, <textarea>, <select>) — iterate in reverse paint order
    for (auto it = container_->formControls.rbegin(); it != container_->formControls.rend(); ++it) {
        auto c = it->lock();
        if (!c || c->kind == FormControlElement::Kind::Hidden) continue;
        if (c->get_attr("disabled") != nullptr) continue;
        if (c->css().get_display() == litehtml::display_none ||
            c->css().get_visibility() != litehtml::visibility_visible) continue;
        const auto& r = c->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            if (c->isTextEditable()) {
                clearTextSelection();
                blurFocusedInput();
                c->focused = true;
                container_->focusedControl = c;
                container_->datalistDismissed = false;
                container_->datalistSelIdx = -1;
                // Clicking right-hand up/down spinner buttons on <input type="number">!
                if (c->kind == FormControlElement::Kind::Number && r.width.value() >= 42.0f &&
                    static_cast<float>(docX) >= r.x.value() + r.width.value() - 16.0f) {
                    bool isUp = (static_cast<float>(docY) < r.y.value() + r.height.value() * 0.5f);
                    if (c->stepNumber(isUp ? +1 : -1)) {
                        const char* cid = c->get_attr("id");
                        const char* oin = c->get_attr("oninput");
                        const char* och = c->get_attr("onchange");
                        if (jsEnabled_ && pageJs_ && pageJs_->ctx && cid && *cid) {
                            JSValue glob = JS_GetGlobalObject(pageJs_->ctx);
                            JSValue docObj = JS_GetPropertyStr(pageJs_->ctx, glob, "document");
                            JSValue byId = JS_GetPropertyStr(pageJs_->ctx, docObj, "__elementsById");
                            JSValue jsEl = JS_GetPropertyStr(pageJs_->ctx, byId, cid);
                            if (JS_IsObject(jsEl)) {
                                JS_SetPropertyStr(pageJs_->ctx, jsEl, "value", JS_NewString(pageJs_->ctx, c->value.c_str()));
                                JS_SetPropertyStr(pageJs_->ctx, jsEl, "__dirtyValue", JS_NewBool(pageJs_->ctx, 0));
                            }
                            JS_FreeValue(pageJs_->ctx, jsEl);
                            JS_FreeValue(pageJs_->ctx, byId);
                            JS_FreeValue(pageJs_->ctx, docObj);
                            JS_FreeValue(pageJs_->ctx, glob);
                        }
                        if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                            dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", c->value);
                            dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", c->value);
                        }
                    }
                    return true;
                }
                size_t pos = c->value.empty()
                    ? 0
                    : widgetFw_->hitTestTextCursor2D(c->makeHitTestState(), docX, docY);
                c->collapseCursor(pos);
                selectingInput_ = true;
                selLastContentW_ = std::max(40, viewport.width() - (hasScrollbar ? 16 : 0));
                selLastViewportH_ = std::max(1, viewport.height());
                return true;
            }
            if (c->kind == FormControlElement::Kind::Range) {
                clearTextSelection();
                blurFocusedInput();
                float trackX0 = r.x.value() + 7.0f;
                float trackW = std::max(1.0f, r.width.value() - 14.0f);
                double frac = std::clamp((static_cast<double>(docX) - trackX0) / trackW, 0.0, 1.0);
                double rawV = c->rangeMin + frac * (c->rangeMax - c->rangeMin);
                if (c->rangeStep > 1e-9) {
                    rawV = c->rangeMin + std::round((rawV - c->rangeMin) / c->rangeStep) * c->rangeStep;
                }
                c->rangeVal = std::clamp(rawV, c->rangeMin, c->rangeMax);
                c->value = FormControlElement::formatRangeValue(c->rangeVal, c->rangeStep);
                const char* cid = c->get_attr("id");
                const char* oin = c->get_attr("oninput");
                const char* och = c->get_attr("onchange");
                if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                    dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", c->value);
                    dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", c->value);
                }
                return true;
            }
            if (c->kind == FormControlElement::Kind::Color) {
                clearTextSelection();
                blurFocusedInput();
                static const char* kPalette[] = {
                    "#e53935", "#fb8c00", "#fdd835", "#43a047", "#1e88e5",
                    "#8e24aa", "#d81b60", "#00897b", "#3949ab", "#212121"
                };
                constexpr int kPalCount = static_cast<int>(sizeof(kPalette) / sizeof(kPalette[0]));
                std::string curLow = toLowerASCII(c->value);
                int nextIdx = 0;
                for (int pi = 0; pi < kPalCount; ++pi) {
                    if (curLow == kPalette[pi]) { nextIdx = (pi + 1) % kPalCount; break; }
                }
                c->value = kPalette[nextIdx];
                const char* cid = c->get_attr("id");
                const char* oin = c->get_attr("oninput");
                const char* och = c->get_attr("onchange");
                if (jsEnabled_ && ((cid && *cid) || (oin && *oin) || (och && *och))) {
                    dispatchJsElementEvent(cid ? cid : "", oin ? oin : "", "input", c->value);
                    dispatchJsElementEvent(cid ? cid : "", och ? och : "", "change", c->value);
                }
                return true;
            }
            if (c->kind == FormControlElement::Kind::Checkbox) {
                c->checked = !c->checked;
                const char* cid = c->get_attr("id");
                const char* och = c->get_attr("onchange");
                const char* ocl = c->get_attr("onclick");
                if (jsEnabled_ && ((cid && *cid) || (och && *och) || (ocl && *ocl))) {
                    dispatchJsElementEvent(cid ? cid : "", ocl ? ocl : (och ? och : ""), "change", c->value, 0, c->checked);
                }
                return true;
            }
            if (c->kind == FormControlElement::Kind::Radio) {
                auto form = findEnclosingForm(c, doc_);
                for (const auto& owp : container_->formControls) {
                    auto oc = owp.lock();
                    if (oc && oc->kind == FormControlElement::Kind::Radio &&
                        oc->ctrlName == c->ctrlName && findEnclosingForm(oc, doc_) == form) {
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
                auto form = findEnclosingForm(c, doc_);
                for (const auto& owp : container_->formControls) {
                    auto oc = owp.lock();
                    if (oc && (!form || findEnclosingForm(oc, doc_) == form)) {
                        oc->value = oc->defaultValue;
                        oc->checked = oc->defaultChecked;
                        oc->selectedIdx = oc->defaultSelectedIdx;
                        oc->collapseCursor(oc->value.size());
                    }
                }
                return true;
            }
            if (c->kind == FormControlElement::Kind::Submit || c->kind == FormControlElement::Kind::Button) {
                const char* onclick = c->get_attr("onclick");
                const char* cid = c->get_attr("id");
                if (c->kind == FormControlElement::Kind::Button) {
                    if (jsEnabled_ && ((cid && *cid) || (onclick && *onclick))) {
                        dispatchJsElementEvent(cid ? cid : "", onclick ? onclick : "", "click", c->value, 0, c->checked);
                    }
                    return true;
                }
                auto form = findEnclosingForm(c, doc_);
                if (form) {
                    if (jsEnabled_ && ((cid && *cid) || (onclick && *onclick))) {
                        dispatchJsElementEvent(cid ? cid : "", onclick ? onclick : "", "click", c->value, 0, c->checked);
                    }
                    // Enforce HTML5 constraint validation before submitting (unless novalidate / formnovalidate)
                    if (form->get_attr("novalidate") == nullptr && c->get_attr("formnovalidate") == nullptr) {
                        for (const auto& owp : container_->formControls) {
                            auto oc = owp.lock();
                            if (!oc || findEnclosingForm(oc, doc_) != form) continue;
                            std::string verr = oc->validateNative();
                            if (!verr.empty()) {
                                statusText_ = verr;
                                return true;
                            }
                        }
                    }
                    std::string action = form->get_attr("action", "");
                    std::string method = toLowerASCII(form->get_attr("method", "get"));
                    std::string enctype = toLowerASCII(form->get_attr("enctype", ""));
                    std::string target = action.empty() ? currentUrl_ : HttpClient::resolveUrl(currentUrl_, action);
                    std::string payload;
                    std::vector<std::pair<std::string, std::string>> fields;
                    auto appendField = [&](const std::string& k, const std::string& v) {
                        if (k.empty()) return;
                        fields.push_back({k, v});
                        if (!payload.empty()) payload.push_back('&');
                        payload += percentEncodeQuery(k) + "=" + percentEncodeQuery(v);
                    };
                    for (const auto& owp : container_->formControls) {
                        auto oc = owp.lock();
                        if (!oc || findEnclosingForm(oc, doc_) != form) continue;
                        if (oc->kind == FormControlElement::Kind::Hidden ||
                            oc->kind == FormControlElement::Kind::Text ||
                            oc->kind == FormControlElement::Kind::Password ||
                            oc->kind == FormControlElement::Kind::Textarea ||
                            oc->kind == FormControlElement::Kind::Select ||
                            oc->kind == FormControlElement::Kind::Range ||
                            oc->kind == FormControlElement::Kind::Color ||
                            oc->kind == FormControlElement::Kind::Date ||
                            oc->kind == FormControlElement::Kind::Number) {
                            appendField(oc->ctrlName, oc->value);
                        } else if ((oc->kind == FormControlElement::Kind::Checkbox ||
                                    oc->kind == FormControlElement::Kind::Radio) && oc->checked) {
                            appendField(oc->ctrlName, oc->value.empty() ? "on" : oc->value);
                        }
                    }
                    if (!c->ctrlName.empty()) {
                        appendField(c->ctrlName, c->value.empty() ? c->effectiveButtonLabel() : c->value);
                    }
                    blurFocusedInput();
                    if (method == "post") {
                        if (enctype.find("multipart/form-data") != std::string::npos) {
                            navigatePostMultipart(target, fields, true);
                        } else {
                            navigatePost(target, payload, true);
                        }
                    } else {
                        size_t qPos = target.find('?');
                        std::string baseTarget = (qPos == std::string::npos) ? target : target.substr(0, qPos);
                        if (!payload.empty()) baseTarget += "?" + payload;
                        navigate(baseTarget, true);
                    }
                    return true;
                }
                if (jsEnabled_ && ((cid && *cid) || (onclick && *onclick))) {
                    dispatchJsElementEvent(cid ? cid : "", onclick ? onclick : "", "click", c->value, 0, c->checked);
                }
                return true;
            }
        }
    }

    // 2.25 HTML5 contenteditable="true" inline editing focus hit-test!
    for (auto it = container_->contentEditables.rbegin(); it != container_->contentEditables.rend(); ++it) {
        auto ed = it->lock();
        if (!ed) continue;
        const auto& r = ed->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            clearTextSelection();
            blurFocusedInput();
            ed->ensureTextInitialized();
            ed->focused = true;
            size_t pos = ed->hitTestDocPos(static_cast<float>(docX), static_cast<float>(docY));
            ed->collapseCursor(pos);
            container_->focusedEditable = ed;
            selectingInput_ = true;
            selLastContentW_ = std::max(40, viewport.width() - (hasScrollbar ? 16 : 0));
            selLastViewportH_ = std::max(1, viewport.height());
            return true;
        }
    }

    // 2.5 HTML5 <details>/<summary> interactive disclosure toggle!
    for (auto it = container_->summaryElements.rbegin(); it != container_->summaryElements.rend(); ++it) {
        auto sum = it->lock();
        if (!sum) continue;
        const auto& r = sum->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            if (auto p = sum->parent()) {
                if (auto* det = dynamic_cast<DetailsElement*>(p.get())) {
                    bool nextOpen = !det->isOpen;
                    const char* detIdC = det->get_attr("id");
                    const char* onTogC = det->get_attr("ontoggle");
                    std::string detId = detIdC ? detIdC : "";
                    std::string onTog = onTogC ? onTogC : "";
                    toggleDetailsOpenInHtml(currentHtml_, det->detailsIdx, nextOpen);
                    int prevScroll = scrollY_;
                    rebuildDocument(layoutWidth_);
                    scrollTo(prevScroll);
                    if (jsEnabled_ && pageJs_ && pageJs_->ctx && !detId.empty()) {
                        JSContext* ctx = pageJs_->ctx;
                        JSValue glob = JS_GetGlobalObject(ctx);
                        JSValue docObj = JS_GetPropertyStr(ctx, glob, "document");
                        JSValue byId = JS_GetPropertyStr(ctx, docObj, "__elementsById");
                        JSValue jsEl = JS_GetPropertyStr(ctx, byId, detId.c_str());
                        if (JS_IsObject(jsEl)) {
                            JS_SetPropertyStr(ctx, jsEl, "__suppressToggleEvent", JS_NewBool(ctx, 1));
                            JS_SetPropertyStr(ctx, jsEl, "open", JS_NewBool(ctx, nextOpen ? 1 : 0));
                            JS_SetPropertyStr(ctx, jsEl, "__suppressToggleEvent", JS_NewBool(ctx, 0));
                            JS_SetPropertyStr(ctx, jsEl, "__dirtyOpen", JS_NewBool(ctx, 0));
                        }
                        JS_FreeValue(ctx, jsEl);
                        JS_FreeValue(ctx, byId);
                        JS_FreeValue(ctx, docObj);
                        JS_FreeValue(ctx, glob);
                    }
                    if (jsEnabled_ && (!detId.empty() || !onTog.empty())) {
                        dispatchJsElementEvent(detId, onTog, "toggle");
                    }
                    return true;
                }
            }
        }
    }

    // 3. Links / general DOM clicks (including interactive JS click handlers on any #id / onclick element!)
    blurFocusedInput();
    container_->clickedUrl.clear();
    auto noopRedraw = [](const litehtml::position&) {};
    doc_->on_lbutton_down(litehtml::pixel_t(docX), litehtml::pixel_t(docY),
                          litehtml::pixel_t(vx), litehtml::pixel_t(vy), noopRedraw);
    doc_->on_lbutton_up(litehtml::pixel_t(docX), litehtml::pixel_t(docY),
                        litehtml::pixel_t(vx), litehtml::pixel_t(vy), noopRedraw);

    if (!container_->clickedUrl.empty()) {
        clearTextSelection();
        std::string target = HttpClient::resolveUrl(currentUrl_, container_->clickedUrl);
        navigate(target, true);
        return true;
    }

    if (jsEnabled_ && doc_->root_render()) {
        auto hit = doc_->root_render()->get_element_by_point(
            litehtml::pixel_t(docX), litehtml::pixel_t(docY),
            litehtml::pixel_t(vx), litehtml::pixel_t(vy),
            litehtml::pixel_t(docX), litehtml::pixel_t(docY), nullptr);
        auto cur = hit;
        while (cur) {
            if (!cur->is_text()) {
                const char* cid = cur->get_attr("id");
                const char* ocl = cur->get_attr("onclick");
                if ((cid && *cid) || (ocl && *ocl)) {
                    if (dispatchJsElementEvent(cid ? cid : "", ocl ? ocl : "", "click")) {
                        return true;
                    }
                    break;
                }
            }
            cur = cur->parent();
        }
    }
    return false;
}

bool WebEngine::handleMouseMove(int vx, int vy, const MacRect& viewport, bool hasScrollbar) {
    int sbW = hasScrollbar ? 16 : 0;
    int contentW = std::max(40, viewport.width() - sbW);
    if (!doc_ || !doc_->root_render() || vx < 0 || vy < 0 || vx >= contentW || vy >= viewport.height()) {
        bool changed = !hoveredUrl_.empty() || overSelectableText_;
        hoveredUrl_.clear();
        overSelectableText_ = false;
        return changed;
    }
    int docX = vx;
    int docY = vy + scrollY_;
    bool hoverRedraw = false;
    auto onRedraw = [&](const litehtml::position&) { hoverRedraw = true; };
    doc_->on_mouse_over(litehtml::pixel_t(docX), litehtml::pixel_t(docY),
                        litehtml::pixel_t(vx), litehtml::pixel_t(vy), onRedraw);

    std::string nextHref;
    auto hit = doc_->root_render()->get_element_by_point(
        litehtml::pixel_t(docX), litehtml::pixel_t(docY),
        litehtml::pixel_t(vx), litehtml::pixel_t(vy),
        litehtml::pixel_t(docX), litehtml::pixel_t(docY), nullptr);
    auto cur = hit;
    while (cur) {
        if (!cur->is_text()) {
            const char* tn = cur->get_tagName();
            if (tn && toLowerASCII(tn) == "a") {
                const char* href = cur->get_attr("href");
                if (href && *href) {
                    nextHref = HttpClient::resolveUrl(currentUrl_, href);
                    break;
                }
            }
        }
        cur = cur->parent();
    }

    // Detect hover over selectable text or editable input (for I-beam cursor feedback)
    bool nextOverText = false;
    if (nextHref.empty()) {
        for (const auto& r : container_->textRuns) {
            if (docX >= r.docX - 1.0f && docX <= r.docX + r.width + 1.0f &&
                docY >= r.docY - 1.0f && docY <= r.docY + r.height + 1.0f) {
                nextOverText = true;
                break;
            }
        }
        if (!nextOverText) {
            for (const auto& wp : container_->formControls) {
                auto fc = wp.lock();
                if (!fc || !fc->isTextEditable()) continue;
                const auto& r = fc->lastDocPos;
                if (r.width.value() > 0 && r.height.value() > 0 &&
                    docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
                    docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
                    nextOverText = true;
                    break;
                }
            }
        }
        if (!nextOverText) {
            for (const auto& wp : container_->contentEditables) {
                auto ed = wp.lock();
                if (!ed) continue;
                const auto& r = ed->lastDocPos;
                if (r.width.value() > 0 && r.height.value() > 0 &&
                    docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
                    docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
                    nextOverText = true;
                    break;
                }
            }
        }
    }
    overSelectableText_ = nextOverText;

    if (nextHref != hoveredUrl_) {
        hoveredUrl_ = std::move(nextHref);
        return true;
    }
    return hoverRedraw;
}

// =========================================================================
// Interactive Page Text Selection & Copy (Click-Drag, Double-Click, Cmd+A/C)
// =========================================================================

bool WebEngine::beginTextSelection(int vx, int vy, const MacRect& viewport, bool hasScrollbar, bool doubleClick) {
    int sbW = hasScrollbar ? 16 : 0;
    selLastContentW_ = std::max(40, viewport.width() - sbW);
    selLastViewportH_ = std::max(1, viewport.height());
    container_->selectAllActive = false;

    if (vx < 0 || vy < 0 || vx >= selLastContentW_ || vy >= selLastViewportH_) {
        clearTextSelection();
        return false;
    }

    float docX = static_cast<float>(vx);
    float docY = static_cast<float>(vy + scrollY_);

    auto expandWordBounds = [](const std::string& txt, size_t pos, size_t& outStart, size_t& outEnd) {
        if (txt.empty()) { outStart = outEnd = 0; return; }
        if (pos >= txt.size()) pos = txt.size() - 1;
        unsigned char c0 = static_cast<unsigned char>(txt[pos]);
        bool wantWord = isWordByte(c0);
        bool wantSpace = std::isspace(c0) != 0;
        auto matchesClass = [&](unsigned char ch) {
            if (wantWord) return isWordByte(ch);
            if (wantSpace) return std::isspace(ch) != 0;
            return !isWordByte(ch) && std::isspace(ch) == 0;
        };
        size_t s = pos;
        while (s > 0 && matchesClass(static_cast<unsigned char>(txt[s - 1]))) --s;
        size_t e = pos + 1;
        while (e < txt.size() && matchesClass(static_cast<unsigned char>(txt[e]))) ++e;
        outStart = s;
        outEnd = e;
    };

    // 1. Delegate smoothly into clicked HTML <input> / <textarea> controls!
    for (auto it = container_->formControls.rbegin(); it != container_->formControls.rend(); ++it) {
        auto c = it->lock();
        if (!c || !c->isTextEditable()) continue;
        if (c->get_attr("disabled") != nullptr) continue;
        if (c->css().get_display() == litehtml::display_none ||
            c->css().get_visibility() != litehtml::visibility_visible) continue;
        const auto& r = c->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            selectingText_ = false;
            hasSelection_ = false;
            container_->selectAllActive = false;
            container_->selHasDocCoords = false;
            if (container_->focusedControl.lock() != c) {
                blurFocusedInput();
                c->focused = true;
                container_->focusedControl = c;
            }
            size_t pos = c->value.empty()
                ? 0
                : widgetFw_->hitTestTextCursor2D(c->makeHitTestState(), static_cast<int>(docX), static_cast<int>(docY));
            if (doubleClick) {
                size_t ws = 0, we = 0;
                expandWordBounds(c->value, pos, ws, we);
                c->setSelection(ws, we);
                selectingInput_ = false;
                return we > ws;
            }
            c->collapseCursor(pos);
            selectingInput_ = true;
            return true;
        }
    }

    // 2. Delegate smoothly into clicked contenteditable="true" elements!
    for (auto it = container_->contentEditables.rbegin(); it != container_->contentEditables.rend(); ++it) {
        auto ed = it->lock();
        if (!ed) continue;
        const auto& r = ed->lastDocPos;
        if (r.width.value() <= 0 || r.height.value() <= 0) continue;
        if (docX >= r.x.value() && docX < r.x.value() + r.width.value() &&
            docY >= r.y.value() && docY < r.y.value() + r.height.value()) {
            selectingText_ = false;
            hasSelection_ = false;
            container_->selectAllActive = false;
            container_->selHasDocCoords = false;
            if (container_->focusedEditable.lock() != ed) {
                blurFocusedInput();
                ed->ensureTextInitialized();
                ed->focused = true;
                container_->focusedEditable = ed;
            } else {
                ed->ensureTextInitialized();
            }
            size_t pos = ed->hitTestDocPos(docX, docY);
            if (doubleClick) {
                size_t ws = 0, we = 0;
                expandWordBounds(ed->text, pos, ws, we);
                ed->setSelection(ws, we);
                selectingInput_ = false;
                return we > ws;
            }
            ed->collapseCursor(pos);
            selectingInput_ = true;
            return true;
        }
    }

    if (container_->textRuns.empty()) {
        clearTextSelection();
        return false;
    }

    size_t runIdx = 0, charIdx = 0;
    if (!hitTestTextPosition(container_->textRuns, docX, docY, runIdx, charIdx, doubleClick)) {
        clearTextSelection();
        return false;
    }

    if (doubleClick) {
        const auto& run = container_->textRuns[runIdx];
        if (run.text.empty()) {
            clearTextSelection();
            return false;
        }
        size_t pos = std::min(charIdx, run.text.size());
        if (pos == run.text.size() && pos > 0) pos = utf8PrevChar(run.text, pos);
        bool wantWord = isWordByte(static_cast<unsigned char>(run.text[pos]));
        bool wantSpace = std::isspace(static_cast<unsigned char>(run.text[pos])) != 0;
        auto matchesClass = [&](unsigned char ch) {
            if (wantWord) return isWordByte(ch);
            if (wantSpace) return std::isspace(ch) != 0;
            return !isWordByte(ch) && std::isspace(ch) == 0;
        };
        size_t start = pos;
        while (start > 0) {
            size_t prev = utf8PrevChar(run.text, start);
            if (!matchesClass(static_cast<unsigned char>(run.text[prev]))) break;
            start = prev;
        }
        size_t end = utf8NextChar(run.text, pos);
        while (end < run.text.size()) {
            if (!matchesClass(static_cast<unsigned char>(run.text[end]))) break;
            end = utf8NextChar(run.text, end);
        }
        selAnchorRun_ = runIdx;
        selAnchorChar_ = start;
        selFocusRun_ = runIdx;
        selFocusChar_ = end;
        selectingText_ = false;
        hasSelection_ = (end > start);
        container_->selScrollY = scrollY_;
        container_->selAnchorDocX = run.docX + measureTextRunPrefix(run, start);
        container_->selAnchorDocY = run.docY + run.height * 0.5f;
        container_->selFocusDocX = run.docX + measureTextRunPrefix(run, end);
        container_->selFocusDocY = run.docY + run.height * 0.5f;
        container_->selHasDocCoords = hasSelection_;
        return hasSelection_;
    }

    selAnchorRun_ = runIdx;
    selAnchorChar_ = charIdx;
    selFocusRun_ = runIdx;
    selFocusChar_ = charIdx;
    selectingText_ = true;
    hasSelection_ = false;
    container_->selScrollY = scrollY_;
    container_->selAnchorDocX = docX;
    container_->selAnchorDocY = docY;
    container_->selFocusDocX = docX;
    container_->selFocusDocY = docY;
    container_->selHasDocCoords = true;
    return true;
}

bool WebEngine::updateTextSelection(int vx, int vy) {
    if (auto m = container_->scrubbingMedia.lock()) {
        const auto& r = m->lastDocPos;
        float relX = static_cast<float>(vx) - r.x.value();
        float frac = 0.0f;
        if (m->isAudio_) {
            frac = std::clamp((relX - 114.0f) / std::max(1.0f, r.width.value() - 150.0f), 0.0f, 0.99f);
        } else {
            frac = std::clamp((relX - 12.0f) / std::max(1.0f, r.width.value() - 24.0f), 0.0f, 0.99f);
        }
        double targetSec = m->clampSeekSec(frac * m->durationSec);
        container_->scrubbingTargetSec = targetSec;
        container_->scrubbingDragged = true;
        uint32_t newMs = static_cast<uint32_t>(std::max(0.0, targetSec) * 1000.0);
        return m->currentTimeMs.exchange(newMs) != newMs;
    }

    if (selectingInput_) {
        int docX = vx;
        int docY = vy + scrollY_;
        if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
            size_t prevS0 = ed->selStart, prevS1 = ed->selEnd;
            size_t pos = ed->hitTestDocPos(static_cast<float>(docX), static_cast<float>(docY));
            ed->setSelection(ed->selAnchor, pos);
            return ed->selStart != prevS0 || ed->selEnd != prevS1;
        }
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused && fc->isTextEditable()) {
            size_t prevS0 = fc->selStart, prevS1 = fc->selEnd;
            size_t pos = fc->value.empty()
                ? 0
                : widgetFw_->hitTestTextCursor2D(fc->makeHitTestState(), docX, docY);
            fc->setSelection(fc->selAnchor, pos);
            return fc->selStart != prevS0 || fc->selEnd != prevS1;
        }
        selectingInput_ = false;
        return false;
    }

    if (!selectingText_ || container_->textRuns.empty()) return false;
    int cx = std::clamp(vx, 0, std::max(0, selLastContentW_ - 1));
    int cy = std::clamp(vy, 0, std::max(0, selLastViewportH_ - 1));
    float docX = static_cast<float>(cx);
    float docY = static_cast<float>(cy + scrollY_);
    size_t runIdx = 0, charIdx = 0;
    if (!hitTestTextPosition(container_->textRuns, docX, docY, runIdx, charIdx, false)) {
        return false;
    }
    bool changed = (runIdx != selFocusRun_ || charIdx != selFocusChar_);
    selFocusRun_ = runIdx;
    selFocusChar_ = charIdx;
    hasSelection_ = (selAnchorRun_ != selFocusRun_ || selAnchorChar_ != selFocusChar_);
    container_->selScrollY = scrollY_;
    container_->selFocusDocX = docX;
    container_->selFocusDocY = docY;
    container_->selHasDocCoords = true;
    return changed;
}

void WebEngine::endTextSelection() {
    if (auto m = container_->scrubbingMedia.lock()) {
        bool didDrag = container_->scrubbingDragged;
        double targetSec = container_->scrubbingTargetSec;
        container_->scrubbingMedia.reset();
        container_->scrubbingDragged = false;
        if (didDrag) {
            m->startPlayback(targetSec);
        }
    }
    selectingText_ = false;
    selectingInput_ = false;
    if (!container_->selectAllActive) {
        hasSelection_ = (selAnchorRun_ != selFocusRun_ || selAnchorChar_ != selFocusChar_);
    }
}

bool WebEngine::isSelectingText() const {
    return selectingText_ || selectingInput_ || (container_ && !container_->scrubbingMedia.expired());
}

bool WebEngine::hasTextSelection() const {
    if (hasSelection_ || (container_ && container_->selectAllActive)) return true;
    if (container_) {
        if (auto ed = container_->focusedEditable.lock(); ed && ed->focused && ed->hasSelectionRange()) return true;
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused && fc->isTextEditable() && fc->hasSelectionRange()) return true;
    }
    return false;
}

void WebEngine::clearTextSelection() {
    selectingText_ = false;
    selectingInput_ = false;
    hasSelection_ = false;
    selAnchorRun_ = selAnchorChar_ = selFocusRun_ = selFocusChar_ = 0;
    if (container_) {
        container_->selectAllActive = false;
        container_->selHasDocCoords = false;
        if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) ed->collapseCursor(ed->cursor);
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused) fc->collapseCursor(fc->cursor);
    }
}

void WebEngine::selectAllText() {
    selectingText_ = false;
    selectingInput_ = false;
    if (container_) {
        if (auto ed = container_->focusedEditable.lock(); ed && ed->focused) {
            ed->ensureTextInitialized();
            ed->selectAll();
            hasSelection_ = false;
            container_->selectAllActive = false;
            container_->selHasDocCoords = false;
            return;
        }
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused && fc->isTextEditable()) {
            fc->selectAll();
            hasSelection_ = false;
            container_->selectAllActive = false;
            container_->selHasDocCoords = false;
            return;
        }
    }
    if (!doc_ && (!container_ || container_->textRuns.empty())) {
        clearTextSelection();
        return;
    }
    container_->selectAllActive = true;
    hasSelection_ = true;
    if (!container_->textRuns.empty()) {
        selAnchorRun_ = 0;
        selAnchorChar_ = 0;
        selFocusRun_ = container_->textRuns.size() - 1;
        selFocusChar_ = container_->textRuns.back().text.size();
        container_->selScrollY = scrollY_;
    }
}

std::string WebEngine::selectedText() const {
    if (container_) {
        if (auto ed = container_->focusedEditable.lock(); ed && ed->focused && ed->hasSelectionRange()) {
            return ed->selectedSubstr();
        }
        if (auto fc = container_->focusedControl.lock(); fc && fc->focused && fc->isTextEditable() && fc->hasSelectionRange()) {
            return (fc->kind == FormControlElement::Kind::Password) ? std::string() : fc->selectedSubstr();
        }
    }
    if (!hasTextSelection() || !container_) return {};
    if (container_->selectAllActive && doc_ && doc_->root()) {
        std::string full = extractVisibleDocumentText(doc_, jsEnabled_ && !jsFallbackActive_);
        if (!full.empty()) return full;
    }
    const auto& runs = container_->textRuns;
    if (runs.empty()) return {};

    size_t r0 = 0, c0 = 0, r1 = runs.size() - 1, c1 = runs.back().text.size();
    if (!container_->selectAllActive) {
        size_t ar = std::min(selAnchorRun_, runs.size() - 1);
        size_t fr = std::min(selFocusRun_, runs.size() - 1);
        size_t ac = std::min(selAnchorChar_, runs[ar].text.size());
        size_t fc = std::min(selFocusChar_, runs[fr].text.size());
        if (ar < fr || (ar == fr && ac <= fc)) {
            r0 = ar; c0 = ac; r1 = fr; c1 = fc;
        } else {
            r0 = fr; c0 = fc; r1 = ar; c1 = ac;
        }
        if (r0 == r1 && c0 == c1) return {};
    }

    std::string out;
    bool havePrev = false;
    int prevLine = -1;
    float prevRight = 0.0f;
    for (size_t i = r0; i <= r1 && i < runs.size(); ++i) {
        const auto& run = runs[i];
        size_t sc = (i == r0) ? std::min(c0, run.text.size()) : 0;
        size_t ec = (i == r1) ? std::min(c1, run.text.size()) : run.text.size();
        if (ec <= sc) continue;
        std::string part = run.text.substr(sc, ec - sc);
        if (havePrev) {
            if (run.lineGroup != prevLine) {
                if (!out.empty() && out.back() != '\n') out.push_back('\n');
            } else if (run.docX - prevRight > 2.5f &&
                       !out.empty() && !std::isspace(static_cast<unsigned char>(out.back())) &&
                       !part.empty() && !std::isspace(static_cast<unsigned char>(part.front()))) {
                out.push_back(' ');
            }
        }
        out += part;
        havePrev = true;
        prevLine = run.lineGroup;
        prevRight = run.docX + measureTextRunPrefix(run, ec);
    }
    return out;
}

// =========================================================================
// Interactive Find-in-Page (Ctrl+F / Cmd+F, Multi-Word, Auto-Scroll)
// =========================================================================

int WebEngine::findInPage(const std::string& query) {
    findQuery_ = query;
    findCurrentIdx_ = -1;
    if (!container_) return 0;
    container_->findMatches.clear();
    if (query.empty() || !doc_) return 0;

    std::string needle = toLowerASCII(query);
    if (needle.empty()) return 0;

    // Fast non-painting dry pass over the ENTIRE document height so offscreen matches are found accurately!
    auto savedRuns = std::move(container_->textRuns);
    int savedScroll = container_->currentScrollY;
    int savedOX = container_->originOffsetX;
    int savedOY = container_->originOffsetY;

    container_->textRuns.clear();
    container_->skipPaint = true;
    container_->currentScrollY = 0;
    container_->originOffsetX = 0;
    container_->originOffsetY = 0;
    container_->opacityStack.clear();
    container_->blendStack.clear();
    container_->transformStack.clear();
    container_->maskStack.clear();
    container_->filterStack.clear();
    container_->clipPathStack.clear();
    container_->updateStickyPositions(0, container_->clientRect.height());

    int fullH = std::max(contentHeight_, container_->clientRect.height()) + 256;
    litehtml::position fullClip(0_px, 0_px, litehtml::pixel_t(layoutWidth_ + 64), litehtml::pixel_t(fullH));
    doc_->draw(0, 0_px, 0_px, &fullClip);

    container_->skipPaint = false;
    auto allRuns = std::move(container_->textRuns);
    container_->textRuns = std::move(savedRuns);
    container_->currentScrollY = savedScroll;
    container_->originOffsetX = savedOX;
    container_->originOffsetY = savedOY;
    container_->updateStickyPositions(scrollY_, container_->clientRect.height());

    sortAndGroupTextRuns(allRuns);
    if (allRuns.empty()) return 0;

    // Group runs by visual line so multi-word queries match seamlessly across adjacent text runs!
    size_t idx = 0;
    while (idx < allRuns.size()) {
        int grp = allRuns[idx].lineGroup;
        size_t endIdx = idx;
        while (endIdx < allRuns.size() && allRuns[endIdx].lineGroup == grp) ++endIdx;

        struct CharOrigin {
            size_t runIdx;
            size_t bytePos;
            bool isSyntheticSpace;
        };
        std::string lineLower;
        std::vector<CharOrigin> origins;
        float prevRight = 0.0f;
        bool hasPrev = false;

        for (size_t ri = idx; ri < endIdx; ++ri) {
            const auto& r = allRuns[ri];
            if (hasPrev && r.docX - prevRight > 2.0f &&
                !lineLower.empty() && lineLower.back() != ' ' &&
                !r.text.empty() && !std::isspace(static_cast<unsigned char>(r.text.front()))) {
                lineLower.push_back(' ');
                origins.push_back({ri, 0, true});
            }
            for (size_t bi = 0; bi < r.text.size(); ++bi) {
                lineLower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(r.text[bi]))));
                origins.push_back({ri, bi, false});
            }
            prevRight = r.docX + r.width;
            hasPrev = true;
        }

        size_t pos = 0;
        while ((pos = lineLower.find(needle, pos)) != std::string::npos && container_->findMatches.size() < 2048) {
            size_t mEnd = pos + needle.size();
            QuickDrawHtmlContainer::FindMatch match;
            float sumY = 0.0f;
            int cntY = 0;

            // Collect per-run highlight boxes for [pos, mEnd) and merge contiguous spans cleanly
            size_t c = pos;
            while (c < mEnd) {
                if (origins[c].isSyntheticSpace) { ++c; continue; }
                size_t runI = origins[c].runIdx;
                size_t startB = origins[c].bytePos;
                size_t endB = startB + 1;
                size_t k = c + 1;
                while (k < mEnd && !origins[k].isSyntheticSpace && origins[k].runIdx == runI) {
                    endB = origins[k].bytePos + 1;
                    ++k;
                }
                const auto& r = allRuns[runI];
                float rx0 = r.docX + measureTextRunPrefix(r, startB);
                float rx1 = r.docX + measureTextRunPrefix(r, std::min(endB, r.text.size()));
                QuickDrawHtmlContainer::FindRect fr{rx0, r.docY, std::max(2.0f, rx1 - rx0), r.height};
                if (!match.rects.empty() && std::fabs(match.rects.back().docY - fr.docY) <= 4.0f &&
                    fr.docX - (match.rects.back().docX + match.rects.back().width) <= 24.0f) {
                    auto& prev = match.rects.back();
                    float newRight = std::max(prev.docX + prev.width, fr.docX + fr.width);
                    prev.docY = std::min(prev.docY, fr.docY);
                    prev.height = std::max(prev.height, fr.height);
                    prev.width = newRight - prev.docX;
                } else {
                    match.rects.push_back(fr);
                }
                sumY += r.docY + r.height * 0.5f;
                ++cntY;
                c = k;
            }
            if (!match.rects.empty()) {
                match.centerY = (cntY > 0) ? (sumY / static_cast<float>(cntY)) : match.rects.front().docY;
                container_->findMatches.push_back(std::move(match));
            }
            pos = mEnd;
        }
        idx = endIdx;
    }

    if (!container_->findMatches.empty()) {
        findCurrentIdx_ = 0;
        int vpH = std::max(1, container_->clientRect.height());
        scrollTo(std::max(0, static_cast<int>(std::lround(container_->findMatches[0].centerY)) - vpH / 2));
    }
    return static_cast<int>(container_->findMatches.size());
}

bool WebEngine::findNext() {
    if (!container_ || container_->findMatches.empty()) return false;
    int n = static_cast<int>(container_->findMatches.size());
    findCurrentIdx_ = (findCurrentIdx_ + 1) % n;
    int vpH = std::max(1, container_->clientRect.height());
    scrollTo(std::max(0, static_cast<int>(std::lround(container_->findMatches[static_cast<size_t>(findCurrentIdx_)].centerY)) - vpH / 2));
    return true;
}

bool WebEngine::findPrev() {
    if (!container_ || container_->findMatches.empty()) return false;
    int n = static_cast<int>(container_->findMatches.size());
    findCurrentIdx_ = (findCurrentIdx_ <= 0) ? (n - 1) : (findCurrentIdx_ - 1);
    int vpH = std::max(1, container_->clientRect.height());
    scrollTo(std::max(0, static_cast<int>(std::lround(container_->findMatches[static_cast<size_t>(findCurrentIdx_)].centerY)) - vpH / 2));
    return true;
}

void WebEngine::clearFind() {
    findQuery_.clear();
    findCurrentIdx_ = -1;
    if (container_) container_->findMatches.clear();
}

int WebEngine::findMatchCount() const {
    return container_ ? static_cast<int>(container_->findMatches.size()) : 0;
}

void WebEngine::endScrollbarDrag() {
    draggingScrollbar_ = false;
    sbHoldPart_ = ScrollbarHoldPart::None;
    sbHoldAccumMs_ = 0;
    sbHoldPastInitialDelay_ = false;
}

bool WebEngine::handleScrollbarDrag(int globalY) {
    if (sbHoldPart_ == ScrollbarHoldPart::PageUp || sbHoldPart_ == ScrollbarHoldPart::PageDown) {
        sbHoldTargetLocalY_ = globalY - lastGlobalSbRect_.top;
        return false;
    }
    if (!draggingScrollbar_) return false;
    int maxScroll = std::max(0, contentHeight_ - lastSbPageH_);
    if (maxScroll <= 0) return false;
    auto g = QuickDraw::computeVScrollBar(lastGlobalSbRect_, scrollY_, maxScroll, lastSbPageH_);
    if (g.thumbRange <= 0) return false;
    int desiredTop = std::clamp(globalY - sbGrabOffsetY_, static_cast<int>(g.track.top),
                                static_cast<int>(g.track.top) + g.thumbRange);
    int rel = desiredTop - g.track.top;
    int newScroll = static_cast<int>((static_cast<int64_t>(rel) * maxScroll + g.thumbRange / 2) / g.thumbRange);
    scrollTo(newScroll);
    return true;
}

bool WebEngine::tickScrollbarHold(int dtMs) {
    if (dtMs <= 0) return false;
    if (sbHoldPart_ == ScrollbarHoldPart::None || sbHoldPart_ == ScrollbarHoldPart::Thumb) {
        return false;
    }
    int maxScroll = std::max(0, contentHeight_ - lastSbPageH_);
    if (maxScroll <= 0) return false;

    sbHoldAccumMs_ += dtMs;
    const int threshold = sbHoldPastInitialDelay_
                              ? ((sbHoldPart_ == ScrollbarHoldPart::PageUp || sbHoldPart_ == ScrollbarHoldPart::PageDown) ? 60 : 50)
                              : 300;
    if (sbHoldAccumMs_ < threshold) return false;

    sbHoldPastInitialDelay_ = true;
    int prevScroll = scrollY_;
    const int stepMs = (sbHoldPart_ == ScrollbarHoldPart::PageUp || sbHoldPart_ == ScrollbarHoldPart::PageDown) ? 60 : 50;
    const int pageStep = std::max(32, lastSbPageH_ - 24);

    int steps = 0;
    while (sbHoldAccumMs_ >= (steps == 0 ? threshold : stepMs) && steps < 8) {
        sbHoldAccumMs_ -= (steps == 0 ? threshold : stepMs);
        ++steps;
        if (sbHoldPart_ == ScrollbarHoldPart::UpArrow) {
            scrollBy(-24);
        } else if (sbHoldPart_ == ScrollbarHoldPart::DownArrow) {
            scrollBy(24);
        } else if (sbHoldPart_ == ScrollbarHoldPart::PageUp || sbHoldPart_ == ScrollbarHoldPart::PageDown) {
            MacRect sbLocal = {0, 0, static_cast<int16_t>(std::max(1, lastSbPageH_)), 16};
            auto g = QuickDraw::computeVScrollBar(sbLocal, scrollY_, maxScroll, lastSbPageH_);
            if (sbHoldPart_ == ScrollbarHoldPart::PageUp) {
                if (sbHoldTargetLocalY_ < g.thumb.top) scrollBy(-pageStep);
                else break;
            } else {
                if (sbHoldTargetLocalY_ >= g.thumb.bottom) scrollBy(pageStep);
                else break;
            }
        }
    }
    return scrollY_ != prevScroll;
}

} // namespace mac
