#pragma once

#include "memory.h"
#include "fonts.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace mac {

using Pattern = std::array<uint8_t, 8>;

struct RGBColor {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    bool operator==(const RGBColor& o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!=(const RGBColor& o) const { return !(*this == o); }
};

// Classic QuickDraw transfer modes
enum QDMode : int16_t {
    srcCopy    = 0,
    srcOr      = 1,
    srcXor     = 2,
    srcBic     = 3,
    notSrcCopy = 4,
    notSrcOr   = 5,
    notSrcXor  = 6,
    notSrcBic  = 7,
    patCopy    = 8,
    patOr      = 9,
    patXor     = 10,
    patBic     = 11,
    notPatCopy = 12,
    notPatOr   = 13,
    notPatXor  = 14,
    notPatBic  = 15
};

// Classic Mac text styles
enum TextStyleFlags : uint8_t {
    STYLE_PLAIN     = 0x00,
    STYLE_BOLD      = 0x01,
    STYLE_ITALIC    = 0x02,
    STYLE_UNDERLINE = 0x04,
    STYLE_OUTLINE   = 0x08
};

struct GrafState {
    MacRect clipRect   = {0, 0, SCREEN_HEIGHT, SCREEN_WIDTH};
    MacPoint origin    = {0, 0}; // Global offset of port's (0,0)
    MacPoint penLoc    = {0, 0};
    int16_t  penW      = 1;
    int16_t  penH      = 1;
    int16_t  penMode   = patCopy;
    Pattern  penPat    = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    Pattern  backPat   = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    int16_t  txFont    = FONT_CHICAGO;
    uint8_t  txFace    = STYLE_PLAIN;
    int16_t  txMode    = srcOr;
    int16_t  txSize    = 12;
    int16_t  pnVis     = 0;
    RGBColor foreColor = {0, 0, 0};
    RGBColor backColor = {255, 255, 255};
};

// Classic 16x16 Macintosh hardware/QuickDraw cursor
struct MacCursor {
    uint16_t data[16];
    uint16_t mask[16];
    int16_t  hotV;
    int16_t  hotH;
};

enum CursorType {
    CURSOR_ARROW = 0,
    CURSOR_IBEAM = 1,
    CURSOR_WATCH = 2,
    CURSOR_CROSS = 3,
    CURSOR_PLUS  = 4
};

class QuickDraw {
public:
    explicit QuickDraw(Memory& mem);

    void reset();
    void clearScreen(bool black = false);

    // Color Macintosh (Mac II / Color QuickDraw) & Hi-Res (1024x684) mode toggles
    void setColorMode(bool enabled) { colorMode_ = enabled; }
    bool colorMode() const { return colorMode_; }
    void setHiResMode(bool hiRes);
    void syncResolution();
    bool hiResMode() const { return mem_.isHiRes(); }
    int screenWidth() const { return static_cast<int>(mem_.screenWidth()); }
    int screenHeight() const { return static_cast<int>(mem_.screenHeight()); }
    const uint8_t* colorFramebuffer() const { return colorFB_.data(); }

    // Classic Macintosh 16-color palette (System 7 / Mac II)
    static RGBColor macColor(int idx);
    static RGBColor quickDrawOldColor(int32_t qdColorId);

    // Classic 24 QuickDraw patterns
    static const Pattern& pattern(int idx);
    static const Pattern PAT_WHITE;
    static const Pattern PAT_BLACK;
    static const Pattern PAT_GRAY;
    static const Pattern PAT_LTGRAY;
    static const Pattern PAT_DKGRAY;

    static const MacCursor& standardCursor(CursorType type);

