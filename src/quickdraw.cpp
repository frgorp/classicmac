#include "quickdraw.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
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
        case 69:  return {240, 188,   0}; // yellowColor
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
        {0x0000,0x6300,0x1400,0x0800,0x0800,0x0800,0x0800,0x0800,
         0x0800,0x0800,0x0800,0x0800,0x0800,0x1400,0x6300,0x0000},
        {0xF780,0xFF80,0xFF80,0x3E00,0x1C00,0x1C00,0x1C00,0x1C00,
         0x1C00,0x1C00,0x1C00,0x1C00,0x3E00,0xFF80,0xFF80,0xF780},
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

namespace {

inline void fill1BitRowSolid(uint8_t* row, int x0, int x1, bool setBits) {
    if (x0 >= x1) return;
    int firstByte = x0 >> 3;
    int lastByte  = (x1 - 1) >> 3;
    uint8_t leftMask  = static_cast<uint8_t>(0xFFu >> (x0 & 7));
    uint8_t rightMask = static_cast<uint8_t>(0xFFu << (7 - ((x1 - 1) & 7)));
    if (firstByte == lastByte) {
        uint8_t m = static_cast<uint8_t>(leftMask & rightMask);
        if (setBits) row[firstByte] |= m;
        else         row[firstByte] &= static_cast<uint8_t>(~m);
        return;
    }
    if (setBits) {
        row[firstByte] |= leftMask;
        if (lastByte > firstByte + 1) {
            std::memset(row + firstByte + 1, 0xFF, static_cast<size_t>(lastByte - firstByte - 1));
        }
        row[lastByte] |= rightMask;
    } else {
        row[firstByte] &= static_cast<uint8_t>(~leftMask);
        if (lastByte > firstByte + 1) {
            std::memset(row + firstByte + 1, 0x00, static_cast<size_t>(lastByte - firstByte - 1));
        }
        row[lastByte] &= static_cast<uint8_t>(~rightMask);
    }
}

inline void fill1BitRowPattern(uint8_t* row, int x0, int x1, uint8_t patRow) {
    if (x0 >= x1) return;
    if (patRow == 0xFF) { fill1BitRowSolid(row, x0, x1, true); return; }
    if (patRow == 0x00) { fill1BitRowSolid(row, x0, x1, false); return; }
    int firstByte = x0 >> 3;
    int lastByte  = (x1 - 1) >> 3;
    uint8_t leftMask  = static_cast<uint8_t>(0xFFu >> (x0 & 7));
    uint8_t rightMask = static_cast<uint8_t>(0xFFu << (7 - ((x1 - 1) & 7)));
    if (firstByte == lastByte) {
        uint8_t m = static_cast<uint8_t>(leftMask & rightMask);
        row[firstByte] = static_cast<uint8_t>((row[firstByte] & ~m) | (patRow & m));
        return;
    }
    row[firstByte] = static_cast<uint8_t>((row[firstByte] & ~leftMask) | (patRow & leftMask));
    if (lastByte > firstByte + 1) {
        std::memset(row + firstByte + 1, patRow, static_cast<size_t>(lastByte - firstByte - 1));
    }
    row[lastByte] = static_cast<uint8_t>((row[lastByte] & ~rightMask) | (patRow & rightMask));
}

inline void xor1BitRowPattern(uint8_t* row, int x0, int x1, uint8_t patRow) {
    if (x0 >= x1 || patRow == 0x00) return;
    int firstByte = x0 >> 3;
    int lastByte  = (x1 - 1) >> 3;
    uint8_t leftMask  = static_cast<uint8_t>(0xFFu >> (x0 & 7));
    uint8_t rightMask = static_cast<uint8_t>(0xFFu << (7 - ((x1 - 1) & 7)));
    if (firstByte == lastByte) {
        row[firstByte] ^= static_cast<uint8_t>(patRow & leftMask & rightMask);
        return;
    }
    row[firstByte] ^= static_cast<uint8_t>(patRow & leftMask);
    for (int b = firstByte + 1; b < lastByte; ++b) row[b] ^= patRow;
    row[lastByte] ^= static_cast<uint8_t>(patRow & rightMask);
}

inline uint16_t packRGB555(RGBColor c) {
    return static_cast<uint16_t>(((c.r >> 3) << 10) | ((c.g >> 3) << 5) | (c.b >> 3));
}

inline RGBColor unpackRGB555(uint16_t v) {
    uint8_t r = static_cast<uint8_t>((v >> 10) & 0x1F);
    uint8_t g = static_cast<uint8_t>((v >> 5) & 0x1F);
    uint8_t b = static_cast<uint8_t>(v & 0x1F);
    return {static_cast<uint8_t>((r << 3) | (r >> 2)),
            static_cast<uint8_t>((g << 3) | (g >> 2)),
            static_cast<uint8_t>((b << 3) | (b >> 2))};
}

inline RGBColor rgbaToRGBColor(uint32_t rgba) {
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return {static_cast<uint8_t>((rgba >> 24) & 0xFFu),
            static_cast<uint8_t>((rgba >> 16) & 0xFFu),
            static_cast<uint8_t>((rgba >> 8) & 0xFFu)};
#else
    return {static_cast<uint8_t>(rgba & 0xFFu),
            static_cast<uint8_t>((rgba >> 8) & 0xFFu),
            static_cast<uint8_t>((rgba >> 16) & 0xFFu)};
#endif
}

} // namespace

QuickDraw::QuickDraw(Memory& mem)
    : mem_(mem), colorFB_(mem.screenWidth() * mem.screenHeight() * 3, 255) {
    reset();
}

void QuickDraw::setHiResMode(bool hiRes) {
    mem_.setScreenMode(hiRes);
    target_ = PortSurface{};
    syncResolution();
}

void QuickDraw::setDisplayMode(int width, int height, int depth) {
    mem_.setDisplayMode(width, height, depth);
    target_ = PortSurface{};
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
    target_ = PortSurface{};
    rgnRecording_ = false;
    rgnRecBands_.clear();
    rgnRecEdges_.clear();
    syncResolution();
}

void QuickDraw::penNormal() {
    st_.penW = 1;
    st_.penH = 1;
    st_.penMode = patCopy;
    st_.penPat = PAT_BLACK;
}

void QuickDraw::clearScreen(bool black) {
    if (mem_.indexedColorMode()) {
        size_t sz = static_cast<size_t>(mem_.activeScreenRowBytes()) * mem_.screenHeight();
        if (sz <= mem_.vramSize()) {
            std::memset(mem_.vram(), black ? 0xFF : 0x00, sz);
        }
        mem_.markVramDirty();
    }
    if (mem_.screenSize() > 0 && (mem_.isExtMonoFramebuffer() || mem_.screenBase() + mem_.screenSize() <= RAM_SIZE)) {
        std::memset(mem_.framebuffer(), black ? 0xFF : 0x00, mem_.screenSize());
    }
    size_t wantSize = static_cast<size_t>(mem_.screenWidth()) * mem_.screenHeight() * 3;
    if (colorFB_.size() != wantSize) colorFB_.resize(wantSize);
    std::memset(colorFB_.data(), black ? 0x00 : 0xFF, colorFB_.size());
    mem_.markDisplayDirty();
}

void QuickDraw::renderIndexedToRGB(uint8_t* dstRGB) const {
    if (!dstRGB) return;
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int rb = mem_.activeScreenRowBytes();
    const uint8_t* vram = mem_.vram();
    const uint32_t* clut = mem_.clutRGBA();
    if (!vram || !clut || rb <= 0) return;
    if (static_cast<size_t>(sh) * static_cast<size_t>(rb) > mem_.vramSize()) return;

    if (rb == sw) {
        const size_t n = static_cast<size_t>(sw) * sh;
        uint8_t* out = dstRGB;
        for (size_t i = 0; i < n; ++i) {
            RGBColor c = rgbaToRGBColor(clut[vram[i]]);
            out[0] = c.r;
            out[1] = c.g;
            out[2] = c.b;
            out += 3;
        }
    } else {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* row = vram + static_cast<size_t>(y) * rb;
            uint8_t* out = dstRGB + static_cast<size_t>(y) * sw * 3;
            for (int x = 0; x < sw; ++x) {
                RGBColor c = rgbaToRGBColor(clut[row[x]]);
                out[0] = c.r;
                out[1] = c.g;
                out[2] = c.b;
                out += 3;
            }
        }
    }
}

void QuickDraw::renderIndexedToRGBA(uint32_t* dstRGBA) const {
    if (!dstRGBA) return;
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int rb = mem_.activeScreenRowBytes();
    const uint8_t* vram = mem_.vram();
    const uint32_t* clut = mem_.clutRGBA();
    if (!vram || !clut || rb <= 0) return;
    if (static_cast<size_t>(sh) * static_cast<size_t>(rb) > mem_.vramSize()) return;

    if (rb == sw) {
        const size_t n = static_cast<size_t>(sw) * sh;
        for (size_t i = 0; i < n; ++i) {
            dstRGBA[i] = clut[vram[i]];
        }
    } else {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* row = vram + static_cast<size_t>(y) * rb;
            uint32_t* out = dstRGBA + static_cast<size_t>(y) * sw;
            for (int x = 0; x < sw; ++x) {
                out[x] = clut[row[x]];
            }
        }
    }
}

uint8_t QuickDraw::nearestClutIndex(RGBColor c) const {
    const uint32_t* clut = mem_.clutRGBA();
    // Instant fast paths for classic Mac white (0) and black (255)
    if (c.r == 255 && c.g == 255 && c.b == 255 && clut[0] == detail::packRGBA(255, 255, 255)) return 0;
    if (c.r == 0 && c.g == 0 && c.b == 0 && clut[255] == detail::packRGBA(0, 0, 0)) return 255;

    uint8_t bestIdx = 0;
    int bestDist = 0x7FFFFFFF;
    for (int i = 0; i < 256; ++i) {
        RGBColor e = rgbaToRGBColor(clut[i]);
        int dr = static_cast<int>(c.r) - static_cast<int>(e.r);
        int dg = static_cast<int>(c.g) - static_cast<int>(e.g);
        int db = static_cast<int>(c.b) - static_cast<int>(e.b);
        int d = dr * dr + dg * dg + db * db;
        if (d < bestDist) {
            bestDist = d;
            bestIdx = static_cast<uint8_t>(i);
            if (d == 0) break;
        }
    }
    return bestIdx;
}

void QuickDraw::setForeColor(RGBColor c) {
    st_.foreColor = c;
    if (target_.active || mem_.indexedColorMode()) {
        st_.foreIndex = nearestClutIndex(c);
    }
}

void QuickDraw::setBackColor(RGBColor c) {
    st_.backColor = c;
    if (target_.active || mem_.indexedColorMode()) {
        st_.backIndex = nearestClutIndex(c);
    }
}

void QuickDraw::setForeIndex(uint8_t idx) {
    st_.foreIndex = idx;
    st_.foreColor = rgbaToRGBColor(mem_.clutRGBA()[idx]);
}

void QuickDraw::setBackIndex(uint8_t idx) {
    st_.backIndex = idx;
    st_.backColor = rgbaToRGBColor(mem_.clutRGBA()[idx]);
}

bool QuickDraw::activeSurface(uint32_t& baseAddr, int& rowBytes, int& pixelSize,
                              int& surfW, int& surfH, bool& isScreen) const {
    if (target_.active) {
        baseAddr  = mem_.maskAddr(target_.baseAddr);
        rowBytes  = target_.rowBytes;
        pixelSize = target_.pixelSize;
        surfW     = target_.bounds.width();
        surfH     = target_.bounds.height();
        isScreen  = target_.isScreen;
        return (baseAddr != 0 && rowBytes > 0 && surfW > 0 && surfH > 0);
    }
    if (mem_.indexedColorMode()) {
        baseAddr  = mem_.maskAddr(mem_.activeScreenBase());
        rowBytes  = mem_.activeScreenRowBytes();
        pixelSize = 8;
        surfW     = static_cast<int>(mem_.screenWidth());
        surfH     = static_cast<int>(mem_.screenHeight());
        isScreen  = true;
        return (rowBytes > 0 && surfW > 0 && surfH > 0);
    }
    return false;
}

uint8_t* QuickDraw::resolveHostPtr(uint32_t addr, uint32_t byteLen) const {
    return mem_.rawWritableSlice(addr, byteLen);
}

uint8_t QuickDraw::getPixelIndexSurface(int px, int py) const {
    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (px < 0 || px >= surfW || py < 0 || py >= surfH) return 0;
        if (pixelSize == 8) {
            return mem_.read8(baseAddr + static_cast<uint32_t>(py * rowBytes + px));
        } else if (pixelSize == 1) {
            uint8_t b = mem_.read8(baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 3)));
            return (b & (0x80u >> (px & 7))) ? 1 : 0;
        } else if (pixelSize == 4) {
            uint8_t b = mem_.read8(baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 1)));
            return (px & 1) ? (b & 0x0Fu) : (b >> 4);
        } else if (pixelSize == 2) {
            uint8_t b = mem_.read8(baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 2)));
            return (b >> (6 - 2 * (px & 3))) & 0x03u;
        }
        return 0;
    }
    return getPixelGlobal(px, py) ? 255 : 0;
}

void QuickDraw::setPixelIndexSurface(int px, int py, uint8_t idx) {
    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (px < 0 || px >= surfW || py < 0 || py >= surfH) return;
        if (pixelSize == 8) {
            mem_.write8(baseAddr + static_cast<uint32_t>(py * rowBytes + px), idx);
        } else if (pixelSize == 1) {
            uint32_t a = baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 3));
            uint8_t m = static_cast<uint8_t>(0x80u >> (px & 7));
            uint8_t b = mem_.read8(a);
            if (idx) b |= m; else b &= static_cast<uint8_t>(~m);
            mem_.write8(a, b);
        } else if (pixelSize == 4) {
            uint32_t a = baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 1));
            uint8_t b = mem_.read8(a);
            if (px & 1) b = static_cast<uint8_t>((b & 0xF0u) | (idx & 0x0Fu));
            else        b = static_cast<uint8_t>((b & 0x0Fu) | ((idx & 0x0Fu) << 4));
            mem_.write8(a, b);
        } else if (pixelSize == 2) {
            uint32_t a = baseAddr + static_cast<uint32_t>(py * rowBytes + (px >> 2));
            int shift = 6 - 2 * (px & 3);
            uint8_t b = mem_.read8(a);
            b = static_cast<uint8_t>((b & ~(0x03u << shift)) | ((idx & 0x03u) << shift));
            mem_.write8(a, b);
        } else if (pixelSize == 16) {
            RGBColor c = rgbaToRGBColor(mem_.clutRGBA()[idx]);
            mem_.write16(baseAddr + static_cast<uint32_t>(py * rowBytes + px * 2), packRGB555(c));
        } else if (pixelSize == 32) {
            RGBColor c = rgbaToRGBColor(mem_.clutRGBA()[idx]);
            uint32_t v = (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
            mem_.write32(baseAddr + static_cast<uint32_t>(py * rowBytes + px * 4), v);
        }
        if (isScreen) mem_.markVramDirty();
        return;
    }
    setPixelRGBGlobal(px, py, rgbaToRGBColor(mem_.clutRGBA()[idx]));
}

bool QuickDraw::getPixelGlobal(int x, int y) const {
    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (x < 0 || x >= surfW || y < 0 || y >= surfH) return false;
        if (pixelSize == 1) {
            uint8_t b = mem_.read8(baseAddr + static_cast<uint32_t>(y * rowBytes + (x >> 3)));
            return (b & (0x80u >> (x & 7))) != 0;
        }
        return getPixelIndexSurface(x, y) != st_.backIndex;
    }
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return false;
    const uint8_t* fb = mem_.framebuffer();
    uint8_t byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    return (byte & (0x80u >> (x & 7))) != 0;
}

