#include "quickdraw.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <vector>

namespace mac {

const Pattern QuickDraw::PAT_WHITE  = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
const Pattern QuickDraw::PAT_BLACK  = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
const Pattern QuickDraw::PAT_GRAY   = {0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55};
const Pattern QuickDraw::PAT_LTGRAY = {0x88,0x22,0x88,0x22,0x88,0x22,0x88,0x22};
const Pattern QuickDraw::PAT_DKGRAY = {0x77,0xDD,0x77,0xDD,0x77,0xDD,0x77,0xDD};

// Classic Macintosh II / System 7 16-Color Palette
static const RGBColor kMacPalette[16] = {
    {255, 255, 255}, // 0: White
    {  0,   0,   0}, // 1: Black
    { 51, 102, 204}, // 2: Classic Mac Blue
    { 51, 153, 153}, // 3: System 7 Teal
    {153, 153, 204}, // 4: System 7 Lavender
    { 51, 170,  68}, // 5: Apple Green
    {255, 204,   0}, // 6: Apple Yellow
    {255, 119,   0}, // 7: Apple Orange
    {221,  34,  34}, // 8: Apple Red
    {153,  51, 170}, // 9: Apple Purple
    {102, 170, 221}, // 10: Sky Blue
    {224, 224, 232}, // 11: Platinum Light
    {184, 184, 200}, // 12: Platinum Mid
    {112, 112, 136}, // 13: Platinum Dark
    {248, 240, 212}, // 14: Warm Cream
    { 24,  52, 112}, // 15: Deep Navy
};

RGBColor QuickDraw::macColor(int idx) {
    if (idx < 0) idx = 0;
    return kMacPalette[idx % 16];
}

RGBColor QuickDraw::quickDrawOldColor(int32_t qdColorId) {
    // Classic Inside Macintosh original 8-color QuickDraw constants
    switch (qdColorId) {
        case 30:  return {255, 255, 255}; // whiteColor
        case 33:  return {  0,   0,   0}; // blackColor
        case 69:  return {240, 188,   0}; // yellowColor (slightly deeper for readability on white)
        case 137: return {170,  40, 170}; // magentaColor
        case 205: return {216,  32,  32}; // redColor
        case 273: return {  0, 148, 178}; // cyanColor
        case 341: return { 36, 154,  58}; // greenColor
        case 409: return { 36,  86, 208}; // blueColor
        default:  return {  0,   0,   0};
    }
}

// 24 classic Macintosh QuickDraw patterns (for Desktop, MacPaint, Control Panel, PAT# resources)
static const Pattern kPatterns[24] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 0: White
    {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, // 1: Black
    {0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55}, // 2: Classic 50% Gray
    {0x88,0x22,0x88,0x22,0x88,0x22,0x88,0x22}, // 3: Light Gray (25%)
    {0x77,0xDD,0x77,0xDD,0x77,0xDD,0x77,0xDD}, // 4: Dark Gray (75%)
    {0x80,0x00,0x08,0x00,0x80,0x00,0x08,0x00}, // 5: Very Light Dots
    {0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00}, // 6: Horizontal Stripes
    {0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}, // 7: Vertical Stripes
    {0x88,0x44,0x22,0x11,0x88,0x44,0x22,0x11}, // 8: Diagonal Right
    {0x11,0x22,0x44,0x88,0x11,0x22,0x44,0x88}, // 9: Diagonal Left
    {0xFF,0x80,0x80,0x80,0xFF,0x08,0x08,0x08}, // 10: Classic Brick Wall
    {0xFF,0x88,0x88,0x88,0xFF,0x88,0x88,0x88}, // 11: Grid / Tiles
    {0x99,0x66,0x66,0x99,0x99,0x66,0x66,0x99}, // 12: Checker 2x2
    {0xF0,0xF0,0xF0,0xF0,0x0F,0x0F,0x0F,0x0F}, // 13: Checker 4x4
    {0x81,0x42,0x24,0x18,0x18,0x24,0x42,0x81}, // 14: Diamonds / Crosshatch
    {0xAA,0x00,0x80,0x00,0x88,0x00,0x80,0x00}, // 15: Classic Mac Desk Subtle
    {0xEE,0xDD,0xBB,0x77,0xEE,0xDD,0xBB,0x77}, // 16: Thick Diagonal
    {0xBF,0x00,0xBF,0xBF,0xB0,0xB0,0xB0,0xB0}, // 17: Basketweave
    {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80}, // 18: Fine Slash
    {0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01}, // 19: Fine Backslash
    {0x77,0x89,0x8F,0x8F,0x77,0x98,0xF8,0xF8}, // 20: Woven
    {0xFF,0x80,0x80,0x80,0x80,0x80,0x80,0x80}, // 21: Large Grid
    {0x82,0x44,0x39,0x44,0x82,0x01,0x01,0x01}, // 22: Classic Scales
    {0x55,0xA0,0x40,0x40,0x55,0x0A,0x04,0x04}, // 23: Herringbone
};

const Pattern& QuickDraw::pattern(int idx) {
    if (idx < 0) idx = 0;
    return kPatterns[idx % 24];
}

const MacCursor& QuickDraw::standardCursor(CursorType type) {
    static const MacCursor kArrow = {
        {0x0000,0x4000,0x6000,0x7000,0x7800,0x7C00,0x7E00,0x7F00,
         0x7F80,0x7C00,0x6C00,0x4600,0x0600,0x0300,0x0300,0x0000},
        {0xC000,0xE000,0xF000,0xF800,0xFC00,0xFE00,0xFF00,0xFF80,
         0xFFC0,0xFFE0,0xFE00,0xEF00,0xCF00,0x0780,0x0780,0x0380},
        1, 1
    };
    static const MacCursor kIBeam = {
        {0x39C0,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,
         0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,0x39C0,0x0000},
        {0x39C0,0x1C00,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,
         0x0800,0x0800,0x0800,0x0800,0x0800,0x1C00,0x39C0,0x0000},
        7, 4
    };
    static const MacCursor kWatch = {
        {0x3F00,0x3F00,0x3F00,0x4080,0x8440,0x8440,0x8460,0x9C60,
         0x8040,0x8040,0x4080,0x3F00,0x3F00,0x3F00,0x0000,0x0000},
        {0x3F00,0x3F00,0x7F80,0xFFC0,0xFFC0,0xFFC0,0xFFE0,0xFFE0,
         0xFFC0,0xFFC0,0x7F80,0x3F00,0x3F00,0x3F00,0x0000,0x0000},
        7, 5
    };
    static const MacCursor kCross = {
        {0x0400,0x0400,0x0400,0x0400,0x0400,0xFFE0,0x0400,0x0400,
         0x0400,0x0400,0x0400,0x0000,0x0000,0x0000,0x0000,0x0000},
        {0x0E00,0x0E00,0x0E00,0x0E00,0xFFF0,0xFFF0,0xFFF0,0x0E00,
         0x0E00,0x0E00,0x0E00,0x0000,0x0000,0x0000,0x0000,0x0000},
        5, 5
    };
    switch (type) {
        case CURSOR_IBEAM: return kIBeam;
        case CURSOR_WATCH: return kWatch;
        case CURSOR_CROSS:
        case CURSOR_PLUS:  return kCross;
        default:           return kArrow;
    }
}

QuickDraw::QuickDraw(Memory& mem)
    : mem_(mem), colorFB_(mem.screenWidth() * mem.screenHeight() * 3, 255) {
    reset();
}

void QuickDraw::setHiResMode(bool hiRes) {
    mem_.setScreenMode(hiRes);
    syncResolution();
}

void QuickDraw::syncResolution() {
    size_t wantSize = static_cast<size_t>(mem_.screenWidth()) * mem_.screenHeight() * 3;
    if (colorFB_.size() != wantSize) {
        colorFB_.assign(wantSize, 255);
    }
    resetClip();
    clearScreen(false);
}

void QuickDraw::reset() {
    st_ = GrafState{};
    syncResolution();
}

void QuickDraw::penNormal() {
    st_.penW = 1;
    st_.penH = 1;
    st_.penMode = patCopy;
    st_.penPat = PAT_BLACK;
}

void QuickDraw::clearScreen(bool black) {
    uint8_t* fb = mem_.framebuffer();
    std::memset(fb, black ? 0xFF : 0x00, mem_.screenSize());
    size_t wantSize = static_cast<size_t>(mem_.screenWidth()) * mem_.screenHeight() * 3;
    if (colorFB_.size() != wantSize) colorFB_.resize(wantSize);
    std::memset(colorFB_.data(), black ? 0x00 : 0xFF, colorFB_.size());
}

bool QuickDraw::getPixelGlobal(int x, int y) const {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return false;
    const uint8_t* fb = mem_.framebuffer();
    uint8_t byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    return (byte & (0x80u >> (x & 7))) != 0;
}

void QuickDraw::setPixelGlobal(int x, int y, bool black) {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return;
    uint8_t* fb = mem_.framebuffer();
    uint8_t& byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (black) byte |= mask;
    else byte &= ~mask;

    RGBColor c = black ? st_.foreColor : st_.backColor;
    size_t idx = static_cast<size_t>((y * sw + x) * 3);
    colorFB_[idx + 0] = c.r;
    colorFB_[idx + 1] = c.g;
    colorFB_[idx + 2] = c.b;
}

void QuickDraw::setPixelRGBGlobal(int x, int y, RGBColor c) {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return;
    if (x < st_.clipRect.left || x >= st_.clipRect.right ||
        y < st_.clipRect.top  || y >= st_.clipRect.bottom) return;

    // Also update 1-bit framebuffer using luminance threshold so Mono/ScrnBase stays coherent
    int lum = (c.r * 3 + c.g * 6 + c.b) / 10;
    uint8_t* fb = mem_.framebuffer();
    uint8_t& byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (lum < 140) byte |= mask;
    else byte &= ~mask;

    size_t idx = static_cast<size_t>((y * sw + x) * 3);
    colorFB_[idx + 0] = c.r;
    colorFB_[idx + 1] = c.g;
    colorFB_[idx + 2] = c.b;
}

void QuickDraw::applyPixelMode(int gx, int gy, bool srcBit, int16_t mode) {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (gx < 0 || gx >= sw || gy < 0 || gy >= sh) return;
    if (gx < st_.clipRect.left || gx >= st_.clipRect.right ||
        gy < st_.clipRect.top  || gy >= st_.clipRect.bottom) return;

    int m = mode & 7;
    if (m >= 4) {
        srcBit = !srcBit;
        m -= 4;
    }
    bool dst = getPixelGlobal(gx, gy);
    size_t cidx = static_cast<size_t>((gy * sw + gx) * 3);

    bool out = dst;
    switch (m) {
        case 0: // Copy
            out = srcBit;
            setPixelGlobal(gx, gy, out);
            return;
        case 1: // Or (draw foreground ink only where srcBit=1)
            if (srcBit) setPixelGlobal(gx, gy, true);
            return;
        case 2: // Xor (invert pixel where srcBit=1)
            if (srcBit) {
                uint8_t* fb = mem_.framebuffer();
                uint8_t& byte = fb[gy * mem_.screenRowBytes() + (gx >> 3)];
                byte ^= static_cast<uint8_t>(0x80u >> (gx & 7));
                colorFB_[cidx + 0] = static_cast<uint8_t>(255 - colorFB_[cidx + 0]);
                colorFB_[cidx + 1] = static_cast<uint8_t>(255 - colorFB_[cidx + 1]);
                colorFB_[cidx + 2] = static_cast<uint8_t>(255 - colorFB_[cidx + 2]);
            }
            return;
        case 3: // Bic (erase to background where srcBit=1)
            if (srcBit) setPixelGlobal(gx, gy, false);
            return;
    }
}

void QuickDraw::plotPixelLocal(int x, int y, const Pattern& pat, int16_t mode) {
    int gx = x + st_.origin.h;
    int gy = y + st_.origin.v;
    uint8_t row = pat[gy & 7];
    bool patBit = (row & (0x80u >> (gx & 7))) != 0;
    applyPixelMode(gx, gy, patBit, mode);
}

void QuickDraw::fillRectRGB(const MacRect& r, RGBColor c) {
    if (r.empty()) return;
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int x0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
    int y0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
    int x1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(sw, st_.clipRect.right));
    int y1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(sh, st_.clipRect.bottom));
    if (x0 >= x1 || y0 >= y1) return;

    bool isDark = ((c.r * 3 + c.g * 6 + c.b) / 10) < 140;
    uint8_t* fb = mem_.framebuffer();
    int rowBytes = static_cast<int>(mem_.screenRowBytes());

    for (int gy = y0; gy < y1; ++gy) {
        uint8_t* cPtr = colorFB_.data() + static_cast<size_t>((gy * sw + x0) * 3);
        uint8_t* bRow = fb + gy * rowBytes;
        for (int gx = x0; gx < x1; ++gx) {
            cPtr[0] = c.r;
            cPtr[1] = c.g;
            cPtr[2] = c.b;
            cPtr += 3;
            uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
            if (isDark) bRow[gx >> 3] |= mask;
            else bRow[gx >> 3] &= static_cast<uint8_t>(~mask);
        }
    }
}

