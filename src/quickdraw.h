#pragma once

#include "memory.h"
#include "fonts.h"
#include <array>
#include <cstdint>
#include <functional>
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

// Classic & Color QuickDraw transfer modes
enum QDMode : int16_t {
    srcCopy     = 0,
    srcOr       = 1,
    srcXor      = 2,
    srcBic      = 3,
    notSrcCopy  = 4,
    notSrcOr    = 5,
    notSrcXor   = 6,
    notSrcBic   = 7,
    patCopy     = 8,
    patOr       = 9,
    patXor      = 10,
    patBic      = 11,
    notPatCopy  = 12,
    notPatOr    = 13,
    notPatXor   = 14,
    notPatBic   = 15,
    // Color QuickDraw arithmetic & transparent transfer modes
    blend       = 32,
    addPin      = 33,
    addOver     = 34,
    subPin      = 35,
    transparent = 36,
    adMax       = 37,
    subOver     = 38,
    adMin       = 39,
    hilite      = 50,
    ditherCopy  = 64
};

// Classic Mac text styles (Inside Macintosh: QuickDraw Style bits)
enum TextStyleFlags : uint8_t {
    STYLE_PLAIN     = 0x00,
    STYLE_BOLD      = 0x01,
    STYLE_ITALIC    = 0x02,
    STYLE_UNDERLINE = 0x04,
    STYLE_OUTLINE   = 0x08,
    STYLE_SHADOW    = 0x10,
    STYLE_CONDENSE  = 0x20,
    STYLE_EXTEND    = 0x40
};

struct GrafState {
    MacRect  clipRect  = {0, 0, SCREEN_HEIGHT, SCREEN_WIDTH};
    MacPoint origin    = {0, 0}; // Global/surface offset of port's (0,0) = (-bounds.top, -bounds.left)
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
    uint8_t  foreIndex = 255; // Mac System CLUT black
    uint8_t  backIndex = 0;   // Mac System CLUT white
};

// Active drawing target surface (screen COLOR_VRAM_BASE, offscreen CGrafPort PixMap, or offscreen BitMap)
struct PortSurface {
    bool     active    = false; // false => legacy screen (mem_.framebuffer() + colorFB_, or COLOR_VRAM when indexedColorMode)
    uint32_t baseAddr  = 0;     // Emulated RAM or COLOR_VRAM_BASE address
    int      rowBytes  = 0;     // Byte stride (positive)
    int      pixelSize = 1;     // 1, 2, 4, 8, 16, or 32
    MacRect  bounds{};          // BitMap/PixMap bounds
    bool     isScreen  = false; // true if writing to active screen VRAM/framebuffer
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

    // Color Macintosh (Mac II / Color QuickDraw) & Display mode toggles
    void setColorMode(bool enabled) { colorMode_ = enabled; mem_.markDisplayDirty(); }
    bool colorMode() const { return colorMode_; }
    void setHiResMode(bool hiRes);
    void setDisplayMode(int width, int height, int depth);
    void syncResolution();
    bool hiResMode() const { return mem_.isHiRes(); }
    int screenWidth() const { return static_cast<int>(mem_.screenWidth()); }
    int screenHeight() const { return static_cast<int>(mem_.screenHeight()); }
    const uint8_t* colorFramebuffer() const { return colorFB_.data(); }

    // 8-bit indexed COLOR_VRAM -> RGB24 / RGBA32 presentation helpers (using mem_.clutRGBA())
    void renderIndexedToRGB(uint8_t* dstRGB) const;
    void renderIndexedToRGBA(uint32_t* dstRGBA) const;

    // Active target surface for offscreen PixMap/BitMap or 8-bit screen VRAM
    void setTargetSurface(const PortSurface& surf) { target_ = surf; }
    void clearTargetSurface() { target_ = PortSurface{}; }
    const PortSurface& targetSurface() const { return target_; }
    bool isTargetingOffscreen() const { return target_.active && !target_.isScreen; }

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
    void setForeColor(RGBColor c);
    void setBackColor(RGBColor c);
    void setForeIndex(uint8_t idx);
    void setBackIndex(uint8_t idx);
    uint8_t foreIndex() const { return st_.foreIndex; }
    uint8_t backIndex() const { return st_.backIndex; }
    uint8_t nearestClutIndex(RGBColor c) const;
    void penNormal();

    // Pixel access (global/surface coordinates, 0 = white, 1 = black)
    bool getPixelGlobal(int x, int y) const;
    void setPixelGlobal(int x, int y, bool black);
    void setPixelRGBGlobal(int x, int y, RGBColor c);
    void plotPixelLocal(int x, int y, const Pattern& pat, int16_t mode);