void QuickDraw::setPixelGlobal(int x, int y, bool black) {
    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (x < 0 || x >= surfW || y < 0 || y >= surfH) return;
        if (pixelSize == 8) {
            mem_.write8(baseAddr + static_cast<uint32_t>(y * rowBytes + x), black ? st_.foreIndex : st_.backIndex);
        } else if (pixelSize == 1) {
            uint32_t a = baseAddr + static_cast<uint32_t>(y * rowBytes + (x >> 3));
            uint8_t m = static_cast<uint8_t>(0x80u >> (x & 7));
            uint8_t b = mem_.read8(a);
            if (black) b |= m; else b &= static_cast<uint8_t>(~m);
            mem_.write8(a, b);
        } else if (pixelSize == 16) {
            RGBColor c = black ? st_.foreColor : st_.backColor;
            mem_.write16(baseAddr + static_cast<uint32_t>(y * rowBytes + x * 2), packRGB555(c));
        } else if (pixelSize == 32) {
            RGBColor c = black ? st_.foreColor : st_.backColor;
            uint32_t v = (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
            mem_.write32(baseAddr + static_cast<uint32_t>(y * rowBytes + x * 4), v);
        } else {
            setPixelIndexSurface(x, y, black ? st_.foreIndex : st_.backIndex);
        }
        if (isScreen) mem_.markVramDirty();
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return;
    uint8_t* fb = mem_.framebuffer();
    uint8_t& byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (black) byte |= mask;
    else byte &= static_cast<uint8_t>(~mask);

    RGBColor c = black ? st_.foreColor : st_.backColor;
    size_t idx = static_cast<size_t>((y * sw + x) * 3);
    colorFB_[idx + 0] = c.r;
    colorFB_[idx + 1] = c.g;
    colorFB_[idx + 2] = c.b;
    mem_.markDisplayDirty();
}

void QuickDraw::setPixelRGBGlobal(int x, int y, RGBColor c) {
    if (x < st_.clipRect.left || x >= st_.clipRect.right ||
        y < st_.clipRect.top  || y >= st_.clipRect.bottom) return;

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (x < 0 || x >= surfW || y < 0 || y >= surfH) return;
        if (pixelSize == 8) {
            mem_.write8(baseAddr + static_cast<uint32_t>(y * rowBytes + x), nearestClutIndex(c));
        } else if (pixelSize == 1) {
            int lum = (c.r * 3 + c.g * 6 + c.b) / 10;
            setPixelGlobal(x, y, lum < 140);
        } else if (pixelSize == 16) {
            mem_.write16(baseAddr + static_cast<uint32_t>(y * rowBytes + x * 2), packRGB555(c));
        } else if (pixelSize == 32) {
            uint32_t v = (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
            mem_.write32(baseAddr + static_cast<uint32_t>(y * rowBytes + x * 4), v);
        } else {
            setPixelIndexSurface(x, y, nearestClutIndex(c));
        }
        if (isScreen) mem_.markVramDirty();
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (x < 0 || x >= sw || y < 0 || y >= sh) return;

    int lum = (c.r * 3 + c.g * 6 + c.b) / 10;
    uint8_t* fb = mem_.framebuffer();
    uint8_t& byte = fb[y * mem_.screenRowBytes() + (x >> 3)];
    uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (lum < 140) byte |= mask;
    else byte &= static_cast<uint8_t>(~mask);

    size_t idx = static_cast<size_t>((y * sw + x) * 3);
    colorFB_[idx + 0] = c.r;
    colorFB_[idx + 1] = c.g;
    colorFB_[idx + 2] = c.b;
    mem_.markDisplayDirty();
}

void QuickDraw::setCPixelLocal(int x, int y, RGBColor c, uint8_t colorIdx) {
    int gx = x + st_.origin.h;
    int gy = y + st_.origin.v;
    if (gx < st_.clipRect.left || gx >= st_.clipRect.right ||
        gy < st_.clipRect.top  || gy >= st_.clipRect.bottom) return;

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (gx < 0 || gx >= surfW || gy < 0 || gy >= surfH) return;
        if (pixelSize == 8) {
            mem_.write8(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx), colorIdx);
        } else if (pixelSize == 16) {
            mem_.write16(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 2), packRGB555(c));
        } else if (pixelSize == 32) {
            uint32_t v = (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
            mem_.write32(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 4), v);
        } else {
            setPixelIndexSurface(gx, gy, colorIdx);
        }
        if (isScreen) mem_.markVramDirty();
        return;
    }
    setPixelRGBGlobal(gx, gy, c);
}

RGBColor QuickDraw::getCPixelLocal(int x, int y) const {
    int gx = x + st_.origin.h;
    int gy = y + st_.origin.v;
    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (gx < 0 || gx >= surfW || gy < 0 || gy >= surfH) return {0, 0, 0};
        if (pixelSize == 8) {
            uint8_t idx = mem_.read8(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx));
            return rgbaToRGBColor(mem_.clutRGBA()[idx]);
        } else if (pixelSize == 16) {
            return unpackRGB555(mem_.read16(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 2)));
        } else if (pixelSize == 32) {
            uint32_t v = mem_.read32(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 4));
            return {static_cast<uint8_t>((v >> 16) & 0xFF),
                    static_cast<uint8_t>((v >> 8) & 0xFF),
                    static_cast<uint8_t>(v & 0xFF)};
        } else if (pixelSize == 1) {
            uint8_t b = mem_.read8(baseAddr + static_cast<uint32_t>(gy * rowBytes + (gx >> 3)));
            return (b & (0x80u >> (gx & 7))) ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255};
        } else {
            uint8_t idx = getPixelIndexSurface(gx, gy);
            return rgbaToRGBColor(mem_.clutRGBA()[idx]);
        }
    }
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (gx < 0 || gx >= sw || gy < 0 || gy >= sh) return {0, 0, 0};
    size_t idx = static_cast<size_t>((gy * sw + gx) * 3);
    return {colorFB_[idx], colorFB_[idx + 1], colorFB_[idx + 2]};
}

void QuickDraw::applyPixelMode(int gx, int gy, bool srcBit, int16_t mode) {
    if (gx < st_.clipRect.left || gx >= st_.clipRect.right ||
        gy < st_.clipRect.top  || gy >= st_.clipRect.bottom) return;

    int m = mode & 7;
    if (m >= 4) {
        srcBit = !srcBit;
        m -= 4;
    }

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (gx < 0 || gx >= surfW || gy < 0 || gy >= surfH) return;
        if (pixelSize == 8) {
            uint32_t addr = baseAddr + static_cast<uint32_t>(gy * rowBytes + gx);
            switch (m) {
                case 0: mem_.write8(addr, srcBit ? st_.foreIndex : st_.backIndex); break;
                case 1: if (srcBit) mem_.write8(addr, st_.foreIndex); break;
                case 2: if (srcBit) mem_.write8(addr, static_cast<uint8_t>(mem_.read8(addr) ^ 0xFFu)); break;
                case 3: if (srcBit) mem_.write8(addr, st_.backIndex); break;
            }
        } else if (pixelSize == 1) {
            uint32_t addr = baseAddr + static_cast<uint32_t>(gy * rowBytes + (gx >> 3));
            uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
            uint8_t b = mem_.read8(addr);
            switch (m) {
                case 0: if (srcBit) b |= mask; else b &= static_cast<uint8_t>(~mask); break;
                case 1: if (srcBit) b |= mask; break;
                case 2: if (srcBit) b ^= mask; break;
                case 3: if (srcBit) b &= static_cast<uint8_t>(~mask); break;
            }
            mem_.write8(addr, b);
        } else if (pixelSize == 16) {
            uint32_t addr = baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 2);
            switch (m) {
                case 0: mem_.write16(addr, packRGB555(srcBit ? st_.foreColor : st_.backColor)); break;
                case 1: if (srcBit) mem_.write16(addr, packRGB555(st_.foreColor)); break;
                case 2: if (srcBit) mem_.write16(addr, static_cast<uint16_t>(mem_.read16(addr) ^ 0x7FFFu)); break;
                case 3: if (srcBit) mem_.write16(addr, packRGB555(st_.backColor)); break;
            }
        } else if (pixelSize == 32) {
            uint32_t addr = baseAddr + static_cast<uint32_t>(gy * rowBytes + gx * 4);
            auto pack32 = [](RGBColor c) -> uint32_t {
                return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
            };
            switch (m) {
                case 0: mem_.write32(addr, pack32(srcBit ? st_.foreColor : st_.backColor)); break;
                case 1: if (srcBit) mem_.write32(addr, pack32(st_.foreColor)); break;
                case 2: if (srcBit) mem_.write32(addr, mem_.read32(addr) ^ 0x00FFFFFFu); break;
                case 3: if (srcBit) mem_.write32(addr, pack32(st_.backColor)); break;
            }
        } else {
            switch (m) {
                case 0: setPixelGlobal(gx, gy, srcBit); break;
                case 1: if (srcBit) setPixelGlobal(gx, gy, true); break;
                case 2: if (srcBit) setPixelIndexSurface(gx, gy, static_cast<uint8_t>(getPixelIndexSurface(gx, gy) ^ 0xFFu)); break;
                case 3: if (srcBit) setPixelGlobal(gx, gy, false); break;
            }
        }
        if (isScreen) mem_.markVramDirty();
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (gx < 0 || gx >= sw || gy < 0 || gy >= sh) return;

    size_t cidx = static_cast<size_t>((gy * sw + gx) * 3);
    switch (m) {
        case 0: // Copy
            setPixelGlobal(gx, gy, srcBit);
            return;
        case 1: // Or
            if (srcBit) setPixelGlobal(gx, gy, true);
            return;
        case 2: // Xor
            if (srcBit) {
                uint8_t* fb = mem_.framebuffer();
                uint8_t& byte = fb[gy * mem_.screenRowBytes() + (gx >> 3)];
                byte ^= static_cast<uint8_t>(0x80u >> (gx & 7));
                colorFB_[cidx + 0] = static_cast<uint8_t>(255 - colorFB_[cidx + 0]);
                colorFB_[cidx + 1] = static_cast<uint8_t>(255 - colorFB_[cidx + 1]);
                colorFB_[cidx + 2] = static_cast<uint8_t>(255 - colorFB_[cidx + 2]);
                mem_.markDisplayDirty();
            }
            return;
        case 3: // Bic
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

void QuickDraw::fillSpanSurface(int gy, int gx0, int gx1, const Pattern& pat, int16_t mode) {
    int m = mode & 7;
    bool invertPat = (m >= 4);
    if (invertPat) m -= 4;
    uint8_t patRow = invertPat ? static_cast<uint8_t>(~pat[gy & 7]) : pat[gy & 7];

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (gy < 0 || gy >= surfH || gy < st_.clipRect.top || gy >= st_.clipRect.bottom) return;
        gx0 = std::max(gx0, std::max<int>(0, st_.clipRect.left));
        gx1 = std::min(gx1, std::min<int>(surfW, st_.clipRect.right));
        if (gx0 >= gx1) return;

        uint32_t rowAddr = baseAddr + static_cast<uint32_t>(gy * rowBytes);
        uint8_t* hostRow = resolveHostPtr(rowAddr, static_cast<uint32_t>(rowBytes));

        if (pixelSize == 8 && hostRow) {
            uint8_t fg = st_.foreIndex;
            uint8_t bg = st_.backIndex;
            if (m == 0) { // Copy
                if (patRow == 0xFF) {
                    std::memset(hostRow + gx0, fg, static_cast<size_t>(gx1 - gx0));
                } else if (patRow == 0x00) {
                    std::memset(hostRow + gx0, bg, static_cast<size_t>(gx1 - gx0));
                } else {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        hostRow[gx] = (patRow & (0x80u >> (gx & 7))) ? fg : bg;
                    }
                }
            } else if (m == 1) { // Or
                if (patRow == 0xFF) {
                    std::memset(hostRow + gx0, fg, static_cast<size_t>(gx1 - gx0));
                } else if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        if (patRow & (0x80u >> (gx & 7))) hostRow[gx] = fg;
                    }
                }
            } else if (m == 2) { // Xor
                if (patRow == 0xFF) {
                    for (int gx = gx0; gx < gx1; ++gx) hostRow[gx] ^= 0xFFu;
                } else if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        if (patRow & (0x80u >> (gx & 7))) hostRow[gx] ^= 0xFFu;
                    }
                }
            } else if (m == 3) { // Bic
                if (patRow == 0xFF) {
                    std::memset(hostRow + gx0, bg, static_cast<size_t>(gx1 - gx0));
                } else if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        if (patRow & (0x80u >> (gx & 7))) hostRow[gx] = bg;
                    }
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }

        if (pixelSize == 16 && hostRow) {
            uint16_t fg16 = packRGB555(st_.foreColor);
            uint16_t bg16 = packRGB555(st_.backColor);
            auto wr16 = [hostRow](int gx, uint16_t v) {
                hostRow[gx * 2 + 0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
                hostRow[gx * 2 + 1] = static_cast<uint8_t>(v & 0xFFu);
            };
            if (m == 0) {
                for (int gx = gx0; gx < gx1; ++gx) wr16(gx, (patRow & (0x80u >> (gx & 7))) ? fg16 : bg16);
            } else if (m == 1) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) if (patRow & (0x80u >> (gx & 7))) wr16(gx, fg16);
                }
            } else if (m == 2) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        if (patRow & (0x80u >> (gx & 7))) {
                            uint16_t cur = static_cast<uint16_t>((static_cast<uint16_t>(hostRow[gx * 2]) << 8) | hostRow[gx * 2 + 1]);
                            wr16(gx, static_cast<uint16_t>(cur ^ 0x7FFFu));
                        }
                    }
                }
            } else if (m == 3) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) if (patRow & (0x80u >> (gx & 7))) wr16(gx, bg16);
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }

        if (pixelSize == 32 && hostRow) {
            auto wr32 = [hostRow](int gx, RGBColor c) {
                hostRow[gx * 4 + 0] = 0u;
                hostRow[gx * 4 + 1] = c.r;
                hostRow[gx * 4 + 2] = c.g;
                hostRow[gx * 4 + 3] = c.b;
            };
            if (m == 0) {
                for (int gx = gx0; gx < gx1; ++gx) wr32(gx, (patRow & (0x80u >> (gx & 7))) ? st_.foreColor : st_.backColor);
            } else if (m == 1) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) if (patRow & (0x80u >> (gx & 7))) wr32(gx, st_.foreColor);
                }
            } else if (m == 2) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        if (patRow & (0x80u >> (gx & 7))) {
                            hostRow[gx * 4 + 1] ^= 0xFFu;
                            hostRow[gx * 4 + 2] ^= 0xFFu;
                            hostRow[gx * 4 + 3] ^= 0xFFu;
                        }
                    }
                }
            } else if (m == 3) {
                if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) if (patRow & (0x80u >> (gx & 7))) wr32(gx, st_.backColor);
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }

        if (pixelSize == 1 && hostRow) {
            if (m == 0) {
                fill1BitRowPattern(hostRow, gx0, gx1, patRow);
            } else if (m == 1) {
                if (patRow == 0xFF) fill1BitRowSolid(hostRow, gx0, gx1, true);
                else if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                        if (patRow & mask) hostRow[gx >> 3] |= mask;
                    }
                }
            } else if (m == 2) {
                xor1BitRowPattern(hostRow, gx0, gx1, patRow);
            } else if (m == 3) {
                if (patRow == 0xFF) fill1BitRowSolid(hostRow, gx0, gx1, false);
                else if (patRow != 0x00) {
                    for (int gx = gx0; gx < gx1; ++gx) {
                        uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                        if (patRow & mask) hostRow[gx >> 3] &= static_cast<uint8_t>(~mask);
                    }
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }

        // Generic surface fallback (2/4/16/32-bit or unmapped address)
        for (int gx = gx0; gx < gx1; ++gx) {
            bool patBit = (patRow & (0x80u >> (gx & 7))) != 0;
            applyPixelMode(gx, gy, patBit, static_cast<int16_t>(m));
        }
        return;
    }

    // Legacy Desktop screen (1-bit mem_.framebuffer() + 24-bit colorFB_)
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (gy < 0 || gy >= sh || gy < st_.clipRect.top || gy >= st_.clipRect.bottom) return;
    gx0 = std::max(gx0, std::max<int>(0, st_.clipRect.left));
    gx1 = std::min(gx1, std::min<int>(sw, st_.clipRect.right));
    if (gx0 >= gx1) return;

    uint8_t* bRow = mem_.framebuffer() + gy * mem_.screenRowBytes();
    uint8_t* cPtr = colorFB_.data() + static_cast<size_t>((gy * sw + gx0) * 3);
    const RGBColor fg = st_.foreColor;
    const RGBColor bg = st_.backColor;

    if (m == 0) { // Copy
        fill1BitRowPattern(bRow, gx0, gx1, patRow);
        if (patRow == 0xFF) {
            for (int gx = gx0; gx < gx1; ++gx) {
                cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b; cPtr += 3;
            }
        } else if (patRow == 0x00) {
            for (int gx = gx0; gx < gx1; ++gx) {
                cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b; cPtr += 3;
            }
        } else {
            for (int gx = gx0; gx < gx1; ++gx) {
                if (patRow & (0x80u >> (gx & 7))) {
                    cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b;
                } else {
                    cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b;
                }
                cPtr += 3;
            }
        }
    } else if (m == 1) { // Or
        if (patRow == 0xFF) {
            fill1BitRowSolid(bRow, gx0, gx1, true);
            for (int gx = gx0; gx < gx1; ++gx) {
                cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b; cPtr += 3;
            }
        } else if (patRow != 0x00) {
            for (int gx = gx0; gx < gx1; ++gx) {
                uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                if (patRow & mask) {
                    bRow[gx >> 3] |= mask;
                    cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b;
                }
                cPtr += 3;
            }
        }
    } else if (m == 2) { // Xor
        if (patRow != 0x00) {
            xor1BitRowPattern(bRow, gx0, gx1, patRow);
            if (patRow == 0xFF) {
                for (int gx = gx0; gx < gx1; ++gx) {
                    cPtr[0] = static_cast<uint8_t>(255 - cPtr[0]);
                    cPtr[1] = static_cast<uint8_t>(255 - cPtr[1]);
                    cPtr[2] = static_cast<uint8_t>(255 - cPtr[2]);
                    cPtr += 3;
                }
            } else {
                for (int gx = gx0; gx < gx1; ++gx) {
                    if (patRow & (0x80u >> (gx & 7))) {
                        cPtr[0] = static_cast<uint8_t>(255 - cPtr[0]);
                        cPtr[1] = static_cast<uint8_t>(255 - cPtr[1]);
                        cPtr[2] = static_cast<uint8_t>(255 - cPtr[2]);
                    }
                    cPtr += 3;
                }
            }
        }
    } else if (m == 3) { // Bic
        if (patRow == 0xFF) {
            fill1BitRowSolid(bRow, gx0, gx1, false);
            for (int gx = gx0; gx < gx1; ++gx) {
                cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b; cPtr += 3;
            }
        } else if (patRow != 0x00) {
            for (int gx = gx0; gx < gx1; ++gx) {
                uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                if (patRow & mask) {
                    bRow[gx >> 3] &= static_cast<uint8_t>(~mask);
                    cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b;
                }
                cPtr += 3;
            }
        }
    }
    mem_.markDisplayDirty();
}