void QuickDraw::fillPatternColor(const MacRect& r, const Pattern& pat, RGBColor fg, RGBColor bg) {
    if (r.empty()) return;
    GrafState saved = st_;
    st_.foreColor = fg;
    st_.backColor = bg;
    fillRect(r, pat);
    st_ = saved;
}

void QuickDraw::drawRainbowApple(int x, int y) {
    // Classic 6-stripe Macintosh Rainbow Apple logo (10x11 pixel art)!
    static const char* art[11] = {
        ".....##...",
        "....##....",
        "....#.....",
        ".###..###.",
        "########..",
        "#######...",
        "#######...",
        "########..",
        "#########.",
        ".#######..",
        "..##.##..."
    };
    static const RGBColor stripes[11] = {
        { 58, 178,  66}, // leaf green
        { 58, 178,  66}, // leaf green
        { 58, 178,  66}, // leaf green
        { 58, 178,  66}, // green stripe
        { 58, 178,  66}, // green stripe
        {245, 192,   0}, // yellow stripe
        {242, 126,   0}, // orange stripe
        {220,  42,  42}, // red stripe
        {150,  58, 168}, // purple stripe
        { 36, 132, 224}, // blue stripe
        { 36, 132, 224}, // blue stripe
    };
    for (int r = 0; r < 11; ++r) {
        for (int c = 0; c < 10; ++c) {
            if (art[r][c] == '#') {
                if (colorMode_) {
                    setPixelRGBGlobal(x + c + st_.origin.h, y + r + st_.origin.v, stripes[r]);
                } else {
                    applyPixelMode(x + c + st_.origin.h, y + r + st_.origin.v, true, srcOr);
                }
            }
        }
    }
}

