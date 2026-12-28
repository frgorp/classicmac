#pragma once

#include <cstdint>
#include <string>

namespace mac {

class QuickDraw;
struct MacRect;
struct RGBColor;

enum FontId : int16_t {
    FONT_CHICAGO = 0, // System UI font (12px bold proportional)
    FONT_APPL    = 1, // Application default (Geneva)
    FONT_GENEVA  = 3, // Small crisp proportional (9px)
    FONT_MONACO  = 4  // Monospace (9px / 6x10)
};

// Special MacRoman control glyph codes used in menus/UI
static constexpr uint8_t CHAR_CMD_MARK   = 0x11; // Command cloverleaf
static constexpr uint8_t CHAR_CHECK_MARK = 0x12; // Checkmark
static constexpr uint8_t CHAR_DIAMOND    = 0x13; // Diamond
static constexpr uint8_t CHAR_APPLE_LOGO = 0x14; // Classic Apple icon

struct GlyphBitmap {
    uint8_t width;      // Pixel advance width
    uint8_t height;     // Row count
    int8_t  ascent;     // Baseline offset from top
    uint16_t rows[14];  // Left-aligned MSB at bit 15
};

class BitmapFonts {
public:
    static const GlyphBitmap& getGlyph(int16_t fontId, uint8_t ch);
    static int charWidth(int16_t fontId, uint8_t ch, uint8_t style = 0);
    static int stringWidth(int16_t fontId, const std::string& s, uint8_t style = 0);
    static int lineHeight(int16_t fontId);
    static int fontAscent(int16_t fontId);
    static int fontDescent(int16_t fontId);
};

// =========================================================================
// Anti-Aliased TrueType Font Engine (stb_truetype, portable x64/m68k/ppc)
// =========================================================================
// Discovers system TrueType fonts on Linux/Windows (!MACWEB_REAL_MACOS) and
// renders UTF-8 text with alpha-blended anti-aliasing, kerning, bold/italic
// variants, arbitrary CSS sizes (6px-144px), and Unicode fallback chaining.
// Automatically falls back to BitmapFonts when unavailable or MACWEB_REAL_MACOS.

enum class TTFontFamily : uint8_t {
    Sans = 0,     // Arial / Helvetica / Roboto / Liberation Sans / DejaVu Sans
    Verdana = 1,  // Verdana / Geneva / Tahoma
    Serif = 2,    // Times New Roman / Liberation Serif / DejaVu Serif
    Georgia = 3,  // Georgia / Linux Libertine
    Mono = 4      // Courier New / Liberation Mono / DejaVu Sans Mono
};

struct TTFontMetrics {
    float ascent = 12.0f;
    float descent = 3.0f;
    float height = 16.0f;
    float xHeight = 8.0f;
    float capHeight = 11.0f;
    float underlinePos = 2.0f;
    float underlineThickness = 1.0f;
};

struct TTFontSpec {
    TTFontFamily family = TTFontFamily::Sans;
    float sizePx = 16.0f;
    bool bold = false;
    bool italic = false;
    float letterSpacingPx = 0.0f;
    float wordSpacingPx = 0.0f;
};

class TrueTypeFonts {
public:
    static TrueTypeFonts& instance();

    // Returns true if at least one TrueType face was loaded from disk
    bool available() const;

    // Resolve CSS font-family list (e.g. "'Linux Libertine', Georgia, Times, serif")
    static TTFontFamily matchCssFamily(const std::string& cssFamilyList);

    // Decode next UTF-8 codepoint; advances `i` and returns U+FFFD on invalid bytes
    static uint32_t nextUtf8(const char* s, size_t len, size_t& i);

    // Compute exact font vertical metrics for the requested font spec
    TTFontMetrics metrics(const TTFontSpec& spec);

    // Measure exact UTF-8 string advance width in pixels (with kerning)
    float measureText(const TTFontSpec& spec, const char* utf8, size_t len);
    float measureText(const TTFontSpec& spec, const std::string& utf8);

    // Draw anti-aliased UTF-8 text onto QuickDraw at global/local baseline (x, baselineY).
    // Coordinates `x` and `baselineY` are in QuickDraw LOCAL coordinates (origin is added).
    // Honors QuickDraw clipRect, colorMode(), alpha, and optional extra clip callback.
    void drawText(QuickDraw& qd,
                  const TTFontSpec& spec,
                  const char* utf8,
                  size_t len,
                  float localX,
                  float localBaselineY,
                  RGBColor color,
                  uint8_t alpha = 255);

    // Draw anti-aliased UTF-8 text (or BitmapFonts fallback) directly into an RGBA8 buffer
    // (used by HTML5 <canvas> 2D fillText/strokeText across all platforms).
    void drawTextToRgba(uint8_t* rgba,
                        int bufW,
                        int bufH,
                        const TTFontSpec& spec,
                        const char* utf8,
                        size_t len,
                        float x,
                        float baselineY,
                        RGBColor color,
                        uint8_t alpha = 255);
};

} // namespace mac