void QuickDraw::fillSpanLocal(int ly, int lx0, int lx1, const Pattern& pat, int16_t mode) {
    fillSpanSurface(ly + st_.origin.v, lx0 + st_.origin.h, lx1 + st_.origin.h, pat, mode);
}

void QuickDraw::fillRectRGB(const MacRect& r, RGBColor c) {
    if (r.empty()) return;

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        int x0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
        int y0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
        int x1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(surfW, st_.clipRect.right));
        int y1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(surfH, st_.clipRect.bottom));
        if (x0 >= x1 || y0 >= y1) return;

        if (pixelSize == 8) {
            uint8_t idx = nearestClutIndex(c);
            uint8_t* basePtr = resolveHostPtr(baseAddr, static_cast<uint32_t>(y1 * rowBytes));
            if (basePtr) {
                size_t len = static_cast<size_t>(x1 - x0);
                for (int gy = y0; gy < y1; ++gy) {
                    std::memset(basePtr + gy * rowBytes + x0, idx, len);
                }
            } else {
                for (int gy = y0; gy < y1; ++gy) {
                    for (int gx = x0; gx < x1; ++gx) {
                        mem_.write8(baseAddr + static_cast<uint32_t>(gy * rowBytes + gx), idx);
                    }
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }
        for (int gy = y0; gy < y1; ++gy) {
            for (int gx = x0; gx < x1; ++gx) {
                setPixelRGBGlobal(gx, gy, c);
            }
        }
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int x0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
    int y0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
    int x1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(sw, st_.clipRect.right));
    int y1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(sh, st_.clipRect.bottom));
    if (x0 >= x1 || y0 >= y1) return;

    bool isDark = ((c.r * 3 + c.g * 6 + c.b) / 10) < 140;
    uint8_t* fb = mem_.framebuffer();
    int rowBytes1 = static_cast<int>(mem_.screenRowBytes());

    for (int gy = y0; gy < y1; ++gy) {
        fill1BitRowSolid(fb + gy * rowBytes1, x0, x1, isDark);
        uint8_t* cPtr = colorFB_.data() + static_cast<size_t>((gy * sw + x0) * 3);
        for (int gx = x0; gx < x1; ++gx) {
            cPtr[0] = c.r; cPtr[1] = c.g; cPtr[2] = c.b;
            cPtr += 3;
        }
    }
    mem_.markDisplayDirty();
}

void QuickDraw::blitRGB24(const uint8_t* srcRGB, int srcW, int srcH, int dstX, int dstY, int startRow) {
    if (!srcRGB || srcW <= 0 || srcH <= 0 || startRow >= srcH) return;
    if (startRow < 0) startRow = 0;

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        int gx0 = std::max<int>(dstX + st_.origin.h, std::max<int>(0, st_.clipRect.left));
        int gy0 = std::max<int>(dstY + startRow + st_.origin.v, std::max<int>(0, st_.clipRect.top));
        int gx1 = std::min<int>(dstX + srcW + st_.origin.h, std::min<int>(surfW, st_.clipRect.right));
        int gy1 = std::min<int>(dstY + srcH + st_.origin.v, std::min<int>(surfH, st_.clipRect.bottom));
        if (gx0 >= gx1 || gy0 >= gy1) return;
        for (int gy = gy0; gy < gy1; ++gy) {
            int sy = gy - (dstY + st_.origin.v);
            const uint8_t* sRow = srcRGB + static_cast<size_t>(sy) * static_cast<size_t>(srcW) * 3u;
            for (int gx = gx0; gx < gx1; ++gx) {
                int sx = gx - (dstX + st_.origin.h);
                setPixelRGBGlobal(gx, gy, {sRow[sx * 3 + 0], sRow[sx * 3 + 1], sRow[sx * 3 + 2]});
            }
        }
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int gx0 = std::max<int>(dstX + st_.origin.h, std::max<int>(0, st_.clipRect.left));
    int gy0 = std::max<int>(dstY + startRow + st_.origin.v, std::max<int>(0, st_.clipRect.top));
    int gx1 = std::min<int>(dstX + srcW + st_.origin.h, std::min<int>(sw, st_.clipRect.right));
    int gy1 = std::min<int>(dstY + srcH + st_.origin.v, std::min<int>(sh, st_.clipRect.bottom));
    if (gx0 >= gx1 || gy0 >= gy1) return;

    int sx0 = gx0 - (dstX + st_.origin.h);
    size_t rowBytesRGB = static_cast<size_t>(gx1 - gx0) * 3u;
    for (int gy = gy0; gy < gy1; ++gy) {
        int sy = gy - (dstY + st_.origin.v);
        const uint8_t* srcRow = srcRGB + (static_cast<size_t>(sy) * static_cast<size_t>(srcW) + static_cast<size_t>(sx0)) * 3u;
        uint8_t* dstRow = colorFB_.data() + (static_cast<size_t>(gy) * static_cast<size_t>(sw) + static_cast<size_t>(gx0)) * 3u;
        std::memcpy(dstRow, srcRow, rowBytesRGB);
    }
    mem_.markDisplayDirty();
}

void QuickDraw::fillPattern8x8RGB(const MacRect& r, const uint8_t rows[8][8], const RGBColor pal[4]) {
    if (r.empty()) return;

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        int gx0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
        int gy0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
        int gx1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(surfW, st_.clipRect.right));
        int gy1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(surfH, st_.clipRect.bottom));
        if (gx0 >= gx1 || gy0 >= gy1) return;
        for (int gy = gy0; gy < gy1; ++gy) {
            int py = gy & 7;
            for (int gx = gx0; gx < gx1; ++gx) {
                setPixelRGBGlobal(gx, gy, pal[rows[py][gx & 7] & 3u]);
            }
        }
        return;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int gx0 = std::max<int>(r.left + st_.origin.h, std::max<int>(0, st_.clipRect.left));
    int gy0 = std::max<int>(r.top  + st_.origin.v, std::max<int>(0, st_.clipRect.top));
    int gx1 = std::min<int>(r.right  + st_.origin.h, std::min<int>(sw, st_.clipRect.right));
    int gy1 = std::min<int>(r.bottom + st_.origin.v, std::min<int>(sh, st_.clipRect.bottom));
    if (gx0 >= gx1 || gy0 >= gy1) return;

    // Pre-expand 8 tiled scanlines of width (gx1 - gx0) once, then memcpy each screen row!
    const int spanW = gx1 - gx0;
    const size_t spanBytes = static_cast<size_t>(spanW) * 3u;
    std::vector<uint8_t> tileRows(8u * spanBytes);
    for (int py = 0; py < 8; ++py) {
        uint8_t* dst = tileRows.data() + static_cast<size_t>(py) * spanBytes;
        for (int i = 0; i < spanW; ++i) {
            const RGBColor c = pal[rows[py][(gx0 + i) & 7] & 3u];
            dst[0] = c.r; dst[1] = c.g; dst[2] = c.b;
            dst += 3;
        }
    }
    for (int gy = gy0; gy < gy1; ++gy) {
        const uint8_t* srcRow = tileRows.data() + static_cast<size_t>(gy & 7) * spanBytes;
        uint8_t* dstRow = colorFB_.data() + (static_cast<size_t>(gy) * static_cast<size_t>(sw) + static_cast<size_t>(gx0)) * 3u;
        std::memcpy(dstRow, srcRow, spanBytes);
    }
    mem_.markDisplayDirty();
}

void QuickDraw::fillPatternColor(const MacRect& r, const Pattern& pat, RGBColor fg, RGBColor bg) {
    if (r.empty()) return;
    GrafState saved = st_;
    setForeColor(fg);
    setBackColor(bg);
    fillRect(r, pat);
    st_ = saved;
}

void QuickDraw::drawRainbowApple(int x, int y) {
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
        { 58, 178,  66},
        { 58, 178,  66},
        { 58, 178,  66},
        { 58, 178,  66},
        { 58, 178,  66},
        {245, 192,   0},
        {242, 126,   0},
        {220,  42,  42},
        {150,  58, 168},
        { 36, 132, 224},
        { 36, 132, 224},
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
            case 'G': isDark = false; return {208, 212, 222};
            case 'D': isDark = true;  return {116, 120, 138};
            case 'B': isDark = true;  return { 48, 102, 204};
            case 'S': isDark = false; return {136, 194, 240};
            case 'E': isDark = true;  return { 44, 184,  76};
            case 'R': isDark = true;  return {218,  44,  44};
            case 'Y': isDark = false; return {252, 210,  28};
            case 'O': isDark = true;  return {240, 124,  24};
            case 'P': isDark = true;  return {148,  60, 174};
            case 'C': isDark = false; return {244, 236, 210};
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
                    c.r = static_cast<uint8_t>(c.r / 2);
                    c.g = static_cast<uint8_t>(c.g / 2);
                    c.b = static_cast<uint8_t>((c.b * 3) / 5);
                }
                setPixelRGBGlobal(gx, gy, c);
            } else {
                bool bit = (ch == '#');
                if (selected) bit = !bit;
                applyPixelMode(gx, gy, bit, srcCopy);
            }
        }
    }
}

void QuickDraw::stampPen(int lx, int ly) {
    if (st_.pnVis < 0) return;
    if (st_.penW == 1 && st_.penH == 1) {
        plotPixelLocal(lx, ly, st_.penPat, st_.penMode);
        return;
    }
    for (int dy = 0; dy < st_.penH; ++dy) {
        fillSpanLocal(ly + dy, lx, lx + st_.penW, st_.penPat, st_.penMode);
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
    st_.penLoc.h = x2;
    st_.penLoc.v = y2;
    if (rgnRecording_ && y1 != y2) {
        rgnRecEdges_.push_back({{static_cast<int16_t>(y1), static_cast<int16_t>(x1)}, {y2, x2}});
    }
    if (st_.pnVis < 0) return;

    // Fast path for horizontal and vertical lines (very common in UI frames & borders!)
    if (y1 == y2) {
        int lx0 = std::min(x1, static_cast<int>(x2));
        int lx1 = std::max(x1, static_cast<int>(x2)) + st_.penW;
        for (int dy = 0; dy < st_.penH; ++dy) {
            fillSpanLocal(y1 + dy, lx0, lx1, st_.penPat, st_.penMode);
        }
        return;
    }
    if (x1 == x2) {
        int ly0 = std::min(y1, static_cast<int>(y2));
        int ly1 = std::max(y1, static_cast<int>(y2)) + st_.penH;
        for (int ly = ly0; ly < ly1; ++ly) {
            fillSpanLocal(ly, x1, x1 + st_.penW, st_.penPat, st_.penMode);
        }
        return;
    }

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
}

void QuickDraw::line(int16_t dx, int16_t dy) {
    lineTo(static_cast<int16_t>(st_.penLoc.h + dx),
           static_cast<int16_t>(st_.penLoc.v + dy));
}

void QuickDraw::fillRect(const MacRect& r, const Pattern& pat) {
    if (r.empty()) return;
    int gx0 = r.left + st_.origin.h;
    int gx1 = r.right + st_.origin.h;
    int gy0 = std::max<int>(r.top + st_.origin.v, st_.clipRect.top);
    int gy1 = std::min<int>(r.bottom + st_.origin.v, st_.clipRect.bottom);
    for (int gy = gy0; gy < gy1; ++gy) {
        fillSpanSurface(gy, gx0, gx1, pat, patCopy);
    }
}

void QuickDraw::paintRect(const MacRect& r) {
    if (r.empty()) return;
    int gx0 = r.left + st_.origin.h;
    int gx1 = r.right + st_.origin.h;
    int gy0 = std::max<int>(r.top + st_.origin.v, st_.clipRect.top);
    int gy1 = std::min<int>(r.bottom + st_.origin.v, st_.clipRect.bottom);
    for (int gy = gy0; gy < gy1; ++gy) {
        fillSpanSurface(gy, gx0, gx1, st_.penPat, st_.penMode);
    }
}

void QuickDraw::eraseRect(const MacRect& r) {
    fillRect(r, st_.backPat);
}

void QuickDraw::invertRect(const MacRect& r) {
    if (r.empty()) return;
    int gx0 = r.left + st_.origin.h;
    int gx1 = r.right + st_.origin.h;
    int gy0 = std::max<int>(r.top + st_.origin.v, st_.clipRect.top);
    int gy1 = std::min<int>(r.bottom + st_.origin.v, st_.clipRect.bottom);
    for (int gy = gy0; gy < gy1; ++gy) {
        fillSpanSurface(gy, gx0, gx1, PAT_BLACK, patXor);
    }
}

void QuickDraw::frameRect(const MacRect& r) {
    if (r.empty()) return;
    if (rgnRecording_) {
        recordRgnBand(r.top, r.bottom, r.left, r.right);
        if (st_.pnVis < 0) return;
    }
    if (st_.pnVis < 0) return;
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    paintRect({r.top, r.left, static_cast<int16_t>(std::min<int>(r.bottom, r.top + ph)), r.right});
    paintRect({static_cast<int16_t>(std::max<int>(r.top, r.bottom - ph)), r.left, r.bottom, r.right});
    paintRect({static_cast<int16_t>(r.top + ph), r.left, static_cast<int16_t>(r.bottom - ph), static_cast<int16_t>(std::min<int>(r.right, r.left + pw))});
    paintRect({static_cast<int16_t>(r.top + ph), static_cast<int16_t>(std::max<int>(r.left, r.right - pw)), static_cast<int16_t>(r.bottom - ph), r.right});
}

// =========================================================================
// Fast Integer Scanline Oval & RoundRect Primitives (P3 optimization)
// =========================================================================

bool QuickDraw::ovalSpanForRow(int y, const MacRect& r, int& x0, int& x1) {
    int w = r.width();
    int h = r.height();
    if (w <= 0 || h <= 0 || y < r.top || y >= r.bottom) return false;
    int64_t W = w;
    int64_t H = h;
    int64_t dy = 2LL * (y - r.top) + 1LL - H;
    int64_t hh = H * H;
    int64_t remY = hh - dy * dy;
    if (remY < 0) return false;

    int64_t rhs = remY * W * W;
    int64_t maxDx2 = rhs / hh;
    int64_t maxDx = static_cast<int64_t>(std::sqrt(static_cast<double>(maxDx2)));
    while ((maxDx + 1) * (maxDx + 1) * hh <= rhs) ++maxDx;
    while (maxDx > 0 && maxDx * maxDx * hh > rhs) --maxDx;

    int64_t ix0 = std::max<int64_t>(0, (W - maxDx) / 2);
    int64_t ixMax = std::min<int64_t>(W - 1, (W - 1 + maxDx) / 2);
    if (ix0 > ixMax) return false;
    x0 = r.left + static_cast<int>(ix0);
    x1 = r.left + static_cast<int>(ixMax) + 1;
    return true;
}

bool QuickDraw::roundRectSpanForRow(int y, const MacRect& r, int rx, int ry, int& x0, int& x1) {
    if (r.empty() || y < r.top || y >= r.bottom) return false;
    if (rx <= 0 || ry <= 0) {
        x0 = r.left;
        x1 = r.right;
        return true;
    }
    int topEdge = r.top + ry;
    int botEdge = r.bottom - ry;
    if (y >= topEdge && y < botEdge) {
        x0 = r.left;
        x1 = r.right;
        return true;
    }
    int cy = (y < topEdge) ? (y - r.top) : (2 * ry - 1 - (r.bottom - 1 - y));
    MacRect cornerOval = {0, 0, static_cast<int16_t>(2 * ry), static_cast<int16_t>(2 * rx)};
    int cx0 = 0, cx1 = 0;
    if (!ovalSpanForRow(cy, cornerOval, cx0, cx1)) return false;
    int inset = cx0;
    x0 = r.left + inset;
    x1 = r.right - inset;
    return x0 < x1;
}

void QuickDraw::drawRoundRectImpl(const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern& pat, int16_t mode) {
    if (r.empty()) return;
    int rx = std::min<int>(std::max<int>(0, ovalW) / 2, r.width() / 2);
    int ry = std::min<int>(std::max<int>(0, ovalH) / 2, r.height() / 2);
    int y0 = std::max<int>(r.top, st_.clipRect.top - st_.origin.v);
    int y1 = std::min<int>(r.bottom, st_.clipRect.bottom - st_.origin.v);
    for (int y = y0; y < y1; ++y) {
        int x0 = 0, x1 = 0;
        if (roundRectSpanForRow(y, r, rx, ry, x0, x1)) {
            fillSpanLocal(y, x0, x1, pat, mode);
        }
    }
}

void QuickDraw::fillRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern& pat) {
    drawRoundRectImpl(r, ovalW, ovalH, pat, patCopy);
}