void QuickDraw::drawColorIcon32(const char* const art[32], int dstX, int dstY, bool selected) {
    auto charToRGB = [](char ch, bool& isDark) -> RGBColor {
        isDark = false;
        switch (ch) {
            case '#': isDark = true;  return {  0,   0,   0};
            case 'W': isDark = false; return {255, 255, 255};
            case 'G': isDark = false; return {208, 212, 222}; // Platinum
            case 'D': isDark = true;  return {116, 120, 138}; // Dark slate
            case 'B': isDark = true;  return { 48, 102, 204}; // Mac Blue
            case 'S': isDark = false; return {136, 194, 240}; // Sky Blue
            case 'E': isDark = true;  return { 44, 184,  76}; // Green LED
            case 'R': isDark = true;  return {218,  44,  44}; // Apple Red
            case 'Y': isDark = false; return {252, 210,  28}; // Gold/Yellow
            case 'O': isDark = true;  return {240, 124,  24}; // Orange
            case 'P': isDark = true;  return {148,  60, 174}; // Purple
            case 'C': isDark = false; return {244, 236, 210}; // Warm Mac Cream
            default:  return {255, 255, 255};
        }
    };

    for (int y = 0; y < 32; ++y) {
        const char* row = art[y];
        for (int x = 0; x < 32; ++x) {
            char ch = row[x];
            if (ch == '.') continue;
            int gx = dstX + x + st_.origin.h;
            int gy = dstY + y + st_.origin.v;
            bool isDark = false;
            RGBColor c = charToRGB(ch, isDark);
            if (colorMode_) {
                if (selected) {
                    // Authentic System 7 Color Icon selection: darken by 50%!
                    c.r = static_cast<uint8_t>(c.r / 2);
                    c.g = static_cast<uint8_t>(c.g / 2);
                    c.b = static_cast<uint8_t>((c.b * 3) / 5);
                }
                setPixelRGBGlobal(gx, gy, c);
            } else {
                // Classic 1-bit monochrome rendering
                bool bit = (ch == '#');
                if (selected) bit = !bit;
                applyPixelMode(gx, gy, bit, srcCopy);
            }
        }
    }
}

void QuickDraw::stampPen(int lx, int ly) {
    if (st_.pnVis < 0) return;
    for (int dy = 0; dy < st_.penH; ++dy) {
        for (int dx = 0; dx < st_.penW; ++dx) {
            plotPixelLocal(lx + dx, ly + dy, st_.penPat, st_.penMode);
        }
    }
}

void QuickDraw::moveTo(int16_t x, int16_t y) {
    st_.penLoc.h = x;
    st_.penLoc.v = y;
}

void QuickDraw::move(int16_t dx, int16_t dy) {
    st_.penLoc.h += dx;
    st_.penLoc.v += dy;
}

void QuickDraw::lineTo(int16_t x2, int16_t y2) {
    int x1 = st_.penLoc.h;
    int y1 = st_.penLoc.v;
    int dx = std::abs(x2 - x1);
    int dy = std::abs(y2 - y1);
    int sx = (x1 < x2) ? 1 : -1;
    int sy = (y1 < y2) ? 1 : -1;
    int err = dx - dy;

    while (true) {
        stampPen(x1, y1);
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x1 += sx; }
        if (e2 <  dx) { err += dx; y1 += sy; }
    }
    st_.penLoc.h = x2;
    st_.penLoc.v = y2;
}

void QuickDraw::line(int16_t dx, int16_t dy) {
    lineTo(static_cast<int16_t>(st_.penLoc.h + dx),
           static_cast<int16_t>(st_.penLoc.v + dy));
}

void QuickDraw::fillRect(const MacRect& r, const Pattern& pat) {
    if (r.empty()) return;
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int x0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
    int y0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
    int x1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(sw, st_.clipRect.right));
    int y1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(sh, st_.clipRect.bottom));
    if (x0 >= x1 || y0 >= y1) return;

    const RGBColor fg = st_.foreColor;
    const RGBColor bg = st_.backColor;
    uint8_t* fb = mem_.framebuffer();
    int rowBytes = static_cast<int>(mem_.screenRowBytes());

    for (int gy = y0; gy < y1; ++gy) {
        uint8_t patRow = pat[gy & 7];
        uint8_t* cPtr = colorFB_.data() + static_cast<size_t>((gy * sw + x0) * 3);
        uint8_t* bRow = fb + gy * rowBytes;

        if (patRow == 0x00) {
            for (int gx = x0; gx < x1; ++gx) {
                cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b; cPtr += 3;
                bRow[gx >> 3] &= static_cast<uint8_t>(~(0x80u >> (gx & 7)));
            }
        } else if (patRow == 0xFF) {
            for (int gx = x0; gx < x1; ++gx) {
                cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b; cPtr += 3;
                bRow[gx >> 3] |= static_cast<uint8_t>(0x80u >> (gx & 7));
            }
        } else {
            for (int gx = x0; gx < x1; ++gx) {
                uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                if (patRow & mask) {
                    cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b;
                    bRow[gx >> 3] |= mask;
                } else {
                    cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b;
                    bRow[gx >> 3] &= static_cast<uint8_t>(~mask);
                }
                cPtr += 3;
            }
        }
    }
}

void QuickDraw::paintRect(const MacRect& r) {
    if (r.empty()) return;
    if (st_.penMode == patCopy || st_.penMode == srcCopy) {
        fillRect(r, st_.penPat);
        return;
    }
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            plotPixelLocal(x, y, st_.penPat, st_.penMode);
        }
    }
}

void QuickDraw::eraseRect(const MacRect& r) {
    fillRect(r, st_.backPat);
}

void QuickDraw::invertRect(const MacRect& r) {
    if (r.empty()) return;
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            plotPixelLocal(x, y, PAT_BLACK, patXor);
        }
    }
}

