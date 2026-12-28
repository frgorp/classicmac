#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace macpaint_app {

enum class Tool : int {
    Pencil = 0,
    Brush1,
    Brush3,
    Brush6,
    SprayCan,
    Line,
    RectFrame,
    RectFill,
    OvalFrame,
    OvalFill,
    BucketFill,
    Eraser,
    Count
};

struct RGBColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

// Clean-room Classic Macintosh 16-color palette
inline const std::array<RGBColor, 16>& palette16() {
    static const std::array<RGBColor, 16> kPal = {{
        {255, 255, 255}, // 0: White
        {  0,   0,   0}, // 1: Black
        { 85,  85,  85}, // 2: Charcoal
        {187, 187, 187}, // 3: Silver
        {196,  30,  58}, // 4: Crimson
        {235,  72,  72}, // 5: Scarlet
        {242, 136,  42}, // 6: Sunset Orange
        {248, 210,  72}, // 7: Gold
        { 46, 158,  82}, // 8: Emerald
        { 36, 148, 168}, // 9: Teal
        { 98, 178, 232}, // 10: Sky Blue
        { 42,  82, 176}, // 11: Royal Blue
        {128,  72, 184}, // 12: Violet
        {214,  82, 156}, // 13: Magenta
        {244, 174, 194}, // 14: Rose
        {142,  86,  48}, // 15: Sienna
    }};
    return kPal;
}

