// Clean-room SVG & HTML5 MathML Core rasterizer (split from web_engine.cpp)
#include "web_internal.h"

namespace mac {

// =========================================================================
// Pure C++17 Anti-Aliased SVG Rasterizer (Portable x64, Windows, m68k, ppc!)
// =========================================================================
namespace svg {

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

bool parseSvgColor(const std::string& raw, RGBA& out, RGBA currentColor) {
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

std::vector<SubPath> parsePathData(const std::string& d) {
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

void rasterizeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                              const std::vector<SubPath>& subs, const Mat2D& xform,
                              const RGBA& color, float opacity, bool evenOdd,
                       const LinearGrad* grad,
                       const std::vector<uint8_t>* clipMask) {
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

void boxBlurRgba(std::vector<uint8_t>& rgba, int w, int h, int radX, int radY) {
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

void compositeRgbaOver(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src,
                              const std::vector<uint8_t>* clipMask) {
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

void strokeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                           const std::vector<SubPath>& subs, const Mat2D& xform,
                           const RGBA& color, float strokeW, float opacity,
                           const std::vector<uint8_t>* clipMask,
                           const std::vector<float>* dashArray,
                           float dashOffset) {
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

SvgAttrMap parseTagAttrs(const std::string& tagBody) {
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

bool extractSvgDimensions(const std::string& svgSrc, float& outW, float& outH,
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

bool rasterizeSvg(const std::string& svgSrc, int targetW, int targetH,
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
// Clean-Room HTML5 MathML Core -> Crisp Inline <svg> Renderer
// =========================================================================
static std::string encodeUtf8Cp(uint32_t cp) {
    std::string out;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

static std::string decodeMathEntities(const std::string& in) {
    static const std::pair<const char*, const char*> kMathEnt[] = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"},
        {"nbsp", " "}, {"thinsp", " "}, {"ensp", " "}, {"emsp", " "},
        {"pi", "\xCF\x80"}, {"alpha", "\xCE\xB1"}, {"beta", "\xCE\xB2"}, {"gamma", "\xCE\xB3"},
        {"delta", "\xCE\xB4"}, {"epsilon", "\xCE\xB5"}, {"zeta", "\xCE\xB6"}, {"eta", "\xCE\xB7"},
        {"theta", "\xCE\xB8"}, {"lambda", "\xCE\xBB"}, {"mu", "\xCE\xBC"}, {"nu", "\xCE\xBD"},
        {"xi", "\xCE\xBE"}, {"rho", "\xCF\x81"}, {"sigma", "\xCF\x83"}, {"tau", "\xCF\x84"},
        {"phi", "\xCF\x86"}, {"chi", "\xCF\x87"}, {"psi", "\xCF\x88"}, {"omega", "\xCF\x89"},
        {"Delta", "\xCE\x94"}, {"Theta", "\xCE\x98"}, {"Lambda", "\xCE\x9B"},
        {"Sigma", "\xCE\xA3"}, {"Phi", "\xCE\xA6"}, {"Psi", "\xCE\xA8"}, {"Omega", "\xCE\xA9"},
        {"plusmn", "\xC2\xB1"}, {"minus", "\xE2\x88\x92"}, {"times", "\xC3\x97"}, {"divide", "\xC3\xB7"},
        {"middot", "\xC2\xB7"}, {"sdot", "\xC2\xB7"}, {"le", "\xE2\x89\xA4"}, {"ge", "\xE2\x89\xA5"},
        {"ne", "\xE2\x89\xA0"}, {"approx", "\xE2\x89\x88"}, {"equiv", "\xE2\x89\xA1"},
        {"infin", "\xE2\x88\x9E"}, {"radic", "\xE2\x88\x9A"}, {"int", "\xE2\x88\xAB"},
        {"sum", "\xE2\x88\x91"}, {"prod", "\xE2\x88\x8F"}, {"part", "\xE2\x88\x82"},
        {"nabla", "\xE2\x88\x87"}, {"rarr", "\xE2\x86\x92"}, {"larr", "\xE2\x86\x90"},
        {"harr", "\xE2\x86\x94"}, {"rArr", "\xE2\x87\x92"}, {"forall", "\xE2\x88\x80"},
        {"exist", "\xE2\x88\x83"}, {"isin", "\xE2\x88\x88"}, {"notin", "\xE2\x88\x89"},
        {"sub", "\xE2\x8A\x82"}, {"sup", "\xE2\x8A\x83"}, {"cup", "\xE2\x88\xAA"},
        {"cap", "\xE2\x88\xA9"}, {"hellip", "\xE2\x80\xA6"}, {"deg", "\xC2\xB0"},
        {"prime", "\xE2\x80\xB2"}, {"in", "\xE2\x88\x88"},
    };
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            size_t sc = in.find(';', i + 1);
            if (sc != std::string::npos && sc - i <= 14) {
                std::string ent = in.substr(i + 1, sc - i - 1);
                if (!ent.empty() && ent[0] == '#') {
                    uint32_t cp = 0;
                    if (ent.size() >= 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                        for (size_t k = 2; k < ent.size(); ++k) {
                            char c = ent[k];
                            cp *= 16;
                            if (c >= '0' && c <= '9') cp += static_cast<uint32_t>(c - '0');
                            else if (c >= 'a' && c <= 'f') cp += static_cast<uint32_t>(10 + c - 'a');
                            else if (c >= 'A' && c <= 'F') cp += static_cast<uint32_t>(10 + c - 'A');
                            else { cp = 0; break; }
                        }
                    } else {
                        for (size_t k = 1; k < ent.size(); ++k) {
                            if (ent[k] >= '0' && ent[k] <= '9') cp = cp * 10 + static_cast<uint32_t>(ent[k] - '0');
                            else { cp = 0; break; }
                        }
                    }
                    if (cp > 0 && cp <= 0x10FFFF) { out += encodeUtf8Cp(cp); i = sc; continue; }
                }
                bool found = false;
                for (const auto& kv : kMathEnt) {
                    if (ent == kv.first) { out += kv.second; i = sc; found = true; break; }
                }
                if (found) continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}


std::string applyMathMlTransforms(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("<math") == std::string::npos) return html;

    struct MathNode {
        std::string tag;
        svg::SvgAttrMap attrs;
        std::string text;
        std::vector<MathNode> kids;
    };
    struct MathOp {
        enum Kind { Text, Line, Polyline } kind = Text;
        float x = 0, y = 0, x2 = 0, y2 = 0, fontSize = 15.0f, strokeW = 1.2f;
        bool italic = false;
        std::string text;
        std::string color;
        std::string points;
    };
    struct MathBox {
        float w = 0, asc = 0, desc = 0;
        std::vector<MathOp> ops;
        void shift(float dx, float dy) {
            for (auto& op : ops) {
                op.x += dx; op.y += dy;
                if (op.kind == MathOp::Line) { op.x2 += dx; op.y2 += dy; }
                else if (op.kind == MathOp::Polyline) {
                    std::ostringstream oss;
                    size_t p = 0;
                    bool first = true;
                    while (p < op.points.size()) {
                        while (p < op.points.size() && (op.points[p] == ' ' || op.points[p] == ',')) ++p;
                        if (p >= op.points.size()) break;
                        char* ep = nullptr;
                        float px = std::strtof(op.points.c_str() + p, &ep);
                        if (!ep || ep == op.points.c_str() + p) break;
                        p = static_cast<size_t>(ep - op.points.c_str());
                        while (p < op.points.size() && (op.points[p] == ' ' || op.points[p] == ',')) ++p;
                        float py = std::strtof(op.points.c_str() + p, &ep);
                        if (!ep) break;
                        p = static_cast<size_t>(ep - op.points.c_str());
                        if (!first) oss << ' ';
                        first = false;
                        oss << (px + dx) << ',' << (py + dy);
                    }
                    op.points = oss.str();
                }
            }
        }
        void append(const MathBox& b, float dx, float dy) {
            MathBox copy = b;
            copy.shift(dx, dy);
            ops.insert(ops.end(), copy.ops.begin(), copy.ops.end());
        }
    };

    auto stripNs = [](std::string t) {
        size_t c = t.find(':');
        if (c != std::string::npos) t = t.substr(c + 1);
        return toLowerASCII(t);
    };

    auto parseMathSubtree = [&](const std::string& src) -> MathNode {
        MathNode root;
        root.tag = "mrow";
        std::vector<MathNode*> st;
        st.push_back(&root);
        size_t i = 0;
        while (i < src.size()) {
            if (src[i] == '<') {
                if (src.compare(i, 4, "<!--") == 0) {
                    size_t ce = src.find("-->", i + 4);
                    if (ce == std::string::npos) break;
                    i = ce + 3;
                    continue;
                }
                size_t gt = src.find('>', i + 1);
                if (gt == std::string::npos) break;
                std::string raw = src.substr(i + 1, gt - i - 1);
                i = gt + 1;
                if (raw.empty() || raw[0] == '!' || raw[0] == '?') continue;
                if (raw[0] == '/') {
                    size_t ns = 1;
                    while (ns < raw.size() && std::isspace(static_cast<unsigned char>(raw[ns]))) ++ns;
                    size_t ne = ns;
                    while (ne < raw.size() && (std::isalnum(static_cast<unsigned char>(raw[ne])) || raw[ne] == ':' || raw[ne] == '-')) ++ne;
                    std::string ct = stripNs(raw.substr(ns, ne - ns));
                    for (int k = static_cast<int>(st.size()) - 1; k >= 1; --k) {
                        if (st[static_cast<size_t>(k)]->tag == ct) { st.resize(static_cast<size_t>(k)); break; }
                    }
                    continue;
                }
                bool selfClose = (!raw.empty() && raw.back() == '/');
                size_t ne = 0;
                while (ne < raw.size() && (std::isalnum(static_cast<unsigned char>(raw[ne])) || raw[ne] == ':' || raw[ne] == '-')) ++ne;
                std::string ot = stripNs(raw.substr(0, ne));
                MathNode node;
                node.tag = ot;
                node.attrs = svg::parseTagAttrs(raw);
                st.back()->kids.push_back(std::move(node));
                if (!selfClose && st.size() < 32) {
                    st.push_back(&st.back()->kids.back());
                }
            } else {
                size_t lt = src.find('<', i);
                if (lt == std::string::npos) lt = src.size();
                std::string chunk = decodeMathEntities(src.substr(i, lt - i));
                std::string trimmed = trimASCII(chunk);
                if (!trimmed.empty()) st.back()->text += trimmed;
                i = lt;
            }
        }
        return root;
    };

    auto countUtf8Cp = [](const std::string& s) -> size_t {
        size_t n = 0;
        for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
        return n;
    };
    auto measureText = [&](const std::string& txt, float fs, bool italic) -> float {
        if (txt.empty()) return 0.0f;
        if (TrueTypeFonts::instance().available()) {
            float w = TrueTypeFonts::instance().measureText({TTFontFamily::Serif, fs, false, italic}, txt);
            if (w > 0.1f) return w;
        }
        return static_cast<float>(countUtf8Cp(txt)) * fs * 0.56f;
    };
    auto makeTextBox = [&](const std::string& txt, float fs, bool italic, const std::string& color, float padL, float padR) -> MathBox {
        MathBox b;
        float tw = measureText(txt, fs, italic);
        b.w = padL + tw + padR;
        b.asc = fs * 0.76f;
        b.desc = fs * 0.24f;
        if (!txt.empty()) {
            MathOp op;
            op.kind = MathOp::Text;
            op.x = padL;
            op.y = 0.0f;
            op.fontSize = fs;
            op.italic = italic;
            op.text = txt;
            op.color = color;
            b.ops.push_back(std::move(op));
        }
        return b;
    };

    std::function<MathBox(const MathNode&, float, const std::string&, int)> layoutNode =
        [&](const MathNode& n, float fs, const std::string& color, int depth) -> MathBox {
        if (depth > 28) return {};
        std::string col = n.attrs.has("mathcolor") ? n.attrs.get("mathcolor") : color;
        const std::string& t = n.tag;
        if (t == "annotation" || t == "annotation-xml") return {};
        if (t == "mphantom") {
            MathBox inner;
            for (const auto& k : n.kids) {
                MathBox kb = layoutNode(k, fs, col, depth + 1);
                inner.w += kb.w;
                inner.asc = std::max(inner.asc, kb.asc);
                inner.desc = std::max(inner.desc, kb.desc);
            }
            return inner;
        }
        if (t == "mi") {
            std::string mv = toLowerASCII(n.attrs.get("mathvariant"));
            bool isSingle = (countUtf8Cp(n.text) == 1);
            bool italic = (mv == "italic") || (mv.empty() && isSingle && !(n.text.size() == 1 && std::isdigit(static_cast<unsigned char>(n.text[0]))));
            return makeTextBox(n.text, fs, italic, col, 0.4f, italic ? 1.6f : 0.6f);
        }
        if (t == "mn" || t == "mtext") {
            return makeTextBox(n.text, fs, false, col, 0.4f, 0.4f);
        }
        if (t == "mo") {
            const std::string& tx = n.text;
            bool tight = (tx == "(" || tx == ")" || tx == "[" || tx == "]" || tx == "{" || tx == "}" || tx == "," || tx == "." || tx == ";" || tx == "!");
            float pad = tight ? 0.8f : std::max(2.0f, fs * 0.19f);
            return makeTextBox(tx, fs, false, col, pad, pad);
        }
        if (t == "semantics") {
            for (const auto& k : n.kids) {
                if (k.tag != "annotation" && k.tag != "annotation-xml") return layoutNode(k, fs, col, depth + 1);
            }
            return {};
        }
        if (t == "mfrac" && n.kids.size() >= 2) {
            float cfs = std::max(9.0f, fs * 0.88f);
            MathBox num = layoutNode(n.kids[0], cfs, col, depth + 1);
            MathBox den = layoutNode(n.kids[1], cfs, col, depth + 1);
            float axis = fs * 0.28f;
            float gap = std::max(2.0f, fs * 0.14f);
            float fw = std::max(num.w, den.w) + 6.0f;
            MathBox out;
            out.w = fw + 2.0f;
            float numY = -(axis + gap + num.desc);
            float denY = (-axis + gap + den.asc);
            out.asc = std::max(axis + gap + num.desc + num.asc, fs * 0.80f);
            out.desc = std::max(-axis + gap + den.asc + den.desc, fs * 0.28f);
            out.append(num, 1.0f + (fw - num.w) * 0.5f, numY);
            MathOp bar;
            bar.kind = MathOp::Line;
            bar.x = 1.0f; bar.y = -axis; bar.x2 = 1.0f + fw; bar.y2 = -axis;
            bar.strokeW = std::max(1.0f, fs * 0.068f);
            bar.color = col;
            out.ops.push_back(std::move(bar));
            out.append(den, 1.0f + (fw - den.w) * 0.5f, denY);
            return out;
        }
        if (t == "msup" && n.kids.size() >= 2) {
            MathBox base = layoutNode(n.kids[0], fs, col, depth + 1);
            MathBox sup = layoutNode(n.kids[1], std::max(8.5f, fs * 0.68f), col, depth + 1);
            float supY = -std::max(fs * 0.36f, base.asc * 0.48f);
            MathBox out;
            out.w = base.w + sup.w + 0.5f;
            out.asc = std::max(base.asc, -supY + sup.asc);
            out.desc = std::max(base.desc, supY + sup.desc);
            out.append(base, 0.0f, 0.0f);
            out.append(sup, base.w + 0.2f, supY);
            return out;
        }
        if (t == "msub" && n.kids.size() >= 2) {
            MathBox base = layoutNode(n.kids[0], fs, col, depth + 1);
            MathBox sub = layoutNode(n.kids[1], std::max(8.5f, fs * 0.68f), col, depth + 1);
            float subY = std::max(fs * 0.24f, base.desc + fs * 0.08f);
            MathBox out;
            out.w = base.w + sub.w + 0.5f;
            out.asc = std::max(base.asc, -subY + sub.asc);
            out.desc = std::max(base.desc, subY + sub.desc);
            out.append(base, 0.0f, 0.0f);
            out.append(sub, base.w + 0.2f, subY);
            return out;
        }
        if (t == "msubsup" && n.kids.size() >= 3) {
            MathBox base = layoutNode(n.kids[0], fs, col, depth + 1);
            MathBox sub = layoutNode(n.kids[1], std::max(8.5f, fs * 0.66f), col, depth + 1);
            MathBox sup = layoutNode(n.kids[2], std::max(8.5f, fs * 0.66f), col, depth + 1);
            float supY = -std::max(fs * 0.36f, base.asc * 0.48f);
            float subY = std::max(fs * 0.26f, base.desc + fs * 0.10f);
            MathBox out;
            out.w = base.w + std::max(sub.w, sup.w) + 0.8f;
            out.asc = std::max(base.asc, -supY + sup.asc);
            out.desc = std::max(base.desc, subY + sub.desc);
            out.append(base, 0.0f, 0.0f);
            out.append(sub, base.w + 0.2f, subY);
            out.append(sup, base.w + 0.2f, supY);
            return out;
        }
        if (t == "msqrt" || (t == "mroot" && !n.kids.empty())) {
            MathBox rad;
            size_t radCount = (t == "mroot") ? 1 : n.kids.size();
            for (size_t k = 0; k < radCount; ++k) {
                MathBox kb = layoutNode(n.kids[k], fs, col, depth + 1);
                rad.append(kb, rad.w, 0.0f);
                rad.w += kb.w;
                rad.asc = std::max(rad.asc, kb.asc);
                rad.desc = std::max(rad.desc, kb.desc);
            }
            if (rad.asc < fs * 0.72f) rad.asc = fs * 0.72f;
            float idxW = 0.0f;
            MathBox idxBox;
            bool hasIdx = (t == "mroot" && n.kids.size() >= 2);
            if (hasIdx) {
                idxBox = layoutNode(n.kids[1], std::max(8.0f, fs * 0.56f), col, depth + 1);
                idxW = std::max(0.0f, idxBox.w - 3.0f);
            }
            float radW = std::max(9.0f, fs * 0.55f);
            float topY = -(rad.asc + 2.5f);
            float botY = std::max(rad.desc, fs * 0.14f);
            MathBox out;
            out.w = idxW + radW + rad.w + 3.5f;
            out.asc = -topY + 1.5f;
            out.desc = botY + 1.0f;
            if (hasIdx) {
                out.append(idxBox, 0.0f, topY + (botY - topY) * 0.42f);
            }
            MathOp poly;
            poly.kind = MathOp::Polyline;
            poly.strokeW = std::max(1.1f, fs * 0.072f);
            poly.color = col;
            std::ostringstream pts;
            float x0 = idxW + 1.0f;
            pts << x0 << ',' << (topY + (botY - topY) * 0.58f) << ' '
                << (x0 + radW * 0.25f) << ',' << (topY + (botY - topY) * 0.52f) << ' '
                << (x0 + radW * 0.52f) << ',' << botY << ' '
                << (x0 + radW * 0.92f) << ',' << topY << ' '
                << (out.w - 1.5f) << ',' << topY;
            poly.points = pts.str();
            out.ops.push_back(std::move(poly));
            out.append(rad, idxW + radW + 1.0f, 0.0f);
            return out;
        }
        if ((t == "munder" || t == "mover" || t == "munderover") && n.kids.size() >= 2) {
            MathBox base = layoutNode(n.kids[0], fs, col, depth + 1);
            float sfs = std::max(8.5f, fs * 0.65f);
            MathBox over, under;
            bool hasUnder = (t == "munder" || t == "munderover");
            bool hasOver = (t == "mover" || t == "munderover");
            if (hasUnder) under = layoutNode(n.kids[1], sfs, col, depth + 1);
            if (t == "mover") over = layoutNode(n.kids[1], sfs, col, depth + 1);
            else if (t == "munderover" && n.kids.size() >= 3) over = layoutNode(n.kids[2], sfs, col, depth + 1);
            float w = std::max(base.w, std::max(over.w, under.w));
            MathBox out;
            out.w = w;
            out.asc = base.asc + (hasOver ? (over.asc + over.desc + 1.5f) : 0.0f);
            out.desc = base.desc + (hasUnder ? (under.asc + under.desc + 1.5f) : 0.0f);
            out.append(base, (w - base.w) * 0.5f, 0.0f);
            if (hasOver) out.append(over, (w - over.w) * 0.5f, -(base.asc + 1.5f + over.desc));
            if (hasUnder) out.append(under, (w - under.w) * 0.5f, base.desc + 1.5f + under.asc);
            return out;
        }
        // Default row container (<mrow>, <mstyle>, <mpadded>, etc.)
        MathBox row;
        if (n.kids.empty() && !n.text.empty()) return makeTextBox(n.text, fs, false, col, 0.0f, 0.0f);
        for (const auto& k : n.kids) {
            MathBox kb = layoutNode(k, fs, col, depth + 1);
            row.append(kb, row.w, 0.0f);
            row.w += kb.w;
            row.asc = std::max(row.asc, kb.asc);
            row.desc = std::max(row.desc, kb.desc);
        }
        return row;
    };

    std::string out;
    out.reserve(html.size() + 256);
    size_t p = 0;
    while (p < html.size()) {
        size_t st = lhtml.find("<math", p);
        if (st == std::string::npos) { out.append(html, p, html.size() - p); break; }
        size_t after = st + 5;
        if (after < html.size() && (std::isalnum(static_cast<unsigned char>(html[after])) || html[after] == '-')) {
            out.append(html, p, after - p);
            p = after;
            continue;
        }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</math>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { out.append(html, p, html.size() - p); break; }
        out.append(html, p, st - p);
        std::string openInner = html.substr(st + 1, gt - st - 1);
        svg::SvgAttrMap attrs = svg::parseTagAttrs(openInner);
        bool isBlock = (toLowerASCII(attrs.get("display")) == "block");
        std::string color = attrs.has("mathcolor") ? attrs.get("mathcolor") : "#0f172a";
        float baseFs = isBlock ? 18.0f : 15.0f;
        std::string inner = html.substr(gt + 1, en - (gt + 1));
        MathNode root = parseMathSubtree(inner);
        MathBox box = layoutNode(root, baseFs, color, 0);
        if (box.w < 2.0f) {
            out.append(html, st, (en + 7) - st);
        } else {
            float padX = 2.0f, padY = 2.0f;
            int svgW = std::max(4, static_cast<int>(std::ceil(box.w + padX * 2.0f)));
            int svgH = std::max(12, static_cast<int>(std::ceil(box.asc + box.desc + padY * 2.0f)));
            float baselineY = padY + box.asc;
            std::ostringstream svgOut;
            std::string clsAttr = attrs.has("class") ? (" class=\"" + escapeHtml(attrs.get("class")) + "\"") : "";
            std::string idAttr = attrs.has("id") ? (" id=\"" + escapeHtml(attrs.get("id")) + "\"") : "";
            if (isBlock) {
                svgOut << "<math" << idAttr << clsAttr << " data-mw-mathml=\"1\" style=\"display:block;text-align:center;margin:6px 0;line-height:0;\">";
            } else {
                int vAlign = static_cast<int>(std::lround(box.desc + padY));
                svgOut << "<math" << idAttr << clsAttr << " data-mw-mathml=\"1\" style=\"display:inline-block;vertical-align:-" << vAlign << "px;line-height:0;\">";
            }
            svgOut << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << svgW << "\" height=\"" << svgH
                   << "\" viewBox=\"0 0 " << svgW << ' ' << svgH << "\">";
            for (const auto& op : box.ops) {
                if (op.kind == MathOp::Text) {
                    svgOut << "<text x=\"" << (op.x + padX) << "\" y=\"" << (op.y + baselineY)
                           << "\" font-family=\"serif\" font-size=\"" << op.fontSize << "\""
                           << (op.italic ? " font-style=\"italic\"" : "")
                           << " fill=\"" << escapeHtml(op.color) << "\">" << escapeHtml(op.text) << "</text>";
                } else if (op.kind == MathOp::Line) {
                    svgOut << "<line x1=\"" << (op.x + padX) << "\" y1=\"" << (op.y + baselineY)
                           << "\" x2=\"" << (op.x2 + padX) << "\" y2=\"" << (op.y2 + baselineY)
                           << "\" stroke=\"" << escapeHtml(op.color) << "\" stroke-width=\"" << op.strokeW << "\"/>";
                } else if (op.kind == MathOp::Polyline) {
                    MathBox shiftHelper;
                    MathOp cp = op;
                    shiftHelper.ops.push_back(cp);
                    shiftHelper.shift(padX, baselineY);
                    svgOut << "<polyline points=\"" << shiftHelper.ops[0].points
                           << "\" fill=\"none\" stroke=\"" << escapeHtml(op.color)
                           << "\" stroke-width=\"" << op.strokeW << "\"/>";
                }
            }
            svgOut << "</svg></math>";
            out += svgOut.str();
        }
        p = en + 7;
    }
    return out;
}

} // namespace mac