void QuickDraw::frameRect(const MacRect& r) {
    if (r.empty()) return;
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    paintRect({r.top, r.left, static_cast<int16_t>(std::min<int>(r.bottom, r.top + ph)), r.right});
    paintRect({static_cast<int16_t>(std::max<int>(r.top, r.bottom - ph)), r.left, r.bottom, r.right});
    paintRect({static_cast<int16_t>(r.top + ph), r.left, static_cast<int16_t>(r.bottom - ph), static_cast<int16_t>(std::min<int>(r.right, r.left + pw))});
    paintRect({static_cast<int16_t>(r.top + ph), static_cast<int16_t>(std::max<int>(r.left, r.right - pw)), static_cast<int16_t>(r.bottom - ph), r.right});
}

bool QuickDraw::pointInRoundRect(int x, int y, const MacRect& r, int rx, int ry) const {
    if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) return false;
    if (rx <= 0 || ry <= 0) return true;
    int leftEdge   = r.left + rx;
    int rightEdge  = r.right - rx;
    int topEdge    = r.top + ry;
    int bottomEdge = r.bottom - ry;
    double cx = 0, cy = 0;
    if (x < leftEdge && y < topEdge) { cx = leftEdge - 0.5; cy = topEdge - 0.5; }
    else if (x >= rightEdge && y < topEdge) { cx = rightEdge - 0.5; cy = topEdge - 0.5; }
    else if (x < leftEdge && y >= bottomEdge) { cx = leftEdge - 0.5; cy = bottomEdge - 0.5; }
    else if (x >= rightEdge && y >= bottomEdge) { cx = rightEdge - 0.5; cy = bottomEdge - 0.5; }
    else return true;

    double dx = (x - cx) / rx;
    double dy = (y - cy) / ry;
    return (dx * dx + dy * dy) <= 1.0;
}

void QuickDraw::fillRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern& pat) {
    if (r.empty()) return;
    int rx = std::min<int>(ovalW / 2, r.width() / 2);
    int ry = std::min<int>(ovalH / 2, r.height() / 2);
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInRoundRect(x, y, r, rx, ry)) {
                plotPixelLocal(x, y, pat, patCopy);
            }
        }
    }
}

void QuickDraw::paintRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    if (r.empty()) return;
    int rx = std::min<int>(ovalW / 2, r.width() / 2);
    int ry = std::min<int>(ovalH / 2, r.height() / 2);
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInRoundRect(x, y, r, rx, ry)) {
                plotPixelLocal(x, y, st_.penPat, st_.penMode);
            }
        }
    }
}

void QuickDraw::eraseRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    fillRoundRect(r, ovalW, ovalH, st_.backPat);
}

void QuickDraw::invertRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    if (r.empty()) return;
    int rx = std::min<int>(ovalW / 2, r.width() / 2);
    int ry = std::min<int>(ovalH / 2, r.height() / 2);
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInRoundRect(x, y, r, rx, ry)) {
                plotPixelLocal(x, y, PAT_BLACK, patXor);
            }
        }
    }
}

void QuickDraw::frameRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    if (r.empty()) return;
    int rx = std::min<int>(ovalW / 2, r.width() / 2);
    int ry = std::min<int>(ovalH / 2, r.height() / 2);
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    MacRect inner = {
        static_cast<int16_t>(r.top + ph),
        static_cast<int16_t>(r.left + pw),
        static_cast<int16_t>(r.bottom - ph),
        static_cast<int16_t>(r.right - pw)
    };
    int irx = std::max(0, rx - pw);
    int iry = std::max(0, ry - ph);
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInRoundRect(x, y, r, rx, ry) &&
                (inner.empty() || !pointInRoundRect(x, y, inner, irx, iry))) {
                plotPixelLocal(x, y, st_.penPat, st_.penMode);
            }
        }
    }
}

bool QuickDraw::pointInOval(int x, int y, const MacRect& r) const {
    if (r.empty()) return false;
    double rx = r.width() * 0.5;
    double ry = r.height() * 0.5;
    double cx = r.left + rx - 0.5;
    double cy = r.top + ry - 0.5;
    double dx = (x - cx) / rx;
    double dy = (y - cy) / ry;
    return (dx * dx + dy * dy) <= 1.0;
}

void QuickDraw::fillOval(const MacRect& r, const Pattern& pat) {
    if (r.empty()) return;
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInOval(x, y, r)) {
                plotPixelLocal(x, y, pat, patCopy);
            }
        }
    }
}

void QuickDraw::paintOval(const MacRect& r) {
    if (r.empty()) return;
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInOval(x, y, r)) {
                plotPixelLocal(x, y, st_.penPat, st_.penMode);
            }
        }
    }
}

void QuickDraw::eraseOval(const MacRect& r) {
    fillOval(r, st_.backPat);
}

void QuickDraw::invertOval(const MacRect& r) {
    if (r.empty()) return;
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInOval(x, y, r)) {
                plotPixelLocal(x, y, PAT_BLACK, patXor);
            }
        }
    }
}

void QuickDraw::frameOval(const MacRect& r) {
    if (r.empty()) return;
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    MacRect inner = {
        static_cast<int16_t>(r.top + ph),
        static_cast<int16_t>(r.left + pw),
        static_cast<int16_t>(r.bottom - ph),
        static_cast<int16_t>(r.right - pw)
    };
    for (int y = r.top; y < r.bottom; ++y) {
        for (int x = r.left; x < r.right; ++x) {
            if (pointInOval(x, y, r) && (inner.empty() || !pointInOval(x, y, inner))) {
                plotPixelLocal(x, y, st_.penPat, st_.penMode);
            }
        }
    }
}

void QuickDraw::drawChar(uint8_t ch) {
    const GlyphBitmap& g = BitmapFonts::getGlyph(st_.txFont, ch);
    int baseX = st_.penLoc.h + st_.origin.h;
    int topY  = st_.penLoc.v + st_.origin.v - g.ascent;
    bool bold = (st_.txFace & STYLE_BOLD) != 0;
    bool italic = (st_.txFace & STYLE_ITALIC) != 0;

    for (int row = 0; row < g.height; ++row) {
        uint16_t bits = g.rows[row];
        if (bold) bits |= (bits >> 1);
        int slant = italic ? ((g.height - row) / 4) : 0;
        for (int col = 0; col < 16 && col < g.width + (bold ? 1 : 0); ++col) {
            bool bit = (bits & (0x8000u >> col)) != 0;
            if (bit || st_.txMode == srcCopy || st_.txMode == notSrcCopy) {
                applyPixelMode(baseX + col + slant, topY + row, bit, st_.txMode);
            }
        }
    }

    int adv = BitmapFonts::charWidth(st_.txFont, ch, st_.txFace);
    if (st_.txFace & STYLE_UNDERLINE) {
        int uy = st_.penLoc.v + st_.origin.v + 1;
        for (int x = 0; x < adv; ++x) {
            applyPixelMode(baseX + x, uy, true, st_.txMode);
        }
    }
    st_.penLoc.h += static_cast<int16_t>(adv);
}