    // State management
    GrafState& state() { return st_; }
    const GrafState& state() const { return st_; }
    void setClipRect(const MacRect& r) { st_.clipRect = r; }
    void resetClip() {
        st_.clipRect = {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    }
    void setOrigin(int16_t x, int16_t y) { st_.origin = {y, x}; }
    void setForeColor(RGBColor c) { st_.foreColor = c; }
    void setBackColor(RGBColor c) { st_.backColor = c; }
    void penNormal();

    // Pixel access (global screen coordinates, 0 = white, 1 = black)
    bool getPixelGlobal(int x, int y) const;
    void setPixelGlobal(int x, int y, bool black);
    void setPixelRGBGlobal(int x, int y, RGBColor c);
    void plotPixelLocal(int x, int y, const Pattern& pat, int16_t mode);

    // Direct RGB helpers (automatically fall back to 1-bit B&W when !colorMode_)
    void fillRectRGB(const MacRect& r, RGBColor c);
    void fillPatternColor(const MacRect& r, const Pattern& pat, RGBColor fg, RGBColor bg);
    void drawRainbowApple(int x, int y);
    void drawColorIcon32(const char* const art[32], int dstX, int dstY, bool selected = false);

    // Line & Pen drawing (local port coordinates)
    void moveTo(int16_t x, int16_t y);
    void move(int16_t dx, int16_t dy);
    void lineTo(int16_t x, int16_t y);
    void line(int16_t dx, int16_t dy);

    // Rectangle primitives
    void frameRect(const MacRect& r);
    void paintRect(const MacRect& r);
    void eraseRect(const MacRect& r);
    void invertRect(const MacRect& r);
    void fillRect(const MacRect& r, const Pattern& pat);

    // Rounded Rectangle primitives
    void frameRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH);
    void paintRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH);
    void eraseRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH);
    void invertRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH);
    void fillRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern& pat);

    // Oval primitives
    void frameOval(const MacRect& r);
    void paintOval(const MacRect& r);
    void eraseOval(const MacRect& r);
    void invertOval(const MacRect& r);
    void fillOval(const MacRect& r, const Pattern& pat);

    // Text drawing
    void drawChar(uint8_t ch);
    void drawString(const std::string& s);
    void drawStringAt(int16_t x, int16_t y, const std::string& s);
    void drawCenteredString(const MacRect& r, const std::string& s);

    // Bitmap & Icon blitting
    void drawBitmap1Bit(const uint8_t* bits, int rowBytes, int srcW, int srcH,
                        int dstX, int dstY, int16_t mode = srcCopy);
    void drawIcon32(const uint8_t* iconData, const uint8_t* maskData,
                    int dstX, int dstY, bool inverted = false);
    void drawIcon16(const uint16_t* iconData, int dstX, int dstY, int16_t mode = srcOr);

    // CopyBits directly between emulated RAM BitMaps
    void copyBits(uint32_t srcBaseAddr, int16_t srcRowBytes, const MacRect& srcBounds,
                  uint32_t dstBaseAddr, int16_t dstRowBytes, const MacRect& dstBounds,
                  const MacRect& srcRect, const MacRect& dstRect, int16_t mode);

    // Scroll rectangle in screen buffer
    void scrollRect(const MacRect& r, int16_t dh, int16_t dv);

    // Flood fill inside a local bounding rect (used by MacPaint)
    void floodFill(const MacRect& bounds, int startX, int startY, const Pattern& pat);

    // Classic Macintosh UI helpers
    struct ScrollBarGeom {
        MacRect bar{};
        MacRect upBtn{};
        MacRect downBtn{};
        MacRect track{};
        MacRect thumb{};
        int maxScroll = 0;
        int thumbRange = 0;
    };
    static ScrollBarGeom computeVScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize);
    void drawVScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active);
    void drawHScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active);

    void drawDesktopCorners(); // Iconic rounded black corners of Classic Mac CRT!
    void drawMacOSLogo32(int dstX, int dstY); // Iconic Mac OS 7.5 Picasso blue/white face logo!
    void drawButton(const MacRect& r, const std::string& label, bool isDefault = false, bool pressed = false);
    void drawCheckbox(int x, int y, const std::string& label, bool checked);
    void drawWindowFrame(const MacRect& bounds, const std::string& title, bool active,
                         bool hasCloseBox = true, bool hasGrowBox = false,
                         bool hasZoomBox = false, bool shaded = false);

private:
    Memory& mem_;
    GrafState st_;
    bool colorMode_ = false;
    std::vector<uint8_t> colorFB_; // 512 * 342 * 3 RGB buffer for Color Macintosh mode

    void applyPixelMode(int gx, int gy, bool srcBit, int16_t mode);
    void stampPen(int lx, int ly);
    bool pointInRoundRect(int x, int y, const MacRect& r, int rx, int ry) const;
    bool pointInOval(int x, int y, const MacRect& r) const;
};

} // namespace mac
