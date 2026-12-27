#pragma once

#include <cstdint>
#include <string>

namespace mac {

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
    uint16_t rows[14];  // Left-aligned MSB at bit (width-1) or bit 15? We use MSB = bit 15 for uniform drawing!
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

} // namespace mac