void QuickDraw::drawString(const std::string& s) {
    for (unsigned char ch : s) {
        drawChar(ch);
    }
}

void QuickDraw::drawStringAt(int16_t x, int16_t y, const std::string& s) {
    moveTo(x, y);
    drawString(s);
}

void QuickDraw::drawCenteredString(const MacRect& r, const std::string& s) {
    int w = BitmapFonts::stringWidth(st_.txFont, s, st_.txFace);
    int asc = BitmapFonts::fontAscent(st_.txFont);
    int desc = BitmapFonts::fontDescent(st_.txFont);
    int x = r.left + (r.width() - w) / 2;
    int y = r.top + (r.height() + asc - desc) / 2;
    drawStringAt(static_cast<int16_t>(x), static_cast<int16_t>(y), s);
}

void QuickDraw::drawBitmap1Bit(const uint8_t* bits, int rowBytes, int srcW, int srcH,
                               int dstX, int dstY, int16_t mode) {
    for (int y = 0; y < srcH; ++y) {
        for (int x = 0; x < srcW; ++x) {
            bool bit = (bits[y * rowBytes + (x >> 3)] & (0x80u >> (x & 7))) != 0;
            applyPixelMode(dstX + x + st_.origin.h, dstY + y + st_.origin.v, bit, mode);
        }
    }
}

void QuickDraw::drawIcon32(const uint8_t* iconData, const uint8_t* maskData,
                           int dstX, int dstY, bool inverted) {
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            int idx = y * 4 + (x >> 3);
            uint8_t m = static_cast<uint8_t>(0x80u >> (x & 7));
            bool maskBit = maskData ? ((maskData[idx] & m) != 0) : true;
            if (!maskBit) continue;
            bool imgBit = (iconData[idx] & m) != 0;
            if (inverted) imgBit = !imgBit;
            applyPixelMode(dstX + x + st_.origin.h, dstY + y + st_.origin.v, imgBit, srcCopy);
        }
    }
}

void QuickDraw::drawIcon16(const uint16_t* iconData, int dstX, int dstY, int16_t mode) {
    for (int y = 0; y < 16; ++y) {
        uint16_t row = iconData[y];
        for (int x = 0; x < 16; ++x) {
            bool bit = (row & (0x8000u >> x)) != 0;
            if (bit || mode == srcCopy) {
                applyPixelMode(dstX + x + st_.origin.h, dstY + y + st_.origin.v, bit, mode);
            }
        }
    }
}

void QuickDraw::copyBits(uint32_t srcBaseAddr, int16_t srcRowBytes, const MacRect& srcBounds,
                         uint32_t dstBaseAddr, int16_t dstRowBytes, const MacRect& dstBounds,
                         const MacRect& srcRect, const MacRect& dstRect, int16_t mode) {
    if (srcRect.empty() || dstRect.empty() || srcRowBytes <= 0 || dstRowBytes <= 0) return;

    int dw = dstRect.width();
    int dh = dstRect.height();
    int sw = srcRect.width();
    int sh = srcRect.height();

    std::vector<uint8_t> tmp(static_cast<size_t>(dw * dh), 0);
    for (int dy = 0; dy < dh; ++dy) {
        int sy = srcRect.top + (dy * sh) / dh - srcBounds.top;
        for (int dx = 0; dx < dw; ++dx) {
            int sx = srcRect.left + (dx * sw) / dw - srcBounds.left;
            if (sx < 0 || sy < 0 || sx >= srcRowBytes * 8) continue;
            uint8_t b = mem_.read8(srcBaseAddr + static_cast<uint32_t>(sy * srcRowBytes + (sx >> 3)));
            tmp[static_cast<size_t>(dy * dw + dx)] = (b & (0x80u >> (sx & 7))) ? 1 : 0;
        }
    }

    bool dstIsScreen = ((dstBaseAddr & 0x00FFFFFFu) == mem_.screenBase());
    for (int dy = 0; dy < dh; ++dy) {
        int gy = dstRect.top + dy - dstBounds.top;
        for (int dx = 0; dx < dw; ++dx) {
            int gx = dstRect.left + dx - dstBounds.left;
            bool srcBit = tmp[static_cast<size_t>(dy * dw + dx)] != 0;
            if (dstIsScreen) {
                applyPixelMode(gx, gy, srcBit, mode);
            } else {
                if (gx < 0 || gy < 0 || gx >= dstRowBytes * 8) continue;
                uint32_t addr = dstBaseAddr + static_cast<uint32_t>(gy * dstRowBytes + (gx >> 3));
                uint8_t byte = mem_.read8(addr);
                uint8_t bitMask = static_cast<uint8_t>(0x80u >> (gx & 7));
                bool dstBit = (byte & bitMask) != 0;
                int m = mode & 7;
                if (m >= 4) { srcBit = !srcBit; m -= 4; }
                bool out = dstBit;
                if (m == 0) out = srcBit;
                else if (m == 1) out = dstBit || srcBit;
                else if (m == 2) out = dstBit != srcBit;
                else if (m == 3) out = dstBit && !srcBit;
                if (out) byte |= bitMask; else byte &= ~bitMask;
                mem_.write8(addr, byte);
            }
        }
    }
}

void QuickDraw::scrollRect(const MacRect& r, int16_t dh, int16_t dv) {
    if (r.empty()) return;
    int w = r.width();
    int h = r.height();
    std::vector<uint8_t> snap(static_cast<size_t>(w * h), 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            snap[static_cast<size_t>(y * w + x)] =
                getPixelGlobal(r.left + x + st_.origin.h, r.top + y + st_.origin.v) ? 1 : 0;
        }
    }
    eraseRect(r);
    for (int y = 0; y < h; ++y) {
        int ny = y + dv;
        if (ny < 0 || ny >= h) continue;
        for (int x = 0; x < w; ++x) {
            int nx = x + dh;
            if (nx < 0 || nx >= w) continue;
            applyPixelMode(r.left + nx + st_.origin.h, r.top + ny + st_.origin.v,
                           snap[static_cast<size_t>(y * w + x)] != 0, srcCopy);
        }
    }
}

void QuickDraw::floodFill(const MacRect& bounds, int startX, int startY, const Pattern& pat) {
    if (!bounds.contains(startX, startY)) return;
    int w = bounds.width();
    int h = bounds.height();
    int sx = startX - bounds.left;
    int sy = startY - bounds.top;
    bool target = getPixelGlobal(startX + st_.origin.h, startY + st_.origin.v);

    std::vector<uint8_t> visited(static_cast<size_t>(w * h), 0);
    std::queue<std::pair<int, int>> q;
    q.push({sx, sy});
    visited[static_cast<size_t>(sy * w + sx)] = 1;

    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        int lx = bounds.left + cx;
        int ly = bounds.top + cy;
        plotPixelLocal(lx, ly, pat, patCopy);

        const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (auto& d : dirs) {
            int nx = cx + d[0];
            int ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            size_t idx = static_cast<size_t>(ny * w + nx);
            if (visited[idx]) continue;
            if (getPixelGlobal(bounds.left + nx + st_.origin.h, bounds.top + ny + st_.origin.v) == target) {
                visited[idx] = 1;
                q.push({nx, ny});
            }
        }
    }
}