void QuickDraw::paintRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    drawRoundRectImpl(r, ovalW, ovalH, st_.penPat, st_.penMode);
}

void QuickDraw::eraseRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    drawRoundRectImpl(r, ovalW, ovalH, st_.backPat, patCopy);
}

void QuickDraw::invertRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    drawRoundRectImpl(r, ovalW, ovalH, PAT_BLACK, patXor);
}

void QuickDraw::frameRoundRect(const MacRect& r, int16_t ovalW, int16_t ovalH) {
    if (r.empty()) return;
    int rx = std::min<int>(std::max<int>(0, ovalW) / 2, r.width() / 2);
    int ry = std::min<int>(std::max<int>(0, ovalH) / 2, r.height() / 2);
    if (rgnRecording_) {
        std::vector<RgnBand> tmp;
        for (int y = r.top; y < r.bottom; ++y) {
            int ox0 = 0, ox1 = 0;
            if (roundRectSpanForRow(y, r, rx, ry, ox0, ox1) && ox0 < ox1) {
                if (!tmp.empty() && tmp.back().y1 == y && tmp.back().xs.size() == 2 &&
                    tmp.back().xs[0] == ox0 && tmp.back().xs[1] == ox1) {
                    tmp.back().y1 = static_cast<int16_t>(y + 1);
                } else {
                    tmp.push_back({static_cast<int16_t>(y), static_cast<int16_t>(y + 1),
                                   {static_cast<int16_t>(ox0), static_cast<int16_t>(ox1)}});
                }
            }
        }
        recordRgnBands(tmp);
        if (st_.pnVis < 0) return;
    }
    if (st_.pnVis < 0) return;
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
    int y0 = std::max<int>(r.top, st_.clipRect.top - st_.origin.v);
    int y1 = std::min<int>(r.bottom, st_.clipRect.bottom - st_.origin.v);

    for (int y = y0; y < y1; ++y) {
        int ox0 = 0, ox1 = 0;
        if (!roundRectSpanForRow(y, r, rx, ry, ox0, ox1)) continue;
        int ix0 = 0, ix1 = 0;
        if (!inner.empty() && roundRectSpanForRow(y, inner, irx, iry, ix0, ix1)) {
            if (ox0 < ix0) fillSpanLocal(y, ox0, ix0, st_.penPat, st_.penMode);
            if (ix1 < ox1) fillSpanLocal(y, ix1, ox1, st_.penPat, st_.penMode);
        } else {
            fillSpanLocal(y, ox0, ox1, st_.penPat, st_.penMode);
        }
    }
}

void QuickDraw::drawOvalImpl(const MacRect& r, const Pattern& pat, int16_t mode) {
    if (r.empty()) return;
    int y0 = std::max<int>(r.top, st_.clipRect.top - st_.origin.v);
    int y1 = std::min<int>(r.bottom, st_.clipRect.bottom - st_.origin.v);
    for (int y = y0; y < y1; ++y) {
        int x0 = 0, x1 = 0;
        if (ovalSpanForRow(y, r, x0, x1)) {
            fillSpanLocal(y, x0, x1, pat, mode);
        }
    }
}

void QuickDraw::fillOval(const MacRect& r, const Pattern& pat) {
    drawOvalImpl(r, pat, patCopy);
}

void QuickDraw::paintOval(const MacRect& r) {
    drawOvalImpl(r, st_.penPat, st_.penMode);
}

void QuickDraw::eraseOval(const MacRect& r) {
    drawOvalImpl(r, st_.backPat, patCopy);
}

void QuickDraw::invertOval(const MacRect& r) {
    drawOvalImpl(r, PAT_BLACK, patXor);
}

void QuickDraw::frameOval(const MacRect& r) {
    if (r.empty()) return;
    if (rgnRecording_) {
        std::vector<RgnBand> tmp;
        for (int y = r.top; y < r.bottom; ++y) {
            int ox0 = 0, ox1 = 0;
            if (ovalSpanForRow(y, r, ox0, ox1) && ox0 < ox1) {
                if (!tmp.empty() && tmp.back().y1 == y && tmp.back().xs.size() == 2 &&
                    tmp.back().xs[0] == ox0 && tmp.back().xs[1] == ox1) {
                    tmp.back().y1 = static_cast<int16_t>(y + 1);
                } else {
                    tmp.push_back({static_cast<int16_t>(y), static_cast<int16_t>(y + 1),
                                   {static_cast<int16_t>(ox0), static_cast<int16_t>(ox1)}});
                }
            }
        }
        recordRgnBands(tmp);
        if (st_.pnVis < 0) return;
    }
    if (st_.pnVis < 0) return;
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    MacRect inner = {
        static_cast<int16_t>(r.top + ph),
        static_cast<int16_t>(r.left + pw),
        static_cast<int16_t>(r.bottom - ph),
        static_cast<int16_t>(r.right - pw)
    };
    int y0 = std::max<int>(r.top, st_.clipRect.top - st_.origin.v);
    int y1 = std::min<int>(r.bottom, st_.clipRect.bottom - st_.origin.v);

    for (int y = y0; y < y1; ++y) {
        int ox0 = 0, ox1 = 0;
        if (!ovalSpanForRow(y, r, ox0, ox1)) continue;
        int ix0 = 0, ix1 = 0;
        if (!inner.empty() && ovalSpanForRow(y, inner, ix0, ix1)) {
            if (ox0 < ix0) fillSpanLocal(y, ox0, ix0, st_.penPat, st_.penMode);
            if (ix1 < ox1) fillSpanLocal(y, ix1, ox1, st_.penPat, st_.penMode);
        } else {
            fillSpanLocal(y, ox0, ox1, st_.penPat, st_.penMode);
        }
    }
}

// =========================================================================
// Arc Primitives (Mac QuickDraw angles: 0 = 12 o'clock, positive = clockwise)
// =========================================================================

void QuickDraw::drawArcImpl(const MacRect& r, int16_t startAngle, int16_t arcAngle,
                            bool frameOnly, const Pattern& pat, int16_t mode) {
    if (r.empty() || arcAngle == 0) return;
    if (std::abs(arcAngle) >= 360) {
        if (frameOnly) frameOval(r);
        else drawOvalImpl(r, pat, mode);
        return;
    }

    int start = startAngle % 360;
    if (start < 0) start += 360;
    int span = arcAngle;
    if (span < 0) {
        start = (start + span) % 360;
        if (start < 0) start += 360;
        span = -span;
    }

    double cx = (r.left + r.right) * 0.5;
    double cy = (r.top + r.bottom) * 0.5;
    double rx = r.width() * 0.5;
    double ry = r.height() * 0.5;
    if (rx <= 0.0 || ry <= 0.0) return;

    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    MacRect inner = {
        static_cast<int16_t>(r.top + ph),
        static_cast<int16_t>(r.left + pw),
        static_cast<int16_t>(r.bottom - ph),
        static_cast<int16_t>(r.right - pw)
    };
    constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

    auto angleMatches = [&](int x, int y) -> bool {
        double nx = (x + 0.5 - cx) / rx;
        double ny = (y + 0.5 - cy) / ry;
        // 0 deg = north (0, -1), 90 deg = east (+1, 0)
        double deg = std::atan2(nx, -ny) * kRadToDeg;
        if (deg < 0.0) deg += 360.0;
        double rel = deg - start;
        if (rel < 0.0) rel += 360.0;
        return rel <= static_cast<double>(span);
    };

    int y0 = std::max<int>(r.top, st_.clipRect.top - st_.origin.v);
    int y1 = std::min<int>(r.bottom, st_.clipRect.bottom - st_.origin.v);
    for (int y = y0; y < y1; ++y) {
        int ox0 = 0, ox1 = 0;
        if (!ovalSpanForRow(y, r, ox0, ox1)) continue;
        int ix0 = 0, ix1 = 0;
        bool hasInner = frameOnly && !inner.empty() && ovalSpanForRow(y, inner, ix0, ix1);
        for (int x = ox0; x < ox1; ++x) {
            if (hasInner && x >= ix0 && x < ix1) continue;
            if (angleMatches(x, y)) {
                plotPixelLocal(x, y, pat, mode);
            }
        }
    }
}

void QuickDraw::frameArc(const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    drawArcImpl(r, startAngle, arcAngle, true, st_.penPat, st_.penMode);
}
void QuickDraw::paintArc(const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    drawArcImpl(r, startAngle, arcAngle, false, st_.penPat, st_.penMode);
}
void QuickDraw::eraseArc(const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    drawArcImpl(r, startAngle, arcAngle, false, st_.backPat, patCopy);
}
void QuickDraw::invertArc(const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    drawArcImpl(r, startAngle, arcAngle, false, PAT_BLACK, patXor);
}
void QuickDraw::fillArc(const MacRect& r, int16_t startAngle, int16_t arcAngle, const Pattern& pat) {
    drawArcImpl(r, startAngle, arcAngle, false, pat, patCopy);
}

// =========================================================================
// Authentic Complex Mac Region Scanline-Inversion Engine & Primitives
// =========================================================================

namespace {

inline int16_t clampMacCoord(int32_t v) {
    return static_cast<int16_t>(std::clamp<int32_t>(v, -32767, 32766));
}

void xorSortedInt16(const std::vector<int16_t>& a, const std::vector<int16_t>& b,
                    std::vector<int16_t>& out) {
    out.clear();
    out.reserve(a.size() + b.size());
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] < b[j])      out.push_back(a[i++]);
        else if (b[j] < a[i]) out.push_back(b[j++]);
        else                  { ++i; ++j; }
    }
    while (i < a.size()) out.push_back(a[i++]);
    while (j < b.size()) out.push_back(b[j++]);
}

void combineSpanLists(const std::vector<int16_t>& a, const std::vector<int16_t>& b,
                      QuickDraw::RgnBoolOp op, std::vector<int16_t>& out) {
    out.clear();
    if (a.empty() && b.empty()) return;

    std::vector<int16_t> pts;
    pts.reserve(a.size() + b.size());
    size_t ia = 0, ib = 0;
    while (ia < a.size() && ib < b.size()) {
        if (a[ia] < b[ib]) {
            if (pts.empty() || pts.back() != a[ia]) pts.push_back(a[ia]);
            ++ia;
        } else if (b[ib] < a[ia]) {
            if (pts.empty() || pts.back() != b[ib]) pts.push_back(b[ib]);
            ++ib;
        } else {
            if (pts.empty() || pts.back() != a[ia]) pts.push_back(a[ia]);
            ++ia; ++ib;
        }
    }
    while (ia < a.size()) { if (pts.empty() || pts.back() != a[ia]) pts.push_back(a[ia]); ++ia; }
    while (ib < b.size()) { if (pts.empty() || pts.back() != b[ib]) pts.push_back(b[ib]); ++ib; }

    ia = 0; ib = 0;
    bool inA = false, inB = false, inOut = false;
    for (int16_t x : pts) {
        while (ia < a.size() && a[ia] == x) { inA = !inA; ++ia; }
        while (ib < b.size() && b[ib] == x) { inB = !inB; ++ib; }
        bool want = false;
        switch (op) {
            case QuickDraw::RgnBoolOp::Union: want = inA || inB;  break;
            case QuickDraw::RgnBoolOp::Sect:  want = inA && inB;  break;
            case QuickDraw::RgnBoolOp::Diff:  want = inA && !inB; break;
            case QuickDraw::RgnBoolOp::Xor:   want = (inA != inB); break;
        }
        if (want != inOut) {
            out.push_back(x);
            inOut = want;
        }
    }
    if (out.size() & 1u) out.pop_back();
}

void normalizeBands(std::vector<QuickDraw::RgnBand>& bands) {
    std::vector<QuickDraw::RgnBand> clean;
    clean.reserve(bands.size());
    for (auto& b : bands) {
        if (b.y0 >= b.y1 || b.xs.size() < 2) continue;
        if (!clean.empty() && clean.back().y1 == b.y0 && clean.back().xs == b.xs) {
            clean.back().y1 = b.y1;
        } else {
            clean.push_back(std::move(b));
        }
    }
    bands.swap(clean);
}

std::vector<QuickDraw::RgnBand> insetBands1D(const std::vector<QuickDraw::RgnBand>& in, int16_t d) {
    if (d == 0 || in.empty()) return in;
    std::vector<QuickDraw::RgnBand> out;
    out.reserve(in.size());
    for (const auto& b : in) {
        std::vector<int16_t> xs;
        if (d > 0) {
            for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
                int32_t x0 = static_cast<int32_t>(b.xs[i]) + d;
                int32_t x1 = static_cast<int32_t>(b.xs[i + 1]) - d;
                if (x0 < x1) {
                    xs.push_back(clampMacCoord(x0));
                    xs.push_back(clampMacCoord(x1));
                }
            }
        } else {
            // Negative inset expands spans and merges overlapping/adjacent intervals
            for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
                int16_t x0 = clampMacCoord(static_cast<int32_t>(b.xs[i]) + d);
                int16_t x1 = clampMacCoord(static_cast<int32_t>(b.xs[i + 1]) - d);
                if (x0 >= x1) continue;
                if (!xs.empty() && x0 <= xs.back()) {
                    xs.back() = std::max(xs.back(), x1);
                } else {
                    xs.push_back(x0);
                    xs.push_back(x1);
                }
            }
        }
        if (!xs.empty()) {
            if (!out.empty() && out.back().y1 == b.y0 && out.back().xs == xs) {
                out.back().y1 = b.y1;
            } else {
                out.push_back({b.y0, b.y1, std::move(xs)});
            }
        }
    }
    return out;
}

std::vector<QuickDraw::RgnBand> transposeBands(const std::vector<QuickDraw::RgnBand>& in) {
    if (in.empty()) return {};
    std::vector<int16_t> allX;
    for (const auto& b : in) {
        allX.insert(allX.end(), b.xs.begin(), b.xs.end());
    }
    std::sort(allX.begin(), allX.end());
    allX.erase(std::unique(allX.begin(), allX.end()), allX.end());
    if (allX.size() < 2) return {};

    std::vector<QuickDraw::RgnBand> out;
    for (size_t k = 0; k + 1 < allX.size(); ++k) {
        int16_t x0 = allX[k];
        int16_t x1 = allX[k + 1];
        if (x0 >= x1) continue;
        std::vector<int16_t> ys;
        for (const auto& b : in) {
            bool covered = false;
            for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
                if (b.xs[i] <= x0 && x1 <= b.xs[i + 1]) { covered = true; break; }
                if (b.xs[i] > x0) break;
            }
            if (covered) {
                if (!ys.empty() && ys.back() == b.y0) {
                    ys.back() = b.y1;
                } else {
                    ys.push_back(b.y0);
                    ys.push_back(b.y1);
                }
            }
        }
        if (!ys.empty()) {
            if (!out.empty() && out.back().y1 == x0 && out.back().xs == ys) {
                out.back().y1 = x1;
            } else {
                out.push_back({x0, x1, std::move(ys)});
            }
        }
    }
    return out;
}

} // namespace

std::vector<QuickDraw::RgnBand> QuickDraw::decodeRegionBytes(const uint8_t* rgnData, size_t rgnLen) {
    std::vector<RgnBand> bands;
    if (!rgnData || rgnLen < 10) return bands;
    auto rd16 = [&](size_t off) -> int16_t {
        return static_cast<int16_t>((static_cast<uint16_t>(rgnData[off]) << 8) | rgnData[off + 1]);
    };
    uint16_t rgnSize = static_cast<uint16_t>(rd16(0));
    MacRect bbox = {rd16(2), rd16(4), rd16(6), rd16(8)};
    if (bbox.empty() || rgnSize < 10) return bands;

    if (rgnSize == 10 || rgnLen < 12) {
        bands.push_back({bbox.top, bbox.bottom, {bbox.left, bbox.right}});
        return bands;
    }

    size_t limit = std::min<size_t>(rgnLen, rgnSize);
    size_t pos = 10;
    std::vector<int16_t> activeX, nextX, rowToggle;
    int16_t prevY = bbox.top;
    bool havePrevY = false;

    while (pos + 2 <= limit) {
        int16_t y = rd16(pos);
        pos += 2;
        if (y == 0x7FFF) break;

        if (havePrevY && !activeX.empty()) {
            int16_t y0 = std::max(prevY, bbox.top);
            int16_t y1 = std::min(y, bbox.bottom);
            if (y0 < y1) {
                std::vector<int16_t> clipped;
                for (size_t i = 0; i + 1 < activeX.size(); i += 2) {
                    int16_t x0 = std::max(activeX[i], bbox.left);
                    int16_t x1 = std::min(activeX[i + 1], bbox.right);
                    if (x0 < x1) {
                        clipped.push_back(x0);
                        clipped.push_back(x1);
                    }
                }
                if (!clipped.empty()) {
                    if (!bands.empty() && bands.back().y1 == y0 && bands.back().xs == clipped) {
                        bands.back().y1 = y1;
                    } else {
                        bands.push_back({y0, y1, std::move(clipped)});
                    }
                }
            }
        }

        rowToggle.clear();
        while (pos + 2 <= limit) {
            int16_t x = rd16(pos);
            pos += 2;
            if (x == 0x7FFF) break;
            rowToggle.push_back(x);
        }
        std::sort(rowToggle.begin(), rowToggle.end());
        xorSortedInt16(activeX, rowToggle, nextX);
        activeX.swap(nextX);
        prevY = y;
        havePrevY = true;
    }
    return bands;
}

