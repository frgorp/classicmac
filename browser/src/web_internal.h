#pragma once

#include "quickdraw.h"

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
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mac {

constexpr float kPi = 3.14159265358979323846f;

inline std::string toLowerASCII(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string trimASCII(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline std::string escapeHtml(const std::string& in) {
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

inline std::string decodeHtmlEntitiesSimple(const std::string& in) {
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
// Clean-Room SVG & MathML Module (browser/src/web_svg_math.cpp)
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

struct SubPath {
    std::vector<Pt> pts;
    bool closed = false;
};

struct SvgAttrMap {
    std::unordered_map<std::string, std::string> attrs;
    std::string get(const char* k) const {
        auto it = attrs.find(k);
        return (it != attrs.end()) ? it->second : std::string();
    }
    bool has(const char* k) const { return attrs.find(k) != attrs.end(); }
};

bool parseSvgColor(const std::string& raw, RGBA& out, RGBA currentColor);
std::vector<SubPath> parsePathData(const std::string& d);
void rasterizeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                       const std::vector<SubPath>& subs, const Mat2D& xform,
                       const RGBA& color, float opacity, bool evenOdd = false,
                       const LinearGrad* grad = nullptr,
                       const std::vector<uint8_t>* clipMask = nullptr);
void boxBlurRgba(std::vector<uint8_t>& rgba, int w, int h, int radX, int radY);
void compositeRgbaOver(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src,
                       const std::vector<uint8_t>* clipMask = nullptr);
void strokeSubpaths(std::vector<uint8_t>& rgba, int imgW, int imgH,
                    const std::vector<SubPath>& subs, const Mat2D& xform,
                    const RGBA& color, float strokeW, float opacity,
                    const std::vector<uint8_t>* clipMask = nullptr,
                    const std::vector<float>* dashArray = nullptr,
                    float dashOffset = 0.0f);
SvgAttrMap parseTagAttrs(const std::string& tagBody);
bool extractSvgDimensions(const std::string& svgSrc, float& outW, float& outH,
                          float& vbX, float& vbY, float& vbW, float& vbH, bool& hasViewBox);
bool rasterizeSvg(const std::string& svgSrc, int targetW, int targetH,
                  RGBA currentColor, bool hasRootFill, RGBA rootFill,
                  DecodedImage& out);

} // namespace svg

std::string applyMathMlTransforms(const std::string& html);

// =========================================================================
// Pure-C++ Web Crypto & RFC 1950/1951/1952 Compression (browser/src/web_crypto.cpp)
// =========================================================================
std::vector<uint8_t> shaDigestByName(const std::string& alg, const uint8_t* data, size_t len);
size_t shaBlockSize(const std::string& alg);
size_t shaHashLen(const std::string& alg);
std::vector<uint8_t> computeHmac(const std::string& alg, const std::vector<uint8_t>& key,
                                 const uint8_t* msg, size_t msgLen);
std::vector<uint8_t> computePbkdf2(const std::string& alg, const std::vector<uint8_t>& password,
                                   const std::vector<uint8_t>& salt, uint32_t iterations, size_t dkLen);
std::vector<uint8_t> computeHkdf(const std::string& alg, const std::vector<uint8_t>& ikm,
                                 const std::vector<uint8_t>& salt, const std::vector<uint8_t>& info, size_t outLen);
bool aesGcmCrypt(bool encrypt, const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                 const std::vector<uint8_t>& aad, const std::vector<uint8_t>& input, size_t tagBytes,
                 std::vector<uint8_t>& output);
bool aesCbcCrypt(bool encrypt, const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                 const std::vector<uint8_t>& input, std::vector<uint8_t>& output);
bool aesCtrCrypt(const std::vector<uint8_t>& key, const std::vector<uint8_t>& counterInit,
                 int lengthBits, const std::vector<uint8_t>& input, std::vector<uint8_t>& output);
bool aesKeyWrap(const std::vector<uint8_t>& kek, const std::vector<uint8_t>& plainKey,
                std::vector<uint8_t>& output);
bool aesKeyUnwrap(const std::vector<uint8_t>& kek, const std::vector<uint8_t>& wrappedKey,
                  std::vector<uint8_t>& output);
uint32_t mwCrc32(const uint8_t* data, size_t len);
uint32_t mwAdler32(const uint8_t* data, size_t len);
std::vector<uint8_t> mwDeflateRaw(const uint8_t* in, size_t len);
bool mwInflateRaw(const uint8_t* in, size_t len, std::vector<uint8_t>& out, size_t* consumedOut = nullptr);

// =========================================================================
// Pure-C++ CSS Preprocessor & Color Level 4 (browser/src/web_css_preprocess.cpp)
// =========================================================================
bool cssPrefersDark();
void setCssPrefersDark(bool on);
bool evaluateCssSupportsDeclaration(const std::string& rawProp, const std::string& rawVal);
bool evaluateCssSupportsCondition(const std::string& rawCond, int depth = 0);
std::string resolveCssSupportsRules(const std::string& css, int depth = 0);
std::string expandCssLogicalProperties(const std::string& css);
std::string resolveCssColorMix(const std::string& css);
bool parseCssColor4Number(const std::string& tokRaw, double pctScale, double& out, bool& isNone);
size_t findMatchingCssBrace(const std::string& s, size_t openPos);
std::vector<std::string> splitCssTopLevelList(const std::string& s);
std::vector<std::string> splitCssValueTokens(const std::string& val);
bool parseCssBackdropRgba(const std::string& valRaw, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a);
int parseCssScrollPx(const std::string& valRaw);
bool rawTagHasBooleanAttr(const std::string& innerTag, const char* attrName);
std::string lookupCssBorderImage(int idx);
std::string preprocessCssMediaCalc(const std::string& rawCss);
std::string preprocessCssForLitehtml(const std::string& rawCss, int viewportW = 1024, int viewportH = 768);
std::string preprocessHtmlCssForLitehtml(const std::string& html, int viewportW, int viewportH);

} // namespace mac