void QuickDraw::drawDesktopCorners() {
    GrafState saved = st_;
    st_.foreColor = {0, 0, 0};
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    static const int cornerCut[5] = {5, 3, 2, 1, 1};
    for (int r = 0; r < 5; ++r) {
        int n = cornerCut[r];
        for (int c = 0; c < n; ++c) {
            setPixelGlobal(c, r, true);
            setPixelGlobal(sw - 1 - c, r, true);
            setPixelGlobal(c, sh - 1 - r, true);
            setPixelGlobal(sw - 1 - c, sh - 1 - r, true);
        }
    }
    st_ = saved;
}

void QuickDraw::drawButton(const MacRect& r, const std::string& label, bool isDefault, bool pressed) {
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};
    st_.txFont = FONT_CHICAGO;
    st_.txFace = STYLE_PLAIN;

    if (isDefault) {
        MacRect outer = {static_cast<int16_t>(r.top - 4), static_cast<int16_t>(r.left - 4),
                         static_cast<int16_t>(r.bottom + 4), static_cast<int16_t>(r.right + 4)};
        st_.penW = 3; st_.penH = 3;
        if (colorMode_) st_.foreColor = {48, 86, 168};
        frameRoundRect(outer, 16, 16);
        st_.foreColor = {0, 0, 0};
        st_.penW = 1; st_.penH = 1;
    }

    if (pressed) {
        if (colorMode_) st_.foreColor = {48, 102, 204};
        fillRoundRect(r, 10, 10, PAT_BLACK);
        st_.txMode = srcBic;
        drawCenteredString(r, label);
    } else {
        fillRoundRect(r, 10, 10, PAT_WHITE);
        frameRoundRect(r, 10, 10);
        st_.txMode = srcOr;
        drawCenteredString(r, label);
    }
    st_ = saved;
}

void QuickDraw::drawCheckbox(int x, int y, const std::string& label, bool checked) {
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};
    MacRect box = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                   static_cast<int16_t>(y + 12), static_cast<int16_t>(x + 12)};
    fillRect(box, PAT_WHITE);
    frameRect(box);
    if (checked) {
        if (colorMode_) st_.foreColor = {44, 92, 196};
        moveTo(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2));
        lineTo(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 9));
        moveTo(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 2));
        lineTo(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 9));
        st_.foreColor = {0, 0, 0};
    }
    st_.txFont = FONT_CHICAGO;
    st_.txFace = STYLE_PLAIN;
    st_.txMode = srcOr;
    drawStringAt(static_cast<int16_t>(x + 17), static_cast<int16_t>(y + 10), label);
    st_ = saved;
}

void QuickDraw::drawMacOSLogo32(int dstX, int dstY) {
    // Iconic Mac OS 7.5 blue/sky-blue smiling Picasso face logo (32x32)
    static const char* const art[32] = {
        "................................",
        "..############################..",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBBBB#SSSSSSSSSSSSS#.",
        ".#BBBBBBB##BBBB#SSSS##SSSSSSSS#.",
        ".#BBBBBBB##BBB#SSSSS##SSSSSSSS#.",
        ".#BBBBBBBBBBB#SSSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBB#SSSSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBB#SSSSSSSSSSSSSSSSSS#.",
        ".#BBBBBBBB#SSSSSSSSSSSSSSSSSSS#.",
        ".#BBBBBBB#SSSSSSSSSSSSSSSSSSSS#.",
        ".#BBBBBBB#######SSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBB#SSSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBB#SSSSSSSSSSSSSSSS#.",
        ".#BBBBBB#BBBB#SSSSSSS#SSSSSSSS#.",
        ".#BBBBBBB##BB#SSSSS##SSSSSSSSS#.",
        ".#BBBBBBBBB####SS##SSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        ".#BBBBBBBBBBBB#SSSSSSSSSSSSSSS#.",
        "..############################..",
        "................................",
        "................................"
    };
    drawColorIcon32(art, dstX, dstY, false);
}