std::vector<uint8_t> QuickDraw::encodeRegionBytes(const std::vector<RgnBand>& rawBands) {
    std::vector<RgnBand> bands = rawBands;
    normalizeBands(bands);

    auto pushBE16 = [](std::vector<uint8_t>& v, int16_t val) {
        uint16_t u = static_cast<uint16_t>(val);
        v.push_back(static_cast<uint8_t>(u >> 8));
        v.push_back(static_cast<uint8_t>(u & 0xFF));
    };

    std::vector<uint8_t> out;
    if (bands.empty()) {
        out.reserve(10);
        pushBE16(out, 10);
        pushBE16(out, 0); pushBE16(out, 0); pushBE16(out, 0); pushBE16(out, 0);
        return out;
    }

    // Automatically simplify pure single-rectangle regions to 10 bytes (authentic Classic Mac OS!)
    if (bands.size() == 1 && bands[0].xs.size() == 2) {
        out.reserve(10);
        pushBE16(out, 10);
        pushBE16(out, bands[0].y0);
        pushBE16(out, bands[0].xs[0]);
        pushBE16(out, bands[0].y1);
        pushBE16(out, bands[0].xs[1]);
        return out;
    }

    int16_t minY = bands.front().y0;
    int16_t maxY = bands.back().y1;
    int16_t minX = bands.front().xs.front();
    int16_t maxX = bands.front().xs.back();
    std::vector<int16_t> ys;
    ys.reserve(bands.size() * 2);
    for (const auto& b : bands) {
        minX = std::min(minX, b.xs.front());
        maxX = std::max(maxX, b.xs.back());
        ys.push_back(b.y0);
        ys.push_back(b.y1);
    }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());

    out.reserve(10 + ys.size() * 8 + 2);
    pushBE16(out, 0); // patched with rgnSize below
    pushBE16(out, minY);
    pushBE16(out, minX);
    pushBE16(out, maxY);
    pushBE16(out, maxX);

    std::vector<int16_t> curX, diff;
    const std::vector<int16_t> emptyX;
    size_t bi = 0;
    for (int16_t y : ys) {
        while (bi < bands.size() && bands[bi].y1 <= y) ++bi;
        const std::vector<int16_t>& nextX =
            (bi < bands.size() && bands[bi].y0 <= y && y < bands[bi].y1) ? bands[bi].xs : emptyX;
        xorSortedInt16(curX, nextX, diff);
        if (!diff.empty()) {
            pushBE16(out, y);
            for (int16_t x : diff) pushBE16(out, x);
            pushBE16(out, 0x7FFF);
            curX = nextX;
        }
    }
    pushBE16(out, 0x7FFF);

    // Classic Mac rgnSize is 16-bit; guard overflow safely by falling back to tight bbox
    if (out.size() > 65534u) {
        out.clear();
        pushBE16(out, 10);
        pushBE16(out, minY); pushBE16(out, minX); pushBE16(out, maxY); pushBE16(out, maxX);
        return out;
    }

    uint16_t sz = static_cast<uint16_t>(out.size());
    out[0] = static_cast<uint8_t>(sz >> 8);
    out[1] = static_cast<uint8_t>(sz & 0xFF);
    return out;
}

std::vector<QuickDraw::RgnBand> QuickDraw::combineRegionBands(const std::vector<RgnBand>& a,
                                                              const std::vector<RgnBand>& b,
                                                              RgnBoolOp op) {
    if (a.empty()) {
        if (op == RgnBoolOp::Union || op == RgnBoolOp::Xor) return b;
        return {};
    }
    if (b.empty()) {
        if (op == RgnBoolOp::Sect) return {};
        return a;
    }

    std::vector<int16_t> ys;
    ys.reserve((a.size() + b.size()) * 2);
    for (const auto& band : a) { ys.push_back(band.y0); ys.push_back(band.y1); }
    for (const auto& band : b) { ys.push_back(band.y0); ys.push_back(band.y1); }
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());

    std::vector<RgnBand> out;
    std::vector<int16_t> merged;
    const std::vector<int16_t> emptyX;
    size_t ia = 0, ib = 0;

    for (size_t k = 0; k + 1 < ys.size(); ++k) {
        int16_t y0 = ys[k];
        int16_t y1 = ys[k + 1];
        if (y0 >= y1) continue;
        while (ia < a.size() && a[ia].y1 <= y0) ++ia;
        while (ib < b.size() && b[ib].y1 <= y0) ++ib;
        const auto& sa = (ia < a.size() && a[ia].y0 <= y0) ? a[ia].xs : emptyX;
        const auto& sb = (ib < b.size() && b[ib].y0 <= y0) ? b[ib].xs : emptyX;
        combineSpanLists(sa, sb, op, merged);
        if (!merged.empty()) {
            if (!out.empty() && out.back().y1 == y0 && out.back().xs == merged) {
                out.back().y1 = y1;
            } else {
                out.push_back({y0, y1, merged});
            }
        }
    }
    return out;
}

std::vector<uint8_t> QuickDraw::mapRegionBytes(const uint8_t* rgnData, size_t rgnLen,
                                               const MacRect& srcRect, const MacRect& dstRect,
                                               int32_t originShiftX, int32_t originShiftY) {
    auto bands = decodeRegionBytes(rgnData, rgnLen);
    if (bands.empty() || srcRect.empty()) return encodeRegionBytes({});

    int32_t sw = srcRect.width(), sh = srcRect.height();
    int32_t dw = dstRect.width(), dh = dstRect.height();
    auto mapX = [&](int32_t x) -> int16_t {
        int32_t adj = x - originShiftX;
        return clampMacCoord(dstRect.left + ((adj - srcRect.left) * dw) / sw);
    };
    auto mapY = [&](int32_t y) -> int16_t {
        int32_t adj = y - originShiftY;
        return clampMacCoord(dstRect.top + ((adj - srcRect.top) * dh) / sh);
    };

    std::vector<RgnBand> mapped;
    mapped.reserve(bands.size());
    for (const auto& b : bands) {
        int16_t ny0 = mapY(b.y0);
        int16_t ny1 = mapY(b.y1);
        if (ny0 >= ny1) continue;
        std::vector<int16_t> nxs;
        nxs.reserve(b.xs.size());
        for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
            int16_t nx0 = mapX(b.xs[i]);
            int16_t nx1 = mapX(b.xs[i + 1]);
            if (nx0 < nx1) {
                if (!nxs.empty() && nx0 <= nxs.back()) nxs.back() = std::max(nxs.back(), nx1);
                else { nxs.push_back(nx0); nxs.push_back(nx1); }
            }
        }
        if (!nxs.empty()) {
            if (!mapped.empty() && mapped.back().y1 == ny0 && mapped.back().xs == nxs) {
                mapped.back().y1 = ny1;
            } else {
                mapped.push_back({ny0, ny1, std::move(nxs)});
            }
        }
    }
    return encodeRegionBytes(mapped);
}

std::vector<QuickDraw::RgnBand> QuickDraw::decodeRegion(uint32_t rgnHandle) const {
    if (!rgnHandle) return {};
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return {};
    uint16_t rgnSize = mem_.read16(p);
    if (rgnSize < 10) return {};
    if (rgnSize == 10) {
        MacRect r = mem_.readRect(p + 2);
        if (r.empty()) return {};
        return {{r.top, r.bottom, {r.left, r.right}}};
    }
    const uint8_t* hostPtr = resolveHostPtr(p, rgnSize);
    if (hostPtr) return decodeRegionBytes(hostPtr, rgnSize);
    std::vector<uint8_t> tmp(rgnSize);
    mem_.readBytes(p, tmp.data(), rgnSize);
    return decodeRegionBytes(tmp.data(), tmp.size());
}

void QuickDraw::writeRegionHandle(uint32_t rgnHandle, const std::vector<RgnBand>& bands) {
    if (!rgnHandle) return;
    std::vector<uint8_t> bytes = encodeRegionBytes(bands);
    if (!mem_.setHandleSize(rgnHandle, static_cast<uint32_t>(bytes.size()))) return;
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (p && !bytes.empty()) {
        mem_.writeBytes(p, bytes.data(), static_cast<uint32_t>(bytes.size()));
    }
}

void QuickDraw::setEmptyRgn(uint32_t rgnHandle) {
    writeRegionHandle(rgnHandle, {});
}

void QuickDraw::setRectRgn(uint32_t rgnHandle, int16_t left, int16_t top, int16_t right, int16_t bottom) {
    if (left >= right || top >= bottom) {
        writeRegionHandle(rgnHandle, {});
    } else {
        writeRegionHandle(rgnHandle, {{top, bottom, {left, right}}});
    }
}

void QuickDraw::rectRgn(uint32_t rgnHandle, const MacRect& r) {
    setRectRgn(rgnHandle, r.left, r.top, r.right, r.bottom);
}

void QuickDraw::copyRgn(uint32_t srcRgnHandle, uint32_t dstRgnHandle) {
    if (!dstRgnHandle || srcRgnHandle == dstRgnHandle) return;
    if (!srcRgnHandle) { setEmptyRgn(dstRgnHandle); return; }
    uint32_t sp = mem_.derefHandle(srcRgnHandle);
    if (!sp) { setEmptyRgn(dstRgnHandle); return; }
    uint16_t sz = mem_.read16(sp);
    if (sz < 10) { setEmptyRgn(dstRgnHandle); return; }
    std::vector<uint8_t> tmp(sz);
    mem_.readBytes(sp, tmp.data(), sz);
    if (!mem_.setHandleSize(dstRgnHandle, sz)) return;
    uint32_t dp = mem_.derefHandle(dstRgnHandle);
    if (dp) mem_.writeBytes(dp, tmp.data(), sz);
}

void QuickDraw::regionOp(uint32_t srcA, uint32_t srcB, uint32_t dstRgn, RgnBoolOp op) {
    if (!dstRgn) return;
    auto a = decodeRegion(srcA);
    auto b = decodeRegion(srcB);
    auto res = combineRegionBands(a, b, op);
    writeRegionHandle(dstRgn, res);
}

void QuickDraw::offsetRgn(uint32_t rgnHandle, int16_t dh, int16_t dv) {
    if (!rgnHandle || (dh == 0 && dv == 0)) return;
    auto bands = decodeRegion(rgnHandle);
    for (auto& b : bands) {
        b.y0 = clampMacCoord(static_cast<int32_t>(b.y0) + dv);
        b.y1 = clampMacCoord(static_cast<int32_t>(b.y1) + dv);
        for (auto& x : b.xs) x = clampMacCoord(static_cast<int32_t>(x) + dh);
    }
    writeRegionHandle(rgnHandle, bands);
}

void QuickDraw::insetRgn(uint32_t rgnHandle, int16_t dh, int16_t dv) {
    if (!rgnHandle || (dh == 0 && dv == 0)) return;
    auto bands = decodeRegion(rgnHandle);
    if (bands.empty()) return;
    if (dh != 0) bands = insetBands1D(bands, dh);
    if (dv != 0 && !bands.empty()) {
        bands = transposeBands(insetBands1D(transposeBands(bands), dv));
    }
    writeRegionHandle(rgnHandle, bands);
}

void QuickDraw::mapRgn(uint32_t rgnHandle, const MacRect& srcRect, const MacRect& dstRect) {
    if (!rgnHandle || srcRect.empty()) return;
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return;
    uint16_t sz = mem_.read16(p);
    if (sz < 10) return;
    std::vector<uint8_t> raw(sz);
    mem_.readBytes(p, raw.data(), sz);
    std::vector<uint8_t> mapped = mapRegionBytes(raw.data(), raw.size(), srcRect, dstRect, 0, 0);
    if (!mem_.setHandleSize(rgnHandle, static_cast<uint32_t>(mapped.size()))) return;
    p = mem_.derefHandle(rgnHandle);
    if (p && !mapped.empty()) mem_.writeBytes(p, mapped.data(), static_cast<uint32_t>(mapped.size()));
}

bool QuickDraw::ptInRgn(MacPoint pt, uint32_t rgnHandle) const {
    auto bands = decodeRegion(rgnHandle);
    for (const auto& b : bands) {
        if (pt.v < b.y0) return false;
        if (pt.v < b.y1) {
            for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
                if (pt.h < b.xs[i]) return false;
                if (pt.h < b.xs[i + 1]) return true;
            }
            return false;
        }
    }
    return false;
}

bool QuickDraw::rectInRgn(const MacRect& r, uint32_t rgnHandle) const {
    if (r.empty()) return false;
    auto bands = decodeRegion(rgnHandle);
    for (const auto& b : bands) {
        if (b.y1 <= r.top) continue;
        if (b.y0 >= r.bottom) break;
        for (size_t i = 0; i + 1 < b.xs.size(); i += 2) {
            if (b.xs[i + 1] <= r.left) continue;
            if (b.xs[i] >= r.right) break;
            return true;
        }
    }
    return false;
}

bool QuickDraw::emptyRgn(uint32_t rgnHandle) const {
    return decodeRegion(rgnHandle).empty();
}

bool QuickDraw::equalRgn(uint32_t rgnA, uint32_t rgnB) const {
    return decodeRegion(rgnA) == decodeRegion(rgnB);
}

MacRect QuickDraw::regionBBox(uint32_t rgnHandle) const {
    if (!rgnHandle) return {0, 0, 0, 0};
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return {0, 0, 0, 0};
    return mem_.readRect(p + 2);
}

void QuickDraw::recordRgnBand(int16_t y0, int16_t y1, int16_t x0, int16_t x1) {
    if (y0 >= y1 || x0 >= x1) return;
    std::vector<RgnBand> one = {{y0, y1, {x0, x1}}};
    rgnRecBands_ = combineRegionBands(rgnRecBands_, one, RgnBoolOp::Xor);
}

void QuickDraw::recordRgnBands(const std::vector<RgnBand>& bands) {
    if (bands.empty()) return;
    rgnRecBands_ = combineRegionBands(rgnRecBands_, bands, RgnBoolOp::Xor);
}

void QuickDraw::openRgn() {
    if (!rgnRecording_) {
        --st_.pnVis; // Classic Mac OpenRgn calls HidePen() so framed outlines do not paint to screen
        rgnRecording_ = true;
    }
    rgnRecBands_.clear();
    rgnRecEdges_.clear();
}

void QuickDraw::closeRgn(uint32_t dstRgnHandle) {
    if (!rgnRecording_) return;
    rgnRecording_ = false;
    ++st_.pnVis; // Restore matching ShowPen()

    std::vector<RgnBand> result = std::move(rgnRecBands_);
    rgnRecBands_.clear();

    if (!rgnRecEdges_.empty()) {
        int32_t minY = 32767, maxY = -32768;
        for (const auto& e : rgnRecEdges_) {
            minY = std::min<int32_t>(minY, std::min(e.first.v, e.second.v));
            maxY = std::max<int32_t>(maxY, std::max(e.first.v, e.second.v));
        }
        minY = std::max<int32_t>(minY, -16384);
        maxY = std::min<int32_t>(maxY,  16384);

        std::vector<RgnBand> edgeBands;
        std::vector<int16_t> xs;
        for (int32_t y = minY; y < maxY; ++y) {
            xs.clear();
            for (const auto& e : rgnRecEdges_) {
                MacPoint a = e.first, b = e.second;
                if (a.v == b.v) continue;
                if (a.v > b.v) std::swap(a, b);
                if (y < a.v || y >= b.v) continue;
                int32_t ix = a.h + ((y - a.v) * (b.h - a.h)) / (b.v - a.v);
                xs.push_back(clampMacCoord(ix));
            }
            if (xs.size() < 2) continue;
            std::sort(xs.begin(), xs.end());
            std::vector<int16_t> spans;
            for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                if (xs[i] < xs[i + 1]) {
                    if (!spans.empty() && xs[i] <= spans.back()) {
                        spans.back() = std::max(spans.back(), xs[i + 1]);
                    } else {
                        spans.push_back(xs[i]);
                        spans.push_back(xs[i + 1]);
                    }
                }
            }
            if (!spans.empty()) {
                int16_t sy = static_cast<int16_t>(y);
                int16_t sy1 = static_cast<int16_t>(y + 1);
                if (!edgeBands.empty() && edgeBands.back().y1 == sy && edgeBands.back().xs == spans) {
                    edgeBands.back().y1 = sy1;
                } else {
                    edgeBands.push_back({sy, sy1, std::move(spans)});
                }
            }
        }
        rgnRecEdges_.clear();
        if (!edgeBands.empty()) {
            result = combineRegionBands(result, edgeBands, RgnBoolOp::Xor);
        }
    }

    if (dstRgnHandle) {
        writeRegionHandle(dstRgnHandle, result);
    }
}