// 8 classic 8x8 fill patterns (1 = foreground color, 0 = white)
inline uint8_t patternRow(int patIdx, int y) {
    static const uint8_t kPats[8][8] = {
        {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, // 0: Solid
        {0xEE, 0xFF, 0xBB, 0xFF, 0xEE, 0xFF, 0xBB, 0xFF}, // 1: 75% Gray
        {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}, // 2: 50% Gray
        {0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22}, // 3: 25% Gray
        {0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00}, // 4: Horizontal
        {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA}, // 5: Vertical
        {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81}, // 6: Diagonal Hatch
        {0xFF, 0x88, 0x88, 0x88, 0xFF, 0x08, 0x08, 0x08}, // 7: Brick
    };
    int p = std::clamp(patIdx, 0, 7);
    return kPats[p][y & 7];
}

inline const char* toolName(Tool t) {
    switch (t) {
        case Tool::Pencil:     return "Pencil";
        case Tool::Brush1:     return "Brush 1px";
        case Tool::Brush3:     return "Brush 3px";
        case Tool::Brush6:     return "Brush 6px";
        case Tool::SprayCan:   return "Spray Can";
        case Tool::Line:       return "Line";
        case Tool::RectFrame:  return "Rect Frame";
        case Tool::RectFill:   return "Rect Fill";
        case Tool::OvalFrame:  return "Oval Frame";
        case Tool::OvalFill:   return "Oval Fill";
        case Tool::BucketFill: return "Paint Bucket";
        case Tool::Eraser:     return "Eraser";
        default:               return "Pencil";
    }
}

namespace detail {

inline uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

inline uint32_t adler32(const uint8_t* data, size_t len) {
    uint32_t s1 = 1u, s2 = 0u;
    for (size_t i = 0; i < len; ++i) {
        s1 = (s1 + data[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

inline void writeBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

inline void writeLE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

inline void writeLE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

inline void appendPngChunk(std::vector<uint8_t>& png, const char type[4],
                           const uint8_t* data, size_t len) {
    writeBE32(png, static_cast<uint32_t>(len));
    size_t typePos = png.size();
    png.push_back(static_cast<uint8_t>(type[0]));
    png.push_back(static_cast<uint8_t>(type[1]));
    png.push_back(static_cast<uint8_t>(type[2]));
    png.push_back(static_cast<uint8_t>(type[3]));
    if (len > 0) png.insert(png.end(), data, data + len);
    uint32_t crc = crc32Update(0, png.data() + typePos, 4 + len);
    writeBE32(png, crc);
}

inline bool writePngRGB(const std::string& path, const uint8_t* rgb, int w, int h) {
    if (w <= 0 || h <= 0 || !rgb) return false;
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(h) * (1u + static_cast<size_t>(w) * 3u));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0); // Filter: None
        const uint8_t* row = rgb + static_cast<size_t>(y) * static_cast<size_t>(w) * 3u;
        raw.insert(raw.end(), row, row + static_cast<size_t>(w) * 3u);
    }
    // Uncompressed zlib stream (stored DEFLATE blocks, max 65535 bytes each)
    std::vector<uint8_t> zlib;
    zlib.push_back(0x78u); // CMF
    zlib.push_back(0x01u); // FLG (no dict, FCHECK ok: 0x7801 % 31 == 0)
    size_t off = 0;
    while (off < raw.size()) {
        size_t chunk = std::min<size_t>(65535u, raw.size() - off);
        bool finalBlk = (off + chunk == raw.size());
        zlib.push_back(finalBlk ? 0x01u : 0x00u);
        uint16_t len = static_cast<uint16_t>(chunk);
        uint16_t nlen = static_cast<uint16_t>(~len);
        writeLE16(zlib, len);
        writeLE16(zlib, nlen);
        zlib.insert(zlib.end(), raw.data() + off, raw.data() + off + chunk);
        off += chunk;
    }
    writeBE32(zlib, adler32(raw.data(), raw.size()));

    std::vector<uint8_t> png;
    static const uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), kSig, kSig + 8);
    std::vector<uint8_t> ihdr;
    writeBE32(ihdr, static_cast<uint32_t>(w));
    writeBE32(ihdr, static_cast<uint32_t>(h));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(2); // RGB
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    appendPngChunk(png, "IHDR", ihdr.data(), ihdr.size());
    appendPngChunk(png, "IDAT", zlib.data(), zlib.size());
    appendPngChunk(png, "IEND", nullptr, 0);

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(ofs);
}

inline bool writeBmpRGB(const std::string& path, const uint8_t* rgb, int w, int h) {
    if (w <= 0 || h <= 0 || !rgb) return false;
    uint32_t rowStride = (static_cast<uint32_t>(w) * 3u + 3u) & ~3u;
    uint32_t imgSize = rowStride * static_cast<uint32_t>(h);
    std::vector<uint8_t> bmp;
    bmp.reserve(54u + imgSize);
    bmp.push_back('B'); bmp.push_back('M');
    writeLE32(bmp, 54u + imgSize);
    writeLE32(bmp, 0u);
    writeLE32(bmp, 54u);
    writeLE32(bmp, 40u);
    writeLE32(bmp, static_cast<uint32_t>(w));
    writeLE32(bmp, static_cast<uint32_t>(h));
    writeLE16(bmp, 1u);
    writeLE16(bmp, 24u);
    writeLE32(bmp, 0u);
    writeLE32(bmp, imgSize);
    writeLE32(bmp, 2835u);
    writeLE32(bmp, 2835u);
    writeLE32(bmp, 0u);
    writeLE32(bmp, 0u);
    for (int y = h - 1; y >= 0; --y) {
        const uint8_t* row = rgb + static_cast<size_t>(y) * static_cast<size_t>(w) * 3u;
        for (int x = 0; x < w; ++x) {
            bmp.push_back(row[x * 3 + 2]);
            bmp.push_back(row[x * 3 + 1]);
            bmp.push_back(row[x * 3 + 0]);
        }
        while ((bmp.size() - 54u) % rowStride != 0u) bmp.push_back(0);
    }
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
    return static_cast<bool>(ofs);
}

// Compact clean-room 5x7 uppercase/lowercase/symbol bitmap font for standalone UI rendering
inline const uint8_t* glyph5x7(char c) {
    static const uint8_t kSpace[7] = {0,0,0,0,0,0,0};
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    static const uint8_t kA[7]={0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const uint8_t kB[7]={0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
    static const uint8_t kC[7]={0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static const uint8_t kD[7]={0x1E,0x11,0x11,0x11,0x11,0x11,0x1E};
    static const uint8_t kE[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
    static const uint8_t kF[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
    static const uint8_t kG[7]={0x0E,0x11,0x10,0x17,0x11,0x11,0x0F};
    static const uint8_t kH[7]={0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const uint8_t kI[7]={0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
    static const uint8_t kJ[7]={0x07,0x02,0x02,0x02,0x12,0x12,0x0C};
    static const uint8_t kK[7]={0x11,0x12,0x14,0x18,0x14,0x12,0x11};
    static const uint8_t kL[7]={0x10,0x10,0x10,0x10,0x10,0x10,0x1F};
    static const uint8_t kM[7]={0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
    static const uint8_t kN[7]={0x11,0x19,0x15,0x13,0x11,0x11,0x11};
    static const uint8_t kO[7]={0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t kP[7]={0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
    static const uint8_t kQ[7]={0x0E,0x11,0x11,0x11,0x15,0x12,0x0D};
    static const uint8_t kR[7]={0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
    static const uint8_t kS[7]={0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
    static const uint8_t kT[7]={0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
    static const uint8_t kU[7]={0x11,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t kV[7]={0x11,0x11,0x11,0x11,0x11,0x0A,0x04};
    static const uint8_t kW[7]={0x11,0x11,0x11,0x15,0x15,0x1B,0x11};
    static const uint8_t kX[7]={0x11,0x11,0x0A,0x04,0x0A,0x11,0x11};
    static const uint8_t kY[7]={0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
    static const uint8_t kZ[7]={0x1F,0x01,0x02,0x04,0x08,0x10,0x1F};
    static const uint8_t k0[7]={0x0E,0x11,0x13,0x15,0x19,0x11,0x0E};
    static const uint8_t k1[7]={0x04,0x0C,0x04,0x04,0x04,0x04,0x0E};
    static const uint8_t k2[7]={0x0E,0x11,0x01,0x02,0x04,0x08,0x1F};
    static const uint8_t k3[7]={0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E};
    static const uint8_t k4[7]={0x02,0x06,0x0A,0x12,0x1F,0x02,0x02};
    static const uint8_t k5[7]={0x1F,0x10,0x10,0x1E,0x01,0x01,0x1E};
    static const uint8_t k6[7]={0x0E,0x10,0x10,0x1E,0x11,0x11,0x0E};
    static const uint8_t k7[7]={0x1F,0x01,0x02,0x04,0x08,0x08,0x08};
    static const uint8_t k8[7]={0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E};
    static const uint8_t k9[7]={0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E};
    static const uint8_t kDot[7]={0,0,0,0,0,0x0C,0x0C};
    static const uint8_t kComma[7]={0,0,0,0,0x0C,0x04,0x08};
    static const uint8_t kBang[7]={0x04,0x04,0x04,0x04,0x04,0,0x04};
    static const uint8_t kQuot[7]={0x0A,0x0A,0x0A,0,0,0,0};
    static const uint8_t kApos[7]={0x04,0x04,0x08,0,0,0,0};
    static const uint8_t kPlus[7]={0,0x04,0x04,0x1F,0x04,0x04,0};
    static const uint8_t kEq[7]={0,0,0x1F,0,0x1F,0,0};
    static const uint8_t kStar[7]={0,0x15,0x0E,0x1F,0x0E,0x15,0};
    static const uint8_t kSemi[7]={0,0x04,0,0,0x04,0x04,0x08};
    static const uint8_t kCaret[7]={0x04,0x0A,0x11,0,0,0,0};
    static const uint8_t kPct[7]={0x19,0x1A,0x02,0x04,0x08,0x0B,0x13};
    static const uint8_t kGt[7]={0x10,0x08,0x04,0x02,0x04,0x08,0x10};
    static const uint8_t kAmp[7]={0x0C,0x12,0x14,0x08,0x15,0x12,0x0D};
    static const uint8_t kCol[7]={0,0x0C,0x0C,0,0x0C,0x0C,0};
    static const uint8_t kDash[7]={0,0,0,0x1F,0,0,0};
    static const uint8_t kSlash[7]={0x01,0x02,0x02,0x04,0x08,0x08,0x10};
    static const uint8_t kLP[7]={0x02,0x04,0x08,0x08,0x08,0x04,0x02};
    static const uint8_t kRP[7]={0x08,0x04,0x02,0x02,0x02,0x04,0x08};
    static const uint8_t kBar[7]={0x04,0x04,0x04,0x04,0x04,0x04,0x04};
    switch (c) {
        case 'A': return kA; case 'B': return kB; case 'C': return kC; case 'D': return kD;
        case 'E': return kE; case 'F': return kF; case 'G': return kG; case 'H': return kH;
        case 'I': return kI; case 'J': return kJ; case 'K': return kK; case 'L': return kL;
        case 'M': return kM; case 'N': return kN; case 'O': return kO; case 'P': return kP;
        case 'Q': return kQ; case 'R': return kR; case 'S': return kS; case 'T': return kT;
        case 'U': return kU; case 'V': return kV; case 'W': return kW; case 'X': return kX;
        case 'Y': return kY; case 'Z': return kZ;
        case '0': return k0; case '1': return k1; case '2': return k2; case '3': return k3;
        case '4': return k4; case '5': return k5; case '6': return k6; case '7': return k7;
        case '8': return k8; case '9': return k9;
        case '.': return kDot; case ',': return kComma; case '!': return kBang;
        case '"': return kQuot; case '\'': return kApos; case '+': return kPlus;
        case '=': return kEq; case '*': return kStar; case ';': return kSemi;
        case '^': return kCaret; case '%': return kPct; case '>': return kGt;
        case '&': return kAmp;
        case ':': return kCol; case '-': return kDash;
        case '/': return kSlash; case '(': return kLP; case ')': return kRP;
        case '|': return kBar;
        default: return kSpace;
    }
}

} // namespace detail

class MacPaintEngine {
public:
    static constexpr int kDefaultW = 544;
    static constexpr int kDefaultH = 340;
    static constexpr int kMaxUndo = 32;

    // UI chrome geometry (total window = 640x432)
    static constexpr int kMenuBarH = 20;
    static constexpr int kWinTitleH = 20;
    static constexpr int kToolPaneW = 76;
    static constexpr int kBottomBarH = 44;
    static constexpr int kCanvasMargin = 8;

    MacPaintEngine(int w = kDefaultW, int h = kDefaultH)
        : w_(w), h_(h), pixels_(static_cast<size_t>(w * h), 0u) {}

    int width() const { return w_; }
    int height() const { return h_; }
    uint8_t pixel(int x, int y) const {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
        return pixels_[static_cast<size_t>(y * w_ + x)];
    }

    Tool activeTool() const { return tool_; }
    void setTool(Tool t) { tool_ = t; }
    uint8_t activeColor() const { return color_; }
    void setColor(uint8_t c) { color_ = static_cast<uint8_t>(c & 15u); }
    int activePattern() const { return pattern_; }
    void setPattern(int p) { pattern_ = std::clamp(p, 0, 7); }

    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }
    size_t undoDepth() const { return undoStack_.size(); }

    void pushUndo() {
        undoStack_.push_back(pixels_);
        if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    bool undo() {
        if (undoStack_.empty()) return false;
        redoStack_.push_back(pixels_);
        pixels_ = std::move(undoStack_.back());
        undoStack_.pop_back();
        return true;
    }

    bool redo() {
        if (redoStack_.empty()) return false;
        undoStack_.push_back(pixels_);
        pixels_ = std::move(redoStack_.back());
        redoStack_.pop_back();
        return true;
    }

    void clear(uint8_t colorIdx = 0) {
        pushUndo();
        std::fill(pixels_.begin(), pixels_.end(), static_cast<uint8_t>(colorIdx & 15u));
    }

    void setPixel(int x, int y, uint8_t c, bool usePattern = false) {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
        if (usePattern) {
            uint8_t row = patternRow(pattern_, y);
            bool bit = ((row >> (7 - (x & 7))) & 1u) != 0;
            pixels_[static_cast<size_t>(y * w_ + x)] = bit ? static_cast<uint8_t>(c & 15u) : 0u;
        } else {
            pixels_[static_cast<size_t>(y * w_ + x)] = static_cast<uint8_t>(c & 15u);
        }
    }

    void drawDisc(int cx, int cy, int r, uint8_t c, bool usePattern = false) {
        if (r <= 0) { setPixel(cx, cy, c, usePattern); return; }
        int r2 = r * r;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (dx * dx + dy * dy <= r2) setPixel(cx + dx, cy + dy, c, usePattern);
            }
        }
    }

    void drawSpray(int cx, int cy, uint8_t c) {
        for (int i = 0; i < 20; ++i) {
            rngState_ = rngState_ * 1664525u + 1013904223u;
            int dx = static_cast<int>((rngState_ >> 16) % 15u) - 7;
            rngState_ = rngState_ * 1664525u + 1013904223u;
            int dy = static_cast<int>((rngState_ >> 16) % 15u) - 7;
            if (dx * dx + dy * dy <= 49) setPixel(cx + dx, cy + dy, c, false);
        }
    }

    void drawLine(int x0, int y0, int x1, int y1, uint8_t c, int radius = 0) {
        int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        while (true) {
            if (radius > 0) drawDisc(x0, y0, radius, c);
            else setPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }

    void drawRect(int x0, int y0, int x1, int y1, uint8_t c, bool filled, bool usePattern = false) {
        int lx = std::min(x0, x1), rx = std::max(x0, x1);
        int ty = std::min(y0, y1), by = std::max(y0, y1);
        if (filled) {
            for (int y = ty; y <= by; ++y) {
                for (int x = lx; x <= rx; ++x) setPixel(x, y, c, usePattern);
            }
        } else {
            drawLine(lx, ty, rx, ty, c);
            drawLine(lx, by, rx, by, c);
            drawLine(lx, ty, lx, by, c);
            drawLine(rx, ty, rx, by, c);
        }
    }

    void drawOval(int x0, int y0, int x1, int y1, uint8_t c, bool filled, bool usePattern = false) {
        int lx = std::min(x0, x1), rx = std::max(x0, x1);
        int ty = std::min(y0, y1), by = std::max(y0, y1);
        double cx = 0.5 * (lx + rx), cy = 0.5 * (ty + by);
        double rxR = std::max(0.5, 0.5 * (rx - lx));
        double ryR = std::max(0.5, 0.5 * (by - ty));
        if (filled) {
            for (int y = ty; y <= by; ++y) {
                for (int x = lx; x <= rx; ++x) {
                    double nx = (x - cx) / rxR;
                    double ny = (y - cy) / ryR;
                    if (nx * nx + ny * ny <= 1.0) setPixel(x, y, c, usePattern);
                }
            }
        } else {
            int steps = std::max(48, static_cast<int>(6.28318 * std::max(rxR, ryR) * 1.4));
            int px = static_cast<int>(std::lround(cx + rxR));
            int py = static_cast<int>(std::lround(cy));
            for (int i = 1; i <= steps; ++i) {
                double ang = (6.28318530718 * i) / steps;
                int nx = static_cast<int>(std::lround(cx + std::cos(ang) * rxR));
                int ny = static_cast<int>(std::lround(cy + std::sin(ang) * ryR));
                drawLine(px, py, nx, ny, c);
                px = nx; py = ny;
            }
        }
    }

    // 4-connected iterative scanline flood fill (respects active 8x8 fill pattern)
    size_t floodFill(int sx, int sy, uint8_t newColor, bool usePattern = false) {
        if (sx < 0 || sy < 0 || sx >= w_ || sy >= h_) return 0;
        uint8_t target = pixel(sx, sy);
        newColor &= 15u;
        if (target == newColor && !usePattern) return 0;
        std::vector<uint8_t> visited(static_cast<size_t>(w_ * h_), 0u);
        std::vector<std::pair<int, int>> stack;
        stack.emplace_back(sx, sy);
        size_t filled = 0;
        while (!stack.empty()) {
            auto [x, y] = stack.back();
            stack.pop_back();
            if (y < 0 || y >= h_) continue;
            int xl = x;
            while (xl >= 0 && !visited[static_cast<size_t>(y * w_ + xl)] && pixel(xl, y) == target) --xl;
            ++xl;
            int xr = x;
            while (xr < w_ && !visited[static_cast<size_t>(y * w_ + xr)] && pixel(xr, y) == target) ++xr;
            bool spanUp = false, spanDown = false;
            for (int cx = xl; cx < xr; ++cx) {
                visited[static_cast<size_t>(y * w_ + cx)] = 1u;
                setPixel(cx, y, newColor, usePattern);
                ++filled;
                if (y > 0) {
                    bool match = !visited[static_cast<size_t>((y - 1) * w_ + cx)] && pixel(cx, y - 1) == target;
                    if (match && !spanUp) { stack.emplace_back(cx, y - 1); spanUp = true; }
                    else if (!match) spanUp = false;
                }
                if (y + 1 < h_) {
                    bool match = !visited[static_cast<size_t>((y + 1) * w_ + cx)] && pixel(cx, y + 1) == target;
                    if (match && !spanDown) { stack.emplace_back(cx, y + 1); spanDown = true; }
                    else if (!match) spanDown = false;
                }
            }
        }
        return filled;
    }

    void beginStroke(int x, int y) {
        pushUndo();
        dragging_ = true;
        startX_ = lastX_ = x;
        startY_ = lastY_ = y;
        if (tool_ == Tool::BucketFill) {
            floodFill(x, y, color_, pattern_ != 0);
            dragging_ = false;
        } else {
            applyPointTool(x, y);
        }
    }

    void moveStroke(int x, int y) {
        if (!dragging_) return;
        applyPointTool(x, y);
        lastX_ = x;
        lastY_ = y;
    }

    void endStroke(int x, int y) {
        if (!dragging_) return;
        switch (tool_) {
            case Tool::Line:      drawLine(startX_, startY_, x, y, color_); break;
            case Tool::RectFrame: drawRect(startX_, startY_, x, y, color_, false); break;
            case Tool::RectFill:  drawRect(startX_, startY_, x, y, color_, true, pattern_ != 0); break;
            case Tool::OvalFrame: drawOval(startX_, startY_, x, y, color_, false); break;
            case Tool::OvalFill:  drawOval(startX_, startY_, x, y, color_, true, pattern_ != 0); break;
            default:              applyPointTool(x, y); break;
        }
        dragging_ = false;
    }

    // Export canvas only (RGB24)
    std::vector<uint8_t> canvasRGB() const {
        const auto& pal = palette16();
        std::vector<uint8_t> rgb(static_cast<size_t>(w_ * h_ * 3), 0);
        for (int i = 0; i < w_ * h_; ++i) {
            const auto& c = pal[pixels_[static_cast<size_t>(i)] & 15u];
            rgb[static_cast<size_t>(i * 3 + 0)] = c.r;
            rgb[static_cast<size_t>(i * 3 + 1)] = c.g;
            rgb[static_cast<size_t>(i * 3 + 2)] = c.b;
        }
        return rgb;
    }

    bool exportPPM(const std::string& path) const {
        auto rgb = canvasRGB();
        std::ofstream ofs(path, std::ios::binary);
        if (!ofs) return false;
        ofs << "P6\n" << w_ << " " << h_ << "\n255\n";
        ofs.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        return static_cast<bool>(ofs);
    }

    bool exportBMP(const std::string& path) const {
        auto rgb = canvasRGB();
        return detail::writeBmpRGB(path, rgb.data(), w_, h_);
    }

    bool exportPNG(const std::string& path) const {
        auto rgb = canvasRGB();
        return detail::writePngRGB(path, rgb.data(), w_, h_);
    }

    // Clean-room showcase illustration for --demo-screenshot
    void populateDemoArtwork() {
        std::fill(pixels_.begin(), pixels_.end(), 0u);
        // Sunset sky gradient bands using Classic Mac halftone dithers
        setPattern(0); drawRect(0, 0, w_ - 1, 78, 11, true, false);
        setPattern(2); drawRect(0, 56, w_ - 1, 86, 12, true, true);
        setPattern(0); drawRect(0, 86, w_ - 1, 134, 13, true, false);
        setPattern(2); drawRect(0, 120, w_ - 1, 148, 6, true, true);
        setPattern(0); drawRect(0, 148, w_ - 1, 198, 6, true, false);
        setPattern(0); drawRect(0, 192, w_ - 1, 224, 7, true, false);

        // Glowing sun & clouds
        setPattern(0);
        drawOval(388, 112, 472, 196, 7, true);
        drawOval(402, 126, 458, 182, 0, true);
        drawOval(244, 42, 316, 70, 0, true);
        drawOval(278, 32, 348, 66, 0, true);
        drawOval(410, 56, 474, 80, 14, true);

        // Teal bay water with sunlit shimmer bars
        drawRect(0, 224, w_ - 1, h_ - 1, 9, true);
        setPattern(4); drawRect(0, 240, w_ - 1, h_ - 1, 10, true, true);
        setPattern(0);
        for (int i = 0; i < 6; ++i) {
            int y = 232 + i * 11;
            int half = 42 - i * 4;
            drawRect(430 - half, y, 430 + half, y + 3, (i % 2 == 0) ? 7 : 0, true);
        }

        // Rolling emerald & pine hills
        drawOval(-60, 190, 260, 310, 8, true);
        drawOval(120, 204, 380, 318, 2, true);
        drawOval(110, 210, 360, 326, 8, true);

        // Crisp stylized pine trees
        auto drawPine = [&](int cx, int baseY, int sz) {
            drawRect(cx - 3, baseY - 12, cx + 3, baseY, 15, true);
            for (int tier = 0; tier < 3; ++tier) {
                int ty = baseY - 12 - tier * (sz / 2);
                int hw = sz - tier * (sz / 5);
                for (int r = 0; r < sz; ++r) {
                    int wRow = (hw * (sz - r)) / sz;
                    drawLine(cx - wRow, ty - r, cx + wRow, ty - r, (tier == 2) ? 8 : 1);
                }
            }
        };
        drawPine(58, 232, 22);
        drawPine(88, 238, 16);
        drawPine(306, 236, 18);

        // Classic beige compact Macintosh silhouette drawn on the canvas!
        int mx = 128, my = 86;
        drawRect(mx + 6, my + 8, mx + 126, my + 170, 1, true);   // drop shadow
        drawRect(mx, my, mx + 120, my + 162, 3, true);          // bezel
        drawRect(mx, my, mx + 120, my + 162, 1, false);
        drawRect(mx + 14, my + 16, mx + 106, my + 90, 1, true); // recessed screen
        drawRect(mx + 18, my + 20, mx + 102, my + 86, 10, true);// aqua screen glow
        // Happy face inside the Mac
        drawRect(mx + 42, my + 32, mx + 46, my + 46, 1, true);
        drawRect(mx + 72, my + 32, mx + 76, my + 46, 1, true);
        drawRect(mx + 58, my + 38, mx + 60, my + 52, 1, true);
        drawLine(mx + 55, my + 52, mx + 60, my + 52, 1);
        drawOval(mx + 42, my + 50, mx + 78, my + 74, 1, false);
        drawRect(mx + 42, my + 48, mx + 78, my + 60, 10, true);
        drawOval(mx + 43, my + 51, mx + 77, my + 73, 1, false);
        drawRect(mx + 43, my + 49, mx + 77, my + 61, 10, true);
        // Rainbow badge & floppy slot
        drawRect(mx + 14, my + 114, mx + 26, my + 117, 8, true);
        drawRect(mx + 14, my + 117, mx + 26, my + 120, 7, true);
        drawRect(mx + 14, my + 120, mx + 26, my + 123, 6, true);
        drawRect(mx + 14, my + 123, mx + 26, my + 126, 4, true);
        drawRect(mx + 14, my + 126, mx + 26, my + 129, 12, true);
        drawRect(mx + 14, my + 129, mx + 26, my + 132, 11, true);
        drawRect(mx + 64, my + 118, mx + 106, my + 122, 1, true);
        drawRect(mx + 64, my + 138, mx + 106, my + 150, 2, false);

        // Sailboat gliding across open bay water
        drawLine(400, 250, 456, 250, 1);
        drawRect(406, 250, 450, 260, 4, true);
        drawRect(406, 250, 450, 260, 1, false);
        drawLine(428, 200, 428, 250, 1);
        for (int r = 0; r < 42; ++r) {
            drawLine(430, 206 + r, 430 + (r * 24) / 42, 206 + r, 0);
        }
        drawLine(430, 206, 454, 248, 1);

        // Clean framed banner (labeled cleanly in renderUI)
        drawRect(22, 18, 188, 38, 0, true);
        drawRect(22, 18, 188, 38, 1, false);
        drawRect(24, 20, 186, 36, 11, false);
        demoLabel_ = true;
        setTool(Tool::Brush3);
        setColor(4);
        setPattern(0);
    }

    int uiWidth() const { return kToolPaneW + kCanvasMargin * 2 + w_; }
    int uiHeight() const { return kMenuBarH + kWinTitleH + kCanvasMargin * 2 + h_ + kBottomBarH; }
    int canvasX() const { return kToolPaneW + kCanvasMargin; }
    int canvasY() const { return kMenuBarH + kWinTitleH + kCanvasMargin; }

    // Render full Classic Mac OS 7.5.5 MacPaint window (RGBA32 + RGB24 helpers)
    void renderUI(std::vector<uint8_t>& outRGBA, int& outW, int& outH) const {
        outW = uiWidth();
        outH = uiHeight();
        outRGBA.assign(static_cast<size_t>(outW * outH * 4), 255u);
        auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
            if (x < 0 || y < 0 || x >= outW || y >= outH) return;
            size_t o = static_cast<size_t>((y * outW + x) * 4);
            outRGBA[o + 0] = r; outRGBA[o + 1] = g; outRGBA[o + 2] = b; outRGBA[o + 3] = 255;
        };
        auto fillR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            for (int yy = y; yy < y + rh; ++yy)
                for (int xx = x; xx < x + rw; ++xx) put(xx, yy, r, g, b);
        };
        auto frameR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            fillR(x, y, rw, 1, r, g, b);
            fillR(x, y + rh - 1, rw, 1, r, g, b);
            fillR(x, y, 1, rh, r, g, b);
            fillR(x + rw - 1, y, 1, rh, r, g, b);
        };
        auto drawTxt = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b) {
            int cx = x;
            for (char c : s) {
                const uint8_t* g5 = detail::glyph5x7(c);
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if ((g5[row] >> (4 - col)) & 1u) put(cx + col, y + row, r, g, b);
                    }
                }
                cx += 6;
            }
        };

        // Menu bar
        fillR(0, 0, outW, kMenuBarH, 240, 240, 240);
        fillR(0, kMenuBarH - 1, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  GOODIES  FONT  STYLE  PATTERNS", 0, 0, 0);

        // Classic Platinum striped title bar
        fillR(0, kMenuBarH, outW, kWinTitleH, 232, 232, 238);
        for (int s = 0; s < 6; ++s) {
            int sy = kMenuBarH + 4 + s * 2;
            fillR(6, sy, outW - 12, 1, 130, 130, 140);
        }
        fillR(8, kMenuBarH + 4, 12, 12, 255, 255, 255);
        frameR(8, kMenuBarH + 4, 12, 12, 0, 0, 0);
        std::string title = "UNTITLED - MACPAINT 2.0";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        int tx = (outW - tw) / 2;
        fillR(tx, kMenuBarH + 2, tw, 16, 232, 232, 238);
        drawTxt(tx + 8, kMenuBarH + 6, title, 0, 0, 0);
        fillR(0, kMenuBarH + kWinTitleH - 1, outW, 1, 0, 0, 0);

        // Left Tool Palette (2 columns x 6 rows)
        int topY = kMenuBarH + kWinTitleH;
        fillR(0, topY, kToolPaneW, outH - topY, 224, 224, 230);
        fillR(kToolPaneW - 1, topY, 1, outH - topY, 0, 0, 0);
        for (int i = 0; i < static_cast<int>(Tool::Count); ++i) {
            int col = i % 2, row = i / 2;
            int bx = 6 + col * 33;
            int by = topY + 8 + row * 33;
            bool sel = (static_cast<int>(tool_) == i);
            fillR(bx, by, 30, 30, sel ? 0 : 252, sel ? 0 : 252, sel ? 0 : 252);
            frameR(bx, by, 30, 30, 0, 0, 0);
            uint8_t ir = sel ? 255 : 0, ig = sel ? 255 : 0, ib = sel ? 255 : 0;
            // Clean-room miniature tool icons
            int cx = bx + 15, cy = by + 15;
            switch (static_cast<Tool>(i)) {
                case Tool::Pencil:
                    for (int k = -7; k <= 7; ++k) { fillR(cx + k, cy - k, 3, 3, ir, ig, ib); }
                    break;
                case Tool::Brush1: fillR(cx - 2, cy - 2, 4, 4, ir, ig, ib); break;
                case Tool::Brush3: fillR(cx - 4, cy - 4, 8, 8, ir, ig, ib); break;
                case Tool::Brush6: fillR(cx - 7, cy - 7, 14, 14, ir, ig, ib); break;
                case Tool::SprayCan:
                    fillR(cx - 3, cy - 1, 7, 9, ir, ig, ib);
                    fillR(cx - 6, cy - 7, 2, 2, ir, ig, ib);
                    fillR(cx - 1, cy - 8, 2, 2, ir, ig, ib);
                    fillR(cx + 4, cy - 6, 2, 2, ir, ig, ib);
                    break;
                case Tool::Line:
                    for (int k = -8; k <= 8; ++k) fillR(cx + k, cy - k, 2, 2, ir, ig, ib);
                    break;
                case Tool::RectFrame: frameR(cx - 8, cy - 6, 16, 12, ir, ig, ib); break;
                case Tool::RectFill: fillR(cx - 8, cy - 6, 16, 12, ir, ig, ib); break;
                case Tool::OvalFrame:
                    for (int d = 0; d < 24; ++d) {
                        double a = 6.28318 * d / 24.0;
                        fillR(cx + static_cast<int>(std::cos(a) * 8), cy + static_cast<int>(std::sin(a) * 6), 2, 2, ir, ig, ib);
                    }
                    break;
                case Tool::OvalFill:
                    for (int yy = -6; yy <= 6; ++yy)
                        for (int xx = -8; xx <= 8; ++xx)
                            if (xx * xx / 64.0 + yy * yy / 36.0 <= 1.0) put(cx + xx, cy + yy, ir, ig, ib);
                    break;
                case Tool::BucketFill:
                    fillR(cx - 5, cy - 3, 10, 10, ir, ig, ib);
                    fillR(cx - 8, cy + 4, 3, 5, ir, ig, ib);
                    break;
                case Tool::Eraser:
                    frameR(cx - 7, cy - 5, 14, 10, ir, ig, ib);
                    fillR(cx - 6, cy - 4, 12, 8, sel ? 80 : 255, sel ? 80 : 255, sel ? 80 : 255);
                    break;
                default: break;
            }
        }

        // Tool status readout in lower left panel
        const auto& pal = palette16();
        fillR(6, topY + 218, 62, 24, pal[color_].r, pal[color_].g, pal[color_].b);
        frameR(6, topY + 218, 62, 24, 0, 0, 0);
        drawTxt(6, topY + 252, "UNDO:" + std::to_string(undoStack_.size()), 0, 0, 0);
        drawTxt(6, topY + 266, "CLR:" + std::to_string(color_), 0, 0, 0);
        drawTxt(6, topY + 280, "PAT:" + std::to_string(pattern_), 0, 0, 0);

        // Canvas backdrop + framed canvas
        int cx0 = canvasX(), cy0 = canvasY();
        fillR(kToolPaneW, topY, outW - kToolPaneW, outH - topY - kBottomBarH, 176, 176, 186);
        frameR(cx0 - 1, cy0 - 1, w_ + 2, h_ + 2, 0, 0, 0);
        for (int y = 0; y < h_; ++y) {
            for (int x = 0; x < w_; ++x) {
                const auto& c = pal[pixels_[static_cast<size_t>(y * w_ + x)] & 15u];
                put(cx0 + x, cy0 + y, c.r, c.g, c.b);
            }
        }
        // Crisp title label inside the showcase banner
        if (demoLabel_) {
            drawTxt(cx0 + 36, cy0 + 25, "MACPAINT 2.0 - 16 COLORS!", 42, 82, 176);
        }

        // Bottom Patterns + 16-Color Swatch Bar
        int by0 = outH - kBottomBarH;
        fillR(kToolPaneW, by0, outW - kToolPaneW, kBottomBarH, 232, 232, 238);
        fillR(kToolPaneW, by0, outW - kToolPaneW, 1, 0, 0, 0);
        for (int p = 0; p < 8; ++p) {
            int px = kToolPaneW + 10 + p * 26;
            int py = by0 + 10;
            for (int yy = 0; yy < 22; ++yy) {
                uint8_t bits = patternRow(p, yy);
                for (int xx = 0; xx < 22; ++xx) {
                    bool on = ((bits >> (7 - (xx & 7))) & 1u) != 0;
                    const auto& c = on ? pal[color_] : pal[0];
                    put(px + xx, py + yy, c.r, c.g, c.b);
                }
            }
            frameR(px - 1, py - 1, 24, 24, (p == pattern_) ? 220 : 0, (p == pattern_) ? 40 : 0, 0);
            if (p == pattern_) frameR(px - 2, py - 2, 26, 26, 0, 0, 0);
        }
        int swX = kToolPaneW + 230;
        for (int c = 0; c < 16; ++c) {
            int sx = swX + c * 20;
            int sy = by0 + 11;
            fillR(sx, sy, 17, 20, pal[c].r, pal[c].g, pal[c].b);
            frameR(sx, sy, 17, 20, 0, 0, 0);
            if (c == color_) frameR(sx - 2, sy - 2, 21, 24, 0, 0, 0);
        }
    }

    bool handleUIClick(int ux, int uy) {
        int topY = kMenuBarH + kWinTitleH;
        // Tool palette hit test
        if (ux >= 6 && ux < kToolPaneW - 4 && uy >= topY + 8 && uy < topY + 8 + 6 * 33) {
            int col = (ux - 6) / 33;
            int row = (uy - (topY + 8)) / 33;
            int idx = row * 2 + col;
            if (col >= 0 && col < 2 && idx >= 0 && idx < static_cast<int>(Tool::Count)) {
                tool_ = static_cast<Tool>(idx);
                return true;
            }
        }
        // Bottom pattern bar
        int by0 = uiHeight() - kBottomBarH;
        if (uy >= by0 + 8 && uy < by0 + 36) {
            for (int p = 0; p < 8; ++p) {
                int px = kToolPaneW + 10 + p * 26;
                if (ux >= px && ux < px + 24) { pattern_ = p; return true; }
            }
            int swX = kToolPaneW + 230;
            for (int c = 0; c < 16; ++c) {
                int sx = swX + c * 20;
                if (ux >= sx && ux < sx + 18) { color_ = static_cast<uint8_t>(c); return true; }
            }
        }
        return false;
    }

    bool exportUIScreenshotPNG(const std::string& path) const {
        std::vector<uint8_t> rgba;
        int uw = 0, uh = 0;
        renderUI(rgba, uw, uh);
        std::vector<uint8_t> rgb(static_cast<size_t>(uw * uh * 3));
        for (int i = 0; i < uw * uh; ++i) {
            rgb[static_cast<size_t>(i * 3 + 0)] = rgba[static_cast<size_t>(i * 4 + 0)];
            rgb[static_cast<size_t>(i * 3 + 1)] = rgba[static_cast<size_t>(i * 4 + 1)];
            rgb[static_cast<size_t>(i * 3 + 2)] = rgba[static_cast<size_t>(i * 4 + 2)];
        }
        return detail::writePngRGB(path, rgb.data(), uw, uh);
    }

private:
    void applyPointTool(int x, int y) {
        switch (tool_) {
            case Tool::Pencil:   drawLine(lastX_, lastY_, x, y, color_, 0); break;
            case Tool::Brush1:   drawLine(lastX_, lastY_, x, y, color_, 0); break;
            case Tool::Brush3:   drawLine(lastX_, lastY_, x, y, color_, 1); break;
            case Tool::Brush6:   drawLine(lastX_, lastY_, x, y, color_, 3); break;
            case Tool::SprayCan: drawSpray(x, y, color_); break;
            case Tool::Eraser:   drawLine(lastX_, lastY_, x, y, 0, 5); break;
            default: break;
        }
    }

    int w_ = kDefaultW;
    int h_ = kDefaultH;
    std::vector<uint8_t> pixels_;
    std::vector<std::vector<uint8_t>> undoStack_;
    std::vector<std::vector<uint8_t>> redoStack_;
    Tool tool_ = Tool::Pencil;
    uint8_t color_ = 1;
    int pattern_ = 0;
    bool dragging_ = false;
    bool demoLabel_ = false;
    int startX_ = 0, startY_ = 0, lastX_ = 0, lastY_ = 0;
    uint32_t rngState_ = 0x12345678u;
};

} // namespace macpaint_app