void QuickDraw::drawWindowFrame(const MacRect& bounds, const std::string& title, bool active,
                                bool hasCloseBox, bool hasGrowBox,
                                bool hasZoomBox, bool shaded) {
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};
    const int titleH = 19;
    MacRect full = {static_cast<int16_t>(bounds.top - titleH), bounds.left,
                    shaded ? bounds.top : bounds.bottom, bounds.right};

    // Classic 1px drop shadow on right & bottom
    fillRect({static_cast<int16_t>(full.top + 1), full.right, static_cast<int16_t>(full.bottom + 1), static_cast<int16_t>(full.right + 1)}, PAT_BLACK);
    fillRect({full.bottom, static_cast<int16_t>(full.left + 1), static_cast<int16_t>(full.bottom + 1), static_cast<int16_t>(full.right + 1)}, PAT_BLACK);

    // Window body & outer border
    fillRect(full, PAT_WHITE);

    if (colorMode_) {
        // Mac OS 7.5.5 Platinum / Periwinkle Title Bar!
        RGBColor titleBg = active ? RGBColor{228, 228, 240} : RGBColor{242, 242, 246};
        fillRectRGB({static_cast<int16_t>(full.top + 1), static_cast<int16_t>(full.left + 1),
                     static_cast<int16_t>(bounds.top - 1), static_cast<int16_t>(full.right - 1)}, titleBg);
        fillRectRGB({static_cast<int16_t>(full.top + 1), static_cast<int16_t>(full.left + 1),
                     static_cast<int16_t>(full.top + 2), static_cast<int16_t>(full.right - 1)}, {255, 255, 255});
    }

    frameRect(full);

    // Title bar separator line
    if (!shaded) {
        moveTo(full.left, static_cast<int16_t>(bounds.top - 1));
        lineTo(static_cast<int16_t>(full.right - 1), static_cast<int16_t>(bounds.top - 1));
    }

    // Authentic Mac OS 7.5.5 6 horizontal pinstripes when window is active
    if (active) {
        if (colorMode_) st_.foreColor = {104, 108, 152};
        for (int sy = full.top + 4; sy <= full.top + 14; sy += 2) {
            moveTo(static_cast<int16_t>(full.left + 2), static_cast<int16_t>(sy));
            lineTo(static_cast<int16_t>(full.right - 3), static_cast<int16_t>(sy));
        }
        st_.foreColor = {0, 0, 0};
    }

    // Close box (left)
    if (active && hasCloseBox) {
        MacRect clearBox = {static_cast<int16_t>(full.top + 3), static_cast<int16_t>(full.left + 7),
                            static_cast<int16_t>(full.top + 16), static_cast<int16_t>(full.left + 20)};
        if (colorMode_) {
            fillRectRGB(clearBox, {228, 228, 240});
            MacRect closeBox = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.left + 8),
                                static_cast<int16_t>(full.top + 15), static_cast<int16_t>(full.left + 19)};
            fillRectRGB(closeBox, {200, 204, 228});
            st_.foreColor = {56, 60, 104};
            frameRect(closeBox);
            st_.foreColor = {0, 0, 0};
        } else {
            fillRect(clearBox, PAT_WHITE);
            MacRect closeBox = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.left + 8),
                                static_cast<int16_t>(full.top + 15), static_cast<int16_t>(full.left + 19)};
            frameRect(closeBox);
        }
    }

    // System 7.5.5 Zoom Box (right of title bar!)
    if (active && hasZoomBox) {
        MacRect clearBox = {static_cast<int16_t>(full.top + 3), static_cast<int16_t>(full.right - 20),
                            static_cast<int16_t>(full.top + 16), static_cast<int16_t>(full.right - 7)};
        MacRect zoomBox  = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.right - 19),
                            static_cast<int16_t>(full.top + 15), static_cast<int16_t>(full.right - 8)};
        MacRect innerZ   = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.right - 19),
                            static_cast<int16_t>(full.top + 11), static_cast<int16_t>(full.right - 12)};
        if (colorMode_) {
            fillRectRGB(clearBox, {228, 228, 240});
            fillRectRGB(zoomBox, {200, 204, 228});
            st_.foreColor = {56, 60, 104};
            frameRect(zoomBox);
            frameRect(innerZ);
            st_.foreColor = {0, 0, 0};
        } else {
            fillRect(clearBox, PAT_WHITE);
            frameRect(zoomBox);
            frameRect(innerZ);
        }
    }

    // Title text centered with backdrop clearing pinstripes
    st_.txFont = FONT_CHICAGO;
    st_.txFace = STYLE_PLAIN;
    st_.txMode = srcOr;
    int tw = BitmapFonts::stringWidth(FONT_CHICAGO, title);
    int tx = full.left + (full.width() - tw) / 2;
    if (hasCloseBox && tx < full.left + 24) tx = full.left + 24;
    int maxRight = hasZoomBox ? (full.right - 24) : (full.right - 6);
    if (tx + tw > maxRight) tx = std::max<int>(full.left + 24, maxRight - tw);

    MacRect titleClear = {static_cast<int16_t>(full.top + 2), static_cast<int16_t>(tx - 6),
                          static_cast<int16_t>(bounds.top - 2), static_cast<int16_t>(tx + tw + 6)};
    if (colorMode_) {
        fillRectRGB(titleClear, active ? RGBColor{228, 228, 240} : RGBColor{242, 242, 246});
        st_.foreColor = active ? RGBColor{0, 0, 0} : RGBColor{110, 110, 128};
    } else {
        fillRect(titleClear, PAT_WHITE);
    }
    drawStringAt(static_cast<int16_t>(tx), static_cast<int16_t>(full.top + 13), title);
    st_.foreColor = {0, 0, 0};

    // Classic bottom-right resize Grow Box & System 7.5 scrollbar strips
    if (!shaded && hasGrowBox) {
        // Right & bottom scrollbar gutters (16px wide/tall) with authentic arrow boxes
        MacRect vScroll = {bounds.top, static_cast<int16_t>(bounds.right - 16),
                           static_cast<int16_t>(bounds.bottom - 15), bounds.right};
        MacRect hScroll = {static_cast<int16_t>(bounds.bottom - 16), bounds.left,
                           bounds.bottom, static_cast<int16_t>(bounds.right - 15)};
        drawVScrollBar(vScroll, 0, 0, 1, active);
        drawHScrollBar(hScroll, 0, 0, 1, active);

        int gx = bounds.right - 16;
        int gy = bounds.bottom - 16;
        MacRect gbox = {static_cast<int16_t>(gy), static_cast<int16_t>(gx), bounds.bottom, bounds.right};
        if (colorMode_) fillRectRGB(gbox, {228, 228, 238});
        else fillRect(gbox, PAT_WHITE);
        frameRect(gbox);
        if (active) {
            if (colorMode_) st_.foreColor = {60, 64, 104};
            frameRect({static_cast<int16_t>(gy + 3), static_cast<int16_t>(gx + 3),
                       static_cast<int16_t>(gy + 10), static_cast<int16_t>(gx + 10)});
            if (colorMode_) fillRectRGB({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                                         static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)}, {204, 206, 226});
            else fillRect({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                           static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)}, PAT_WHITE);
            frameRect({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                       static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)});
            st_.foreColor = {0, 0, 0};
        }
    }

    st_ = saved;
}

QuickDraw::ScrollBarGeom QuickDraw::computeVScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize) {
    ScrollBarGeom g{};
    g.bar = barRect;
    g.maxScroll = std::max(0, maxScroll);
    int h = barRect.height();
    int arrowH = std::min(16, std::max(8, h / 3));
    g.upBtn   = {barRect.top, barRect.left, static_cast<int16_t>(barRect.top + arrowH), barRect.right};
    g.downBtn = {static_cast<int16_t>(barRect.bottom - arrowH), barRect.left, barRect.bottom, barRect.right};
    g.track   = {g.upBtn.bottom, barRect.left, g.downBtn.top, barRect.right};

    int trackH = g.track.height();
    if (g.maxScroll > 0 && trackH >= 16) {
        int totalH = std::max(1, pageSize + g.maxScroll);
        int thumbH = std::clamp((trackH * std::max(16, pageSize)) / totalH, 16, std::max(16, trackH - 2));
        g.thumbRange = std::max(0, trackH - thumbH);
        int clamped = std::clamp(scrollPos, 0, g.maxScroll);
        int thumbTop = g.track.top + (g.thumbRange > 0 ? (clamped * g.thumbRange) / g.maxScroll : 0);
        g.thumb = {static_cast<int16_t>(thumbTop), static_cast<int16_t>(barRect.left + 1),
                   static_cast<int16_t>(thumbTop + thumbH), static_cast<int16_t>(barRect.right - 1)};
    }
    return g;
}