void QuickDraw::rasterizeRegionBytes(const uint8_t* rgnData, size_t rgnLen,
                                     const std::function<void(int y, int x0, int x1)>& emitSpan) {
    if (!rgnData || rgnLen < 10) return;
    auto rd16 = [&](size_t off) -> int16_t {
        return static_cast<int16_t>((static_cast<uint16_t>(rgnData[off]) << 8) | rgnData[off + 1]);
    };
    uint16_t rgnSize = static_cast<uint16_t>(rd16(0));
    MacRect bbox = {rd16(2), rd16(4), rd16(6), rd16(8)};
    if (bbox.empty() || rgnSize < 10) return;

    if (rgnSize == 10 || rgnLen < 12) {
        for (int y = bbox.top; y < bbox.bottom; ++y) {
            emitSpan(y, bbox.left, bbox.right);
        }
        return;
    }

    size_t limit = std::min<size_t>(rgnLen, rgnSize);
    size_t pos = 10;
    std::vector<int16_t> activeX;
    std::vector<int16_t> nextX;
    std::vector<int16_t> rowToggle;
    int prevY = bbox.top;
    bool havePrevY = false;

    while (pos + 2 <= limit) {
        int16_t y = rd16(pos);
        pos += 2;
        if (y == 0x7FFF) break;

        if (havePrevY && !activeX.empty()) {
            int yStart = std::max<int>(prevY, bbox.top);
            int yEnd   = std::min<int>(y, bbox.bottom);
            for (int ry = yStart; ry < yEnd; ++ry) {
                for (size_t i = 0; i + 1 < activeX.size(); i += 2) {
                    if (activeX[i] < activeX[i + 1]) {
                        emitSpan(ry, activeX[i], activeX[i + 1]);
                    }
                }
            }
        }

        rowToggle.clear();
        while (pos + 2 <= limit) {
            int16_t x = rd16(pos);
            pos += 2;
            if (x == 0x7FFF) break;
            rowToggle.push_back(x);
        }

        // Symmetric difference (XOR) of sorted activeX and sorted rowToggle
        nextX.clear();
        size_t i = 0, j = 0;
        while (i < activeX.size() && j < rowToggle.size()) {
            if (activeX[i] < rowToggle[j]) {
                nextX.push_back(activeX[i++]);
            } else if (rowToggle[j] < activeX[i]) {
                nextX.push_back(rowToggle[j++]);
            } else {
                ++i; ++j; // Cancel identical inversion point
            }
        }
        while (i < activeX.size()) nextX.push_back(activeX[i++]);
        while (j < rowToggle.size()) nextX.push_back(rowToggle[j++]);
        activeX.swap(nextX);

        prevY = y;
        havePrevY = true;
    }
}

void QuickDraw::rasterizeRegion(uint32_t rgnHandle,
                                const std::function<void(int y, int x0, int x1)>& emitSpan) const {
    if (!rgnHandle) return;
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return;
    uint16_t rgnSize = mem_.read16(p);
    if (rgnSize < 10) return;

    if (rgnSize == 10) {
        MacRect bbox = mem_.readRect(p + 2);
        if (bbox.empty()) return;
        for (int y = bbox.top; y < bbox.bottom; ++y) {
            emitSpan(y, bbox.left, bbox.right);
        }
        return;
    }

    const uint8_t* hostPtr = resolveHostPtr(p, rgnSize);
    if (hostPtr) {
        rasterizeRegionBytes(hostPtr, rgnSize, emitSpan);
    } else {
        std::vector<uint8_t> tmp(rgnSize);
        mem_.readBytes(p, tmp.data(), rgnSize);
        rasterizeRegionBytes(tmp.data(), tmp.size(), emitSpan);
    }
}

void QuickDraw::drawRgnImpl(uint32_t rgnHandle, const Pattern& pat, int16_t mode) {
    rasterizeRegion(rgnHandle, [&](int y, int x0, int x1) {
        fillSpanLocal(y, x0, x1, pat, mode);
    });
}

void QuickDraw::frameRgn(uint32_t rgnHandle) {
    if (!rgnHandle) return;
    if (rgnRecording_) {
        recordRgnBands(decodeRegion(rgnHandle));
        if (st_.pnVis < 0) return;
    }
    if (st_.pnVis < 0) return;
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return;
    uint16_t rgnSize = mem_.read16(p);
    if (rgnSize == 10) {
        frameRect(mem_.readRect(p + 2));
        return;
    }
    // General region framing: draw spans on boundary pixels
    MacRect bbox = mem_.readRect(p + 2);
    if (bbox.empty()) return;
    int bw = bbox.width();
    int bh = bbox.height();
    if (bw > 2048 || bh > 2048) { frameRect(bbox); return; }

    std::vector<uint8_t> mask(static_cast<size_t>(bw * bh), 0);
    rasterizeRegion(rgnHandle, [&](int y, int x0, int x1) {
        if (y < bbox.top || y >= bbox.bottom) return;
        int sx0 = std::max<int>(x0, bbox.left) - bbox.left;
        int sx1 = std::min<int>(x1, bbox.right) - bbox.left;
        if (sx0 < sx1) {
            std::memset(mask.data() + static_cast<size_t>((y - bbox.top) * bw + sx0), 1, static_cast<size_t>(sx1 - sx0));
        }
    });
    int pw = std::max<int>(1, st_.penW);
    int ph = std::max<int>(1, st_.penH);
    for (int y = 0; y < bh; ++y) {
        for (int x = 0; x < bw; ++x) {
            if (!mask[static_cast<size_t>(y * bw + x)]) continue;
            bool inside = (x >= pw && x + pw < bw && y >= ph && y + ph < bh) &&
                          mask[static_cast<size_t>(y * bw + (x - pw))] &&
                          mask[static_cast<size_t>(y * bw + (x + pw))] &&
                          mask[static_cast<size_t>((y - ph) * bw + x)] &&
                          mask[static_cast<size_t>((y + ph) * bw + x)];
            if (!inside) {
                plotPixelLocal(bbox.left + x, bbox.top + y, st_.penPat, st_.penMode);
            }
        }
    }
}

void QuickDraw::paintRgn(uint32_t rgnHandle) { drawRgnImpl(rgnHandle, st_.penPat, st_.penMode); }
void QuickDraw::eraseRgn(uint32_t rgnHandle) { drawRgnImpl(rgnHandle, st_.backPat, patCopy); }
void QuickDraw::invertRgn(uint32_t rgnHandle) { drawRgnImpl(rgnHandle, PAT_BLACK, patXor); }
void QuickDraw::fillRgn(uint32_t rgnHandle, const Pattern& pat) { drawRgnImpl(rgnHandle, pat, patCopy); }

// =========================================================================
// Polygon Primitives (Classic Mac PolyHandle & Scanline Fill)
// =========================================================================

void QuickDraw::rasterizePolygonSpans(const MacPoint* pts, size_t count, int yMin, int yMax,
                                      const std::function<void(int y, int x0, int x1)>& emitSpan) {
    if (!pts || count < 3 || yMin >= yMax || !emitSpan) return;
    // Edge with exact rational crossing: x(yc) = ax + (2y + 1 - 2ay) * dx / (2 * dy), dy > 0
    struct Edge { int yTop, yBot; int64_t ax, ay, dx, dy; };
    std::vector<Edge> edges;
    edges.reserve(count);
    int pyMin = INT_MAX, pyMax = INT_MIN;
    for (size_t i = 0; i < count; ++i) {
        MacPoint a = pts[i];
        MacPoint b = pts[(i + 1) % count];
        if (a.v == b.v) continue;                 // horizontal edges never cross a pixel-center row
        if (a.v > b.v) std::swap(a, b);
        Edge e;
        e.yTop = a.v; e.yBot = b.v;
        e.ax = a.h; e.ay = a.v; e.dx = b.h - a.h; e.dy = b.v - a.v;
        edges.push_back(e);
        pyMin = std::min(pyMin, e.yTop);
        pyMax = std::max(pyMax, e.yBot);
    }
    if (edges.size() < 2) return;
    std::sort(edges.begin(), edges.end(), [](const Edge& l, const Edge& r) { return l.yTop < r.yTop; });
    auto floorDiv = [](int64_t n, int64_t d) { int64_t q = n / d; return (n % d != 0 && ((n < 0) != (d < 0))) ? q - 1 : q; };
    struct Cross { double x; int boundary; };
    const int y0 = std::max(pyMin, yMin);
    const int y1 = std::min(pyMax, yMax);
    std::vector<size_t> active;
    std::vector<Cross> xs;
    active.reserve(edges.size());
    xs.reserve(edges.size());
    size_t next = 0;
    for (int y = y0; y < y1; ++y) {
        while (next < edges.size() && edges[next].yTop <= y) {
            if (edges[next].yBot > y) active.push_back(next);
            ++next;
        }
        active.erase(std::remove_if(active.begin(), active.end(),
                                    [&](size_t k) { return edges[k].yBot <= y; }), active.end());
        if (active.size() < 2) continue;
        xs.clear();
        for (size_t k : active) {
            const Edge& e = edges[k];
            const int64_t den = 2 * e.dy;
            const int64_t X = e.ax * den + (2 * static_cast<int64_t>(y) + 1 - 2 * e.ay) * e.dx; // crossing * den
            // First pixel ix whose center ix + 0.5 >= crossing: ix = ceil((2X - den) / (2 den)), exactly
            const int64_t n = 2 * X - den, d = 2 * den;
            const int boundary = static_cast<int>(-floorDiv(-n, d));
            xs.push_back({static_cast<double>(X) / static_cast<double>(den), boundary});
        }
        std::sort(xs.begin(), xs.end(), [](const Cross& l, const Cross& r) { return l.x < r.x; });
        // Even-odd: pixel ix is inside iff crossing[2k] <= ix + 0.5 < crossing[2k+1]
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            if (xs[i].boundary < xs[i + 1].boundary) emitSpan(y, xs[i].boundary, xs[i + 1].boundary);
        }
    }
}

void QuickDraw::drawPolyPoints(const MacPoint* pts, size_t count, bool frameOnly,
                               const Pattern& pat, int16_t mode) {
    if (!pts || count < 2) return;
    if (frameOnly) {
        MacPoint savedPen = st_.penLoc;
        moveTo(pts[0].h, pts[0].v);
        for (size_t i = 1; i < count; ++i) {
            lineTo(pts[i].h, pts[i].v);
        }
        st_.penLoc = savedPen;
        return;
    }
    rasterizePolygonSpans(pts, count, st_.clipRect.top - st_.origin.v, st_.clipRect.bottom - st_.origin.v,
                          [&](int y, int x0, int x1) { fillSpanLocal(y, x0, x1, pat, mode); });
}

static std::vector<MacPoint> readPolyHandle(const Memory& mem, uint32_t polyHandle) {
    std::vector<MacPoint> pts;
    if (!polyHandle) return pts;
    uint32_t p = mem.derefHandle(polyHandle);
    if (!p) return pts;
    uint16_t sz = mem.read16(p);
    if (sz < 14) return pts;
    size_t n = (sz - 10) / 4;
    pts.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        pts.push_back(mem.readPoint(p + 10 + static_cast<uint32_t>(i * 4)));
    }
    return pts;
}

void QuickDraw::framePoly(uint32_t polyHandle) {
    auto pts = readPolyHandle(mem_, polyHandle);
    drawPolyPoints(pts.data(), pts.size(), true, st_.penPat, st_.penMode);
}
void QuickDraw::paintPoly(uint32_t polyHandle) {
    auto pts = readPolyHandle(mem_, polyHandle);
    drawPolyPoints(pts.data(), pts.size(), false, st_.penPat, st_.penMode);
}
void QuickDraw::erasePoly(uint32_t polyHandle) {
    auto pts = readPolyHandle(mem_, polyHandle);
    drawPolyPoints(pts.data(), pts.size(), false, st_.backPat, patCopy);
}
void QuickDraw::invertPoly(uint32_t polyHandle) {
    auto pts = readPolyHandle(mem_, polyHandle);
    drawPolyPoints(pts.data(), pts.size(), false, PAT_BLACK, patXor);
}
void QuickDraw::fillPoly(uint32_t polyHandle, const Pattern& pat) {
    auto pts = readPolyHandle(mem_, polyHandle);
    drawPolyPoints(pts.data(), pts.size(), false, pat, patCopy);
}

// =========================================================================
// Text Drawing (Authentic Mac OS 7.5.5 Styled Text Faces & Metrics)
// =========================================================================

int QuickDraw::styledCharWidth(int16_t fontId, uint8_t ch, uint8_t face) {
    int adv = BitmapFonts::charWidth(fontId, ch, 0);
    if (face == STYLE_PLAIN) return adv;
    if (face & STYLE_BOLD)     adv += 1;
    if (face & STYLE_SHADOW)   adv += 2;
    else if (face & STYLE_OUTLINE) adv += 1;
    if (face & STYLE_CONDENSE) adv = std::max(1, adv - 1);
    if (face & STYLE_EXTEND)   adv += 2;
    return adv;
}

int QuickDraw::styledStringWidth(int16_t fontId, const std::string& s, uint8_t face) {
    if (face == STYLE_PLAIN) return BitmapFonts::stringWidth(fontId, s, 0);
    int total = 0;
    for (unsigned char ch : s) {
        total += styledCharWidth(fontId, ch, face);
    }
    return total;
}

int QuickDraw::charWidth(uint8_t ch) const {
    return styledCharWidth(st_.txFont, ch, st_.txFace);
}

int QuickDraw::stringWidth(const std::string& s) const {
    return styledStringWidth(st_.txFont, s, st_.txFace);
}