    // Color QuickDraw direct pixel access (local coordinates)
    void setCPixelLocal(int x, int y, RGBColor c, uint8_t colorIdx);
    RGBColor getCPixelLocal(int x, int y) const;
    uint8_t getPixelIndexSurface(int px, int py) const;
    void setPixelIndexSurface(int px, int py, uint8_t idx);

    // Direct RGB helpers (automatically fall back to 1-bit B&W when !colorMode_, or map to CLUT in 8-bit mode)
    void fillRectRGB(const MacRect& r, RGBColor c);
    void blitRGB24(const uint8_t* srcRGB, int srcW, int srcH, int dstX, int dstY, int startRow = 0);
    void fillPattern8x8RGB(const MacRect& r, const uint8_t rows[8][8], const RGBColor pal[4]);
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

    // Oval primitives (fast integer scanline algorithm)
    void frameOval(const MacRect& r);
    void paintOval(const MacRect& r);
    void eraseOval(const MacRect& r);
    void invertOval(const MacRect& r);
    void fillOval(const MacRect& r, const Pattern& pat);

    // Arc primitives (Classic Mac degrees: 0 = 12 o'clock, clockwise)
    void frameArc(const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void paintArc(const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void eraseArc(const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void invertArc(const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void fillArc(const MacRect& r, int16_t startAngle, int16_t arcAngle, const Pattern& pat);

    // Region primitives (handles both 10-byte rect and full Mac inversion-point regions!)
    struct RgnBand {
        int16_t y0 = 0;
        int16_t y1 = 0;
        std::vector<int16_t> xs; // Strictly increasing pairs [x0, x1), [x2, x3), ...
        bool operator==(const RgnBand& o) const { return y0 == o.y0 && y1 == o.y1 && xs == o.xs; }
    };
    enum class RgnBoolOp { Union, Sect, Diff, Xor };

    void frameRgn(uint32_t rgnHandle);
    void paintRgn(uint32_t rgnHandle);
    void eraseRgn(uint32_t rgnHandle);
    void invertRgn(uint32_t rgnHandle);
    void fillRgn(uint32_t rgnHandle, const Pattern& pat);

    // Authentic Complex Mac Region recording & scanline-inversion algebra
    void openRgn();
    void closeRgn(uint32_t dstRgnHandle);
    bool isRecordingRgn() const { return rgnRecording_; }

    static std::vector<RgnBand> decodeRegionBytes(const uint8_t* rgnData, size_t rgnLen);
    static std::vector<uint8_t> encodeRegionBytes(const std::vector<RgnBand>& bands);
    static std::vector<RgnBand> combineRegionBands(const std::vector<RgnBand>& a,
                                                   const std::vector<RgnBand>& b, RgnBoolOp op);
    static std::vector<uint8_t> mapRegionBytes(const uint8_t* rgnData, size_t rgnLen,
                                               const MacRect& srcRect, const MacRect& dstRect,
                                               int32_t originShiftX = 0, int32_t originShiftY = 0);

    std::vector<RgnBand> decodeRegion(uint32_t rgnHandle) const;
    void writeRegionHandle(uint32_t rgnHandle, const std::vector<RgnBand>& bands);
    void setEmptyRgn(uint32_t rgnHandle);
    void setRectRgn(uint32_t rgnHandle, int16_t left, int16_t top, int16_t right, int16_t bottom);
    void rectRgn(uint32_t rgnHandle, const MacRect& r);
    void copyRgn(uint32_t srcRgnHandle, uint32_t dstRgnHandle);
    void regionOp(uint32_t srcA, uint32_t srcB, uint32_t dstRgn, RgnBoolOp op);
    void offsetRgn(uint32_t rgnHandle, int16_t dh, int16_t dv);
    void insetRgn(uint32_t rgnHandle, int16_t dh, int16_t dv);
    void mapRgn(uint32_t rgnHandle, const MacRect& srcRect, const MacRect& dstRect);
    bool ptInRgn(MacPoint pt, uint32_t rgnHandle) const;
    bool rectInRgn(const MacRect& r, uint32_t rgnHandle) const;
    bool emptyRgn(uint32_t rgnHandle) const;
    bool equalRgn(uint32_t rgnA, uint32_t rgnB) const;
    MacRect regionBBox(uint32_t rgnHandle) const;

    void rasterizeRegion(uint32_t rgnHandle, const std::function<void(int y, int x0, int x1)>& emitSpan) const;
    static void rasterizeRegionBytes(const uint8_t* rgnData, size_t rgnLen,
                                     const std::function<void(int y, int x0, int x1)>& emitSpan);

    // Exact scanline geometry helpers (shared with ColorQD PixPat fills)
    static bool ovalSpanForRow(int y, const MacRect& r, int& x0, int& x1);
    static bool roundRectSpanForRow(int y, const MacRect& r, int rx, int ry, int& x0, int& x1);

    // Polygon primitives (reads Classic Mac PolyHandle or raw point arrays)
    void framePoly(uint32_t polyHandle);
    void paintPoly(uint32_t polyHandle);
    void erasePoly(uint32_t polyHandle);
    void invertPoly(uint32_t polyHandle);
    void fillPoly(uint32_t polyHandle, const Pattern& pat);
    void drawPolyPoints(const MacPoint* pts, size_t count, bool frameOnly, const Pattern& pat, int16_t mode);
    // Exact even-odd scanline polygon rasterizer shared by QuickDraw, ColorQD & the PICT decoder:
    // pixel-center sampling (x+0.5, y+0.5), half-open edges, implicit closing edge; concave, star and
    // self-intersecting polygons fill with the even-odd rule. Emits [x0, x1) spans for yMin <= y < yMax.
    static void rasterizePolygonSpans(const MacPoint* pts, size_t count, int yMin, int yMax,
                                      const std::function<void(int y, int x0, int x1)>& emitSpan);

    // Text drawing & exact styled metrics (Bold, Italic, Underline, Outline, Shadow, Condense, Extend)
    static int styledCharWidth(int16_t fontId, uint8_t ch, uint8_t face);
    static int styledStringWidth(int16_t fontId, const std::string& s, uint8_t face);
    int charWidth(uint8_t ch) const;
    int stringWidth(const std::string& s) const;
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

    // CopyBits directly between emulated RAM BitMaps (zero-alloc fast 1-bit path)
    void copyBits(uint32_t srcBaseAddr, int16_t srcRowBytes, const MacRect& srcBounds,
                  uint32_t dstBaseAddr, int16_t dstRowBytes, const MacRect& dstBounds,
                  const MacRect& srcRect, const MacRect& dstRect, int16_t mode);

    // Scroll rectangle in active surface
    void scrollRect(const MacRect& r, int16_t dh, int16_t dv);

    // Flood fill inside a local bounding rect (used by MacPaint)
    void floodFill(const MacRect& bounds, int startX, int startY, const Pattern& pat);

    // Fast clipped horizontal span filler (surface/local coordinates) — also usable by ColorQD/PictDecoder
    void fillSpanLocal(int ly, int lx0, int lx1, const Pattern& pat, int16_t mode);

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
                         bool hasZoomBox = false, bool shaded = false,
                         int16_t procID = 0, bool clearContent = true);

private:
    Memory& mem_;
    GrafState st_;
    PortSurface target_;
    bool colorMode_ = false;
    std::vector<uint8_t> colorFB_;     // RGB24 buffer for legacy Desktop Color Macintosh mode
    std::vector<uint8_t> copyScratch_; // Reusable scratch buffer for zero-alloc copyBits / scrollRect

    // OpenRgn / CloseRgn scanline-inversion recorder state
    bool rgnRecording_ = false;
    std::vector<RgnBand> rgnRecBands_;
    std::vector<std::pair<MacPoint, MacPoint>> rgnRecEdges_;
    void recordRgnBand(int16_t y0, int16_t y1, int16_t x0, int16_t x1);
    void recordRgnBands(const std::vector<RgnBand>& bands);

    // Resolve active surface (explicit target_ if set, else automatic 8-bit COLOR_VRAM when indexedColorMode())
    bool activeSurface(uint32_t& baseAddr, int& rowBytes, int& pixelSize, int& surfW, int& surfH, bool& isScreen) const;
    uint8_t* resolveHostPtr(uint32_t addr, uint32_t byteLen) const;

    void applyPixelMode(int gx, int gy, bool srcBit, int16_t mode);
    void fillSpanSurface(int gy, int gx0, int gx1, const Pattern& pat, int16_t mode);
    void stampPen(int lx, int ly);
    void drawOvalImpl(const MacRect& r, const Pattern& pat, int16_t mode);
    void drawRoundRectImpl(const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern& pat, int16_t mode);
    void drawArcImpl(const MacRect& r, int16_t startAngle, int16_t arcAngle,
                     bool frameOnly, const Pattern& pat, int16_t mode);
    void drawRgnImpl(uint32_t rgnHandle, const Pattern& pat, int16_t mode);
};

} // namespace mac