void QuickDraw::drawVScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active) {
    if (barRect.width() < 8 || barRect.height() < 24) return;
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};

    ScrollBarGeom g = computeVScrollBar(barRect, scrollPos, maxScroll, pageSize);
    bool scrollable = active && (g.maxScroll > 0);

    // Outer scrollbar border & background
    if (colorMode_) {
        fillRectRGB(barRect, active ? RGBColor{232, 232, 240} : RGBColor{244, 244, 248});
    } else {
        fillRect(barRect, PAT_WHITE);
    }
    frameRect(barRect);

    // Track fill (authentic Mac OS 7.5 recessed stipple/periwinkle when scrollable!)
    if (scrollable && g.track.height() > 2) {
        MacRect innerTrack = {static_cast<int16_t>(g.track.top), static_cast<int16_t>(g.track.left + 1),
                              static_cast<int16_t>(g.track.bottom), static_cast<int16_t>(g.track.right - 1)};
        if (colorMode_) {
            fillRectRGB(innerTrack, {194, 196, 214});
            st_.foreColor = {148, 150, 174};
            moveTo(innerTrack.left, innerTrack.top);
            lineTo(innerTrack.left, static_cast<int16_t>(innerTrack.bottom - 1));
            st_.foreColor = {0, 0, 0};
        } else {
            fillRect(innerTrack, PAT_LTGRAY);
        }
    }

    auto drawArrowBtn = [&](const MacRect& br, bool up) {
        if (colorMode_) {
            fillRectRGB(br, active ? RGBColor{228, 228, 240} : RGBColor{244, 244, 248});
        } else {
            fillRect(br, PAT_WHITE);
        }
        frameRect(br);
        if (!active) return;

        // Subtle Platinum inner highlight
        if (colorMode_) {
            st_.foreColor = {250, 250, 255};
            moveTo(static_cast<int16_t>(br.left + 1), static_cast<int16_t>(br.top + 1));
            lineTo(static_cast<int16_t>(br.right - 2), static_cast<int16_t>(br.top + 1));
            st_.foreColor = scrollable ? RGBColor{36, 40, 84} : RGBColor{140, 142, 160};
        } else {
            st_.foreColor = {0, 0, 0};
        }

        int cx = (br.left + br.right) / 2;
        int cy = (br.top + br.bottom) / 2;
        if (up) {
            for (int r = 0; r < 4; ++r) {
                moveTo(static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - 2 + r));
                lineTo(static_cast<int16_t>(cx + r), static_cast<int16_t>(cy - 2 + r));
            }
        } else {
            for (int r = 0; r < 4; ++r) {
                moveTo(static_cast<int16_t>(cx - (3 - r)), static_cast<int16_t>(cy - 1 + r));
                lineTo(static_cast<int16_t>(cx + (3 - r)), static_cast<int16_t>(cy - 1 + r));
            }
        }
        st_.foreColor = {0, 0, 0};
    };

    drawArrowBtn(g.upBtn, true);
    drawArrowBtn(g.downBtn, false);

    // Scroll thumb (elevator box)
    if (scrollable && !g.thumb.empty()) {
        if (colorMode_) {
            fillRectRGB(g.thumb, {206, 210, 234});
            st_.foreColor = {44, 48, 92};
            frameRect(g.thumb);
            // 3D top/left highlight
            st_.foreColor = {244, 246, 255};
            moveTo(static_cast<int16_t>(g.thumb.left + 1), static_cast<int16_t>(g.thumb.top + 1));
            lineTo(static_cast<int16_t>(g.thumb.right - 2), static_cast<int16_t>(g.thumb.top + 1));
            // Classic Mac OS 7.5/8 grip lines in center of thumb
            int midY = (g.thumb.top + g.thumb.bottom) / 2;
            if (g.thumb.height() >= 16) {
                st_.foreColor = {96, 102, 148};
                for (int dy = -2; dy <= 2; dy += 2) {
                    moveTo(static_cast<int16_t>(g.thumb.left + 3), static_cast<int16_t>(midY + dy));
                    lineTo(static_cast<int16_t>(g.thumb.right - 4), static_cast<int16_t>(midY + dy));
                }
            }
            st_.foreColor = {0, 0, 0};
        } else {
            fillRect(g.thumb, PAT_WHITE);
            frameRect(g.thumb);
        }
    }

    st_ = saved;
}

void QuickDraw::drawHScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active) {
    if (barRect.height() < 8 || barRect.width() < 24) return;
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};

    bool scrollable = active && (maxScroll > 0);
    int w = barRect.width();
    int arrowW = std::min(16, std::max(8, w / 3));
    MacRect leftBtn  = {barRect.top, barRect.left, barRect.bottom, static_cast<int16_t>(barRect.left + arrowW)};
    MacRect rightBtn = {barRect.top, static_cast<int16_t>(barRect.right - arrowW), barRect.bottom, barRect.right};
    MacRect track    = {barRect.top, leftBtn.right, barRect.bottom, rightBtn.left};

    if (colorMode_) fillRectRGB(barRect, active ? RGBColor{232, 232, 240} : RGBColor{244, 244, 248});
    else fillRect(barRect, PAT_WHITE);
    frameRect(barRect);

    if (scrollable && track.width() > 2) {
        MacRect innerTrack = {static_cast<int16_t>(track.top + 1), track.left,
                              static_cast<int16_t>(track.bottom - 1), track.right};
        if (colorMode_) fillRectRGB(innerTrack, {194, 196, 214});
        else fillRect(innerTrack, PAT_LTGRAY);
    }

    auto drawArrowBtn = [&](const MacRect& br, bool left) {
        if (colorMode_) fillRectRGB(br, active ? RGBColor{228, 228, 240} : RGBColor{244, 244, 248});
        else fillRect(br, PAT_WHITE);
        frameRect(br);
        if (!active) return;
        st_.foreColor = colorMode_ ? (scrollable ? RGBColor{36, 40, 84} : RGBColor{140, 142, 160}) : RGBColor{0, 0, 0};
        int cx = (br.left + br.right) / 2;
        int cy = (br.top + br.bottom) / 2;
        if (left) {
            for (int c = 0; c < 4; ++c) {
                moveTo(static_cast<int16_t>(cx - 2 + c), static_cast<int16_t>(cy - c));
                lineTo(static_cast<int16_t>(cx - 2 + c), static_cast<int16_t>(cy + c));
            }
        } else {
            for (int c = 0; c < 4; ++c) {
                moveTo(static_cast<int16_t>(cx - 1 + c), static_cast<int16_t>(cy - (3 - c)));
                lineTo(static_cast<int16_t>(cx - 1 + c), static_cast<int16_t>(cy + (3 - c)));
            }
        }
        st_.foreColor = {0, 0, 0};
    };

    drawArrowBtn(leftBtn, true);
    drawArrowBtn(rightBtn, false);

    if (scrollable && track.width() >= 16) {
        int trackW = track.width();
        int totalW = std::max(1, pageSize + maxScroll);
        int thumbW = std::clamp((trackW * std::max(16, pageSize)) / totalW, 16, std::max(16, trackW - 2));
        int range = std::max(0, trackW - thumbW);
        int clamped = std::clamp(scrollPos, 0, maxScroll);
        int thumbLeft = track.left + (range > 0 ? (clamped * range) / maxScroll : 0);
        MacRect thumb = {static_cast<int16_t>(barRect.top + 1), static_cast<int16_t>(thumbLeft),
                         static_cast<int16_t>(barRect.bottom - 1), static_cast<int16_t>(thumbLeft + thumbW)};
        if (colorMode_) {
            fillRectRGB(thumb, {206, 210, 234});
            st_.foreColor = {44, 48, 92};
            frameRect(thumb);
            st_.foreColor = {0, 0, 0};
        } else {
            fillRect(thumb, PAT_WHITE);
            frameRect(thumb);
        }
    }

    st_ = saved;
}

} // namespace mac