void QuickDraw::drawChar(uint8_t ch) {
    const GlyphBitmap& g = BitmapFonts::getGlyph(st_.txFont, ch);
    int baseX = st_.penLoc.h + st_.origin.h;
    int topY  = st_.penLoc.v + st_.origin.v - g.ascent;
    const uint8_t face   = st_.txFace;
    const bool bold      = (face & STYLE_BOLD) != 0;
    const bool italic    = (face & STYLE_ITALIC) != 0;
    const bool underline = (face & STYLE_UNDERLINE) != 0;
    const bool outline   = (face & STYLE_OUTLINE) != 0;
    const bool shadow    = (face & STYLE_SHADOW) != 0;
    const int adv        = styledCharWidth(st_.txFont, ch, face);

    // Fast path for plain / bold / italic-only glyphs without outline or shadow
    if (!outline && !shadow) {
        int cols = std::min(16, static_cast<int>(g.width) + (bold ? 1 : 0));
        for (int row = 0; row < g.height; ++row) {
            uint16_t bits = g.rows[row];
            if (bold) bits |= (bits >> 1);
            int slant = italic ? ((static_cast<int>(g.height) - 1 - row) / 3) : 0;
            int gy = topY + row;
            if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
            for (int col = 0; col < cols; ++col) {
                bool bit = (bits & (0x8000u >> col)) != 0;
                if (bit || st_.txMode == srcCopy || st_.txMode == notSrcCopy) {
                    applyPixelMode(baseX + col + slant, gy, bit, st_.txMode);
                }
            }
        }
    } else {
        // Authentic Classic Macintosh QuickDraw Outline (1px hollow halo) & Shadow (hollow + drop shadow)
        // Canvas padded by +2 top/left, +4 right, +3 bottom so outline/shadow/italic never clip inside glyph box
        constexpr int kPadL = 2;
        constexpr int kPadT = 2;
        constexpr int kMaxRows = 20;
        uint32_t base[kMaxRows] = {};
        int h = std::min<int>(g.height, 14);
        int maxCol = std::min(28, static_cast<int>(g.width) + (bold ? 1 : 0) + (italic ? 5 : 0) + kPadL + 4);

        for (int r = 0; r < h; ++r) {
            uint32_t bits = static_cast<uint32_t>(g.rows[r]) << 16;
            if (bold) bits |= (bits >> 1);
            int slant = italic ? ((h - 1 - r) / 3) : 0;
            base[r + kPadT] = bits >> (kPadL + slant);
        }

        uint32_t dil[kMaxRows] = {};
        for (int y = 1; y < h + kPadT + 2 && y + 1 < kMaxRows; ++y) {
            uint32_t m = base[y - 1] | base[y] | base[y + 1];
            dil[y] = m | (m << 1) | (m >> 1);
        }

        uint32_t ink[kMaxRows] = {};
        int totalRows = std::min(kMaxRows - 1, h + kPadT + (shadow ? 3 : 2));
        for (int y = 1; y < totalRows; ++y) {
            uint32_t halo = dil[y];
            if (shadow) {
                // Classic Mac drop shadow: 1px outline + bold bottom-right drop shadow (+1,+1) & (+2,+2)
                uint32_t sh1 = (y >= 1) ? (dil[y - 1] >> 1) : 0u;
                uint32_t sh2 = (y >= 2) ? (dil[y - 2] >> 2) : 0u;
                halo |= sh1 | sh2;
            }
            ink[y] = halo & ~base[y]; // Hollow interior!
        }

        for (int y = 1; y < totalRows; ++y) {
            int gy = topY + y - kPadT;
            if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
            uint32_t rowInk = ink[y];
            uint32_t rowInner = base[y];
            if (!rowInk && !rowInner && st_.txMode != srcCopy && st_.txMode != notSrcCopy) continue;
            for (int x = 0; x < maxCol; ++x) {
                uint32_t mask = 0x80000000u >> x;
                bool isInk   = (rowInk & mask) != 0u;
                bool isInner = (rowInner & mask) != 0u;
                if (isInk) {
                    applyPixelMode(baseX + x - kPadL, gy, true, st_.txMode);
                } else if (isInner && (st_.txMode == srcCopy || st_.txMode == notSrcCopy || st_.txMode == srcOr)) {
                    // Paint crisp hollow background inside outlined/shadowed glyphs
                    applyPixelMode(baseX + x - kPadL, gy, false, srcCopy);
                } else if (st_.txMode == srcCopy || st_.txMode == notSrcCopy) {
                    applyPixelMode(baseX + x - kPadL, gy, false, st_.txMode);
                }
            }
        }
    }

    if (underline) {
        int uy = st_.penLoc.v + st_.origin.v + 1;
        fillSpanSurface(uy, baseX, baseX + adv, PAT_BLACK, st_.txMode);
        if (shadow) {
            fillSpanSurface(uy + 1, baseX + 1, baseX + adv + 1, PAT_BLACK, st_.txMode);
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
    int w = styledStringWidth(st_.txFont, s, st_.txFace);
    int asc = BitmapFonts::fontAscent(st_.txFont);
    int desc = BitmapFonts::fontDescent(st_.txFont);
    int x = r.left + (r.width() - w) / 2;
    int y = r.top + (r.height() + asc - desc) / 2;
    drawStringAt(static_cast<int16_t>(x), static_cast<int16_t>(y), s);
}

void QuickDraw::drawBitmap1Bit(const uint8_t* bits, int rowBytes, int srcW, int srcH,
                               int dstX, int dstY, int16_t mode) {
    for (int y = 0; y < srcH; ++y) {
        int gy = dstY + y + st_.origin.v;
        if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
        const uint8_t* sRow = bits + y * rowBytes;
        for (int x = 0; x < srcW; ++x) {
            bool bit = (sRow[x >> 3] & (0x80u >> (x & 7))) != 0;
            applyPixelMode(dstX + x + st_.origin.h, gy, bit, mode);
        }
    }
}

void QuickDraw::drawIcon32(const uint8_t* iconData, const uint8_t* maskData,
                           int dstX, int dstY, bool inverted) {
    for (int y = 0; y < 32; ++y) {
        int gy = dstY + y + st_.origin.v;
        if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
        for (int x = 0; x < 32; ++x) {
            int idx = y * 4 + (x >> 3);
            uint8_t m = static_cast<uint8_t>(0x80u >> (x & 7));
            bool maskBit = maskData ? ((maskData[idx] & m) != 0) : true;
            if (!maskBit) continue;
            bool imgBit = (iconData[idx] & m) != 0;
            if (inverted) imgBit = !imgBit;
            applyPixelMode(dstX + x + st_.origin.h, gy, imgBit, srcCopy);
        }
    }
}

void QuickDraw::drawIcon16(const uint16_t* iconData, int dstX, int dstY, int16_t mode) {
    for (int y = 0; y < 16; ++y) {
        int gy = dstY + y + st_.origin.v;
        if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
        uint16_t row = iconData[y];
        for (int x = 0; x < 16; ++x) {
            bool bit = (row & (0x8000u >> x)) != 0;
            if (bit || mode == srcCopy) {
                applyPixelMode(dstX + x + st_.origin.h, gy, bit, mode);
            }
        }
    }
}

// Zero-alloc fast 1-bit CopyBits between emulated RAM BitMaps
void QuickDraw::copyBits(uint32_t srcBaseAddr, int16_t srcRowBytes, const MacRect& srcBounds,
                         uint32_t dstBaseAddr, int16_t dstRowBytes, const MacRect& dstBounds,
                         const MacRect& srcRect, const MacRect& dstRect, int16_t mode) {
    if (srcRect.empty() || dstRect.empty() || srcRowBytes <= 0 || dstRowBytes <= 0) return;

    int dw = dstRect.width();
    int dh = dstRect.height();
    int sw = srcRect.width();
    int sh = srcRect.height();

    bool dstIsScreen = (mem_.maskAddr(dstBaseAddr) == mem_.screenBase()) && !target_.active && !mem_.indexedColorMode();

    // Upfront destination clipping
    int dxStart = 0, dxEnd = dw;
    int dyStart = 0, dyEnd = dh;
    if (dstIsScreen) {
        int clipL = std::max<int>(0, st_.clipRect.left);
        int clipT = std::max<int>(0, st_.clipRect.top);
        int clipR = std::min<int>(static_cast<int>(mem_.screenWidth()), st_.clipRect.right);
        int clipB = std::min<int>(static_cast<int>(mem_.screenHeight()), st_.clipRect.bottom);
        dxStart = std::max(0, clipL - (dstRect.left - dstBounds.left));
        dyStart = std::max(0, clipT - (dstRect.top  - dstBounds.top));
        dxEnd   = std::min(dw, clipR - (dstRect.left - dstBounds.left));
        dyEnd   = std::min(dh, clipB - (dstRect.top  - dstBounds.top));
    } else {
        dxStart = std::max(0, -(dstRect.left - dstBounds.left));
        dyStart = std::max(0, -(dstRect.top  - dstBounds.top));
        dxEnd   = std::min(dw, dstRowBytes * 8 - (dstRect.left - dstBounds.left));
    }
    if (dxStart >= dxEnd || dyStart >= dyEnd) return;

    int cw = dxEnd - dxStart;
    int ch = dyEnd - dyStart;
    size_t need = static_cast<size_t>(cw * ch);
    if (copyScratch_.size() < need) copyScratch_.resize(need);

    const uint8_t* srcHost = resolveHostPtr(srcBaseAddr, static_cast<uint32_t>(std::max(1, srcBounds.height()) * srcRowBytes));
    int srcMaxBits = srcRowBytes * 8;
    bool unscaled = (sw == dw && sh == dh);

    for (int ry = 0; ry < ch; ++ry) {
        int dy = dyStart + ry;
        int sy = unscaled ? (srcRect.top + dy - srcBounds.top)
                          : (srcRect.top + (dy * sh) / dh - srcBounds.top);
        uint8_t* outRow = copyScratch_.data() + static_cast<size_t>(ry * cw);
        if (sy < 0) {
            std::memset(outRow, 0, static_cast<size_t>(cw));
            continue;
        }
        const uint8_t* sRow = srcHost ? (srcHost + sy * srcRowBytes) : nullptr;
        for (int rx = 0; rx < cw; ++rx) {
            int dx = dxStart + rx;
            int sx = unscaled ? (srcRect.left + dx - srcBounds.left)
                              : (srcRect.left + (dx * sw) / dw - srcBounds.left);
            if (sx < 0 || sx >= srcMaxBits) {
                outRow[rx] = 0;
                continue;
            }
            uint8_t b = sRow ? sRow[sx >> 3]
                             : mem_.read8(srcBaseAddr + static_cast<uint32_t>(sy * srcRowBytes + (sx >> 3)));
            outRow[rx] = (b & (0x80u >> (sx & 7))) ? 1 : 0;
        }
    }

    int m = mode & 7;
    bool invertSrc = (m >= 4);
    if (invertSrc) m -= 4;

    if (dstIsScreen) {
        int scrW = static_cast<int>(mem_.screenWidth());
        uint8_t* fb = mem_.framebuffer();
        int fbRB = static_cast<int>(mem_.screenRowBytes());
        RGBColor fg = st_.foreColor;
        RGBColor bg = st_.backColor;

        for (int ry = 0; ry < ch; ++ry) {
            int gy = dstRect.top + (dyStart + ry) - dstBounds.top;
            const uint8_t* inRow = copyScratch_.data() + static_cast<size_t>(ry * cw);
            uint8_t* bRow = fb + gy * fbRB;
            int gxBase = dstRect.left + dxStart - dstBounds.left;
            uint8_t* cPtr = colorFB_.data() + static_cast<size_t>((gy * scrW + gxBase) * 3);

            for (int rx = 0; rx < cw; ++rx) {
                int gx = gxBase + rx;
                bool srcBit = (inRow[rx] != 0) ^ invertSrc;
                uint8_t mask = static_cast<uint8_t>(0x80u >> (gx & 7));
                if (m == 0) {
                    if (srcBit) {
                        bRow[gx >> 3] |= mask;
                        cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b;
                    } else {
                        bRow[gx >> 3] &= static_cast<uint8_t>(~mask);
                        cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b;
                    }
                } else if (m == 1) {
                    if (srcBit) {
                        bRow[gx >> 3] |= mask;
                        cPtr[0] = fg.r; cPtr[1] = fg.g; cPtr[2] = fg.b;
                    }
                } else if (m == 2) {
                    if (srcBit) {
                        bRow[gx >> 3] ^= mask;
                        cPtr[0] = static_cast<uint8_t>(255 - cPtr[0]);
                        cPtr[1] = static_cast<uint8_t>(255 - cPtr[1]);
                        cPtr[2] = static_cast<uint8_t>(255 - cPtr[2]);
                    }
                } else if (m == 3) {
                    if (srcBit) {
                        bRow[gx >> 3] &= static_cast<uint8_t>(~mask);
                        cPtr[0] = bg.r; cPtr[1] = bg.g; cPtr[2] = bg.b;
                    }
                }
                cPtr += 3;
            }
        }
        mem_.markDisplayDirty();
    } else {
        uint8_t* dstHost = resolveHostPtr(dstBaseAddr, static_cast<uint32_t>(std::max(1, dstBounds.height()) * dstRowBytes));
        for (int ry = 0; ry < ch; ++ry) {
            int gy = dstRect.top + (dyStart + ry) - dstBounds.top;
            if (gy < 0) continue;
            const uint8_t* inRow = copyScratch_.data() + static_cast<size_t>(ry * cw);
            uint8_t* dRow = dstHost ? (dstHost + gy * dstRowBytes) : nullptr;
            int gxBase = dstRect.left + dxStart - dstBounds.left;
            for (int rx = 0; rx < cw; ++rx) {
                int gx = gxBase + rx;
                bool srcBit = (inRow[rx] != 0) ^ invertSrc;
                uint8_t bitMask = static_cast<uint8_t>(0x80u >> (gx & 7));
                uint32_t addr = dstBaseAddr + static_cast<uint32_t>(gy * dstRowBytes + (gx >> 3));
                uint8_t byte = dRow ? dRow[gx >> 3] : mem_.read8(addr);
                bool dstBit = (byte & bitMask) != 0;
                bool out = dstBit;
                if (m == 0) out = srcBit;
                else if (m == 1) out = dstBit || srcBit;
                else if (m == 2) out = dstBit != srcBit;
                else if (m == 3) out = dstBit && !srcBit;
                if (out) byte |= bitMask; else byte &= static_cast<uint8_t>(~bitMask);
                if (dRow) dRow[gx >> 3] = byte;
                else mem_.write8(addr, byte);
            }
        }
    }
}

void QuickDraw::scrollRect(const MacRect& r, int16_t dh, int16_t dv) {
    if (r.empty() || (dh == 0 && dv == 0)) return;
    int w = r.width();
    int h = r.height();

    uint32_t baseAddr; int rowBytes, pixelSize, surfW, surfH; bool isScreen;
    if (activeSurface(baseAddr, rowBytes, pixelSize, surfW, surfH, isScreen)) {
        if (pixelSize == 8 || pixelSize == 1 || pixelSize == 2 || pixelSize == 4) {
            size_t need = static_cast<size_t>(w * h);
            if (copyScratch_.size() < need) copyScratch_.resize(need);
            for (int y = 0; y < h; ++y) {
                int gy = r.top + y + st_.origin.v;
                for (int x = 0; x < w; ++x) {
                    int gx = r.left + x + st_.origin.h;
                    copyScratch_[static_cast<size_t>(y * w + x)] = getPixelIndexSurface(gx, gy);
                }
            }
            eraseRect(r);
            for (int y = 0; y < h; ++y) {
                int ny = y + dv;
                if (ny < 0 || ny >= h) continue;
                int gy = r.top + ny + st_.origin.v;
                if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom) continue;
                for (int x = 0; x < w; ++x) {
                    int nx = x + dh;
                    if (nx < 0 || nx >= w) continue;
                    int gx = r.left + nx + st_.origin.h;
                    if (gx < st_.clipRect.left || gx >= st_.clipRect.right) continue;
                    setPixelIndexSurface(gx, gy, copyScratch_[static_cast<size_t>(y * w + x)]);
                }
            }
            if (isScreen) mem_.markVramDirty();
            return;
        }
        // 16-bit or 32-bit direct RGB surface
        std::vector<RGBColor> tmpRGB(static_cast<size_t>(w * h));
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                tmpRGB[static_cast<size_t>(y * w + x)] = getCPixelLocal(r.left + x, r.top + y);
            }
        }
        eraseRect(r);
        for (int y = 0; y < h; ++y) {
            int ny = y + dv;
            if (ny < 0 || ny >= h) continue;
            for (int x = 0; x < w; ++x) {
                int nx = x + dh;
                if (nx < 0 || nx >= w) continue;
                RGBColor c = tmpRGB[static_cast<size_t>(y * w + x)];
                setCPixelLocal(r.left + nx, r.top + ny, c, nearestClutIndex(c));
            }
        }
        return;
    }

    // Legacy 1-bit + RGB24 framebuffer: preserve both 1-bit pixels and 24-bit colorFB_!
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    size_t need = static_cast<size_t>(w * h);
    if (copyScratch_.size() < need) copyScratch_.resize(need);
    std::vector<RGBColor> tmpRGB(need);
    for (int y = 0; y < h; ++y) {
        int gy = r.top + y + st_.origin.v;
        for (int x = 0; x < w; ++x) {
            int gx = r.left + x + st_.origin.h;
            copyScratch_[static_cast<size_t>(y * w + x)] = getPixelGlobal(gx, gy) ? 1 : 0;
            if (gx >= 0 && gx < sw && gy >= 0 && gy < sh) {
                size_t ci = static_cast<size_t>((gy * sw + gx) * 3);
                tmpRGB[static_cast<size_t>(y * w + x)] = {colorFB_[ci], colorFB_[ci + 1], colorFB_[ci + 2]};
            } else {
                tmpRGB[static_cast<size_t>(y * w + x)] = st_.backColor;
            }
        }
    }
    eraseRect(r);
    for (int y = 0; y < h; ++y) {
        int ny = y + dv;
        if (ny < 0 || ny >= h) continue;
        int gy = r.top + ny + st_.origin.v;
        if (gy < st_.clipRect.top || gy >= st_.clipRect.bottom || gy < 0 || gy >= sh) continue;
        for (int x = 0; x < w; ++x) {
            int nx = x + dh;
            if (nx < 0 || nx >= w) continue;
            int gx = r.left + nx + st_.origin.h;
            if (gx < st_.clipRect.left || gx >= st_.clipRect.right || gx < 0 || gx >= sw) continue;
            setPixelGlobal(gx, gy, copyScratch_[static_cast<size_t>(y * w + x)] != 0);
            if (colorMode_) {
                RGBColor c = tmpRGB[static_cast<size_t>(y * w + x)];
                size_t ci = static_cast<size_t>((gy * sw + gx) * 3);
                colorFB_[ci + 0] = c.r;
                colorFB_[ci + 1] = c.g;
                colorFB_[ci + 2] = c.b;
            }
        }
    }
    mem_.markDisplayDirty();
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
    if (mem_.indexedColorMode()) return; // Mac II 640x480 monitors have square corners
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
    setForeColor({0, 0, 0});
    setBackColor({255, 255, 255});
    st_.txFont = FONT_CHICAGO;
    st_.txFace = STYLE_PLAIN;
    bool usePlatinum = colorMode_ && !mem_.indexedColorMode();

    if (isDefault) {
        MacRect outer = {static_cast<int16_t>(r.top - 4), static_cast<int16_t>(r.left - 4),
                         static_cast<int16_t>(r.bottom + 4), static_cast<int16_t>(r.right + 4)};
        st_.penW = 3; st_.penH = 3;
        if (usePlatinum) setForeColor({48, 86, 168});
        frameRoundRect(outer, 16, 16);
        setForeColor({0, 0, 0});
        st_.penW = 1; st_.penH = 1;
    }

    if (pressed) {
        if (usePlatinum) setForeColor({48, 102, 204});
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
    setForeColor({0, 0, 0});
    setBackColor({255, 255, 255});
    bool usePlatinum = colorMode_ && !mem_.indexedColorMode();
    MacRect box = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                   static_cast<int16_t>(y + 12), static_cast<int16_t>(x + 12)};
    fillRect(box, PAT_WHITE);
    frameRect(box);
    if (checked) {
        if (usePlatinum) setForeColor({44, 92, 196});
        moveTo(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 2));
        lineTo(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 9));
        moveTo(static_cast<int16_t>(x + 9), static_cast<int16_t>(y + 2));
        lineTo(static_cast<int16_t>(x + 2), static_cast<int16_t>(y + 9));
        setForeColor({0, 0, 0});
    }
    st_.txFont = FONT_CHICAGO;
    st_.txFace = STYLE_PLAIN;
    st_.txMode = srcOr;
    drawStringAt(static_cast<int16_t>(x + 17), static_cast<int16_t>(y + 10), label);
    st_ = saved;
}

void QuickDraw::drawMacOSLogo32(int dstX, int dstY) {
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
                                bool hasZoomBox, bool shaded,
                                int16_t procID, bool clearContent) {
    GrafState saved = st_;
    penNormal();
    st_.foreColor = {0, 0, 0};
    st_.backColor = {255, 255, 255};
    st_.foreIndex = 255;
    st_.backIndex = 0;

    // Handle borderless / modal dialog WDEF procIDs (1=dBoxProc, 2=plainDBox, 3=altDBoxProc)
    int varCode = procID & 0x0F;
    bool customWDEF = (procID >= 16);
    if (!customWDEF && (varCode == 1 || varCode == 2 || varCode == 3)) {
        MacRect outer = {static_cast<int16_t>(bounds.top - 1), static_cast<int16_t>(bounds.left - 1),
                         static_cast<int16_t>(bounds.bottom + 1), static_cast<int16_t>(bounds.right + 1)};
        if (clearContent) fillRect(bounds, PAT_WHITE);
        frameRect(outer);
        if (varCode == 1) { // dBoxProc double border
            MacRect dOuter = {static_cast<int16_t>(outer.top - 3), static_cast<int16_t>(outer.left - 3),
                              static_cast<int16_t>(outer.bottom + 3), static_cast<int16_t>(outer.right + 3)};
            frameRect(dOuter);
        } else if (varCode == 3) { // altDBoxProc 2px drop shadow
            fillRect({static_cast<int16_t>(outer.top + 2), outer.right,
                      static_cast<int16_t>(outer.bottom + 2), static_cast<int16_t>(outer.right + 2)}, PAT_BLACK);
            fillRect({outer.bottom, static_cast<int16_t>(outer.left + 2),
                      static_cast<int16_t>(outer.bottom + 2), static_cast<int16_t>(outer.right + 2)}, PAT_BLACK);
        }
        st_ = saved;
        return;
    }

    // noGrowDocProc (4) never has grow box or zoom box
    if (!customWDEF && varCode == 4) {
        hasGrowBox = false;
        hasZoomBox = false;
    }

    bool usePlatinum = colorMode_ && !mem_.indexedColorMode();
    const int titleH = 19;
    MacRect full = {static_cast<int16_t>(bounds.top - titleH), bounds.left,
                    shaded ? bounds.top : bounds.bottom, bounds.right};

    // Classic 1px drop shadow on right & bottom
    fillRect({static_cast<int16_t>(full.top + 1), full.right, static_cast<int16_t>(full.bottom + 1), static_cast<int16_t>(full.right + 1)}, PAT_BLACK);
    fillRect({full.bottom, static_cast<int16_t>(full.left + 1), static_cast<int16_t>(full.bottom + 1), static_cast<int16_t>(full.right + 1)}, PAT_BLACK);

    // Fill title bar (and content body ONLY if clearContent is true!)
    MacRect titleRect = {full.top, full.left, bounds.top, full.right};
    if (clearContent) {
        fillRect(full, PAT_WHITE);
    } else {
        fillRect(titleRect, PAT_WHITE);
    }

    if (usePlatinum) {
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
        if (usePlatinum) setForeColor({104, 108, 152});
        for (int sy = full.top + 4; sy <= full.top + 14; sy += 2) {
            moveTo(static_cast<int16_t>(full.left + 2), static_cast<int16_t>(sy));
            lineTo(static_cast<int16_t>(full.right - 3), static_cast<int16_t>(sy));
        }
        st_.foreColor = {0, 0, 0};
        st_.foreIndex = 255;
    }

    // Close box (left)
    if (active && hasCloseBox) {
        MacRect clearBox = {static_cast<int16_t>(full.top + 3), static_cast<int16_t>(full.left + 7),
                            static_cast<int16_t>(full.top + 16), static_cast<int16_t>(full.left + 20)};
        MacRect closeBox = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.left + 8),
                            static_cast<int16_t>(full.top + 15), static_cast<int16_t>(full.left + 19)};
        if (usePlatinum) {
            fillRectRGB(clearBox, {228, 228, 240});
            fillRectRGB(closeBox, {200, 204, 228});
            setForeColor({56, 60, 104});
            frameRect(closeBox);
            setForeColor({0, 0, 0});
        } else {
            fillRect(clearBox, PAT_WHITE);
            frameRect(closeBox);
        }
    }

    // System 7.5.5 Zoom Box (right of title bar)
    if (active && hasZoomBox) {
        MacRect clearBox = {static_cast<int16_t>(full.top + 3), static_cast<int16_t>(full.right - 20),
                            static_cast<int16_t>(full.top + 16), static_cast<int16_t>(full.right - 7)};
        MacRect zoomBox  = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.right - 19),
                            static_cast<int16_t>(full.top + 15), static_cast<int16_t>(full.right - 8)};
        MacRect innerZ   = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.right - 19),
                            static_cast<int16_t>(full.top + 11), static_cast<int16_t>(full.right - 12)};
        if (usePlatinum) {
            fillRectRGB(clearBox, {228, 228, 240});
            fillRectRGB(zoomBox, {200, 204, 228});
            setForeColor({56, 60, 104});
            frameRect(zoomBox);
            frameRect(innerZ);
            setForeColor({0, 0, 0});
        } else {
            fillRect(clearBox, PAT_WHITE);
            frameRect(zoomBox);
            frameRect(innerZ);
        }
    }

    // Title text centered with backdrop clearing pinstripes (skip notch when title is empty!)
    if (!title.empty()) {
        st_.txFont = FONT_CHICAGO;
        st_.txFace = STYLE_PLAIN;
        st_.txMode = srcOr;
        int tw = BitmapFonts::stringWidth(FONT_CHICAGO, title);
        int tx = full.left + (full.width() - tw) / 2;
        if (hasCloseBox && tx < full.left + 24) tx = full.left + 24;
        int maxRight = hasZoomBox ? (full.right - 24) : (full.right - 6);
        if (tx + tw > maxRight) tx = std::max<int>(full.left + (hasCloseBox ? 24 : 6), maxRight - tw);

        MacRect titleClear = {static_cast<int16_t>(full.top + 2), static_cast<int16_t>(tx - 6),
                              static_cast<int16_t>(bounds.top - 2), static_cast<int16_t>(tx + tw + 6)};
        if (usePlatinum) {
            fillRectRGB(titleClear, active ? RGBColor{228, 228, 240} : RGBColor{242, 242, 246});
            setForeColor(active ? RGBColor{0, 0, 0} : RGBColor{110, 110, 128});
        } else {
            fillRect(titleClear, PAT_WHITE);
        }
        drawStringAt(static_cast<int16_t>(tx), static_cast<int16_t>(full.top + 13), title);
        st_.foreColor = {0, 0, 0};
        st_.foreIndex = 255;
    }

    // Classic bottom-right resize Grow Box & System 7.5 scrollbar strips
    if (!shaded && hasGrowBox) {
        MacRect vScroll = {bounds.top, static_cast<int16_t>(bounds.right - 16),
                           static_cast<int16_t>(bounds.bottom - 15), bounds.right};
        MacRect hScroll = {static_cast<int16_t>(bounds.bottom - 16), bounds.left,
                           bounds.bottom, static_cast<int16_t>(bounds.right - 15)};
        drawVScrollBar(vScroll, 0, 0, 1, active);
        drawHScrollBar(hScroll, 0, 0, 1, active);

        int gx = bounds.right - 16;
        int gy = bounds.bottom - 16;
        MacRect gbox = {static_cast<int16_t>(gy), static_cast<int16_t>(gx), bounds.bottom, bounds.right};
        if (usePlatinum) fillRectRGB(gbox, {228, 228, 238});
        else fillRect(gbox, PAT_WHITE);
        frameRect(gbox);
        if (active) {
            if (usePlatinum) setForeColor({60, 64, 104});
            frameRect({static_cast<int16_t>(gy + 3), static_cast<int16_t>(gx + 3),
                       static_cast<int16_t>(gy + 10), static_cast<int16_t>(gx + 10)});
            if (usePlatinum) fillRectRGB({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                                         static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)}, {204, 206, 226});
            else fillRect({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                           static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)}, PAT_WHITE);
            frameRect({static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                       static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)});
            st_.foreColor = {0, 0, 0};
            st_.foreIndex = 255;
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
        int64_t totalH = std::max<int64_t>(1, static_cast<int64_t>(pageSize) + g.maxScroll);
        int maxThumbH = std::min(trackH, std::max(16, trackH - 2));
        int thumbH = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackH) * std::max(16, pageSize)) / totalH,
                                                          16, maxThumbH));
        g.thumbRange = std::max(0, trackH - thumbH);
        int clamped = std::clamp(scrollPos, 0, g.maxScroll);
        int thumbTop = g.track.top + (g.thumbRange > 0
            ? static_cast<int>((static_cast<int64_t>(clamped) * g.thumbRange + g.maxScroll / 2) / g.maxScroll)
            : 0);
        // Span full bar width for hit-testing so clicking the 1px left/right border never drops thumb grabs!
        g.thumb = {static_cast<int16_t>(thumbTop), barRect.left,
                   static_cast<int16_t>(thumbTop + thumbH), barRect.right};
    }
    return g;
}

void QuickDraw::drawVScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active) {
    if (barRect.width() < 8 || barRect.height() < 24) return;
    GrafState saved = st_;
    penNormal();
    setForeColor({0, 0, 0});
    setBackColor({255, 255, 255});
    bool usePlatinum = colorMode_ && !mem_.indexedColorMode();

    ScrollBarGeom g = computeVScrollBar(barRect, scrollPos, maxScroll, pageSize);
    bool scrollable = active && (g.maxScroll > 0);

    if (usePlatinum) {
        fillRectRGB(barRect, active ? RGBColor{232, 232, 240} : RGBColor{244, 244, 248});
    } else {
        fillRect(barRect, PAT_WHITE);
    }
    frameRect(barRect);

    if (scrollable && g.track.height() > 2) {
        MacRect innerTrack = {static_cast<int16_t>(g.track.top), static_cast<int16_t>(g.track.left + 1),
                              static_cast<int16_t>(g.track.bottom), static_cast<int16_t>(g.track.right - 1)};
        if (usePlatinum) {
            fillRectRGB(innerTrack, {194, 196, 214});
            setForeColor({148, 150, 174});
            moveTo(innerTrack.left, innerTrack.top);
            lineTo(innerTrack.left, static_cast<int16_t>(innerTrack.bottom - 1));
            setForeColor({0, 0, 0});
        } else {
            fillRect(innerTrack, PAT_LTGRAY);
        }
    }

    auto drawArrowBtn = [&](const MacRect& br, bool up) {
        if (usePlatinum) {
            fillRectRGB(br, active ? RGBColor{228, 228, 240} : RGBColor{244, 244, 248});
        } else {
            fillRect(br, PAT_WHITE);
        }
        frameRect(br);
        if (!active) return;

        if (usePlatinum) {
            setForeColor({250, 250, 255});
            moveTo(static_cast<int16_t>(br.left + 1), static_cast<int16_t>(br.top + 1));
            lineTo(static_cast<int16_t>(br.right - 2), static_cast<int16_t>(br.top + 1));
            setForeColor(scrollable ? RGBColor{36, 40, 84} : RGBColor{140, 142, 160});
        } else {
            setForeColor({0, 0, 0});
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
        setForeColor({0, 0, 0});
    };

    drawArrowBtn(g.upBtn, true);
    drawArrowBtn(g.downBtn, false);

    if (scrollable && !g.thumb.empty()) {
        MacRect thumbDraw = {g.thumb.top, static_cast<int16_t>(g.thumb.left + 1),
                             g.thumb.bottom, static_cast<int16_t>(g.thumb.right - 1)};
        if (usePlatinum) {
            fillRectRGB(thumbDraw, {206, 210, 234});
            setForeColor({44, 48, 92});
            frameRect(thumbDraw);
            setForeColor({244, 246, 255});
            moveTo(static_cast<int16_t>(thumbDraw.left + 1), static_cast<int16_t>(thumbDraw.top + 1));
            lineTo(static_cast<int16_t>(thumbDraw.right - 2), static_cast<int16_t>(thumbDraw.top + 1));
            int midY = (thumbDraw.top + thumbDraw.bottom) / 2;
            if (thumbDraw.height() >= 16) {
                setForeColor({96, 102, 148});
                for (int dy = -2; dy <= 2; dy += 2) {
                    moveTo(static_cast<int16_t>(thumbDraw.left + 3), static_cast<int16_t>(midY + dy));
                    lineTo(static_cast<int16_t>(thumbDraw.right - 4), static_cast<int16_t>(midY + dy));
                }
            }
            setForeColor({0, 0, 0});
        } else {
            fillRect(thumbDraw, PAT_WHITE);
            frameRect(thumbDraw);
        }
    }

    st_ = saved;
}

void QuickDraw::drawHScrollBar(const MacRect& barRect, int scrollPos, int maxScroll, int pageSize, bool active) {
    if (barRect.height() < 8 || barRect.width() < 24) return;
    GrafState saved = st_;
    penNormal();
    setForeColor({0, 0, 0});
    setBackColor({255, 255, 255});
    bool usePlatinum = colorMode_ && !mem_.indexedColorMode();

    bool scrollable = active && (maxScroll > 0);
    int w = barRect.width();
    int arrowW = std::min(16, std::max(8, w / 3));
    MacRect leftBtn  = {barRect.top, barRect.left, barRect.bottom, static_cast<int16_t>(barRect.left + arrowW)};
    MacRect rightBtn = {barRect.top, static_cast<int16_t>(barRect.right - arrowW), barRect.bottom, barRect.right};
    MacRect track    = {barRect.top, leftBtn.right, barRect.bottom, rightBtn.left};

    if (usePlatinum) fillRectRGB(barRect, active ? RGBColor{232, 232, 240} : RGBColor{244, 244, 248});
    else fillRect(barRect, PAT_WHITE);
    frameRect(barRect);

    if (scrollable && track.width() > 2) {
        MacRect innerTrack = {static_cast<int16_t>(track.top + 1), track.left,
                              static_cast<int16_t>(track.bottom - 1), track.right};
        if (usePlatinum) fillRectRGB(innerTrack, {194, 196, 214});
        else fillRect(innerTrack, PAT_LTGRAY);
    }

    auto drawArrowBtn = [&](const MacRect& br, bool left) {
        if (usePlatinum) fillRectRGB(br, active ? RGBColor{228, 228, 240} : RGBColor{244, 244, 248});
        else fillRect(br, PAT_WHITE);
        frameRect(br);
        if (!active) return;
        setForeColor(usePlatinum ? (scrollable ? RGBColor{36, 40, 84} : RGBColor{140, 142, 160}) : RGBColor{0, 0, 0});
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
        setForeColor({0, 0, 0});
    };

    drawArrowBtn(leftBtn, true);
    drawArrowBtn(rightBtn, false);

    if (scrollable && track.width() >= 16) {
        int trackW = track.width();
        int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(pageSize) + maxScroll);
        int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
        int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, pageSize)) / totalW,
                                                          16, maxThumbW));
        int range = std::max(0, trackW - thumbW);
        int clamped = std::clamp(scrollPos, 0, maxScroll);
        int thumbLeft = track.left + (range > 0
            ? static_cast<int>((static_cast<int64_t>(clamped) * range + maxScroll / 2) / maxScroll)
            : 0);
        MacRect thumb = {static_cast<int16_t>(barRect.top + 1), static_cast<int16_t>(thumbLeft),
                         static_cast<int16_t>(barRect.bottom - 1), static_cast<int16_t>(thumbLeft + thumbW)};
        if (usePlatinum) {
            fillRectRGB(thumb, {206, 210, 234});
            setForeColor({44, 48, 92});
            frameRect(thumb);
            setForeColor({0, 0, 0});
        } else {
            fillRect(thumb, PAT_WHITE);
            frameRect(thumb);
        }
    }

    st_ = saved;
}

} // namespace mac
