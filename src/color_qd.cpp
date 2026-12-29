#include "color_qd.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <queue>

namespace mac {

namespace {

inline uint32_t packRGBA(uint8_t r, uint8_t g, uint8_t b) {
    return detail::packRGBA(r, g, b);
}

inline uint32_t packRGBA16(MacRGB16 c) {
    return packRGBA(static_cast<uint8_t>(c.r >> 8),
                    static_cast<uint8_t>(c.g >> 8),
                    static_cast<uint8_t>(c.b >> 8));
}

inline RGBColor toRGB8(MacRGB16 c) {
    return {static_cast<uint8_t>(c.r >> 8),
            static_cast<uint8_t>(c.g >> 8),
            static_cast<uint8_t>(c.b >> 8)};
}

inline MacRGB16 toRGB16(RGBColor c) {
    return {static_cast<uint16_t>(c.r * 257u),
            static_cast<uint16_t>(c.g * 257u),
            static_cast<uint16_t>(c.b * 257u)};
}

inline uint16_t packRGB555_16(MacRGB16 c) {
    return static_cast<uint16_t>(((c.r >> 11) << 10) | ((c.g >> 11) << 5) | (c.b >> 11));
}

inline MacRGB16 unpackRGB555_16(uint16_t v) {
    uint8_t r = static_cast<uint8_t>((v >> 10) & 0x1F);
    uint8_t g = static_cast<uint8_t>((v >> 5) & 0x1F);
    uint8_t b = static_cast<uint8_t>(v & 0x1F);
    r = static_cast<uint8_t>((r << 3) | (r >> 2));
    g = static_cast<uint8_t>((g << 3) | (g >> 2));
    b = static_cast<uint8_t>((b << 3) | (b >> 2));
    return toRGB16({r, g, b});
}

// Symmetric zero-mean 4x4 Bayer ordered dithering calibrated to the 6x6x6 Macintosh 256-color CLUT cube:
// Exact destination CLUT colors (within +/-4 per channel) stay 100% noise-free (authentic QuickDraw ditherCopy!),
// while intermediate true-color gradient tones dither smoothly across neighboring CLUT entries.
inline uint8_t ditheredLookup444(const uint8_t inv444[4096], const MacRGB16* dstClut, int dstClutCount,
                                 MacRGB16 sc, int gx, int gy) {
    uint8_t exactIdx = inv444[((sc.r >> 12) << 8) | ((sc.g >> 12) << 4) | (sc.b >> 12)];
    if (dstClut && static_cast<int>(exactIdx) < dstClutCount) {
        int r0 = sc.r >> 8, g0 = sc.g >> 8, b0 = sc.b >> 8;
        int cr = dstClut[exactIdx].r >> 8, cg = dstClut[exactIdx].g >> 8, cb = dstClut[exactIdx].b >> 8;
        if (std::abs(r0 - cr) <= 4 && std::abs(g0 - cg) <= 4 && std::abs(b0 - cb) <= 4) {
            return exactIdx;
        }
    }
    static constexpr int8_t kBayer4x4[4][4] = {
        { -22,   1, -16,   7 },
        {  13, -10,  19,  -4 },
        { -13,  10, -19,   4 },
        {  22,  -1,  16,  -7 }
    };
    int d = kBayer4x4[gy & 3][gx & 3];
    int r = std::clamp(static_cast<int>(sc.r >> 8) + d, 0, 255);
    int g = std::clamp(static_cast<int>(sc.g >> 8) + d, 0, 255);
    int b = std::clamp(static_cast<int>(sc.b >> 8) + d, 0, 255);
    return inv444[((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)];
}

inline uint32_t fourCCLocal(const char s[4]) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8)  |
            static_cast<uint32_t>(static_cast<uint8_t>(s[3]));
}

inline uint16_t rd16be(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t rd32be(const uint8_t* p) {
    return (static_cast<uint32_t>(rd16be(p)) << 16) | rd16be(p + 2);
}

// Read pixel from an arbitrary packed depth row (host pointer or Memory fallback)
inline uint32_t readPixelFromRow(const Memory& mem, const uint8_t* hostRow, uint32_t rowAddr,
                                 int x, int pixelSize) {
    if (hostRow) {
        switch (pixelSize) {
            case 8: return hostRow[x];
            case 1: return (hostRow[x >> 3] & (0x80u >> (x & 7))) ? 1u : 0u;
            case 4: return (x & 1) ? (hostRow[x >> 1] & 0x0Fu) : (hostRow[x >> 1] >> 4);
            case 2: return (hostRow[x >> 2] >> (6 - 2 * (x & 3))) & 0x03u;
            case 16: return rd16be(hostRow + x * 2);
            case 32: return rd32be(hostRow + x * 4);
            default: return hostRow[x];
        }
    }
    switch (pixelSize) {
        case 8: return mem.read8(rowAddr + static_cast<uint32_t>(x));
        case 1: return (mem.read8(rowAddr + static_cast<uint32_t>(x >> 3)) & (0x80u >> (x & 7))) ? 1u : 0u;
        case 4: {
            uint8_t b = mem.read8(rowAddr + static_cast<uint32_t>(x >> 1));
            return (x & 1) ? (b & 0x0Fu) : (b >> 4);
        }
        case 2: {
            uint8_t b = mem.read8(rowAddr + static_cast<uint32_t>(x >> 2));
            return (b >> (6 - 2 * (x & 3))) & 0x03u;
        }
        case 16: return mem.read16(rowAddr + static_cast<uint32_t>(x * 2));
        case 32: return mem.read32(rowAddr + static_cast<uint32_t>(x * 4));
        default: return 0;
    }
}

inline void writePixelToRow(Memory& mem, uint8_t* hostRow, uint32_t rowAddr,
                            int x, int pixelSize, uint32_t val) {
    if (hostRow) {
        switch (pixelSize) {
            case 8: hostRow[x] = static_cast<uint8_t>(val); return;
            case 1: {
                uint8_t m = static_cast<uint8_t>(0x80u >> (x & 7));
                if (val) hostRow[x >> 3] |= m; else hostRow[x >> 3] &= static_cast<uint8_t>(~m);
                return;
            }
            case 4: {
                uint8_t& b = hostRow[x >> 1];
                if (x & 1) b = static_cast<uint8_t>((b & 0xF0u) | (val & 0x0Fu));
                else       b = static_cast<uint8_t>((b & 0x0Fu) | ((val & 0x0Fu) << 4));
                return;
            }
            case 2: {
                uint8_t& b = hostRow[x >> 2];
                int shift = 6 - 2 * (x & 3);
                b = static_cast<uint8_t>((b & ~(0x03u << shift)) | ((val & 0x03u) << shift));
                return;
            }
            case 16:
                hostRow[x * 2 + 0] = static_cast<uint8_t>((val >> 8) & 0xFF);
                hostRow[x * 2 + 1] = static_cast<uint8_t>(val & 0xFF);
                return;
            case 32:
                hostRow[x * 4 + 0] = static_cast<uint8_t>((val >> 24) & 0xFF);
                hostRow[x * 4 + 1] = static_cast<uint8_t>((val >> 16) & 0xFF);
                hostRow[x * 4 + 2] = static_cast<uint8_t>((val >> 8) & 0xFF);
                hostRow[x * 4 + 3] = static_cast<uint8_t>(val & 0xFF);
                return;
            default: return;
        }
    }
    switch (pixelSize) {
        case 8: mem.write8(rowAddr + static_cast<uint32_t>(x), static_cast<uint8_t>(val)); return;
        case 1: {
            uint32_t a = rowAddr + static_cast<uint32_t>(x >> 3);
            uint8_t m = static_cast<uint8_t>(0x80u >> (x & 7));
            uint8_t b = mem.read8(a);
            if (val) b |= m; else b &= static_cast<uint8_t>(~m);
            mem.write8(a, b);
            return;
        }
        case 4: {
            uint32_t a = rowAddr + static_cast<uint32_t>(x >> 1);
            uint8_t b = mem.read8(a);
            if (x & 1) b = static_cast<uint8_t>((b & 0xF0u) | (val & 0x0Fu));
            else       b = static_cast<uint8_t>((b & 0x0Fu) | ((val & 0x0Fu) << 4));
            mem.write8(a, b);
            return;
        }
        case 2: {
            uint32_t a = rowAddr + static_cast<uint32_t>(x >> 2);
            int shift = 6 - 2 * (x & 3);
            uint8_t b = mem.read8(a);
            b = static_cast<uint8_t>((b & ~(0x03u << shift)) | ((val & 0x03u) << shift));
            mem.write8(a, b);
            return;
        }
        case 16: mem.write16(rowAddr + static_cast<uint32_t>(x * 2), static_cast<uint16_t>(val)); return;
        case 32: mem.write32(rowAddr + static_cast<uint32_t>(x * 4), val); return;
        default: return;
    }
}

} // namespace

// =========================================================================
// Standard Macintosh System CLUTs (Apple 1/2/4/8-bit + Grayscale)
// =========================================================================

void ColorQD::fillStandardMacCLUT(int depth, MacRGB16 outRGB[256], int& outCount) {
    if (depth == 1) {
        outCount = 2;
        outRGB[0] = {0xFFFF, 0xFFFF, 0xFFFF};
        outRGB[1] = {0x0000, 0x0000, 0x0000};
        return;
    }
    if (depth == 2) {
        outCount = 4;
        outRGB[0] = {0xFFFF, 0xFFFF, 0xFFFF};
        outRGB[1] = {0xAAAA, 0xAAAA, 0xAAAA};
        outRGB[2] = {0x5555, 0x5555, 0x5555};
        outRGB[3] = {0x0000, 0x0000, 0x0000};
        return;
    }
    if (depth == 4) {
        outCount = 16;
        static const MacRGB16 kMac16[16] = {
            {0xFFFF, 0xFFFF, 0xFFFF}, // 0  White
            {0xFC00, 0xF37D, 0x052F}, // 1  Yellow
            {0xFFFF, 0x648A, 0x028C}, // 2  Orange
            {0xDD6B, 0x08C2, 0x06A2}, // 3  Red
            {0xF2D7, 0x0856, 0x84EC}, // 4  Magenta
            {0x46E3, 0x0000, 0xA53E}, // 5  Purple
            {0x0000, 0x0000, 0xD400}, // 6  Blue
            {0x0241, 0xAB54, 0xEAFF}, // 7  Cyan
            {0x1F21, 0xB793, 0x1431}, // 8  Green
            {0x0000, 0x64AF, 0x11B0}, // 9  Dark Green
            {0x5600, 0x2C9D, 0x0524}, // 10 Brown
            {0x90D7, 0x7160, 0x3A34}, // 11 Tan
            {0xC000, 0xC000, 0xC000}, // 12 Light Gray
            {0x8000, 0x8000, 0x8000}, // 13 Medium Gray
            {0x4000, 0x4000, 0x4000}, // 14 Dark Gray
            {0x0000, 0x0000, 0x0000}, // 15 Black
        };
        for (int i = 0; i < 16; ++i) outRGB[i] = kMac16[i];
        return;
    }

    // Authentic Apple 256-color Mac System CLUT (ctID 8 / 72):
    // 0..214: 6x6x6 RGB cube (excluding 0,0,0)
    // 215..224: 10-step red ramp
    // 225..234: 10-step green ramp
    // 235..244: 10-step blue ramp
    // 245..254: 10-step gray ramp
    // 255: Black (0,0,0)
    outCount = 256;
    int idx = 0;
    for (int r = 5; r >= 0; --r) {
        for (int g = 5; g >= 0; --g) {
            for (int b = 5; b >= 0; --b) {
                if (r == 0 && g == 0 && b == 0) continue;
                outRGB[idx++] = {
                    static_cast<uint16_t>(r * 0x3333u),
                    static_cast<uint16_t>(g * 0x3333u),
                    static_cast<uint16_t>(b * 0x3333u)
                };
            }
        }
    }
    static const uint16_t kRamp[10] = {
        0xEEEE, 0xDDDD, 0xBBBB, 0xAAAA, 0x8888,
        0x7777, 0x5555, 0x4444, 0x2222, 0x1111
    };
    for (int i = 0; i < 10; ++i) outRGB[idx++] = {kRamp[i], 0, 0};
    for (int i = 0; i < 10; ++i) outRGB[idx++] = {0, kRamp[i], 0};
    for (int i = 0; i < 10; ++i) outRGB[idx++] = {0, 0, kRamp[i]};
    for (int i = 0; i < 10; ++i) outRGB[idx++] = {kRamp[i], kRamp[i], kRamp[i]};
    outRGB[255] = {0x0000, 0x0000, 0x0000};
}

void ColorQD::fillGrayscaleCLUT(int depth, MacRGB16 outRGB[256], int& outCount) {
    outCount = (depth == 1) ? 2 : (depth == 2 ? 4 : (depth == 4 ? 16 : 256));
    for (int i = 0; i < outCount; ++i) {
        uint16_t v = static_cast<uint16_t>(0xFFFFu - (static_cast<uint32_t>(i) * 0xFFFFu) / static_cast<uint32_t>(outCount - 1));
        outRGB[i] = {v, v, v};
    }
}

void ColorQD::buildInvTable444(const MacRGB16* colors, int count, uint8_t out444[4096]) {
    if (!colors || count <= 0) {
        std::memset(out444, 0, 4096);
        return;
    }
    int n = std::min(count, 256);
    int cr[256], cg[256], cb[256];
    for (int i = 0; i < n; ++i) {
        cr[i] = static_cast<int>(colors[i].r >> 8);
        cg[i] = static_cast<int>(colors[i].g >> 8);
        cb[i] = static_cast<int>(colors[i].b >> 8);
    }

    int dr2[256];
    int drg2[256];
    for (int r4 = 0; r4 < 16; ++r4) {
        int r = r4 * 17;
        for (int i = 0; i < n; ++i) {
            int d = r - cr[i];
            dr2[i] = d * d;
        }
        for (int g4 = 0; g4 < 16; ++g4) {
            int g = g4 * 17;
            for (int i = 0; i < n; ++i) {
                int d = g - cg[i];
                drg2[i] = dr2[i] + d * d;
            }
            int rowBase = (r4 << 8) | (g4 << 4);
            for (int b4 = 0; b4 < 16; ++b4) {
                int b = b4 * 17;
                int bestDist = 0x7FFFFFFF;
                uint8_t bestIdx = 0;
                for (int i = 0; i < n; ++i) {
                    int d = b - cb[i];
                    int dist = drg2[i] + d * d;
                    if (dist < bestDist) {
                        bestDist = dist;
                        bestIdx = static_cast<uint8_t>(i);
                        if (dist == 0) break;
                    }
                }
                out444[rowBase | b4] = bestIdx;
            }
        }
    }
}

// =========================================================================
// ColorQD Lifecycle
// =========================================================================

ColorQD::ColorQD(Memory& mem, QuickDraw& qd) : mem_(mem), qd_(qd) {
    reset();
}

void ColorQD::reset() {
    mainGDeviceHandle_ = 0;
    curGDeviceHandle_  = 0;
    mainPixMapHandle_  = 0;
    mainClutHandle_    = 0;
    mainITableHandle_  = 0;
    ctSeedCounter_     = 0x00000401u;
    lastQDErr_         = 0;
    activeClutSeed_    = 0;
    invTableValid_     = false;
    windowPalettes_.clear();
    activePaletteHandle_ = 0;
    clutCacheTick_ = 0;
    for (auto& e : clutCache_) e = ClutCacheEntry{};
    opColor_     = {0x8000, 0x8000, 0x8000};
    hiliteColor_ = {0x9999, 0xCCCC, 0xFFFF};
    picRecording_ = false;
    picHandle_ = 0u;
    picBuf_.clear();
    fillStandardMacCLUT(8, activeClut_.data(), activeClutCount_);
    buildInvTable444(activeClut_.data(), activeClutCount_, invTable444_.data());
    invTableValid_ = true;
}

uint8_t* ColorQD::resolveHostPtr(uint32_t addr, uint32_t byteLen) const {
    addr &= 0x00FFFFFFu;
    if (addr < RAM_SIZE && byteLen <= RAM_SIZE - addr) {
        return mem_.rawRam() + addr;
    }
    const uint32_t vramSz = mem_.vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr < COLOR_VRAM_BASE + vramSz &&
        byteLen <= (COLOR_VRAM_BASE + vramSz) - addr) {
        return mem_.vram() + (addr - COLOR_VRAM_BASE);
    }
    return nullptr;
}

uint32_t ColorQD::createRectRegion(const MacRect& r) {
    uint32_t h = mem_.newHandle(10, true);
    if (h) {
        uint32_t p = mem_.derefHandle(h);
        mem_.write16(p + 0, 10);
        mem_.writeRect(p + 2, r);
    }
    return h;
}

MacRect ColorQD::regionBBox(uint32_t rgnHandle) const {
    if (!rgnHandle) return {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return {0, 0, 0, 0};
    return mem_.readRect(p + 2);
}

// =========================================================================
// ColorTable Operations
// =========================================================================

uint32_t ColorQD::createColorTableFromRGB(const MacRGB16* colors, int count, uint16_t ctFlags) {
    count = std::clamp(count, 1, 256);
    uint32_t sz = 8u + static_cast<uint32_t>(count) * 8u;
    uint32_t h = mem_.newHandle(sz, true);
    if (!h) { lastQDErr_ = -108; return 0; }
    uint32_t p = mem_.derefHandle(h);
    mem_.write32(p + 0, nextCTSeed());
    mem_.write16(p + 4, ctFlags);
    mem_.write16(p + 6, static_cast<uint16_t>(count - 1));
    for (int i = 0; i < count; ++i) {
        uint32_t e = p + 8u + static_cast<uint32_t>(i) * 8u;
        MacRGB16 c = colors ? colors[i] : MacRGB16{0, 0, 0};
        mem_.write16(e + 0, static_cast<uint16_t>(i));
        mem_.write16(e + 2, c.r);
        mem_.write16(e + 4, c.g);
        mem_.write16(e + 6, c.b);
    }
    return h;
}

uint32_t ColorQD::getCTable(int16_t ctID) {
    // Try 'clut' resource first for custom IDs (or if present in app resources)
    if (resLoader_) {
        std::vector<uint8_t> raw;
        if (resLoader_(fourCCLocal("clut"), ctID, raw) && raw.size() >= 16) {
            uint32_t h = mem_.newHandle(static_cast<uint32_t>(raw.size()), false);
            if (h) {
                uint32_t p = mem_.derefHandle(h);
                mem_.writeBytes(p, raw.data(), static_cast<uint32_t>(raw.size()));
                mem_.write32(p + 0, nextCTSeed());
                return h;
            }
        }
    }

    MacRGB16 rgb[256];
    int count = 256;
    if (ctID == 33 || ctID == 34 || ctID == 36 || ctID == 40) {
        fillGrayscaleCLUT(ctID - 32, rgb, count);
    } else if (ctID == 65 || ctID == 66 || ctID == 68 || ctID == 72) {
        fillStandardMacCLUT(ctID - 64, rgb, count);
    } else if (ctID == 1 || ctID == 2 || ctID == 4 || ctID == 8) {
        fillStandardMacCLUT(ctID, rgb, count);
    } else {
        fillStandardMacCLUT(8, rgb, count);
    }
    return createColorTableFromRGB(rgb, count, 0);
}

void ColorQD::disposeCTable(uint32_t cTabH) {
    if (cTabH && cTabH != mainClutHandle_) {
        for (auto& e : clutCache_) {
            if (e.pmTable == cTabH) e.pmTable = 0;
        }
        mem_.disposeHandle(cTabH);
    }
}

bool ColorQD::readColorTable(uint32_t cTabH, MacRGB16 outRGB[256], int& outCount, uint32_t* outSeed) const {
    if (!cTabH) return false;
    uint32_t p = mem_.derefHandle(cTabH);
    if (!p) return false;
    uint32_t seed  = mem_.read32(p + 0);
    uint16_t flags = mem_.read16(p + 4);
    int16_t ctSize = static_cast<int16_t>(mem_.read16(p + 6));
    if (ctSize < 0) ctSize = 0;
    int n = std::min<int>(256, static_cast<int>(ctSize) + 1);
    if (outSeed) *outSeed = seed;

    // Pre-fill defaults in case of sparse PixMap CLUT
    int dummy = 256;
    fillStandardMacCLUT(8, outRGB, dummy);

    bool isDeviceTable = (flags & 0x8000u) != 0;
    bool allZeroVal = (n > 1);
    if (!isDeviceTable && allZeroVal) {
        for (int i = 0; i < n; ++i) {
            if (mem_.read16(p + 8u + static_cast<uint32_t>(i) * 8u) != 0) {
                allZeroVal = false;
                break;
            }
        }
    }

    int maxIdx = n - 1;
    for (int i = 0; i < n; ++i) {
        uint32_t e = p + 8u + static_cast<uint32_t>(i) * 8u;
        uint16_t val = mem_.read16(e + 0);
        MacRGB16 c{mem_.read16(e + 2), mem_.read16(e + 4), mem_.read16(e + 6)};
        int slot = (isDeviceTable || allZeroVal) ? i : static_cast<int>(val);
        if (slot >= 0 && slot < 256) {
            outRGB[slot] = c;
            if (slot > maxIdx) maxIdx = slot;
        }
    }
    outCount = std::max(n, maxIdx + 1);
    return true;
}

// =========================================================================
// Main GDevice & Depth Management
// =========================================================================

void ColorQD::initMainDevice(int width, int height, int depth) {
    if (depth != 1 && depth != 2 && depth != 4 && depth != 8) depth = 8;
    mem_.setDisplayMode(width, height, depth);
    qd_.syncResolution();

    MacRGB16 sysClut[256];
    int clutCount = 256;
    fillStandardMacCLUT(depth, sysClut, clutCount);

    if (mainClutHandle_) mem_.disposeHandle(mainClutHandle_);
    mainClutHandle_ = createColorTableFromRGB(sysClut, clutCount, 0x8000u); // Device CLUT flag

    if (mainITableHandle_) mem_.disposeHandle(mainITableHandle_);
    mainITableHandle_ = mem_.newHandle(6u + 4096u, true);

    if (mainPixMapHandle_) mem_.disposeHandle(mainPixMapHandle_);
    mainPixMapHandle_ = mem_.newHandle(50, true);
    if (mainPixMapHandle_) {
        uint32_t pm = mem_.derefHandle(mainPixMapHandle_);
        uint32_t base = (depth == 8) ? COLOR_VRAM_BASE : mem_.activeScreenBase();
        int rb = (depth == 8) ? mem_.activeScreenRowBytes()
                              : (((width * depth + 15) / 16) * 2);
        mem_.write32(pm + 0, base);                                   // baseAddr
        mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu))); // rowBytes
        mem_.writeRect(pm + 6, {0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}); // bounds
        mem_.write16(pm + 14, 0);                                     // pmVersion
        mem_.write16(pm + 16, 0);                                     // packType
        mem_.write32(pm + 18, 0);                                     // packSize
        mem_.write32(pm + 22, 0x00480000u);                           // hRes (72 dpi Fixed)
        mem_.write32(pm + 26, 0x00480000u);                           // vRes (72 dpi Fixed)
        mem_.write16(pm + 30, 0);                                     // pixelType (0 = chunky indexed)
        mem_.write16(pm + 32, static_cast<uint16_t>(depth));          // pixelSize
        mem_.write16(pm + 34, 1);                                     // cmpCount
        mem_.write16(pm + 36, static_cast<uint16_t>(depth));          // cmpSize
        mem_.write32(pm + 38, 0);                                     // planeBytes
        mem_.write32(pm + 42, mainClutHandle_);                       // pmTable
        mem_.write32(pm + 46, 0);                                     // pmReserved
    }

    if (mainGDeviceHandle_) mem_.disposeHandle(mainGDeviceHandle_);
    mainGDeviceHandle_ = mem_.newHandle(62, true);
    if (mainGDeviceHandle_) {
        uint32_t gd = mem_.derefHandle(mainGDeviceHandle_);
        int32_t gdMode = (depth == 8) ? 0x83 : (depth == 4 ? 0x82 : (depth == 2 ? 0x81 : 0x80));
        uint16_t gdFlags = (depth > 1 || qd_.colorMode()) ? 0xB801u : 0xB800u;
        mem_.write16(gd + 0, static_cast<uint16_t>(-50));             // gdRefNum
        mem_.write16(gd + 2, 0);                                      // gdID
        mem_.write16(gd + 4, 0);                                      // gdType (clutType)
        mem_.write32(gd + 6, mainITableHandle_);                      // gdITable
        mem_.write16(gd + 10, 4);                                     // gdResPref
        mem_.write32(gd + 12, 0);                                     // gdSearchProc
        mem_.write32(gd + 16, 0);                                     // gdCompProc
        mem_.write16(gd + 20, gdFlags);                               // gdFlags (exact Mac offset +20!)
        mem_.write32(gd + 22, mainPixMapHandle_);                     // gdPMap
        mem_.write32(gd + 26, 0);                                     // gdRefCon
        mem_.write32(gd + 30, 0);                                     // gdNextGD
        mem_.writeRect(gd + 34, {0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}); // gdRect
        mem_.write32(gd + 42, static_cast<uint32_t>(gdMode));         // gdMode
    }
    curGDeviceHandle_ = mainGDeviceHandle_;

    // Update Classic Macintosh low-memory GDevice globals so 68k apps reading
    // LMGetMainDevice ($08A4), LMGetDeviceList ($08A8), LMGetTheGDevice ($0CC8)
    // directly without traps see valid handles!
    mem_.write32(0x08A4, mainGDeviceHandle_); // MainDevice
    mem_.write32(0x08A8, mainGDeviceHandle_); // DeviceList
    mem_.write32(0x0CC8, curGDeviceHandle_);  // TheGDevice

    syncClutToMemory(true);
    ensureActiveInvTable();
}

void ColorQD::setGDevice(uint32_t gdH) {
    curGDeviceHandle_ = gdH ? (gdH & 0x00FFFFFFu) : mainGDeviceHandle_;
    mem_.write32(0x0CC8, curGDeviceHandle_); // TheGDevice
    activeClutSeed_ = 0; // Force lazy re-sync on next Color2Index if switching GDevice
}

bool ColorQD::testDeviceAttribute(uint32_t gdH, int16_t attr) const {
    if (!gdH) gdH = mainGDeviceHandle_;
    if (gdH) {
        uint32_t gd = mem_.derefHandle(gdH);
        if (gd) {
            uint16_t flags = mem_.read16(gd + 20);
            if (attr >= 0 && attr < 16) {
                return (flags & (1u << attr)) != 0;
            }
        }
    }
    return (attr == 0 && qd_.colorMode()) || attr == 11 || attr == 12 || attr == 13 || attr == 15;
}

void ColorQD::setDeviceAttribute(uint32_t gdH, int16_t attr, bool value) {
    if (!gdH) gdH = mainGDeviceHandle_;
    if (!gdH || attr < 0 || attr >= 16) return;
    uint32_t gd = mem_.derefHandle(gdH);
    if (!gd) return;
    uint16_t flags = mem_.read16(gd + 20);
    if (value) flags |= static_cast<uint16_t>(1u << attr);
    else       flags &= static_cast<uint16_t>(~(1u << attr));
    mem_.write16(gd + 20, flags);
}

uint32_t ColorQD::newGDevice(int16_t refNum, int32_t mode) {
    uint32_t gdH = mem_.newHandle(62, true);
    if (gdH) initGDevice(refNum, mode, gdH);
    return gdH;
}

void ColorQD::initGDevice(int16_t refNum, int32_t mode, uint32_t gdH) {
    if (!gdH) return;
    uint32_t gd = mem_.derefHandle(gdH);
    if (!gd) return;
    mem_.write16(gd + 0, static_cast<uint16_t>(refNum));
    mem_.write16(gd + 4, 0); // clutType
    mem_.write16(gd + 10, 4);
    mem_.write16(gd + 20, 0x0001u); // gdDevType = color
    mem_.write32(gd + 42, static_cast<uint32_t>(mode));
    if (mem_.read32(gd + 22) == 0) {
        uint32_t pmH = newPixMap();
        mem_.write32(gd + 22, pmH);
    }
    if (mem_.read32(gd + 6) == 0) {
        mem_.write32(gd + 6, mem_.newHandle(6u + 4096u, true));
    }
}

void ColorQD::disposeGDevice(uint32_t gdH) {
    gdH &= 0x00FFFFFFu;
    if (!gdH || gdH == mainGDeviceHandle_) return;
    if (curGDeviceHandle_ == gdH) curGDeviceHandle_ = mainGDeviceHandle_;
    mem_.disposeHandle(gdH);
}

int16_t ColorQD::hasDepth(uint32_t gdH, int16_t newDepth, int16_t whichFlags, int16_t flags) const {
    (void)gdH; (void)whichFlags; (void)flags;
    // Accept either explicit bit depth (1,2,4,8) or Mac mode ID (0x80..0x83)
    if (newDepth == 1 || newDepth == 0x80) return 0x80;
    if (newDepth == 2 || newDepth == 0x81) return 0x81;
    if (newDepth == 4 || newDepth == 0x82) return 0x82;
    if (newDepth == 8 || newDepth == 0x83) return 0x83;
    return 0; // Unsupported depth (e.g., 16/32-bit -> returns 0 so 256-color games pick 8-bit!)
}

int16_t ColorQD::setDepth(uint32_t gdH, int16_t newDepth, int16_t whichFlags, int16_t flags) {
    int depth = newDepth;
    if (depth == 0x80) depth = 1;
    else if (depth == 0x81) depth = 2;
    else if (depth == 0x82) depth = 4;
    else if (depth == 0x83) depth = 8;
    if (depth != 1 && depth != 2 && depth != 4 && depth != 8) return -147; // cDepthErr

    if (!gdH) gdH = mainGDeviceHandle_;
    bool isColor = true;
    if (whichFlags & 1) isColor = (flags & 1) != 0;

    int w = static_cast<int>(mem_.screenWidth());
    int h = static_cast<int>(mem_.screenHeight());
    if (depth == 8 && w < 640) {
        w = 640; h = 480;
    }

    // Keep COLOR_VRAM_BASE backing for 8-bit mode; update GDevice & PixMap in place
    mem_.setDisplayMode(w, h, depth == 8 ? 8 : (depth > 1 ? 8 : 1));
    if (gdH) {
        uint32_t gd = mem_.derefHandle(gdH);
        if (gd) {
            int32_t gdMode = (depth == 8) ? 0x83 : (depth == 4 ? 0x82 : (depth == 2 ? 0x81 : 0x80));
            uint16_t gdFlags = mem_.read16(gd + 20);
            if (isColor) gdFlags |= 0x0001u; else gdFlags &= static_cast<uint16_t>(~0x0001u);
            mem_.write16(gd + 20, gdFlags);
            mem_.write32(gd + 42, static_cast<uint32_t>(gdMode));
            mem_.writeRect(gd + 34, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});

            uint32_t pmH = mem_.read32(gd + 22);
            if (pmH) {
                uint32_t pm = mem_.derefHandle(pmH);
                if (pm) {
                    int rb = (depth == 8) ? mem_.activeScreenRowBytes()
                                          : (((w * depth + 15) / 16) * 2);
                    mem_.write32(pm + 0, (depth == 8) ? COLOR_VRAM_BASE : mem_.screenBase());
                    mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
                    mem_.writeRect(pm + 6, {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
                    mem_.write16(pm + 32, static_cast<uint16_t>(depth));
                    mem_.write16(pm + 36, static_cast<uint16_t>(depth));
                }
            }
        }
    }

    MacRGB16 rgb[256];
    int cnt = 256;
    if (isColor) fillStandardMacCLUT(depth, rgb, cnt);
    else         fillGrayscaleCLUT(depth, rgb, cnt);

    if (mainClutHandle_) {
        uint32_t sz = 8u + static_cast<uint32_t>(cnt) * 8u;
        if (mem_.setHandleSize(mainClutHandle_, sz)) {
            uint32_t p = mem_.derefHandle(mainClutHandle_);
            mem_.write32(p + 0, nextCTSeed());
            mem_.write16(p + 4, 0x8000u);
            mem_.write16(p + 6, static_cast<uint16_t>(cnt - 1));
            for (int i = 0; i < cnt; ++i) {
                uint32_t e = p + 8u + static_cast<uint32_t>(i) * 8u;
                mem_.write16(e + 0, static_cast<uint16_t>(i));
                mem_.write16(e + 2, rgb[i].r);
                mem_.write16(e + 4, rgb[i].g);
                mem_.write16(e + 6, rgb[i].b);
            }
        }
    }
    syncClutToMemory(true);
    return 0; // noErr
}

void ColorQD::restoreDeviceClut(uint32_t gdH) {
    if (!gdH) gdH = mainGDeviceHandle_;
    MacRGB16 rgb[256];
    int cnt = 256;
    fillStandardMacCLUT(8, rgb, cnt);
    uint32_t cTabH = mainClutHandle_;
    if (gdH) {
        uint32_t gd = mem_.derefHandle(gdH);
        if (gd) {
            uint32_t pmH = mem_.read32(gd + 22);
            if (pmH) {
                uint32_t pm = mem_.derefHandle(pmH);
                if (pm && mem_.read32(pm + 42)) cTabH = mem_.read32(pm + 42);
            }
        }
    }
    if (cTabH && mem_.setHandleSize(cTabH, 8u + 256u * 8u)) {
        uint32_t p = mem_.derefHandle(cTabH);
        mem_.write32(p + 0, nextCTSeed());
        mem_.write16(p + 4, 0x8000u);
        mem_.write16(p + 6, 255);
        for (int i = 0; i < 256; ++i) {
            uint32_t e = p + 8u + static_cast<uint32_t>(i) * 8u;
            mem_.write16(e + 0, static_cast<uint16_t>(i));
            mem_.write16(e + 2, rgb[i].r);
            mem_.write16(e + 4, rgb[i].g);
            mem_.write16(e + 6, rgb[i].b);
        }
    }
    syncClutToMemory(true);
    ensureActiveInvTable();
}

// =========================================================================
// Color Manager (ITable / Color2Index / Index2Color / SetEntries)
// =========================================================================

void ColorQD::pushActiveClutToMemory() {
    uint32_t rgba[256];
    for (int i = 0; i < 256; ++i) {
        if (i < activeClutCount_) rgba[i] = packRGBA16(activeClut_[i]);
        else                      rgba[i] = packRGBA(0, 0, 0);
    }
    mem_.setClutRGBA(rgba);
    mem_.markVramDirty();
}

void ColorQD::updateGDITableInRam() {
    uint32_t gdH = currentGDevice();
    if (!gdH) return;
    uint32_t gd = mem_.derefHandle(gdH);
    if (!gd) return;
    uint32_t itH = mem_.read32(gd + 6);
    if (!itH) return;
    if (mem_.getHandleSize(itH) < 6u + 4096u) {
        if (!mem_.setHandleSize(itH, 6u + 4096u)) return;
    }
    uint32_t p = mem_.derefHandle(itH);
    if (!p) return;
    mem_.write32(p + 0, activeClutSeed_);
    mem_.write16(p + 4, 4); // 4-bit resolution (4096 entries)
    mem_.writeBytes(p + 6, invTable444_.data(), 4096);
}

void ColorQD::syncClutToMemory(bool force) {
    uint32_t gdH = currentGDevice();
    uint32_t cTabH = mainClutHandle_;
    if (gdH) {
        uint32_t gd = mem_.derefHandle(gdH);
        if (gd) {
            uint32_t pmH = mem_.read32(gd + 22);
            if (pmH) {
                uint32_t pm = mem_.derefHandle(pmH);
                if (pm && mem_.read32(pm + 42)) cTabH = mem_.read32(pm + 42);
            }
        }
    }
    if (!cTabH) {
        if (force) pushActiveClutToMemory();
        return;
    }
    uint32_t p = mem_.derefHandle(cTabH);
    if (!p) return;
    uint32_t seed = mem_.read32(p + 0);
    if (!force && seed == activeClutSeed_ && activeClutSeed_ != 0) return;

    readColorTable(cTabH, activeClut_.data(), activeClutCount_, &activeClutSeed_);
    invTableValid_ = false; // Built lazily only when Color2Index or CLUT-remapping CopyBits needs it!
    if (gdH == mainGDeviceHandle_ || cTabH == mainClutHandle_) {
        pushActiveClutToMemory();
    }
}

void ColorQD::ensureActiveClutSynced() {
    syncClutToMemory(false);
}

void ColorQD::ensureActiveInvTable() {
    ensureActiveClutSynced();
    if (!invTableValid_) {
        buildInvTable444(activeClut_.data(), activeClutCount_, invTable444_.data());
        invTableValid_ = true;
        updateGDITableInRam();
    }
}

bool ColorQD::resolveCachedColorTable(uint32_t cTabH, bool needInv,
                                      const MacRGB16*& outClut, int& outCount,
                                      const uint8_t*& outInv444, uint32_t* outSeed) {
    if (!cTabH || cTabH == mainClutHandle_) {
        ensureActiveClutSynced();
        if (needInv) ensureActiveInvTable();
        outClut   = activeClut_.data();
        outCount  = activeClutCount_;
        outInv444 = invTable444_.data();
        if (outSeed) *outSeed = activeClutSeed_;
        return true;
    }

    uint32_t p = mem_.derefHandle(cTabH);
    if (!p) return false;

    uint32_t seed = mem_.read32(p + 0);
    if (seed != 0 && seed == activeClutSeed_) {
        ensureActiveClutSynced();
        if (needInv) ensureActiveInvTable();
        outClut   = activeClut_.data();
        outCount  = activeClutCount_;
        outInv444 = invTable444_.data();
        if (outSeed) *outSeed = seed;
        return true;
    }

    // For seed==0 tables (apps that didn't assign a ctSeed), hash the raw bytes so mutations never alias
    uint64_t hash = 0;
    if (seed == 0) {
        int16_t ctSize = static_cast<int16_t>(mem_.read16(p + 6));
        int n = std::clamp<int>(static_cast<int>(ctSize) + 1, 1, 256);
        uint32_t byteLen = 8u + static_cast<uint32_t>(n) * 8u;
        const uint8_t* raw = resolveHostPtr(p, byteLen);
        uint64_t h = 14695981039346656037ULL;
        if (raw) {
            for (uint32_t i = 0; i < byteLen; ++i) {
                h ^= raw[i];
                h *= 1099511628211ULL;
            }
        } else {
            for (uint32_t i = 0; i < byteLen; ++i) {
                h ^= mem_.read8(p + i);
                h *= 1099511628211ULL;
            }
        }
        hash = h ? h : 1ULL;
    }

    uint64_t tick = ++clutCacheTick_;
    size_t hitIdx = kClutCacheSize;
    size_t lruIdx = 0;
    uint64_t lruTick = UINT64_MAX;
    for (size_t i = 0; i < kClutCacheSize; ++i) {
        const auto& e = clutCache_[i];
        if (e.pmTable == cTabH && e.seed == seed && (seed != 0 || e.hash == hash)) {
            hitIdx = i;
            break;
        }
        if (e.pmTable == 0 || e.lastUse < lruTick) {
            lruTick = (e.pmTable == 0) ? 0 : e.lastUse;
            lruIdx = i;
        }
    }

    ClutCacheEntry* entry = nullptr;
    if (hitIdx < kClutCacheSize) {
        entry = &clutCache_[hitIdx];
    } else {
        entry = &clutCache_[lruIdx];
        uint32_t parsedSeed = 0;
        if (!readColorTable(cTabH, entry->clut.data(), entry->count, &parsedSeed)) {
            entry->pmTable = 0;
            return false;
        }
        entry->pmTable  = cTabH;
        entry->seed     = parsedSeed;
        entry->hash     = hash;
        entry->invValid = false;
    }
    entry->lastUse = tick;
    if (needInv && !entry->invValid) {
        buildInvTable444(entry->clut.data(), entry->count, entry->inv444.data());
        entry->invValid = true;
    }

    outClut   = entry->clut.data();
    outCount  = entry->count;
    outInv444 = entry->inv444.data();
    if (outSeed) *outSeed = entry->seed;
    return true;
}

void ColorQD::makeITable(uint32_t cTabH, uint32_t iTabH, int16_t res) {
    if (!cTabH || !iTabH) return;
    MacRGB16 clut[256];
    int count = 256;
    uint32_t seed = 0;
    if (!readColorTable(cTabH, clut, count, &seed)) return;

    int rBits = std::clamp<int>(res, 3, 5);
    if (rBits == 4) {
        uint8_t tbl[4096];
        buildInvTable444(clut, count, tbl);
        if (mem_.setHandleSize(iTabH, 6u + 4096u)) {
            uint32_t p = mem_.derefHandle(iTabH);
            mem_.write32(p + 0, seed);
            mem_.write16(p + 4, 4);
            mem_.writeBytes(p + 6, tbl, 4096);
        }
    } else {
        int dim = 1 << rBits;
        uint32_t total = static_cast<uint32_t>(dim * dim * dim);
        if (!mem_.setHandleSize(iTabH, 6u + total)) return;
        uint32_t p = mem_.derefHandle(iTabH);
        mem_.write32(p + 0, seed);
        mem_.write16(p + 4, static_cast<uint16_t>(rBits));
        std::vector<uint8_t> tbl(total);
        int cr[256], cg[256], cb[256];
        for (int i = 0; i < count; ++i) {
            cr[i] = clut[i].r >> 8; cg[i] = clut[i].g >> 8; cb[i] = clut[i].b >> 8;
        }
        int scale = 255 / (dim - 1);
        for (int r = 0; r < dim; ++r) {
            int rv = r * scale;
            for (int g = 0; g < dim; ++g) {
                int gv = g * scale;
                for (int b = 0; b < dim; ++b) {
                    int bv = b * scale;
                    int bestD = 0x7FFFFFFF;
                    uint8_t bestI = 0;
                    for (int i = 0; i < count; ++i) {
                        int dr = rv - cr[i], dg = gv - cg[i], db = bv - cb[i];
                        int d = dr * dr + dg * dg + db * db;
                        if (d < bestD) { bestD = d; bestI = static_cast<uint8_t>(i); if (d == 0) break; }
                    }
                    tbl[static_cast<size_t>((r << (2 * rBits)) | (g << rBits) | b)] = bestI;
                }
            }
        }
        mem_.writeBytes(p + 6, tbl.data(), total);
    }
    lastQDErr_ = 0;
}

uint32_t ColorQD::color2Index(MacRGB16 rgb) {
    ensureActiveInvTable();
    return lookupInvTable444(invTable444_.data(), rgb);
}

MacRGB16 ColorQD::index2Color(uint32_t index) {
    ensureActiveClutSynced();
    if (index < static_cast<uint32_t>(activeClutCount_)) {
        return activeClut_[index];
    }
    return {0, 0, 0};
}

bool ColorQD::realColor(MacRGB16 rgb) {
    uint32_t idx = color2Index(rgb);
    MacRGB16 got = activeClut_[idx];
    return (got.r >> 12) == (rgb.r >> 12) &&
           (got.g >> 12) == (rgb.g >> 12) &&
           (got.b >> 12) == (rgb.b >> 12);
}

void ColorQD::invertColor(MacRGB16& rgb) {
    rgb.r = static_cast<uint16_t>(0xFFFFu - rgb.r);
    rgb.g = static_cast<uint16_t>(0xFFFFu - rgb.g);
    rgb.b = static_cast<uint16_t>(0xFFFFu - rgb.b);
}

void ColorQD::setEntries(int16_t start, int16_t count, uint32_t aTablePtr) {
    if (!aTablePtr || count < 0) return;
    uint32_t gdH = currentGDevice();
    uint32_t cTabH = mainClutHandle_;
    if (gdH) {
        uint32_t gd = mem_.derefHandle(gdH);
        if (gd) {
            uint32_t pmH = mem_.read32(gd + 22);
            if (pmH) {
                uint32_t pm = mem_.derefHandle(pmH);
                if (pm && mem_.read32(pm + 42)) cTabH = mem_.read32(pm + 42);
            }
        }
    }
    if (!cTabH) return;
    uint32_t cp = mem_.derefHandle(cTabH);
    if (!cp) return;
    int ctMax = static_cast<int>(static_cast<int16_t>(mem_.read16(cp + 6))) + 1;
    if (ctMax <= 0) return;

    int n = static_cast<int>(count) + 1;
    for (int i = 0; i < n; ++i) {
        uint32_t src = aTablePtr + static_cast<uint32_t>(i) * 8u;
        int16_t specVal = static_cast<int16_t>(mem_.read16(src + 0));
        uint16_t r = mem_.read16(src + 2);
        uint16_t g = mem_.read16(src + 4);
        uint16_t b = mem_.read16(src + 6);
        int dstSlot = (start >= 0) ? (start + i) : specVal;
        if (dstSlot >= 0 && dstSlot < ctMax) {
            uint32_t dst = cp + 8u + static_cast<uint32_t>(dstSlot) * 8u;
            mem_.write16(dst + 0, static_cast<uint16_t>(dstSlot));
            mem_.write16(dst + 2, r);
            mem_.write16(dst + 4, g);
            mem_.write16(dst + 6, b);
        }
    }
    mem_.write32(cp + 0, nextCTSeed());
    syncClutToMemory(true);
    lastQDErr_ = 0;
}

void ColorQD::setHardwareDacEntries(int16_t start, int16_t count, uint32_t aTablePtr) {
    // Video driver cscSetEntries / cscDirectSetEntries updates only the hardware RAMDAC
    // without clobbering the GDevice's logical ColorTable (so DrawPicture / Color2Index
    // during fade-to-black -> draw -> fade-in still quantizes against the real palette).
    if (!aTablePtr || count < 0) return;
    uint32_t rgba[256];
    std::memcpy(rgba, mem_.clutRGBA(), sizeof(rgba));
    int n = static_cast<int>(count) + 1;
    for (int i = 0; i < n; ++i) {
        uint32_t src = aTablePtr + static_cast<uint32_t>(i) * 8u;
        int16_t specVal = static_cast<int16_t>(mem_.read16(src + 0));
        uint16_t r = mem_.read16(src + 2);
        uint16_t g = mem_.read16(src + 4);
        uint16_t b = mem_.read16(src + 6);
        int dstSlot = (start >= 0) ? (start + i) : specVal;
        if (dstSlot >= 0 && dstSlot < 256) {
            rgba[dstSlot] = packRGBA(static_cast<uint8_t>(r >> 8),
                                     static_cast<uint8_t>(g >> 8),
                                     static_cast<uint8_t>(b >> 8));
        }
    }
    mem_.setClutRGBA(rgba);
    mem_.markVramDirty();
    lastQDErr_ = 0;
}

void ColorQD::saveEntries(uint32_t srcTableH, uint32_t resultTableH, uint32_t selectionPtr) {
    if (!resultTableH) return;
    if (!srcTableH) srcTableH = mainClutHandle_;
    if (!srcTableH) return;
    uint32_t sp = mem_.derefHandle(srcTableH);
    uint32_t dp = mem_.derefHandle(resultTableH);
    if (!sp || !dp) return;
    int srcCount = static_cast<int>(static_cast<int16_t>(mem_.read16(sp + 6))) + 1;
    int dstCount = static_cast<int>(static_cast<int16_t>(mem_.read16(dp + 6))) + 1;
    int n = std::min(srcCount, dstCount);
    for (int i = 0; i < n; ++i) {
        uint32_t se = sp + 8u + static_cast<uint32_t>(i) * 8u;
        uint32_t de = dp + 8u + static_cast<uint32_t>(i) * 8u;
        mem_.write16(de + 0, static_cast<uint16_t>(i));
        mem_.write16(de + 2, mem_.read16(se + 2));
        mem_.write16(de + 4, mem_.read16(se + 4));
        mem_.write16(de + 6, mem_.read16(se + 6));
    }
    (void)selectionPtr;
    lastQDErr_ = 0;
}

void ColorQD::restoreEntries(uint32_t srcTableH, uint32_t dstTableH, uint32_t selectionPtr) {
    if (!srcTableH) return;
    if (!dstTableH) dstTableH = mainClutHandle_;
    if (!dstTableH) return;
    uint32_t sp = mem_.derefHandle(srcTableH);
    uint32_t dp = mem_.derefHandle(dstTableH);
    if (!sp || !dp) return;
    int srcCount = static_cast<int>(static_cast<int16_t>(mem_.read16(sp + 6))) + 1;
    int dstCount = static_cast<int>(static_cast<int16_t>(mem_.read16(dp + 6))) + 1;
    int n = std::min(srcCount, dstCount);
    for (int i = 0; i < n; ++i) {
        uint32_t se = sp + 8u + static_cast<uint32_t>(i) * 8u;
        uint32_t de = dp + 8u + static_cast<uint32_t>(i) * 8u;
        mem_.write16(de + 2, mem_.read16(se + 2));
        mem_.write16(de + 4, mem_.read16(se + 4));
        mem_.write16(de + 6, mem_.read16(se + 6));
    }
    mem_.write32(dp + 0, nextCTSeed());
    if (dstTableH == mainClutHandle_) syncClutToMemory(true);
    (void)selectionPtr;
    lastQDErr_ = 0;
}

// =========================================================================
// CGrafPort / PixMap / PixPat Lifecycle & Sync
// =========================================================================

bool ColorQD::isColorPort(uint32_t portPtr) const {
    if (!portPtr) return false;
    return (mem_.read16(portPtr + 6) & 0xC000u) == 0xC000u;
}

uint32_t ColorQD::newPixMap() {
    uint32_t h = mem_.newHandle(50, true);
    if (!h) { lastQDErr_ = -108; return 0; }
    if (mainPixMapHandle_) {
        copyPixMap(mainPixMapHandle_, h);
    } else {
        uint32_t pm = mem_.derefHandle(h);
        int w = static_cast<int>(mem_.screenWidth());
        int sh = static_cast<int>(mem_.screenHeight());
        mem_.write32(pm + 0, mem_.activeScreenBase());
        mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (mem_.activeScreenRowBytes() & 0x3FFFu)));
        mem_.writeRect(pm + 6, {0, 0, static_cast<int16_t>(sh), static_cast<int16_t>(w)});
        mem_.write32(pm + 22, 0x00480000u);
        mem_.write32(pm + 26, 0x00480000u);
        mem_.write16(pm + 30, 0);
        mem_.write16(pm + 32, static_cast<uint16_t>(mem_.indexedColorMode() ? 8 : 1));
        mem_.write16(pm + 34, 1);
        mem_.write16(pm + 36, static_cast<uint16_t>(mem_.indexedColorMode() ? 8 : 1));
        mem_.write32(pm + 42, mainClutHandle_);
    }
    return h;
}

void ColorQD::disposePixMap(uint32_t pmH) {
    pmH &= 0x00FFFFFFu;
    if (!pmH || pmH == mainPixMapHandle_) return;
    mem_.disposeHandle(pmH);
}

void ColorQD::copyPixMap(uint32_t srcPMH, uint32_t dstPMH) {
    uint32_t sp = mem_.derefHandle(srcPMH);
    uint32_t dp = mem_.derefHandle(dstPMH);
    if (sp && dp) mem_.blockMove(sp, dp, 50);
}

uint32_t ColorQD::newPixPat() {
    uint32_t h = mem_.newHandle(28, true);
    if (h) {
        uint32_t p = mem_.derefHandle(h);
        mem_.write16(p + 0, 0); // patType = old 1-bit pattern
        mem_.writeBytes(p + 20, QuickDraw::PAT_BLACK.data(), 8);
    }
    return h;
}

uint32_t ColorQD::instantiatePixPatResource(uint32_t resH) {
    if (!resH) return newPixPat();
    uint32_t rp = mem_.derefHandle(resH);
    uint32_t rsz = mem_.getHandleSize(resH);
    if (!rp || rsz < 28u) return newPixPat();

    // A 'ppat' resource stores self-relative byte offsets for patMap, patData, and pmTable.
    uint16_t patType = mem_.read16(rp + 0u);
    uint32_t outH = mem_.newHandle(28u, true);
    if (!outH) return 0u;
    uint32_t op = mem_.derefHandle(outH);
    mem_.write16(op + 0u, patType);
    uint8_t pat1[8];
    mem_.readBytes(rp + 20u, pat1, 8u);
    mem_.writeBytes(op + 20u, pat1, 8u);
    if (patType == 0u) return outH;

    uint32_t pmOff = mem_.read32(rp + 2u);
    uint32_t dataOff = mem_.read32(rp + 6u);
    if (pmOff < 28u || pmOff + 50u > rsz) {
        mem_.write16(op + 0u, 0u);
        return outH;
    }

    uint32_t pmH = mem_.newHandle(50u, true);
    if (!pmH) { mem_.write16(op + 0u, 0u); return outH; }
    uint32_t pmDst = mem_.derefHandle(pmH);
    uint8_t pmBytes[50];
    mem_.readBytes(rp + pmOff, pmBytes, 50u);
    mem_.writeBytes(pmDst, pmBytes, 50u);
    mem_.write32(op + 2u, pmH);

    // Copy ColorTable (if present and within resource bounds)
    uint32_t ctOff = mem_.read32(pmDst + 42u);
    mem_.write32(pmDst + 42u, 0u);
    if (ctOff >= 28u && ctOff + 8u <= rsz) {
        uint16_t ctSize = mem_.read16(rp + ctOff + 6u);
        uint32_t ctBytes = 8u + static_cast<uint32_t>(ctSize + 1u) * 8u;
        if (ctOff + ctBytes <= rsz && ctBytes <= 8u + 256u * 8u) {
            uint32_t ctH = mem_.newHandle(ctBytes, true);
            if (ctH) {
                uint32_t ctDst = mem_.derefHandle(ctH);
                std::vector<uint8_t> buf(ctBytes);
                mem_.readBytes(rp + ctOff, buf.data(), ctBytes);
                mem_.writeBytes(ctDst, buf.data(), ctBytes);
                mem_.write32(ctDst + 0u, nextCTSeed());
                mem_.write32(pmDst + 42u, ctH);
            }
        }
    }

    // Copy pixel pattern data for indexed/direct patterns (patType == 1)
    if (patType == 1u) {
        int rb = static_cast<int>(mem_.read16(pmDst + 4u) & 0x3FFFu);
        MacRect b = mem_.readRect(pmDst + 6u);
        int h = b.height();
        if (rb > 0 && h > 0) {
            uint64_t dataBytes = static_cast<uint64_t>(rb) * static_cast<uint64_t>(h);
            if (dataOff >= 28u && dataOff + dataBytes <= rsz && dataBytes <= 1024u * 1024u) {
                uint32_t dH = mem_.newHandle(static_cast<uint32_t>(dataBytes), true);
                if (dH) {
                    std::vector<uint8_t> buf(static_cast<size_t>(dataBytes));
                    mem_.readBytes(rp + dataOff, buf.data(), static_cast<uint32_t>(dataBytes));
                    mem_.writeBytes(mem_.derefHandle(dH), buf.data(), static_cast<uint32_t>(dataBytes));
                    mem_.write32(op + 6u, dH);
                }
            }
        }
    }
    return outH;
}

void ColorQD::disposePixPat(uint32_t ppH) {
    if (ppH) mem_.disposeHandle(ppH);
}

void ColorQD::makeRGBPat(uint32_t ppH, MacRGB16 rgb) {
    if (!ppH) return;
    uint32_t p = mem_.derefHandle(ppH);
    if (!p) return;
    mem_.write16(p + 0, 2); // RGB dither PixPat
    uint32_t pmH = mem_.read32(p + 2);
    if (!pmH) {
        pmH = newPixMap();
        mem_.write32(p + 2, pmH);
    }
    if (pmH) {
        uint32_t cTabH = createColorTableFromRGB(&rgb, 1, 0);
        mem_.write32(mem_.derefHandle(pmH) + 42, cTabH);
    }
    mem_.writeBytes(p + 20, QuickDraw::PAT_BLACK.data(), 8);
}

void ColorQD::penPixPat(uint32_t portPtr, uint32_t ppH) {
    if (!portPtr || !isColorPort(portPtr)) return;
    mem_.write32(portPtr + 58, ppH);
    if (ppH) {
        uint32_t p = mem_.derefHandle(ppH);
        if (p) mem_.readBytes(p + 20, qd_.state().penPat.data(), 8);
    }
}

void ColorQD::backPixPat(uint32_t portPtr, uint32_t ppH) {
    if (!portPtr || !isColorPort(portPtr)) return;
    mem_.write32(portPtr + 32, ppH);
    if (ppH) {
        uint32_t p = mem_.derefHandle(ppH);
        if (p) mem_.readBytes(p + 20, qd_.state().backPat.data(), 8);
    }
}

void ColorQD::initCGrafPort(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect,
                            uint32_t pixMapH) {
    if (!portPtr) return;
    mem_.zeroBytes(portPtr, 108);

    uint32_t pmH = pixMapH ? pixMapH : newPixMap();
    if (pmH) {
        uint32_t pm = mem_.derefHandle(pmH);
        if (pm) {
            mem_.writeRect(pm + 6, bounds);
        }
    }

    uint32_t grafVarsH = mem_.newHandle(30, true);
    if (grafVarsH) {
        uint32_t gv = mem_.derefHandle(grafVarsH);
        mem_.write16(gv + 0, opColor_.r);
        mem_.write16(gv + 2, opColor_.g);
        mem_.write16(gv + 4, opColor_.b);
        mem_.write16(gv + 6, hiliteColor_.r);
        mem_.write16(gv + 8, hiliteColor_.g);
        mem_.write16(gv + 10, hiliteColor_.b);
    }

    uint32_t bkPP   = newPixPat();
    uint32_t pnPP   = newPixPat();
    uint32_t fillPP = newPixPat();
    if (bkPP) mem_.writeBytes(mem_.derefHandle(bkPP) + 20, QuickDraw::PAT_WHITE.data(), 8);
    if (pnPP) mem_.writeBytes(mem_.derefHandle(pnPP) + 20, QuickDraw::PAT_BLACK.data(), 8);
    if (fillPP) mem_.writeBytes(mem_.derefHandle(fillPP) + 20, QuickDraw::PAT_BLACK.data(), 8);

    mem_.write16(portPtr + 0, 0);          // device
    mem_.write32(portPtr + 2, pmH);        // portPixMap
    mem_.write16(portPtr + 6, 0xC000u);    // portVersion = CGrafPort!
    mem_.write32(portPtr + 8, grafVarsH);  // grafVars
    mem_.write16(portPtr + 14, 0x8000u);   // pnLocHFrac
    mem_.writeRect(portPtr + 16, portRect);
    mem_.write32(portPtr + 24, createRectRegion(portRect));
    mem_.write32(portPtr + 28, createRectRegion({-32000, -32000, 32000, 32000}));
    mem_.write32(portPtr + 32, bkPP);
    // rgbFgColor (+36) = Black (0,0,0), rgbBkColor (+42) = White (0xFFFF,0xFFFF,0xFFFF)
    mem_.write16(portPtr + 36, 0);
    mem_.write16(portPtr + 38, 0);
    mem_.write16(portPtr + 40, 0);
    mem_.write16(portPtr + 42, 0xFFFFu);
    mem_.write16(portPtr + 44, 0xFFFFu);
    mem_.write16(portPtr + 46, 0xFFFFu);
    // pnSize (+52) = (1,1), pnMode (+56) = patCopy(8)
    mem_.write16(portPtr + 52, 1);
    mem_.write16(portPtr + 54, 1);
    mem_.write16(portPtr + 56, patCopy);
    mem_.write32(portPtr + 58, pnPP);
    mem_.write32(portPtr + 62, fillPP);
    // txFont (+68) = Chicago, txMode (+72) = srcOr, txSize (+74) = 12
    mem_.write16(portPtr + 68, FONT_CHICAGO);
    mem_.write16(portPtr + 72, srcOr);
    mem_.write16(portPtr + 74, 12);
    // fgColor (+80) = 255 (black index), bkColor (+84) = 0 (white index)
    mem_.write32(portPtr + 80, mem_.indexedColorMode() ? 255u : 33u);
    mem_.write32(portPtr + 84, mem_.indexedColorMode() ? 0u : 30u);
}

void ColorQD::closeCGrafPort(uint32_t portPtr) {
    if (!portPtr || !isColorPort(portPtr)) return;
    uint32_t pmH = mem_.read32(portPtr + 2);
    uint32_t gvH = mem_.read32(portPtr + 8);
    uint32_t vis = mem_.read32(portPtr + 24);
    uint32_t clp = mem_.read32(portPtr + 28);
    uint32_t bkP = mem_.read32(portPtr + 32);
    uint32_t pnP = mem_.read32(portPtr + 58);
    uint32_t flP = mem_.read32(portPtr + 62);
    if (pmH && pmH != mainPixMapHandle_) mem_.disposeHandle(pmH);
    if (gvH) mem_.disposeHandle(gvH);
    if (vis) mem_.disposeHandle(vis);
    if (clp) mem_.disposeHandle(clp);
    if (bkP) mem_.disposeHandle(bkP);
    if (pnP) mem_.disposeHandle(pnP);
    if (flP) mem_.disposeHandle(flP);
}

void ColorQD::setCPortPix(uint32_t portPtr, uint32_t pmH) {
    if (!portPtr || !isColorPort(portPtr)) return;
    mem_.write32(portPtr + 2, pmH);
    syncQuickDrawFromPort(portPtr);
}

MacRect ColorQD::getPortBounds(uint32_t portPtr) const {
    if (!portPtr) return {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    if (isColorPort(portPtr)) {
        uint32_t pmH = mem_.read32(portPtr + 2);
        uint32_t pm = mem_.derefHandle(pmH);
        if (pm) return mem_.readRect(pm + 6);
        return {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    }
    return mem_.readRect(portPtr + 8);
}

void ColorQD::setPortBounds(uint32_t portPtr, const MacRect& bounds) {
    if (!portPtr) return;
    if (isColorPort(portPtr)) {
        uint32_t pmH = mem_.read32(portPtr + 2);
        uint32_t pm = mem_.derefHandle(pmH);
        if (pm) mem_.writeRect(pm + 6, bounds);
    } else {
        mem_.writeRect(portPtr + 8, bounds);
    }
}

void ColorQD::setPortPenPat(uint32_t portPtr, const Pattern& pat) {
    qd_.state().penPat = pat;
    if (!portPtr) return;
    if (isColorPort(portPtr)) {
        uint32_t pnPP = mem_.read32(portPtr + 58);
        if (!pnPP) { pnPP = newPixPat(); mem_.write32(portPtr + 58, pnPP); }
        uint32_t p = mem_.derefHandle(pnPP);
        if (p) {
            mem_.write16(p + 0, 0);
            mem_.writeBytes(p + 20, pat.data(), 8);
        }
    } else {
        mem_.writeBytes(portPtr + 58, pat.data(), 8);
    }
}

void ColorQD::setPortBackPat(uint32_t portPtr, const Pattern& pat) {
    qd_.state().backPat = pat;
    if (!portPtr) return;
    if (isColorPort(portPtr)) {
        uint32_t bkPP = mem_.read32(portPtr + 32);
        if (!bkPP) { bkPP = newPixPat(); mem_.write32(portPtr + 32, bkPP); }
        uint32_t p = mem_.derefHandle(bkPP);
        if (p) {
            mem_.write16(p + 0, 0);
            mem_.writeBytes(p + 20, pat.data(), 8);
        }
    } else {
        mem_.writeBytes(portPtr + 32, pat.data(), 8);
    }
}

void ColorQD::syncQuickDrawFromPort(uint32_t portPtr) {
    if (!portPtr) return;
    bool colorPort = isColorPort(portPtr);
    MacRect bounds{};
    int surfW = static_cast<int>(mem_.screenWidth());
    int surfH = static_cast<int>(mem_.screenHeight());

    if (colorPort) {
        uint32_t pmH = mem_.read32(portPtr + 2);
        uint32_t pm  = mem_.derefHandle(pmH);
        if (pm) {
            uint32_t baseAddr = mem_.read32(pm + 0) & 0x00FFFFFFu;
            int rb = static_cast<int>(mem_.read16(pm + 4) & 0x3FFFu);
            bounds = mem_.readRect(pm + 6);
            int pSize = static_cast<int>(mem_.read16(pm + 32));
            if (pSize != 1 && pSize != 2 && pSize != 4 && pSize != 8 && pSize != 16 && pSize != 32) {
                pSize = mem_.indexedColorMode() ? 8 : 1;
            }
            surfW = std::max(1, bounds.width());
            surfH = std::max(1, bounds.height());
            bool isScr = (baseAddr == COLOR_VRAM_BASE || baseAddr == mem_.screenBase());
            if (isScr && !mem_.indexedColorMode()) {
                // Direct 24-bit RGB24 screen (Hi-Res desktop / 'HRES' apps): target main QuickDraw colorFB_
                qd_.clearTargetSurface();
            } else if (baseAddr != 0 && rb > 0) {
                qd_.setTargetSurface({true, baseAddr, rb, pSize, bounds, isScr});
            } else {
                qd_.clearTargetSurface();
            }
        } else {
            bounds = {0, 0, static_cast<int16_t>(surfH), static_cast<int16_t>(surfW)};
            qd_.clearTargetSurface();
        }
    } else {
        uint32_t baseAddr = mem_.read32(portPtr + 2) & 0x00FFFFFFu;
        int rb = static_cast<int>(mem_.read16(portPtr + 6) & 0x3FFFu);
        bounds = mem_.readRect(portPtr + 8);
        bool isOffscreen = (baseAddr != 0 && baseAddr != mem_.screenBase() &&
                            baseAddr != COLOR_VRAM_BASE && rb > 0);
        if (isOffscreen) {
            surfW = std::max(1, bounds.width());
            surfH = std::max(1, bounds.height());
            qd_.setTargetSurface({true, baseAddr, rb, 1, bounds, false});
        } else {
            qd_.clearTargetSurface();
        }
    }

    MacRect portRect = mem_.readRect(portPtr + 16);
    qd_.setOrigin(static_cast<int16_t>(-bounds.left), static_cast<int16_t>(-bounds.top));

    MacRect gPort = {
        static_cast<int16_t>(portRect.top - bounds.top),
        static_cast<int16_t>(portRect.left - bounds.left),
        static_cast<int16_t>(portRect.bottom - bounds.top),
        static_cast<int16_t>(portRect.right - bounds.left)
    };
    MacRect clip = {
        std::max<int16_t>(0, gPort.top),
        std::max<int16_t>(0, gPort.left),
        std::min<int16_t>(static_cast<int16_t>(surfH), gPort.bottom),
        std::min<int16_t>(static_cast<int16_t>(surfW), gPort.right)
    };

    auto intersectRgnBBox = [&](uint32_t rgnH) {
        if (!rgnH) return;
        MacRect r = regionBBox(rgnH);
        MacRect gr = {
            static_cast<int16_t>(r.top - bounds.top),
            static_cast<int16_t>(r.left - bounds.left),
            static_cast<int16_t>(r.bottom - bounds.top),
            static_cast<int16_t>(r.right - bounds.left)
        };
        clip.top    = std::max(clip.top, gr.top);
        clip.left   = std::max(clip.left, gr.left);
        clip.bottom = std::min(clip.bottom, gr.bottom);
        clip.right  = std::min(clip.right, gr.right);
    };
    intersectRgnBBox(mem_.read32(portPtr + 24)); // visRgn
    intersectRgnBBox(mem_.read32(portPtr + 28)); // clipRgn
    qd_.setClipRect(clip);

    GrafState& s = qd_.state();
    if (colorPort) {
        uint32_t bkPP = mem_.read32(portPtr + 32);
        uint32_t pnPP = mem_.read32(portPtr + 58);
        if (bkPP && mem_.derefHandle(bkPP)) mem_.readBytes(mem_.derefHandle(bkPP) + 20, s.backPat.data(), 8);
        else s.backPat = QuickDraw::PAT_WHITE;
        if (pnPP && mem_.derefHandle(pnPP)) mem_.readBytes(mem_.derefHandle(pnPP) + 20, s.penPat.data(), 8);
        else s.penPat = QuickDraw::PAT_BLACK;

        MacRGB16 fg16{mem_.read16(portPtr + 36), mem_.read16(portPtr + 38), mem_.read16(portPtr + 40)};
        MacRGB16 bk16{mem_.read16(portPtr + 42), mem_.read16(portPtr + 44), mem_.read16(portPtr + 46)};
        s.foreColor = toRGB8(fg16);
        s.backColor = toRGB8(bk16);
        s.foreIndex = static_cast<uint8_t>(mem_.read32(portPtr + 80) & 0xFFu);
        s.backIndex = static_cast<uint8_t>(mem_.read32(portPtr + 84) & 0xFFu);
    } else {
        mem_.readBytes(portPtr + 32, s.backPat.data(), 8);
        mem_.readBytes(portPtr + 58, s.penPat.data(), 8);
    }

    s.penLoc = mem_.readPoint(portPtr + 48);
    s.penH = static_cast<int16_t>(mem_.read16(portPtr + 52));
    s.penW = static_cast<int16_t>(mem_.read16(portPtr + 54));
    if (s.penW <= 0) s.penW = 1;
    if (s.penH <= 0) s.penH = 1;
    s.penMode = static_cast<int16_t>(mem_.read16(portPtr + 56));
    s.pnVis  = static_cast<int16_t>(mem_.read16(portPtr + 66));
    s.txFont = static_cast<int16_t>(mem_.read16(portPtr + 68));
    s.txFace = mem_.read8(portPtr + 70);
    s.txMode = static_cast<int16_t>(mem_.read16(portPtr + 72));
    s.txSize = static_cast<int16_t>(mem_.read16(portPtr + 74));
}

void ColorQD::syncPortFromQuickDraw(uint32_t portPtr) {
    if (!portPtr) return;
    const GrafState& s = qd_.state();
    if (isColorPort(portPtr)) {
        uint32_t bkPP = mem_.read32(portPtr + 32);
        uint32_t pnPP = mem_.read32(portPtr + 58);
        if (bkPP && mem_.derefHandle(bkPP)) mem_.writeBytes(mem_.derefHandle(bkPP) + 20, s.backPat.data(), 8);
        if (pnPP && mem_.derefHandle(pnPP)) mem_.writeBytes(mem_.derefHandle(pnPP) + 20, s.penPat.data(), 8);
    } else {
        mem_.writeBytes(portPtr + 32, s.backPat.data(), 8);
        mem_.writeBytes(portPtr + 58, s.penPat.data(), 8);
    }
    mem_.writePoint(portPtr + 48, s.penLoc);
    mem_.write16(portPtr + 52, static_cast<uint16_t>(s.penH));
    mem_.write16(portPtr + 54, static_cast<uint16_t>(s.penW));
    mem_.write16(portPtr + 56, static_cast<uint16_t>(s.penMode));
    mem_.write16(portPtr + 66, static_cast<uint16_t>(s.pnVis));
    mem_.write16(portPtr + 68, static_cast<uint16_t>(s.txFont));
    mem_.write8(portPtr + 70, s.txFace);
    mem_.write16(portPtr + 72, static_cast<uint16_t>(s.txMode));
    mem_.write16(portPtr + 74, static_cast<uint16_t>(s.txSize));
}

void ColorQD::setRGBForeColor(uint32_t portPtr, MacRGB16 rgb) {
    uint32_t idx = color2Index(rgb);
    qd_.state().foreColor = toRGB8(rgb);
    qd_.state().foreIndex = static_cast<uint8_t>(idx);
    if (portPtr && isColorPort(portPtr)) {
        mem_.write16(portPtr + 36, rgb.r);
        mem_.write16(portPtr + 38, rgb.g);
        mem_.write16(portPtr + 40, rgb.b);
        mem_.write32(portPtr + 80, idx);
    }
}

void ColorQD::setRGBBackColor(uint32_t portPtr, MacRGB16 rgb) {
    uint32_t idx = color2Index(rgb);
    qd_.state().backColor = toRGB8(rgb);
    qd_.state().backIndex = static_cast<uint8_t>(idx);
    if (portPtr && isColorPort(portPtr)) {
        mem_.write16(portPtr + 42, rgb.r);
        mem_.write16(portPtr + 44, rgb.g);
        mem_.write16(portPtr + 46, rgb.b);
        mem_.write32(portPtr + 84, idx);
    }
}

MacRGB16 ColorQD::getRGBForeColor(uint32_t portPtr) const {
    if (portPtr && isColorPort(portPtr)) {
        return {mem_.read16(portPtr + 36), mem_.read16(portPtr + 38), mem_.read16(portPtr + 40)};
    }
    return toRGB16(qd_.state().foreColor);
}

MacRGB16 ColorQD::getRGBBackColor(uint32_t portPtr) const {
    if (portPtr && isColorPort(portPtr)) {
        return {mem_.read16(portPtr + 42), mem_.read16(portPtr + 44), mem_.read16(portPtr + 46)};
    }
    return toRGB16(qd_.state().backColor);
}

void ColorQD::setOldForeColor(uint32_t portPtr, int32_t qdColorId) {
    RGBColor c = QuickDraw::quickDrawOldColor(qdColorId);
    setRGBForeColor(portPtr, toRGB16(c));
}

void ColorQD::setOldBackColor(uint32_t portPtr, int32_t qdColorId) {
    RGBColor c = QuickDraw::quickDrawOldColor(qdColorId);
    setRGBBackColor(portPtr, toRGB16(c));
}

void ColorQD::setOpColor(uint32_t portPtr, MacRGB16 rgb) {
    opColor_ = rgb;
    if (portPtr && isColorPort(portPtr)) {
        uint32_t gvH = mem_.read32(portPtr + 8);
        uint32_t gv = mem_.derefHandle(gvH);
        if (gv) {
            mem_.write16(gv + 0, rgb.r);
            mem_.write16(gv + 2, rgb.g);
            mem_.write16(gv + 4, rgb.b);
        }
    }
}

void ColorQD::setHiliteColor(uint32_t portPtr, MacRGB16 rgb) {
    hiliteColor_ = rgb;
    if (portPtr && isColorPort(portPtr)) {
        uint32_t gvH = mem_.read32(portPtr + 8);
        uint32_t gv = mem_.derefHandle(gvH);
        if (gv) {
            mem_.write16(gv + 6, rgb.r);
            mem_.write16(gv + 8, rgb.g);
            mem_.write16(gv + 10, rgb.b);
        }
    }
}

// =========================================================================
// Palette Manager (0xAA90..0xAAA2)
// =========================================================================

void ColorQD::initPalettes() {
    windowPalettes_.clear();
    activePaletteHandle_ = 0;
}

uint32_t ColorQD::newPalette(int16_t entries, uint32_t srcColorsCTabH, int16_t srcUsage, int16_t srcTolerance) {
    int n = std::clamp<int>(entries, 0, 256);
    uint32_t sz = 16u + static_cast<uint32_t>(n) * 16u;
    uint32_t h = mem_.newHandle(sz, true);
    if (!h) { lastQDErr_ = -108; return 0; }
    uint32_t p = mem_.derefHandle(h);
    mem_.write16(p + 0, static_cast<uint16_t>(n));
    if (srcColorsCTabH) {
        cTab2Palette(srcColorsCTabH, h, srcUsage, srcTolerance);
    } else {
        for (int i = 0; i < n; ++i) {
            uint32_t ci = p + 16u + static_cast<uint32_t>(i) * 16u;
            mem_.write16(ci + 6, static_cast<uint16_t>(srcUsage));
            mem_.write16(ci + 8, static_cast<uint16_t>(srcTolerance));
            mem_.write16(ci + 10, static_cast<uint16_t>(i));
        }
    }
    return h;
}

uint32_t ColorQD::getNewPalette(int16_t paletteID) {
    if (resLoader_) {
        std::vector<uint8_t> raw;
        if (resLoader_(fourCCLocal("pltt"), paletteID, raw) && raw.size() >= 16) {
            uint32_t h = mem_.newHandle(static_cast<uint32_t>(raw.size()), false);
            if (h) {
                mem_.writeBytes(mem_.derefHandle(h), raw.data(), static_cast<uint32_t>(raw.size()));
                return h;
            }
        }
    }
    return newPalette(256, mainClutHandle_, 2, 0);
}

void ColorQD::disposePalette(uint32_t palH) {
    palH &= 0x00FFFFFFu;
    if (!palH) return;
    if (activePaletteHandle_ == palH) activePaletteHandle_ = 0;
    for (auto it = windowPalettes_.begin(); it != windowPalettes_.end(); ) {
        if (it->second == palH) it = windowPalettes_.erase(it);
        else ++it;
    }
    mem_.disposeHandle(palH);
}

void ColorQD::setPalette(uint32_t winPtr, uint32_t palH, bool cUpdates) {
    (void)cUpdates;
    winPtr &= 0x00FFFFFFu;
    palH &= 0x00FFFFFFu;
    if (winPtr) {
        if (palH) windowPalettes_[winPtr] = palH;
        else      windowPalettes_.erase(winPtr);
    }
    if (palH) {
        uint32_t p = mem_.derefHandle(palH);
        if (p) mem_.write32(p + 2, winPtr);
    }
}

void ColorQD::nSetPalette(uint32_t winPtr, uint32_t palH, int16_t nCUpdates) {
    setPalette(winPtr, palH, nCUpdates != 0);
}

uint32_t ColorQD::getPalette(uint32_t winPtr) const {
    auto it = windowPalettes_.find(winPtr & 0x00FFFFFFu);
    return (it != windowPalettes_.end()) ? it->second : 0;
}

void ColorQD::applyPaletteToMainDevice(uint32_t palH) {
    if (!palH || !mainClutHandle_) return;
    uint32_t pp = mem_.derefHandle(palH);
    uint32_t cp = mem_.derefHandle(mainClutHandle_);
    if (!pp || !cp) return;

    int pmEntries = static_cast<int>(mem_.read16(pp + 0));
    int ctMax = static_cast<int>(static_cast<int16_t>(mem_.read16(cp + 6))) + 1;
    int n = std::min(pmEntries, std::min(ctMax, 256));
    if (n <= 0) return;

    for (int i = 0; i < n; ++i) {
        uint32_t ci = pp + 16u + static_cast<uint32_t>(i) * 16u;
        uint16_t r = mem_.read16(ci + 0);
        uint16_t g = mem_.read16(ci + 2);
        uint16_t b = mem_.read16(ci + 4);
        uint16_t usage = mem_.read16(ci + 6);
        // Skip entries explicitly inhibited for 8-bit color (pmInhibitC8 = 0x0400)
        if (usage & 0x0400u) continue;
        // Write into CLUT slot i (record assigned slot in ciDataFields[0])
        mem_.write16(ci + 10, static_cast<uint16_t>(i));
        uint32_t de = cp + 8u + static_cast<uint32_t>(i) * 8u;
        mem_.write16(de + 0, static_cast<uint16_t>(i));
        mem_.write16(de + 2, r);
        mem_.write16(de + 4, g);
        mem_.write16(de + 6, b);
    }
    mem_.write32(cp + 0, nextCTSeed());
    activePaletteHandle_ = palH;
    syncClutToMemory(true);
    ensureActiveInvTable();
}

void ColorQD::activatePalette(uint32_t winPtr) {
    uint32_t palH = getPalette(winPtr);
    if (palH) {
        applyPaletteToMainDevice(palH);
    }
}

void ColorQD::pmForeColor(uint32_t portPtr, int16_t dstEntry) {
    uint32_t palH = getPalette(portPtr);
    if (!palH) palH = activePaletteHandle_;
    if (palH) {
        uint32_t pp = mem_.derefHandle(palH);
        int n = pp ? static_cast<int>(mem_.read16(pp + 0)) : 0;
        if (pp && dstEntry >= 0 && dstEntry < n) {
            uint32_t ci = pp + 16u + static_cast<uint32_t>(dstEntry) * 16u;
            MacRGB16 rgb{mem_.read16(ci + 0), mem_.read16(ci + 2), mem_.read16(ci + 4)};
            uint8_t idx = static_cast<uint8_t>(dstEntry & 0xFF);
            qd_.state().foreColor = toRGB8(rgb);
            qd_.state().foreIndex = idx;
            if (portPtr && isColorPort(portPtr)) {
                mem_.write16(portPtr + 36, rgb.r);
                mem_.write16(portPtr + 38, rgb.g);
                mem_.write16(portPtr + 40, rgb.b);
                mem_.write32(portPtr + 80, idx);
                uint32_t gvH = mem_.read32(portPtr + 8);
                if (uint32_t gv = mem_.derefHandle(gvH)) {
                    mem_.write16(gv + 16, static_cast<uint16_t>(dstEntry));
                }
            }
            return;
        }
    }
    // Fallback: direct CLUT entry
    uint8_t idx = static_cast<uint8_t>(dstEntry & 0xFF);
    MacRGB16 rgb = index2Color(idx);
    qd_.state().foreColor = toRGB8(rgb);
    qd_.state().foreIndex = idx;
    if (portPtr && isColorPort(portPtr)) {
        mem_.write16(portPtr + 36, rgb.r);
        mem_.write16(portPtr + 38, rgb.g);
        mem_.write16(portPtr + 40, rgb.b);
        mem_.write32(portPtr + 80, idx);
    }
}

void ColorQD::pmBackColor(uint32_t portPtr, int16_t dstEntry) {
    uint32_t palH = getPalette(portPtr);
    if (!palH) palH = activePaletteHandle_;
    if (palH) {
        uint32_t pp = mem_.derefHandle(palH);
        int n = pp ? static_cast<int>(mem_.read16(pp + 0)) : 0;
        if (pp && dstEntry >= 0 && dstEntry < n) {
            uint32_t ci = pp + 16u + static_cast<uint32_t>(dstEntry) * 16u;
            MacRGB16 rgb{mem_.read16(ci + 0), mem_.read16(ci + 2), mem_.read16(ci + 4)};
            uint8_t idx = static_cast<uint8_t>(dstEntry & 0xFF);
            qd_.state().backColor = toRGB8(rgb);
            qd_.state().backIndex = idx;
            if (portPtr && isColorPort(portPtr)) {
                mem_.write16(portPtr + 42, rgb.r);
                mem_.write16(portPtr + 44, rgb.g);
                mem_.write16(portPtr + 46, rgb.b);
                mem_.write32(portPtr + 84, idx);
                uint32_t gvH = mem_.read32(portPtr + 8);
                if (uint32_t gv = mem_.derefHandle(gvH)) {
                    mem_.write16(gv + 22, static_cast<uint16_t>(dstEntry));
                }
            }
            return;
        }
    }
    uint8_t idx = static_cast<uint8_t>(dstEntry & 0xFF);
    MacRGB16 rgb = index2Color(idx);
    qd_.state().backColor = toRGB8(rgb);
    qd_.state().backIndex = idx;
    if (portPtr && isColorPort(portPtr)) {
        mem_.write16(portPtr + 42, rgb.r);
        mem_.write16(portPtr + 44, rgb.g);
        mem_.write16(portPtr + 46, rgb.b);
        mem_.write32(portPtr + 84, idx);
    }
}

void ColorQD::animateEntry(uint32_t winPtr, int16_t dstEntry, MacRGB16 srcRGB) {
    uint32_t palH = getPalette(winPtr);
    if (palH) setEntryColor(palH, dstEntry, srcRGB);
    if (dstEntry >= 0 && dstEntry < 256 && mainClutHandle_) {
        uint32_t cp = mem_.derefHandle(mainClutHandle_);
        int ctMax = cp ? (static_cast<int>(static_cast<int16_t>(mem_.read16(cp + 6))) + 1) : 0;
        if (cp && dstEntry < ctMax) {
            uint32_t de = cp + 8u + static_cast<uint32_t>(dstEntry) * 8u;
            mem_.write16(de + 2, srcRGB.r);
            mem_.write16(de + 4, srcRGB.g);
            mem_.write16(de + 6, srcRGB.b);
            mem_.write32(cp + 0, nextCTSeed());
        }
        activeClut_[dstEntry] = srcRGB;
        mem_.setClutEntry(static_cast<uint8_t>(dstEntry),
                          static_cast<uint8_t>(srcRGB.r >> 8),
                          static_cast<uint8_t>(srcRGB.g >> 8),
                          static_cast<uint8_t>(srcRGB.b >> 8));
        invTableValid_ = false;
    }
}

void ColorQD::animatePalette(uint32_t winPtr, uint32_t srcCTabH, int16_t srcIndex,
                             int16_t dstEntry, int16_t dstLength) {
    if (!srcCTabH || dstLength <= 0) return;
    uint32_t sp = mem_.derefHandle(srcCTabH);
    if (!sp) return;
    int srcCount = static_cast<int>(static_cast<int16_t>(mem_.read16(sp + 6))) + 1;
    uint32_t palH = getPalette(winPtr);
    uint32_t cp = mainClutHandle_ ? mem_.derefHandle(mainClutHandle_) : 0;
    int ctMax = cp ? (static_cast<int>(static_cast<int16_t>(mem_.read16(cp + 6))) + 1) : 0;

    for (int i = 0; i < dstLength; ++i) {
        int si = srcIndex + i;
        int di = dstEntry + i;
        if (si < 0 || si >= srcCount || di < 0 || di >= 256) continue;
        uint32_t se = sp + 8u + static_cast<uint32_t>(si) * 8u;
        MacRGB16 rgb{mem_.read16(se + 2), mem_.read16(se + 4), mem_.read16(se + 6)};
        if (palH) setEntryColor(palH, static_cast<int16_t>(di), rgb);
        if (cp && di < ctMax) {
            uint32_t de = cp + 8u + static_cast<uint32_t>(di) * 8u;
            mem_.write16(de + 2, rgb.r);
            mem_.write16(de + 4, rgb.g);
            mem_.write16(de + 6, rgb.b);
        }
        activeClut_[di] = rgb;
    }
    if (cp) mem_.write32(cp + 0, nextCTSeed());
    pushActiveClutToMemory();
    invTableValid_ = false;
}

MacRGB16 ColorQD::getEntryColor(uint32_t palH, int16_t entry) const {
    if (!palH) return {0, 0, 0};
    uint32_t p = mem_.derefHandle(palH);
    if (!p) return {0, 0, 0};
    int n = static_cast<int>(mem_.read16(p + 0));
    if (entry < 0 || entry >= n) return {0, 0, 0};
    uint32_t ci = p + 16u + static_cast<uint32_t>(entry) * 16u;
    return {mem_.read16(ci + 0), mem_.read16(ci + 2), mem_.read16(ci + 4)};
}

void ColorQD::setEntryColor(uint32_t palH, int16_t entry, MacRGB16 rgb) {
    if (!palH) return;
    uint32_t p = mem_.derefHandle(palH);
    if (!p) return;
    int n = static_cast<int>(mem_.read16(p + 0));
    if (entry < 0 || entry >= n) return;
    uint32_t ci = p + 16u + static_cast<uint32_t>(entry) * 16u;
    mem_.write16(ci + 0, rgb.r);
    mem_.write16(ci + 2, rgb.g);
    mem_.write16(ci + 4, rgb.b);
}

void ColorQD::getEntryUsage(uint32_t palH, int16_t entry, int16_t& usage, int16_t& tolerance) const {
    usage = 0; tolerance = 0;
    if (!palH) return;
    uint32_t p = mem_.derefHandle(palH);
    if (!p) return;
    int n = static_cast<int>(mem_.read16(p + 0));
    if (entry < 0 || entry >= n) return;
    uint32_t ci = p + 16u + static_cast<uint32_t>(entry) * 16u;
    usage     = static_cast<int16_t>(mem_.read16(ci + 6));
    tolerance = static_cast<int16_t>(mem_.read16(ci + 8));
}

void ColorQD::setEntryUsage(uint32_t palH, int16_t entry, int16_t usage, int16_t tolerance) {
    if (!palH) return;
    uint32_t p = mem_.derefHandle(palH);
    if (!p) return;
    int n = static_cast<int>(mem_.read16(p + 0));
    if (entry < 0 || entry >= n) return;
    uint32_t ci = p + 16u + static_cast<uint32_t>(entry) * 16u;
    mem_.write16(ci + 6, static_cast<uint16_t>(usage));
    mem_.write16(ci + 8, static_cast<uint16_t>(tolerance));
}

void ColorQD::cTab2Palette(uint32_t srcCTabH, uint32_t dstPalH, int16_t srcUsage, int16_t srcTolerance) {
    if (!srcCTabH || !dstPalH) return;
    MacRGB16 rgb[256];
    int count = 0;
    if (!readColorTable(srcCTabH, rgb, count)) return;
    uint32_t sz = 16u + static_cast<uint32_t>(count) * 16u;
    if (!mem_.setHandleSize(dstPalH, sz)) return;
    uint32_t p = mem_.derefHandle(dstPalH);
    mem_.write16(p + 0, static_cast<uint16_t>(count));
    for (int i = 0; i < count; ++i) {
        uint32_t ci = p + 16u + static_cast<uint32_t>(i) * 16u;
        mem_.write16(ci + 0, rgb[i].r);
        mem_.write16(ci + 2, rgb[i].g);
        mem_.write16(ci + 4, rgb[i].b);
        mem_.write16(ci + 6, static_cast<uint16_t>(srcUsage));
        mem_.write16(ci + 8, static_cast<uint16_t>(srcTolerance));
        mem_.write16(ci + 10, static_cast<uint16_t>(i));
        mem_.write32(ci + 12, 0);
    }
}

void ColorQD::palette2CTab(uint32_t srcPalH, uint32_t dstCTabH) {
    if (!srcPalH || !dstCTabH) return;
    uint32_t pp = mem_.derefHandle(srcPalH);
    if (!pp) return;
    int n = std::clamp<int>(static_cast<int>(mem_.read16(pp + 0)), 1, 256);
    if (!mem_.setHandleSize(dstCTabH, 8u + static_cast<uint32_t>(n) * 8u)) return;
    uint32_t cp = mem_.derefHandle(dstCTabH);
    mem_.write32(cp + 0, nextCTSeed());
    mem_.write16(cp + 4, 0);
    mem_.write16(cp + 6, static_cast<uint16_t>(n - 1));
    for (int i = 0; i < n; ++i) {
        uint32_t ci = pp + 16u + static_cast<uint32_t>(i) * 16u;
        uint32_t ce = cp + 8u + static_cast<uint32_t>(i) * 8u;
        mem_.write16(ce + 0, static_cast<uint16_t>(i));
        mem_.write16(ce + 2, mem_.read16(ci + 0));
        mem_.write16(ce + 4, mem_.read16(ci + 2));
        mem_.write16(ce + 6, mem_.read16(ci + 4));
    }
}

void ColorQD::copyPalette(uint32_t srcPalH, uint32_t dstPalH, int16_t srcEntry,
                          int16_t dstEntry, int16_t dstLength) {
    if (!srcPalH || !dstPalH || dstLength <= 0) return;
    uint32_t sp = mem_.derefHandle(srcPalH);
    uint32_t dp = mem_.derefHandle(dstPalH);
    if (!sp || !dp) return;
    int sN = static_cast<int>(mem_.read16(sp + 0));
    int dN = static_cast<int>(mem_.read16(dp + 0));
    for (int i = 0; i < dstLength; ++i) {
        int si = srcEntry + i, di = dstEntry + i;
        if (si < 0 || si >= sN || di < 0 || di >= dN) continue;
        mem_.blockMove(sp + 16u + static_cast<uint32_t>(si) * 16u,
                       dp + 16u + static_cast<uint32_t>(di) * 16u, 16);
    }
}

void ColorQD::saveFore(uint32_t portPtr, uint32_t colorSpecPtr) {
    if (!colorSpecPtr) return;
    MacRGB16 rgb = getRGBForeColor(portPtr);
    uint16_t val = qd_.state().foreIndex;
    if (portPtr && isColorPort(portPtr)) {
        uint32_t gvH = mem_.read32(portPtr + 8);
        if (uint32_t gv = mem_.derefHandle(gvH)) val = mem_.read16(gv + 16);
    }
    mem_.write16(colorSpecPtr + 0, val);
    mem_.write16(colorSpecPtr + 2, rgb.r);
    mem_.write16(colorSpecPtr + 4, rgb.g);
    mem_.write16(colorSpecPtr + 6, rgb.b);
}

void ColorQD::restoreFore(uint32_t portPtr, uint32_t colorSpecPtr) {
    if (!colorSpecPtr) return;
    MacRGB16 rgb{mem_.read16(colorSpecPtr + 2), mem_.read16(colorSpecPtr + 4), mem_.read16(colorSpecPtr + 6)};
    setRGBForeColor(portPtr, rgb);
}

void ColorQD::saveBack(uint32_t portPtr, uint32_t colorSpecPtr) {
    if (!colorSpecPtr) return;
    MacRGB16 rgb = getRGBBackColor(portPtr);
    uint16_t val = qd_.state().backIndex;
    if (portPtr && isColorPort(portPtr)) {
        uint32_t gvH = mem_.read32(portPtr + 8);
        if (uint32_t gv = mem_.derefHandle(gvH)) val = mem_.read16(gv + 22);
    }
    mem_.write16(colorSpecPtr + 0, val);
    mem_.write16(colorSpecPtr + 2, rgb.r);
    mem_.write16(colorSpecPtr + 4, rgb.g);
    mem_.write16(colorSpecPtr + 6, rgb.b);
}

void ColorQD::restoreBack(uint32_t portPtr, uint32_t colorSpecPtr) {
    if (!colorSpecPtr) return;
    MacRGB16 rgb{mem_.read16(colorSpecPtr + 2), mem_.read16(colorSpecPtr + 4), mem_.read16(colorSpecPtr + 6)};
    setRGBBackColor(portPtr, rgb);
}

// =========================================================================
// Multi-Depth CopyBits / CopyMask / CopyDeepMask / PlotCIcon Engine
// =========================================================================

ResolvedPixMap ColorQD::resolveBitOrPixMap(uint32_t bitsPtr) const {
    ResolvedPixMap out;
    bitsPtr &= 0x00FFFFFFu;
    if (!bitsPtr) return out;

    uint16_t rbWord = mem_.read16(bitsPtr + 4);
    if ((rbWord & 0xC000u) == 0xC000u) {
        // CGrafPort->portBits passed by address: first 4 bytes are PixMapHandle!
        uint32_t pmH = mem_.read32(bitsPtr) & 0x00FFFFFFu;
        uint32_t pm  = mem_.derefHandle(pmH);
        if (!pm) return out;
        out.handle = pmH;
        bitsPtr = pm;
        rbWord = mem_.read16(bitsPtr + 4);
    }

    if ((rbWord & 0x8000u) != 0) {
        out.isPixMap  = true;
        out.baseAddr  = mem_.read32(bitsPtr + 0) & 0x00FFFFFFu;
        out.rowBytes  = static_cast<int>(rbWord & 0x3FFFu);
        out.bounds    = mem_.readRect(bitsPtr + 6);
        out.pixelType = static_cast<int>(mem_.read16(bitsPtr + 30));
        out.pixelSize = static_cast<int>(mem_.read16(bitsPtr + 32));
        out.cmpCount  = static_cast<int>(mem_.read16(bitsPtr + 34));
        out.cmpSize   = static_cast<int>(mem_.read16(bitsPtr + 36));
        out.pmTable   = mem_.read32(bitsPtr + 42) & 0x00FFFFFFu;
        if (out.pixelSize != 1 && out.pixelSize != 2 && out.pixelSize != 4 &&
            out.pixelSize != 8 && out.pixelSize != 16 && out.pixelSize != 32) {
            out.pixelSize = 8;
        }
    } else {
        out.isPixMap  = false;
        out.baseAddr  = mem_.read32(bitsPtr + 0) & 0x00FFFFFFu;
        out.rowBytes  = static_cast<int>(rbWord & 0x3FFFu);
        out.bounds    = mem_.readRect(bitsPtr + 6);
        out.pixelType = 0;
        out.pixelSize = 1;
        out.cmpCount  = 1;
        out.cmpSize   = 1;
        out.pmTable   = 0;
    }
    return out;
}

void ColorQD::blitCore(uint32_t currentPort,
                       const uint8_t* srcHostPtr, uint32_t srcBaseAddr, int srcRowBytes, int srcPixelSize,
                       const MacRect& srcBounds,
                       const MacRGB16* srcClut, int srcClutCount, bool srcClutIdentity,
                       const ResolvedPixMap& dst,
                       const MacRect& srcRect, const MacRect& dstRect,
                       int16_t mode,
                       uint32_t maskRgnH, const uint8_t* maskRgnBytes, size_t maskRgnLen,
                       const uint8_t* maskHostPtr, uint32_t maskBaseAddr, int maskRowBytes, int maskPixelSize,
                       const MacRect& maskBounds, const MacRect& maskRect, bool hasMaskBits,
                       uint32_t maskPmTable) {
    if (srcRect.empty() || dstRect.empty() || srcRowBytes <= 0 || dst.rowBytes <= 0) return;
    if (!srcHostPtr && srcBaseAddr == 0) return;
    if (dst.baseAddr == 0) return;

    // Legacy 1-bit -> 1-bit screen path when NOT in 8-bit indexed mode
    if (!mem_.indexedColorMode() && !dst.isPixMap && srcPixelSize == 1 && dst.pixelSize == 1 &&
        !srcHostPtr && !hasMaskBits && !maskRgnH && !maskRgnBytes &&
        dst.baseAddr == mem_.screenBase()) {
        syncQuickDrawFromPort(currentPort);
        qd_.copyBits(srcBaseAddr, static_cast<int16_t>(srcRowBytes), srcBounds,
                     dst.baseAddr, static_cast<int16_t>(dst.rowBytes), dst.bounds,
                     srcRect, dstRect, mode);
        return;
    }

    ensureActiveClutSynced();

    int sw = srcRect.width();
    int sh = srcRect.height();
    int dw = dstRect.width();
    int dh = dstRect.height();
    int mw = hasMaskBits ? maskRect.width() : 0;
    int mh = hasMaskBits ? maskRect.height() : 0;

    int dstSurfW = dst.bounds.width();
    int dstSurfH = dst.bounds.height();
    if (dstSurfW <= 0) dstSurfW = (dst.rowBytes * 8) / std::max(1, dst.pixelSize);
    if (dstSurfH <= 0) dstSurfH = std::max(1, dstRect.bottom - dst.bounds.top);

    // Destination clip rect in destination surface coordinates [0..dstSurfW, 0..dstSurfH]
    int clipL = 0, clipT = 0, clipR = dstSurfW, clipB = dstSurfH;

    // If destination is the current port's surface, intersect with portRect, visRgn, clipRgn!
    uint32_t curClipRgnH = 0, curVisRgnH = 0;
    bool dstMatchesCurPort = false;
    if (currentPort) {
        ResolvedPixMap curPM = resolveBitOrPixMap(currentPort + 2);
        if (curPM.baseAddr == dst.baseAddr) {
            dstMatchesCurPort = true;
            MacRect pr = mem_.readRect(currentPort + 16);
            clipL = std::max<int>(clipL, pr.left - dst.bounds.left);
            clipT = std::max<int>(clipT, pr.top - dst.bounds.top);
            clipR = std::min<int>(clipR, pr.right - dst.bounds.left);
            clipB = std::min<int>(clipB, pr.bottom - dst.bounds.top);

            curVisRgnH = mem_.read32(currentPort + 24);
            if (curVisRgnH) {
                MacRect vr = regionBBox(curVisRgnH);
                clipL = std::max<int>(clipL, vr.left - dst.bounds.left);
                clipT = std::max<int>(clipT, vr.top - dst.bounds.top);
                clipR = std::min<int>(clipR, vr.right - dst.bounds.left);
                clipB = std::min<int>(clipB, vr.bottom - dst.bounds.top);
            }
            curClipRgnH = mem_.read32(currentPort + 28);
            if (curClipRgnH) {
                MacRect cr = regionBBox(curClipRgnH);
                clipL = std::max<int>(clipL, cr.left - dst.bounds.left);
                clipT = std::max<int>(clipT, cr.top - dst.bounds.top);
                clipR = std::min<int>(clipR, cr.right - dst.bounds.left);
                clipB = std::min<int>(clipB, cr.bottom - dst.bounds.top);
            }
        }
    }

    // Intersect maskRgn bbox (in destination local coords)
    bool complexMaskRgn = false;
    if (maskRgnH) {
        uint32_t rp = mem_.derefHandle(maskRgnH);
        if (rp) {
            MacRect mr = mem_.readRect(rp + 2);
            clipL = std::max<int>(clipL, mr.left - dst.bounds.left);
            clipT = std::max<int>(clipT, mr.top - dst.bounds.top);
            clipR = std::min<int>(clipR, mr.right - dst.bounds.left);
            clipB = std::min<int>(clipB, mr.bottom - dst.bounds.top);
            if (mem_.read16(rp) > 10) complexMaskRgn = true;
        }
    }
    if (maskRgnBytes && maskRgnLen >= 10) {
        MacRect mr{
            static_cast<int16_t>(rd16be(maskRgnBytes + 2)),
            static_cast<int16_t>(rd16be(maskRgnBytes + 4)),
            static_cast<int16_t>(rd16be(maskRgnBytes + 6)),
            static_cast<int16_t>(rd16be(maskRgnBytes + 8))
        };
        clipL = std::max<int>(clipL, mr.left - dst.bounds.left);
        clipT = std::max<int>(clipT, mr.top - dst.bounds.top);
        clipR = std::min<int>(clipR, mr.right - dst.bounds.left);
        clipB = std::min<int>(clipB, mr.bottom - dst.bounds.top);
        if (rd16be(maskRgnBytes) > 10) complexMaskRgn = true;
    }

    int dstOffX = dstRect.left - dst.bounds.left;
    int dstOffY = dstRect.top  - dst.bounds.top;
    int dx0 = std::max(0, clipL - dstOffX);
    int dy0 = std::max(0, clipT - dstOffY);
    int dx1 = std::min(dw, clipR - dstOffX);
    int dy1 = std::min(dh, clipB - dstOffY);
    if (dx0 >= dx1 || dy0 >= dy1) return;

    int cw = dx1 - dx0;
    int ch = dy1 - dy0;

    // Check if currentPort has complex non-rectangular clip/vis regions
    bool complexCurClip = false;
    if (dstMatchesCurPort) {
        if (curClipRgnH && mem_.derefHandle(curClipRgnH) && mem_.read16(mem_.derefHandle(curClipRgnH)) > 10)
            complexCurClip = true;
        if (curVisRgnH && mem_.derefHandle(curVisRgnH) && mem_.read16(mem_.derefHandle(curVisRgnH)) > 10)
            complexCurClip = true;
    }

    // Build reusable pixel mask buffer ONLY when a non-rectangular region is active
    bool useRgnMask = complexMaskRgn || complexCurClip;
    if (useRgnMask) {
        size_t msz = static_cast<size_t>(cw * ch);
        rgnMaskBuf_.assign(msz, 1);
        auto applyRgnFilter = [&](auto rasterFn) {
            // Intersect rgnMaskBuf_ with rasterized region (use bit 2 as temp mark)
            int baseLocalX = dstRect.left + dx0;
            int baseLocalY = dstRect.top  + dy0;
            rasterFn([&](int ly, int lx0, int lx1) {
                int ry = ly - baseLocalY;
                if (ry < 0 || ry >= ch) return;
                int rx0 = std::max(0, lx0 - baseLocalX);
                int rx1 = std::min(cw, lx1 - baseLocalX);
                uint8_t* row = rgnMaskBuf_.data() + static_cast<size_t>(ry * cw);
                for (int rx = rx0; rx < rx1; ++rx) row[rx] |= 2u;
            });
            for (size_t i = 0; i < msz; ++i) {
                rgnMaskBuf_[i] = ((rgnMaskBuf_[i] & 3u) == 3u) ? 1u : 0u;
            }
        };
        if (complexMaskRgn && maskRgnH) {
            applyRgnFilter([&](auto&& fn) { qd_.rasterizeRegion(maskRgnH, fn); });
        }
        if (complexMaskRgn && maskRgnBytes) {
            applyRgnFilter([&](auto&& fn) { QuickDraw::rasterizeRegionBytes(maskRgnBytes, maskRgnLen, fn); });
        }
        if (complexCurClip && curClipRgnH && mem_.read16(mem_.derefHandle(curClipRgnH)) > 10) {
            applyRgnFilter([&](auto&& fn) { qd_.rasterizeRegion(curClipRgnH, fn); });
        }
        if (complexCurClip && curVisRgnH && mem_.read16(mem_.derefHandle(curVisRgnH)) > 10) {
            applyRgnFilter([&](auto&& fn) { qd_.rasterizeRegion(curVisRgnH, fn); });
        }
    }

    // Extract ditherCopy (0x40) flag and base transfer mode
    const bool useDither = (mode & 0x40) != 0;
    int baseMode = mode & ~0x40;
    bool deepMaskBlend = (hasMaskBits && maskPixelSize > 1);
    bool isColorCurPort = (currentPort && isColorPort(currentPort));
    bool indexed8FastModes = (!deepMaskBlend && srcPixelSize <= 8 && dst.pixelSize == 8 &&
                              (baseMode == srcCopy || baseMode == srcOr ||
                               baseMode == srcXor || baseMode == srcBic ||
                               baseMode == transparent ||
                               (srcPixelSize == 1 && baseMode >= 0 && baseMode <= 7)));
    bool mono1To1Fast = (!deepMaskBlend && srcPixelSize == 1 && dst.pixelSize == 1 && baseMode >= 0 && baseMode <= 7);
    bool needPortIndices = (!mono1To1Fast) &&
                           ((!indexed8FastModes) || (srcPixelSize == 1) ||
                            (baseMode == transparent) || (baseMode == srcBic));
    bool needDstInv = false;
    if (dst.pixelSize <= 8 && !mono1To1Fast) {
        if (!indexed8FastModes || deepMaskBlend) {
            needDstInv = true;
        } else {
            if (srcPixelSize > 1 && !srcClutIdentity && srcClut && srcClutCount > 0) needDstInv = true;
            if (needPortIndices && !isColorCurPort) needDstInv = true;
        }
    }
    bool needDstClut = (!mono1To1Fast) &&
                       (needDstInv || deepMaskBlend || (dst.pixelSize > 8) ||
                        (baseMode == transparent || baseMode == srcOr || baseMode == srcBic) ||
                        !indexed8FastModes);

    const MacRGB16* dstClut = activeClut_.data();
    int dstClutCount = activeClutCount_;
    const uint8_t* dstInv444 = invTable444_.data();

    if (needDstClut) {
        if (dst.pixelSize <= 8 && dst.pmTable != 0) {
            resolveCachedColorTable(dst.pmTable, needDstInv, dstClut, dstClutCount, dstInv444);
        } else if (needDstInv) {
            ensureActiveInvTable();
            dstClut = activeClut_.data();
            dstClutCount = activeClutCount_;
            dstInv444 = invTable444_.data();
        }
    }

    // Current port foreground/background colors (only look up when needed)
    MacRGB16 portFg16 = needPortIndices ? getRGBForeColor(currentPort) : MacRGB16{0, 0, 0};
    MacRGB16 portBk16 = needPortIndices ? getRGBBackColor(currentPort) : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF};
    uint8_t portFgIdx = 255;
    uint8_t portBkIdx = 0;
    if (needPortIndices) {
        portFgIdx = isColorCurPort
                        ? static_cast<uint8_t>(mem_.read32(currentPort + 80) & 0xFFu)
                        : lookupInvTable444(dstInv444, portFg16);
        portBkIdx = isColorCurPort
                        ? static_cast<uint8_t>(mem_.read32(currentPort + 84) & 0xFFu)
                        : lookupInvTable444(dstInv444, portBk16);
    }

    // Precompute 256-entry CLUT remap & transparent/white masks only when needed (zero work for identity srcCopy!)
    uint8_t remap[256];
    uint8_t isTrans[256];
    uint8_t isWhite[256];
    bool effectiveIdentity = srcClutIdentity;

    if (srcPixelSize <= 8 && dst.pixelSize <= 8) {
        if (srcPixelSize == 1) {
            remap[0] = portBkIdx;
            remap[1] = portFgIdx;
            isTrans[0] = 1; isTrans[1] = 0;
            isWhite[0] = 1; isWhite[1] = 0;
            effectiveIdentity = false;
        } else {
            int maxEntries = (1 << srcPixelSize);
            bool needRemapTable = !(effectiveIdentity || !srcClut || srcClutCount <= 0);
            if (!needRemapTable) {
                effectiveIdentity = true;
                if (baseMode != srcCopy || srcPixelSize != 8) {
                    for (int i = 0; i < maxEntries; ++i) remap[i] = static_cast<uint8_t>(i);
                }
            } else {
                effectiveIdentity = true;
                for (int i = 0; i < maxEntries; ++i) {
                    MacRGB16 c = (i < srcClutCount) ? srcClut[i] : MacRGB16{0, 0, 0};
                    uint8_t mapped = lookupInvTable444(dstInv444, c);
                    remap[i] = mapped;
                    if (mapped != static_cast<uint8_t>(i)) effectiveIdentity = false;
                }
            }
            if (baseMode == transparent || baseMode == srcOr || baseMode == srcBic || !indexed8FastModes) {
                for (int i = 0; i < maxEntries; ++i) {
                    uint8_t mapped = effectiveIdentity ? static_cast<uint8_t>(i) : remap[i];
                    MacRGB16 c = (!effectiveIdentity && srcClut && i < srcClutCount)
                                     ? srcClut[i]
                                     : (i < dstClutCount ? dstClut[i] : MacRGB16{0, 0, 0});
                    bool eqBk = (mapped == portBkIdx) ||
                                ((c.r >> 8) == (portBk16.r >> 8) &&
                                 (c.g >> 8) == (portBk16.g >> 8) &&
                                 (c.b >> 8) == (portBk16.b >> 8));
                    isTrans[i] = eqBk ? 1 : 0;
                    isWhite[i] = ((c.r >> 8) == 255 && (c.g >> 8) == 255 && (c.b >> 8) == 255) ? 1 : 0;
                }
            }
        }
    }

    // Resolve host pointers for ultra-fast row access
    int srcSurfH = std::max(1, std::max(srcBounds.height(), srcRect.bottom - srcBounds.top));
    const uint8_t* srcHost = srcHostPtr ? srcHostPtr
                                        : resolveHostPtr(srcBaseAddr, static_cast<uint32_t>(srcSurfH * srcRowBytes));
    uint8_t* dstHost = resolveHostPtr(dst.baseAddr, static_cast<uint32_t>(dstSurfH * dst.rowBytes));

    int maskSurfH = hasMaskBits ? std::max(1, std::max(maskBounds.height(), maskRect.bottom - maskBounds.top)) : 0;
    const uint8_t* maskHost = hasMaskBits
                                  ? (maskHostPtr ? maskHostPtr
                                                 : resolveHostPtr(maskBaseAddr, static_cast<uint32_t>(maskSurfH * maskRowBytes)))
                                  : nullptr;

    bool unscaled = (sw == dw && sh == dh);
    bool unscaledMask = (!hasMaskBits) || (mw == dw && mh == dh);
    bool sameBuffer = (!srcHostPtr) && (srcBaseAddr == dst.baseAddr);

    // =====================================================================
    // ULTRA-FAST PATH: 8-bit -> 8-bit Unscaled Blit (DinoPark main path!)
    // =====================================================================
    if (srcPixelSize == 8 && dst.pixelSize == 8 && unscaled && unscaledMask &&
        srcHost && dstHost && !useRgnMask &&
        (baseMode == srcCopy || baseMode == transparent || baseMode == srcOr)) {

        int srcBaseX = srcRect.left + dx0 - srcBounds.left;
        int srcBaseY = srcRect.top  + dy0 - srcBounds.top;
        int dstBaseX = dstOffX + dx0;
        int dstBaseY = dstOffY + dy0;

        // Clip source bounds cleanly
        if (srcBaseX < 0) { int d = -srcBaseX; srcBaseX = 0; dstBaseX += d; cw -= d; dx0 += d; }
        if (srcBaseY < 0) { int d = -srcBaseY; srcBaseY = 0; dstBaseY += d; ch -= d; dy0 += d; }
        int srcMaxW = std::min(srcRowBytes, srcBounds.width() > 0 ? srcBounds.width() : srcRowBytes);
        if (srcBaseX + cw > srcMaxW) cw = srcMaxW - srcBaseX;
        if (srcBaseY + ch > srcSurfH) ch = srcSurfH - srcBaseY;
        if (cw <= 0 || ch <= 0) return;

        bool reverseY = sameBuffer && (dstBaseY > srcBaseY);

        if (!hasMaskBits && baseMode == srcCopy && effectiveIdentity) {
            // Pure memmove per row (~10 microseconds for fullscreen 640x480!)
            for (int i = 0; i < ch; ++i) {
                int ry = reverseY ? (ch - 1 - i) : i;
                const uint8_t* sRow = srcHost + (srcBaseY + ry) * srcRowBytes + srcBaseX;
                uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;
                std::memmove(dRow, sRow, static_cast<size_t>(cw));
            }
            if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
                mem_.markVramDirty();
            }
            return;
        }

        // If overlapping horizontally in same buffer with non-identity/transparent, copy source to scratch first
        const uint8_t* sBuf = srcHost;
        int sStride = srcRowBytes;
        int sOffX = srcBaseX;
        int sOffY = srcBaseY;
        if (sameBuffer) {
            size_t need = static_cast<size_t>(cw * ch);
            if (copyTmpBuf_.size() < need) copyTmpBuf_.resize(need);
            for (int ry = 0; ry < ch; ++ry) {
                std::memcpy(copyTmpBuf_.data() + static_cast<size_t>(ry * cw),
                            srcHost + (srcBaseY + ry) * srcRowBytes + srcBaseX,
                            static_cast<size_t>(cw));
            }
            sBuf = copyTmpBuf_.data();
            sStride = cw;
            sOffX = 0;
            sOffY = 0;
        }

        if (!hasMaskBits) {
            for (int ry = 0; ry < ch; ++ry) {
                const uint8_t* sRow = sBuf + (sOffY + ry) * sStride + sOffX;
                uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;
                if (baseMode == srcCopy) {
                    for (int rx = 0; rx < cw; ++rx) dRow[rx] = remap[sRow[rx]];
                } else if (baseMode == transparent) {
                    for (int rx = 0; rx < cw; ++rx) {
                        uint8_t p = sRow[rx];
                        if (!isTrans[p]) dRow[rx] = remap[p];
                    }
                } else { // srcOr
                    for (int rx = 0; rx < cw; ++rx) {
                        uint8_t p = sRow[rx];
                        if (!isWhite[p]) dRow[rx] = remap[p];
                    }
                }
            }
        } else if (maskHost && maskPixelSize == 1) {
            int mBaseX = maskRect.left + dx0 - maskBounds.left;
            int mBaseY = maskRect.top  + dy0 - maskBounds.top;
            int rxStart = std::max(0, -mBaseX);
            int rxEnd   = std::min(cw, maskRowBytes * 8 - mBaseX);
            if (rxStart < rxEnd) {
                for (int ry = 0; ry < ch; ++ry) {
                    int my = mBaseY + ry;
                    if (my < 0 || my >= maskSurfH) continue;
                    const uint8_t* sRow = sBuf + (sOffY + ry) * sStride + sOffX;
                    const uint8_t* mRow = maskHost + my * maskRowBytes;
                    uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;
                    if (baseMode == srcCopy && effectiveIdentity) {
                        for (int rx = rxStart; rx < rxEnd; ++rx) {
                            int mx = mBaseX + rx;
                            if (mRow[mx >> 3] & (0x80u >> (mx & 7))) {
                                dRow[rx] = sRow[rx];
                            }
                        }
                    } else if (baseMode == srcCopy) {
                        for (int rx = rxStart; rx < rxEnd; ++rx) {
                            int mx = mBaseX + rx;
                            if (mRow[mx >> 3] & (0x80u >> (mx & 7))) {
                                dRow[rx] = remap[sRow[rx]];
                            }
                        }
                    } else if (baseMode == transparent) {
                        for (int rx = rxStart; rx < rxEnd; ++rx) {
                            int mx = mBaseX + rx;
                            if (mRow[mx >> 3] & (0x80u >> (mx & 7))) {
                                uint8_t p = sRow[rx];
                                if (!isTrans[p]) dRow[rx] = remap[p];
                            }
                        }
                    } else { // srcOr
                        for (int rx = rxStart; rx < rxEnd; ++rx) {
                            int mx = mBaseX + rx;
                            if (mRow[mx >> 3] & (0x80u >> (mx & 7))) {
                                uint8_t p = sRow[rx];
                                if (!isWhite[p]) dRow[rx] = remap[p];
                            }
                        }
                    }
                }
            }
        } else {
            // Fall through to general path if mask is unusual depth
            goto general_path;
        }

        if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
            mem_.markVramDirty();
        }
        return;
    }

    // =====================================================================
    // ULTRA-FAST PATH: 1-bit -> 8-bit Unscaled Blit (Shufflepuck Cafe & B&W -> 256c!)
    // =====================================================================
    if (srcPixelSize == 1 && dst.pixelSize == 8 && unscaled && unscaledMask &&
        srcHost && dstHost && !useRgnMask && !sameBuffer &&
        ((baseMode >= 0 && baseMode <= 7) || baseMode == transparent) &&
        (!hasMaskBits || (maskHost && maskPixelSize == 1))) {

        int srcBaseX = srcRect.left + dx0 - srcBounds.left;
        int srcBaseY = srcRect.top  + dy0 - srcBounds.top;
        int dstBaseX = dstOffX + dx0;
        int dstBaseY = dstOffY + dy0;
        int srcMaxW  = srcRowBytes * 8;

        if (srcBaseX < 0) { int d = -srcBaseX; srcBaseX = 0; dstBaseX += d; cw -= d; dx0 += d; }
        if (srcBaseY < 0) { int d = -srcBaseY; srcBaseY = 0; dstBaseY += d; ch -= d; dy0 += d; }
        if (srcBaseX + cw > srcMaxW) cw = srcMaxW - srcBaseX;
        if (srcBaseY + ch > srcSurfH) ch = srcSurfH - srcBaseY;
        if (cw <= 0 || ch <= 0) return;

        int op = (baseMode == transparent) ? 1 : (baseMode & 3);
        uint8_t xorMask = (baseMode >= 4 && baseMode <= 7) ? 0xFFu : 0x00u;
        uint8_t fg = portFgIdx;
        uint8_t bg = portBkIdx;

        auto applySingleBit = [op, fg, bg](uint8_t& dstPx, bool bit) {
            if (op == 0) dstPx = bit ? fg : bg;
            else if (op == 1) { if (bit) dstPx = fg; }
            else if (op == 2) { if (bit) dstPx ^= 0xFFu; }
            else { if (bit) dstPx = bg; }
        };

        if (!hasMaskBits) {
            int lead = (8 - (srcBaseX & 7)) & 7;
            if (lead > cw) lead = cw;
            int midBytes = (cw - lead) >> 3;
            int tailStart = lead + (midBytes << 3);

            for (int ry = 0; ry < ch; ++ry) {
                const uint8_t* sRow = srcHost + (srcBaseY + ry) * srcRowBytes;
                uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;

                // Leading unaligned bits (0..7)
                for (int rx = 0; rx < lead; ++rx) {
                    int sx = srcBaseX + rx;
                    bool bit = (((sRow[sx >> 3] ^ xorMask) & (0x80u >> (sx & 7))) != 0);
                    applySingleBit(dRow[rx], bit);
                }

                // Byte-aligned 8-pixel chunks
                const uint8_t* sp = sRow + ((srcBaseX + lead) >> 3);
                uint8_t* d = dRow + lead;
                if (op == 0) {
                    for (int bi = 0; bi < midBytes; ++bi, d += 8) {
                        uint8_t b = sp[bi] ^ xorMask;
                        if (b == 0x00u) {
                            std::memset(d, bg, 8);
                        } else if (b == 0xFFu) {
                            std::memset(d, fg, 8);
                        } else {
                            d[0] = (b & 0x80u) ? fg : bg;
                            d[1] = (b & 0x40u) ? fg : bg;
                            d[2] = (b & 0x20u) ? fg : bg;
                            d[3] = (b & 0x10u) ? fg : bg;
                            d[4] = (b & 0x08u) ? fg : bg;
                            d[5] = (b & 0x04u) ? fg : bg;
                            d[6] = (b & 0x02u) ? fg : bg;
                            d[7] = (b & 0x01u) ? fg : bg;
                        }
                    }
                } else if (op == 1) {
                    for (int bi = 0; bi < midBytes; ++bi, d += 8) {
                        uint8_t b = sp[bi] ^ xorMask;
                        if (b == 0x00u) continue;
                        if (b == 0xFFu) { std::memset(d, fg, 8); continue; }
                        if (b & 0x80u) d[0] = fg;
                        if (b & 0x40u) d[1] = fg;
                        if (b & 0x20u) d[2] = fg;
                        if (b & 0x10u) d[3] = fg;
                        if (b & 0x08u) d[4] = fg;
                        if (b & 0x04u) d[5] = fg;
                        if (b & 0x02u) d[6] = fg;
                        if (b & 0x01u) d[7] = fg;
                    }
                } else if (op == 2) {
                    for (int bi = 0; bi < midBytes; ++bi, d += 8) {
                        uint8_t b = sp[bi] ^ xorMask;
                        if (b == 0x00u) continue;
                        if (b == 0xFFu) {
                            for (int k = 0; k < 8; ++k) d[k] ^= 0xFFu;
                            continue;
                        }
                        if (b & 0x80u) d[0] ^= 0xFFu;
                        if (b & 0x40u) d[1] ^= 0xFFu;
                        if (b & 0x20u) d[2] ^= 0xFFu;
                        if (b & 0x10u) d[3] ^= 0xFFu;
                        if (b & 0x08u) d[4] ^= 0xFFu;
                        if (b & 0x04u) d[5] ^= 0xFFu;
                        if (b & 0x02u) d[6] ^= 0xFFu;
                        if (b & 0x01u) d[7] ^= 0xFFu;
                    }
                } else { // op == 3 (srcBic / notSrcBic)
                    for (int bi = 0; bi < midBytes; ++bi, d += 8) {
                        uint8_t b = sp[bi] ^ xorMask;
                        if (b == 0x00u) continue;
                        if (b == 0xFFu) { std::memset(d, bg, 8); continue; }
                        if (b & 0x80u) d[0] = bg;
                        if (b & 0x40u) d[1] = bg;
                        if (b & 0x20u) d[2] = bg;
                        if (b & 0x10u) d[3] = bg;
                        if (b & 0x08u) d[4] = bg;
                        if (b & 0x04u) d[5] = bg;
                        if (b & 0x02u) d[6] = bg;
                        if (b & 0x01u) d[7] = bg;
                    }
                }

                // Trailing bits (0..7)
                for (int rx = tailStart; rx < cw; ++rx) {
                    int sx = srcBaseX + rx;
                    bool bit = (((sRow[sx >> 3] ^ xorMask) & (0x80u >> (sx & 7))) != 0);
                    applySingleBit(dRow[rx], bit);
                }
            }
        } else {
            // 1-bit source + 1-bit mask -> 8-bit dst
            int mBaseX = maskRect.left + dx0 - maskBounds.left;
            int mBaseY = maskRect.top  + dy0 - maskBounds.top;
            int rxStart = std::max(0, -mBaseX);
            int rxEnd   = std::min(cw, maskRowBytes * 8 - mBaseX);
            if (rxStart < rxEnd) {
                for (int ry = 0; ry < ch; ++ry) {
                    int my = mBaseY + ry;
                    if (my < 0 || my >= maskSurfH) continue;
                    const uint8_t* sRow = srcHost + (srcBaseY + ry) * srcRowBytes;
                    const uint8_t* mRow = maskHost + my * maskRowBytes;
                    uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;
                    for (int rx = rxStart; rx < rxEnd; ++rx) {
                        int mx = mBaseX + rx;
                        if ((mRow[mx >> 3] & (0x80u >> (mx & 7))) == 0) continue;
                        int sx = srcBaseX + rx;
                        bool bit = (((sRow[sx >> 3] ^ xorMask) & (0x80u >> (sx & 7))) != 0);
                        applySingleBit(dRow[rx], bit);
                    }
                }
            }
        }

        if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
            mem_.markVramDirty();
        }
        return;
    }

    // =====================================================================
    // ULTRA-FAST PATH: 1-bit -> 1-bit Unscaled Blit (MacPaint offscreen BitMaps!)
    // =====================================================================
    if (mono1To1Fast && unscaled && !hasMaskBits && srcHost && dstHost && !useRgnMask) {
        int srcBaseX = srcRect.left + dx0 - srcBounds.left;
        int srcBaseY = srcRect.top  + dy0 - srcBounds.top;
        int dstBaseX = dstOffX + dx0;
        int dstBaseY = dstOffY + dy0;
        int srcMaxW  = srcRowBytes * 8;
        int dstMaxW  = dst.rowBytes * 8;

        if (srcBaseX < 0) { int d = -srcBaseX; srcBaseX = 0; dstBaseX += d; cw -= d; }
        if (srcBaseY < 0) { int d = -srcBaseY; srcBaseY = 0; dstBaseY += d; ch -= d; }
        if (dstBaseX < 0) { int d = -dstBaseX; dstBaseX = 0; srcBaseX += d; cw -= d; }
        if (dstBaseY < 0) { int d = -dstBaseY; dstBaseY = 0; srcBaseY += d; ch -= d; }
        if (srcBaseX + cw > srcMaxW) cw = srcMaxW - srcBaseX;
        if (dstBaseX + cw > dstMaxW) cw = dstMaxW - dstBaseX;
        if (srcBaseY + ch > srcSurfH) ch = srcSurfH - srcBaseY;
        if (dstBaseY + ch > dstSurfH) ch = dstSurfH - dstBaseY;
        if (cw <= 0 || ch <= 0) return;

        // Snapshot source rows on overlapping self-blit
        const uint8_t* sBuf = srcHost;
        int sStride = srcRowBytes;
        int sOffY = srcBaseY;
        if (sameBuffer) {
            size_t need = static_cast<size_t>(ch) * static_cast<size_t>(srcRowBytes);
            if (copyTmpBuf_.size() < need) copyTmpBuf_.resize(need);
            std::memcpy(copyTmpBuf_.data(), srcHost + srcBaseY * srcRowBytes, need);
            sBuf = copyTmpBuf_.data();
            sOffY = 0;
        }

        int op = baseMode & 3;
        uint8_t xorMask = (baseMode >= 4) ? 0xFFu : 0x00u;
        int dstFirstByte = dstBaseX >> 3;
        int dstLastByte  = (dstBaseX + cw - 1) >> 3;
        uint8_t leftMask  = static_cast<uint8_t>(0xFFu >> (dstBaseX & 7));
        uint8_t rightMask = static_cast<uint8_t>(0xFFu << (7 - ((dstBaseX + cw - 1) & 7)));
        int bitDelta = (srcBaseX & 7) - (dstBaseX & 7); // -7..+7
        int srcStartByte = (srcBaseX >> 3) - dstFirstByte;

        auto applyByte = [op](uint8_t& dstB, uint8_t srcB, uint8_t mask) {
            if (op == 0)      dstB = static_cast<uint8_t>((dstB & ~mask) | (srcB & mask));
            else if (op == 1) dstB |= static_cast<uint8_t>(srcB & mask);
            else if (op == 2) dstB ^= static_cast<uint8_t>(srcB & mask);
            else              dstB &= static_cast<uint8_t>(~(srcB & mask));
        };

        for (int ry = 0; ry < ch; ++ry) {
            const uint8_t* sRow = sBuf + (sOffY + ry) * sStride;
            uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes;
            if (bitDelta == 0) {
                if (dstFirstByte == dstLastByte) {
                    uint8_t sb = sRow[dstFirstByte + srcStartByte] ^ xorMask;
                    applyByte(dRow[dstFirstByte], sb, static_cast<uint8_t>(leftMask & rightMask));
                } else {
                    applyByte(dRow[dstFirstByte], sRow[dstFirstByte + srcStartByte] ^ xorMask, leftMask);
                    if (op == 0 && xorMask == 0 && dstLastByte > dstFirstByte + 1) {
                        std::memcpy(dRow + dstFirstByte + 1,
                                    sRow + dstFirstByte + 1 + srcStartByte,
                                    static_cast<size_t>(dstLastByte - dstFirstByte - 1));
                    } else {
                        for (int db = dstFirstByte + 1; db < dstLastByte; ++db) {
                            applyByte(dRow[db], sRow[db + srcStartByte] ^ xorMask, 0xFFu);
                        }
                    }
                    applyByte(dRow[dstLastByte], sRow[dstLastByte + srcStartByte] ^ xorMask, rightMask);
                }
            } else {
                // Shifted byte-at-a-time extraction (8 pixels per iteration!)
                int shift = (bitDelta > 0) ? bitDelta : (bitDelta + 8);
                int baseByteAdj = (bitDelta > 0) ? srcStartByte : (srcStartByte - 1);
                for (int db = dstFirstByte; db <= dstLastByte; ++db) {
                    uint8_t mask = 0xFFu;
                    if (db == dstFirstByte) mask &= leftMask;
                    if (db == dstLastByte)  mask &= rightMask;
                    int sbIdx = db + baseByteAdj;
                    uint8_t b0 = (sbIdx >= 0 && sbIdx < srcRowBytes) ? sRow[sbIdx] : 0u;
                    uint8_t b1 = (sbIdx + 1 >= 0 && sbIdx + 1 < srcRowBytes) ? sRow[sbIdx + 1] : 0u;
                    uint8_t sb = static_cast<uint8_t>(((b0 << shift) | (b1 >> (8 - shift))) ^ xorMask);
                    applyByte(dRow[db], sb, mask);
                }
            }
        }

        if (dst.baseAddr == mem_.screenBase()) {
            mem_.markDisplayDirty();
        }
        return;
    }

    // =====================================================================
    // FAST PATH: Direct 16->16 / 32->32 unscaled srcCopy memmove!
    // =====================================================================
    if ((srcPixelSize == 16 || srcPixelSize == 32) && dst.pixelSize == srcPixelSize &&
        unscaled && !hasMaskBits && srcHost && dstHost && !useRgnMask && baseMode == srcCopy) {
        int bpp = srcPixelSize >> 3;
        int srcBaseX = srcRect.left + dx0 - srcBounds.left;
        int srcBaseY = srcRect.top  + dy0 - srcBounds.top;
        int dstBaseX = dstOffX + dx0;
        int dstBaseY = dstOffY + dy0;
        int srcMaxW  = srcRowBytes / bpp;
        int dstMaxW  = dst.rowBytes / bpp;
        if (srcBaseX < 0) { int d = -srcBaseX; srcBaseX = 0; dstBaseX += d; cw -= d; }
        if (srcBaseY < 0) { int d = -srcBaseY; srcBaseY = 0; dstBaseY += d; ch -= d; }
        if (dstBaseX < 0) { int d = -dstBaseX; dstBaseX = 0; srcBaseX += d; cw -= d; }
        if (dstBaseY < 0) { int d = -dstBaseY; dstBaseY = 0; srcBaseY += d; ch -= d; }
        if (srcBaseX + cw > srcMaxW) cw = srcMaxW - srcBaseX;
        if (dstBaseX + cw > dstMaxW) cw = dstMaxW - dstBaseX;
        if (srcBaseY + ch > srcSurfH) ch = srcSurfH - srcBaseY;
        if (dstBaseY + ch > dstSurfH) ch = dstSurfH - dstBaseY;
        if (cw <= 0 || ch <= 0) return;

        bool reverseY = sameBuffer && (dstBaseY > srcBaseY);
        size_t copyBytes = static_cast<size_t>(cw) * static_cast<size_t>(bpp);
        for (int i = 0; i < ch; ++i) {
            int ry = reverseY ? (ch - 1 - i) : i;
            std::memmove(dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX * bpp,
                         srcHost + (srcBaseY + ry) * srcRowBytes + srcBaseX * bpp,
                         copyBytes);
        }
        if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
            mem_.markVramDirty();
        }
        return;
    }

    // =====================================================================
    // FAST PATH: Direct 32->8 & 16->8 unscaled srcCopy / ditherCopy / transparent!
    // =====================================================================
    if ((srcPixelSize == 32 || srcPixelSize == 16) && dst.pixelSize == 8 &&
        unscaled && !hasMaskBits && srcHost && dstHost && !useRgnMask && !sameBuffer &&
        (baseMode == srcCopy || baseMode == transparent)) {
        int bpp = srcPixelSize >> 3;
        int srcBaseX = srcRect.left + dx0 - srcBounds.left;
        int srcBaseY = srcRect.top  + dy0 - srcBounds.top;
        int dstBaseX = dstOffX + dx0;
        int dstBaseY = dstOffY + dy0;
        int srcMaxW  = srcRowBytes / bpp;
        if (srcBaseX < 0) { int d = -srcBaseX; srcBaseX = 0; dstBaseX += d; cw -= d; }
        if (srcBaseY < 0) { int d = -srcBaseY; srcBaseY = 0; dstBaseY += d; ch -= d; }
        if (srcBaseX + cw > srcMaxW) cw = srcMaxW - srcBaseX;
        if (srcBaseY + ch > srcSurfH) ch = srcSurfH - srcBaseY;
        if (cw <= 0 || ch <= 0) return;

        uint8_t bkR = static_cast<uint8_t>(portBk16.r >> 8);
        uint8_t bkG = static_cast<uint8_t>(portBk16.g >> 8);
        uint8_t bkB = static_cast<uint8_t>(portBk16.b >> 8);
        for (int ry = 0; ry < ch; ++ry) {
            const uint8_t* sRow = srcHost + (srcBaseY + ry) * srcRowBytes + srcBaseX * bpp;
            uint8_t* dRow = dstHost + (dstBaseY + ry) * dst.rowBytes + dstBaseX;
            int gy = dstBaseY + ry;
            if (srcPixelSize == 32) {
                if (baseMode == srcCopy && !useDither) {
                    for (int rx = 0; rx < cw; ++rx) {
                        const uint8_t* sp = sRow + rx * 4;
                        dRow[rx] = dstInv444[((sp[1] >> 4) << 8) | ((sp[2] >> 4) << 4) | (sp[3] >> 4)];
                    }
                } else if (baseMode == srcCopy) {
                    for (int rx = 0; rx < cw; ++rx) {
                        const uint8_t* sp = sRow + rx * 4;
                        MacRGB16 sc{static_cast<uint16_t>(sp[1] * 257u),
                                    static_cast<uint16_t>(sp[2] * 257u),
                                    static_cast<uint16_t>(sp[3] * 257u)};
                        dRow[rx] = ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, dstBaseX + rx, gy);
                    }
                } else if (!useDither) {
                    for (int rx = 0; rx < cw; ++rx) {
                        const uint8_t* sp = sRow + rx * 4;
                        if (sp[1] == bkR && sp[2] == bkG && sp[3] == bkB) continue;
                        dRow[rx] = dstInv444[((sp[1] >> 4) << 8) | ((sp[2] >> 4) << 4) | (sp[3] >> 4)];
                    }
                } else {
                    for (int rx = 0; rx < cw; ++rx) {
                        const uint8_t* sp = sRow + rx * 4;
                        if (sp[1] == bkR && sp[2] == bkG && sp[3] == bkB) continue;
                        MacRGB16 sc{static_cast<uint16_t>(sp[1] * 257u),
                                    static_cast<uint16_t>(sp[2] * 257u),
                                    static_cast<uint16_t>(sp[3] * 257u)};
                        dRow[rx] = ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, dstBaseX + rx, gy);
                    }
                }
            } else {
                if (baseMode == srcCopy && !useDither) {
                    for (int rx = 0; rx < cw; ++rx) {
                        MacRGB16 sc = unpackRGB555_16(rd16be(sRow + rx * 2));
                        dRow[rx] = lookupInvTable444(dstInv444, sc);
                    }
                } else if (baseMode == srcCopy) {
                    for (int rx = 0; rx < cw; ++rx) {
                        MacRGB16 sc = unpackRGB555_16(rd16be(sRow + rx * 2));
                        dRow[rx] = ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, dstBaseX + rx, gy);
                    }
                } else {
                    for (int rx = 0; rx < cw; ++rx) {
                        MacRGB16 sc = unpackRGB555_16(rd16be(sRow + rx * 2));
                        if ((sc.r >> 8) == bkR && (sc.g >> 8) == bkG && (sc.b >> 8) == bkB) continue;
                        dRow[rx] = useDither ? ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, dstBaseX + rx, gy)
                                             : lookupInvTable444(dstInv444, sc);
                    }
                }
            }
        }
        if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
            mem_.markVramDirty();
        }
        return;
    }

general_path:
    // Handle overlapping self-blit safely for general path
    const uint8_t* effSrcHost = srcHost;
    uint32_t effSrcBase = srcBaseAddr;
    int effSrcRB = srcRowBytes;
    MacRect effSrcBounds = srcBounds;
    if (sameBuffer) {
        int sTop = std::max<int>(0, srcRect.top - srcBounds.top);
        int sBot = std::min<int>(srcSurfH, srcRect.bottom - srcBounds.top);
        int rows = std::max(0, sBot - sTop);
        size_t need = static_cast<size_t>(rows) * static_cast<size_t>(srcRowBytes);
        if (copyTmpBuf_.size() < need) copyTmpBuf_.resize(need);
        if (srcHost && need > 0) {
            std::memcpy(copyTmpBuf_.data(), srcHost + sTop * srcRowBytes, need);
        } else {
            for (int r = 0; r < rows; ++r) {
                mem_.readBytes(srcBaseAddr + static_cast<uint32_t>((sTop + r) * srcRowBytes),
                               copyTmpBuf_.data() + static_cast<size_t>(r * srcRowBytes),
                               static_cast<uint32_t>(srcRowBytes));
            }
        }
        effSrcHost = copyTmpBuf_.data();
        effSrcBase = 0;
        effSrcBounds.top = static_cast<int16_t>(srcBounds.top + sTop);
        effSrcBounds.bottom = static_cast<int16_t>(srcBounds.top + sBot);
        srcSurfH = rows;
    }

    int srcMaxPxW = (srcRowBytes * 8) / std::max(1, srcPixelSize);
    int maskMaxPxW = hasMaskBits ? ((maskRowBytes * 8) / std::max(1, maskPixelSize)) : 0;
    const bool useBilinear = (!unscaled && (srcPixelSize == 16 || srcPixelSize == 32) &&
                              (useDither || baseMode == blend));
    const int srcCropX0 = std::max<int>(0, srcRect.left - effSrcBounds.left);
    const int srcCropY0 = std::max<int>(0, srcRect.top  - effSrcBounds.top);
    const int srcCropX1 = std::max(srcCropX0, std::min<int>(srcMaxPxW - 1, srcRect.right  - 1 - effSrcBounds.left));
    const int srcCropY1 = std::max(srcCropY0, std::min<int>(srcSurfH  - 1, srcRect.bottom - 1 - effSrcBounds.top));

    auto decodeDirectRGB16 = [&](const uint8_t* rowH, uint32_t rowA, int x) -> MacRGB16 {
        uint32_t px = readPixelFromRow(mem_, rowH, rowA, x, srcPixelSize);
        if (srcPixelSize == 16) return unpackRGB555_16(static_cast<uint16_t>(px));
        return toRGB16({static_cast<uint8_t>((px >> 16) & 0xFFu),
                        static_cast<uint8_t>((px >> 8)  & 0xFFu),
                        static_cast<uint8_t>(px & 0xFFu)});
    };

    // Resolve deep-mask ColorTable when maskPixelSize > 1 (CopyDeepMask per-channel blending!)
    MacRGB16 fallbackMaskClut[256];
    const MacRGB16* maskClut = nullptr;
    int maskClutCount = 0;
    if (deepMaskBlend && maskPixelSize <= 8) {
        const uint8_t* dummyInv = nullptr;
        if (maskPmTable != 0 && resolveCachedColorTable(maskPmTable, false, maskClut, maskClutCount, dummyInv)) {
            // Use mask's explicit ColorTable
        } else {
            fillGrayscaleCLUT(maskPixelSize, fallbackMaskClut, maskClutCount);
            maskClut = fallbackMaskClut;
        }
    }

    for (int ry = 0; ry < ch; ++ry) {
        int dy = dy0 + ry;
        int sy = unscaled ? (srcRect.top + dy - effSrcBounds.top)
                          : (srcRect.top + (dy * sh) / dh - effSrcBounds.top);
        int sy0 = sy, sy1 = sy, fy256 = 0;
        if (useBilinear) {
            double sfy = (static_cast<double>(dy) + 0.5) * static_cast<double>(sh) / static_cast<double>(dh) - 0.5
                         + static_cast<double>(srcRect.top - effSrcBounds.top);
            int iy = static_cast<int>(std::floor(sfy));
            double frac = sfy - static_cast<double>(iy);
            sy0 = std::clamp(iy,     srcCropY0, srcCropY1);
            sy1 = std::clamp(iy + 1, srcCropY0, srcCropY1);
            fy256 = std::clamp(static_cast<int>(std::round(frac * 256.0)), 0, 256);
            sy = sy0;
        }
        if (sy < 0 || sy >= srcSurfH) continue;

        int my = 0;
        const uint8_t* mRowHost = nullptr;
        uint32_t mRowAddr = 0;
        if (hasMaskBits) {
            my = unscaledMask ? (maskRect.top + dy - maskBounds.top)
                              : (maskRect.top + (dy * mh) / dh - maskBounds.top);
            if (my < 0 || my >= maskSurfH) continue;
            mRowHost = maskHost ? (maskHost + my * maskRowBytes) : nullptr;
            mRowAddr = maskBaseAddr + static_cast<uint32_t>(my * maskRowBytes);
        }

        const uint8_t* sRowHost  = effSrcHost ? (effSrcHost + sy  * effSrcRB) : nullptr;
        uint32_t sRowAddr        = effSrcBase + static_cast<uint32_t>(sy  * effSrcRB);
        const uint8_t* sRow1Host = (useBilinear && effSrcHost) ? (effSrcHost + sy1 * effSrcRB) : nullptr;
        uint32_t sRow1Addr       = effSrcBase + static_cast<uint32_t>(sy1 * effSrcRB);

        int gy = dstOffY + dy;
        uint8_t* dRowHost = dstHost ? (dstHost + gy * dst.rowBytes) : nullptr;
        uint32_t dRowAddr = dst.baseAddr + static_cast<uint32_t>(gy * dst.rowBytes);
        const uint8_t* rgnRow = useRgnMask ? (rgnMaskBuf_.data() + static_cast<size_t>(ry * cw)) : nullptr;

        for (int rx = 0; rx < cw; ++rx) {
            if (rgnRow && !rgnRow[rx]) continue;
            int dx = dx0 + rx;
            int gx = dstOffX + dx;

            bool partialDeepMask = false;
            MacRGB16 maskRGB{0, 0, 0};
            if (hasMaskBits) {
                int mx = unscaledMask ? (maskRect.left + dx - maskBounds.left)
                                      : (maskRect.left + (dx * mw) / dw - maskBounds.left);
                if (mx < 0 || mx >= maskMaxPxW) continue;
                uint32_t mv = readPixelFromRow(mem_, mRowHost, mRowAddr, mx, maskPixelSize);
                if (!deepMaskBlend) {
                    if (mv == 0) continue;
                } else {
                    if (maskPixelSize == 16) {
                        maskRGB = unpackRGB555_16(static_cast<uint16_t>(mv));
                    } else if (maskPixelSize == 32) {
                        maskRGB = toRGB16({static_cast<uint8_t>((mv >> 16) & 0xFF),
                                           static_cast<uint8_t>((mv >> 8) & 0xFF),
                                           static_cast<uint8_t>(mv & 0xFF)});
                    } else if (maskClut && static_cast<int>(mv) < maskClutCount) {
                        maskRGB = maskClut[mv];
                    } else {
                        maskRGB = {0xFFFF, 0xFFFF, 0xFFFF};
                    }
                    // Classic Mac CopyDeepMask: white mask = 100% dst (transparent), black = 100% src
                    if (maskRGB.r == 0xFFFFu && maskRGB.g == 0xFFFFu && maskRGB.b == 0xFFFFu) continue;
                    if (maskRGB.r != 0u || maskRGB.g != 0u || maskRGB.b != 0u) partialDeepMask = true;
                }
            }

            int sx = unscaled ? (srcRect.left + dx - effSrcBounds.left)
                              : (srcRect.left + (dx * sw) / dw - effSrcBounds.left);
            if (sx < 0 || sx >= srcMaxPxW) continue;

            uint32_t spix = readPixelFromRow(mem_, sRowHost, sRowAddr, sx, srcPixelSize);

            // Fast indexed -> indexed / 1-bit handling (skipped when partial deep-mask blend is active)
            if (!partialDeepMask && srcPixelSize <= 8 && dst.pixelSize == 8) {
                uint8_t p = static_cast<uint8_t>(spix);
                uint8_t mp = effectiveIdentity ? p : remap[p];
                if (baseMode == srcCopy) {
                    writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, mp);
                } else if (baseMode == srcOr) {
                    if (srcPixelSize == 1) {
                        if (p) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, portFgIdx);
                    } else {
                        if (!isWhite[p]) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, mp);
                    }
                } else if (baseMode == transparent) {
                    if (!isTrans[p]) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, mp);
                } else if (baseMode == srcXor) {
                    if (srcPixelSize == 1) {
                        if (p) {
                            uint32_t cur = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 8);
                            writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, cur ^ 0xFFu);
                        }
                    } else {
                        uint32_t cur = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 8);
                        writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, cur ^ mp);
                    }
                } else if (baseMode == srcBic) {
                    if ((srcPixelSize == 1 && p) || (srcPixelSize > 1 && !isWhite[p])) {
                        writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, portBkIdx);
                    }
                } else if (baseMode >= notSrcCopy && baseMode <= notSrcBic) {
                    int m = baseMode - 4;
                    if (srcPixelSize == 1) {
                        bool bit = (p == 0);
                        if (m == 0) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, bit ? portFgIdx : portBkIdx);
                        else if (m == 1 && bit) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, portFgIdx);
                        else if (m == 2 && bit) {
                            uint32_t cur = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 8);
                            writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, cur ^ 0xFFu);
                        } else if (m == 3 && bit) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, portBkIdx);
                    } else {
                        MacRGB16 sc = (srcClut && p < srcClutCount) ? srcClut[p] : dstClut[remap[p]];
                        invertColor(sc);
                        uint8_t inv = lookupInvTable444(dstInv444, sc);
                        if (m == 0) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, inv);
                        else if (m == 1) { if (inv != 0) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, inv); }
                        else if (m == 2) {
                            uint32_t cur = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 8);
                            writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, cur ^ inv);
                        } else if (m == 3) { if (inv != 0) writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, portBkIdx); }
                    }
                } else {
                    // Arithmetic transfer modes: blend(32), addPin(33), addOver(34), subPin(35), adMax(37), subOver(38), adMin(39)
                    uint32_t cur = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 8);
                    MacRGB16 sc = (srcPixelSize == 1) ? (p ? portFg16 : portBk16)
                                  : ((srcClut && p < srcClutCount) ? srcClut[p] : dstClut[remap[p]]);
                    MacRGB16 dc = (cur < static_cast<uint32_t>(dstClutCount)) ? dstClut[cur] : MacRGB16{0, 0, 0};
                    auto arith = [&](uint16_t s, uint16_t d, uint16_t op) -> uint16_t {
                        switch (baseMode) {
                            case blend:   return static_cast<uint16_t>((static_cast<uint32_t>(s) * op + static_cast<uint32_t>(d) * (0xFFFFu - op)) / 0xFFFFu);
                            case addPin:  return static_cast<uint16_t>(std::min<uint32_t>(op, static_cast<uint32_t>(s) + d));
                            case addOver: return static_cast<uint16_t>((static_cast<uint32_t>(s) + d) & 0xFFFFu);
                            case subPin:  return static_cast<uint16_t>(d > s ? std::max<uint32_t>(op, d - s) : op);
                            case subOver: return static_cast<uint16_t>((static_cast<uint32_t>(d) - s) & 0xFFFFu);
                            case adMax:   return std::max(s, d);
                            case adMin:   return std::min(s, d);
                            default:      return s;
                        }
                    };
                    MacRGB16 outC{arith(sc.r, dc.r, opColor_.r),
                                  arith(sc.g, dc.g, opColor_.g),
                                  arith(sc.b, dc.b, opColor_.b)};
                    writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, lookupInvTable444(dstInv444, outC));
                }
                continue;
            }

            // General RGB conversion path (16/32-bit direct RGB <-> 1/2/4/8/16/32-bit, all transfer modes!)
            MacRGB16 sc{};
            if (useBilinear) {
                double sfx = (static_cast<double>(dx) + 0.5) * static_cast<double>(sw) / static_cast<double>(dw) - 0.5
                             + static_cast<double>(srcRect.left - effSrcBounds.left);
                int ix = static_cast<int>(std::floor(sfx));
                int fx256 = std::clamp(static_cast<int>(std::round((sfx - static_cast<double>(ix)) * 256.0)), 0, 256);
                int sx0 = std::clamp(ix,     srcCropX0, srcCropX1);
                int sx1 = std::clamp(ix + 1, srcCropX0, srcCropX1);
                MacRGB16 c00 = decodeDirectRGB16(sRowHost,  sRowAddr,  sx0);
                MacRGB16 c10 = decodeDirectRGB16(sRowHost,  sRowAddr,  sx1);
                MacRGB16 c01 = decodeDirectRGB16(sRow1Host, sRow1Addr, sx0);
                MacRGB16 c11 = decodeDirectRGB16(sRow1Host, sRow1Addr, sx1);
                uint32_t wx0 = static_cast<uint32_t>(256 - fx256);
                uint32_t wx1 = static_cast<uint32_t>(fx256);
                uint32_t wy0 = static_cast<uint32_t>(256 - fy256);
                uint32_t wy1 = static_cast<uint32_t>(fy256);
                auto bilerp = [&](uint16_t v00, uint16_t v10, uint16_t v01, uint16_t v11) -> uint16_t {
                    uint32_t top = (static_cast<uint32_t>(v00) * wx0 + static_cast<uint32_t>(v10) * wx1 + 128u) >> 8;
                    uint32_t bot = (static_cast<uint32_t>(v01) * wx0 + static_cast<uint32_t>(v11) * wx1 + 128u) >> 8;
                    return static_cast<uint16_t>((top * wy0 + bot * wy1 + 128u) >> 8);
                };
                sc = {bilerp(c00.r, c10.r, c01.r, c11.r),
                      bilerp(c00.g, c10.g, c01.g, c11.g),
                      bilerp(c00.b, c10.b, c01.b, c11.b)};
            } else if (srcPixelSize == 16) {
                sc = unpackRGB555_16(static_cast<uint16_t>(spix));
            } else if (srcPixelSize == 32) {
                sc = toRGB16({static_cast<uint8_t>((spix >> 16) & 0xFF),
                              static_cast<uint8_t>((spix >> 8) & 0xFF),
                              static_cast<uint8_t>(spix & 0xFF)});
            } else if (srcPixelSize == 1) {
                sc = spix ? portFg16 : portBk16;
            } else if (srcClut && static_cast<int>(spix) < srcClutCount) {
                sc = srcClut[spix];
            } else if (static_cast<int>(spix) < dstClutCount) {
                sc = dstClut[spix];
            }

            if (baseMode == transparent &&
                (sc.r >> 8) == (portBk16.r >> 8) &&
                (sc.g >> 8) == (portBk16.g >> 8) &&
                (sc.b >> 8) == (portBk16.b >> 8)) {
                continue;
            }

            auto readDstRGB16 = [&]() -> MacRGB16 {
                uint32_t dpix = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, dst.pixelSize);
                if (dst.pixelSize == 16) return unpackRGB555_16(static_cast<uint16_t>(dpix));
                if (dst.pixelSize == 32) {
                    return toRGB16({static_cast<uint8_t>((dpix >> 16) & 0xFF),
                                    static_cast<uint8_t>((dpix >> 8) & 0xFF),
                                    static_cast<uint8_t>(dpix & 0xFF)});
                }
                if (dst.pixelSize == 1) {
                    if (dst.baseAddr == mem_.screenBase() && !mem_.indexedColorMode() && qd_.colorMode()) {
                        const uint8_t* cfb = qd_.colorFramebuffer();
                        if (cfb && gx >= 0 && gy >= 0 && gx < qd_.screenWidth() && gy < qd_.screenHeight()) {
                            size_t idx = (static_cast<size_t>(gy) * static_cast<size_t>(qd_.screenWidth()) +
                                          static_cast<size_t>(gx)) * 3u;
                            return toRGB16({cfb[idx], cfb[idx + 1u], cfb[idx + 2u]});
                        }
                    }
                    return dpix ? MacRGB16{0, 0, 0} : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF};
                }
                if (static_cast<int>(dpix) < dstClutCount) return dstClut[dpix];
                return MacRGB16{0, 0, 0};
            };

            // Apply Classic Mac transfer modes on direct/multi-depth RGB pixels (including non-indexed 24-bit RGB)
            const bool dstDirectRGB24 = (dst.pixelSize == 1 && dst.baseAddr == mem_.screenBase() &&
                                         !mem_.indexedColorMode() && qd_.colorMode());
            if (dst.pixelSize > 1 || dstDirectRGB24) {
                int effMode = baseMode;
                if (effMode >= notSrcCopy && effMode <= notSrcBic) {
                    invertColor(sc);
                    effMode -= 4;
                }
                if (effMode == srcOr) {
                    if ((srcPixelSize == 1 && spix == 0 && baseMode == srcOr) ||
                        (srcPixelSize == 1 && spix != 0 && baseMode == notSrcOr) ||
                        (srcPixelSize > 1 && (sc.r >> 8) == 255 && (sc.g >> 8) == 255 && (sc.b >> 8) == 255)) {
                        continue;
                    }
                } else if (effMode == srcBic) {
                    bool isBg = (srcPixelSize == 1)
                                    ? ((baseMode == srcBic) ? (spix == 0) : (spix != 0))
                                    : ((sc.r >> 8) == 255 && (sc.g >> 8) == 255 && (sc.b >> 8) == 255);
                    if (isBg) continue;
                    sc = portBk16;
                } else if (effMode == srcXor) {
                    MacRGB16 dc = readDstRGB16();
                    if (srcPixelSize == 1) {
                        bool bit = (baseMode == srcXor) ? (spix != 0) : (spix == 0);
                        if (!bit) continue;
                        sc = {static_cast<uint16_t>(~dc.r), static_cast<uint16_t>(~dc.g), static_cast<uint16_t>(~dc.b)};
                    } else {
                        sc = {static_cast<uint16_t>(sc.r ^ dc.r),
                              static_cast<uint16_t>(sc.g ^ dc.g),
                              static_cast<uint16_t>(sc.b ^ dc.b)};
                    }
                } else if (effMode == blend || effMode == addPin || effMode == addOver ||
                           effMode == subPin || effMode == subOver || effMode == adMax || effMode == adMin) {
                    MacRGB16 dc = readDstRGB16();
                    auto arith = [&](uint16_t s, uint16_t d, uint16_t op) -> uint16_t {
                        switch (effMode) {
                            case blend:   return static_cast<uint16_t>((static_cast<uint32_t>(s) * op + static_cast<uint32_t>(d) * (0xFFFFu - op)) / 0xFFFFu);
                            case addPin:  return static_cast<uint16_t>(std::min<uint32_t>(op, static_cast<uint32_t>(s) + d));
                            case addOver: return static_cast<uint16_t>((static_cast<uint32_t>(s) + d) & 0xFFFFu);
                            case subPin:  return static_cast<uint16_t>(d > s ? std::max<uint32_t>(op, d - s) : op);
                            case subOver: return static_cast<uint16_t>((static_cast<uint32_t>(d) - s) & 0xFFFFu);
                            case adMax:   return std::max(s, d);
                            case adMin:   return std::min(s, d);
                            default:      return s;
                        }
                    };
                    sc = {arith(sc.r, dc.r, opColor_.r),
                          arith(sc.g, dc.g, opColor_.g),
                          arith(sc.b, dc.b, opColor_.b)};
                }
            }

            if (partialDeepMask) {
                // Blend source RGB with destination RGB per channel using maskRGB (0=100% src, 0xFFFF=100% dst)
                MacRGB16 dc = readDstRGB16();
                auto blendCh = [](uint16_t s, uint16_t d, uint16_t m) -> uint16_t {
                    return static_cast<uint16_t>(
                        (static_cast<uint32_t>(s) * (0xFFFFu - m) + static_cast<uint32_t>(d) * m) / 0xFFFFu);
                };
                sc = {blendCh(sc.r, dc.r, maskRGB.r),
                      blendCh(sc.g, dc.g, maskRGB.g),
                      blendCh(sc.b, dc.b, maskRGB.b)};
            }

            if (dst.pixelSize == 1) {
                bool srcBit = (srcPixelSize == 1)
                                  ? (spix != 0)
                                  : (((sc.r >> 8) * 3 + (sc.g >> 8) * 6 + (sc.b >> 8)) / 10 < 140);
                int m = baseMode & 7;
                if (m >= 4) { srcBit = !srcBit; m -= 4; }
                bool curBit = readPixelFromRow(mem_, dRowHost, dRowAddr, gx, 1) != 0;
                bool outBit = curBit;
                if (m == 0) outBit = srcBit;
                else if (m == 1) outBit = curBit || srcBit;
                else if (m == 2) outBit = curBit != srcBit;
                else if (m == 3) outBit = curBit && !srcBit;
                writePixelToRow(mem_, dRowHost, dRowAddr, gx, 1, outBit ? 1u : 0u);
                if (dst.baseAddr == mem_.screenBase() && !mem_.indexedColorMode() && qd_.colorMode()) {
                    RGBColor rgb = toRGB8(sc);
                    if (baseMode == srcCopy || baseMode == transparent ||
                        baseMode == blend || baseMode == addPin || baseMode == addOver ||
                        baseMode == subPin || baseMode == adMax || baseMode == subOver ||
                        baseMode == adMin) {
                        qd_.setPixelRGBGlobal(gx, gy, rgb);
                    } else if (baseMode == srcOr && (rgb.r != 255 || rgb.g != 255 || rgb.b != 255)) {
                        qd_.setPixelRGBGlobal(gx, gy, rgb);
                    } else if (baseMode == srcXor) {
                        qd_.setPixelRGBGlobal(gx, gy, {static_cast<uint8_t>(255 - rgb.r),
                                                       static_cast<uint8_t>(255 - rgb.g),
                                                       static_cast<uint8_t>(255 - rgb.b)});
                    }
                }
            } else if (dst.pixelSize == 8) {
                uint8_t idx = (useDither && srcPixelSize >= 16)
                                  ? ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, gx, gy)
                                  : lookupInvTable444(dstInv444, sc);
                writePixelToRow(mem_, dRowHost, dRowAddr, gx, 8, idx);
            } else if (dst.pixelSize == 4 || dst.pixelSize == 2) {
                uint8_t idx = (useDither && srcPixelSize >= 16)
                                  ? ditheredLookup444(dstInv444, dstClut, dstClutCount, sc, gx, gy)
                                  : lookupInvTable444(dstInv444, sc);
                writePixelToRow(mem_, dRowHost, dRowAddr, gx, dst.pixelSize, idx);
            } else if (dst.pixelSize == 16) {
                writePixelToRow(mem_, dRowHost, dRowAddr, gx, 16, packRGB555_16(sc));
            } else if (dst.pixelSize == 32) {
                uint32_t v = (static_cast<uint32_t>(sc.r >> 8) << 16) |
                             (static_cast<uint32_t>(sc.g >> 8) << 8) |
                             static_cast<uint32_t>(sc.b >> 8);
                writePixelToRow(mem_, dRowHost, dRowAddr, gx, 32, v);
            }
        }
    }

    if (dst.baseAddr >= COLOR_VRAM_BASE && dst.baseAddr < COLOR_VRAM_BASE + mem_.vramMappedSize()) {
        mem_.markVramDirty();
    } else if (dst.baseAddr == mem_.screenBase()) {
        mem_.markDisplayDirty();
    }
}

void ColorQD::copyBits(uint32_t currentPort, uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                       const MacRect& srcRect, const MacRect& dstRect,
                       int16_t mode, uint32_t maskRgnH) {
    ResolvedPixMap src = resolveBitOrPixMap(srcBitsPtr);
    ResolvedPixMap dst = resolveBitOrPixMap(dstBitsPtr);
    if (src.baseAddr == 0 || dst.baseAddr == 0 || src.rowBytes <= 0 || dst.rowBytes <= 0) return;

    const MacRGB16* srcClut = nullptr;
    int srcClutCount = 0;
    bool srcIdentity = false;

    if (src.pixelSize > 1 && src.pixelSize <= 8) {
        if (src.pmTable == 0 || src.pmTable == dst.pmTable) {
            srcIdentity = true;
        } else {
            uint32_t sp = mem_.derefHandle(src.pmTable);
            uint32_t dp = dst.pmTable ? mem_.derefHandle(dst.pmTable) : 0;
            uint32_t srcSeed = sp ? mem_.read32(sp + 0) : 0;
            uint32_t dstSeed = dp ? mem_.read32(dp + 0) : activeClutSeed_;
            if (srcSeed != 0 && srcSeed == dstSeed) {
                srcIdentity = true;
            } else {
                const uint8_t* dummyInv = nullptr;
                if (!resolveCachedColorTable(src.pmTable, false, srcClut, srcClutCount, dummyInv)) {
                    srcIdentity = true;
                }
            }
        }
    }

    blitCore(currentPort,
             nullptr, src.baseAddr, src.rowBytes, src.pixelSize, src.bounds,
             srcClut, srcClutCount, srcIdentity,
             dst, srcRect, dstRect, mode,
             maskRgnH, nullptr, 0,
             nullptr, 0, 0, 1, {}, {}, false);
}

void ColorQD::copyMask(uint32_t currentPort, uint32_t srcBitsPtr, uint32_t maskBitsPtr, uint32_t dstBitsPtr,
                       const MacRect& srcRect, const MacRect& maskRect, const MacRect& dstRect,
                       int16_t mode, uint32_t maskRgnH) {
    ResolvedPixMap src  = resolveBitOrPixMap(srcBitsPtr);
    ResolvedPixMap mask = resolveBitOrPixMap(maskBitsPtr);
    ResolvedPixMap dst  = resolveBitOrPixMap(dstBitsPtr);
    if (src.baseAddr == 0 || dst.baseAddr == 0 || src.rowBytes <= 0 || dst.rowBytes <= 0) return;

    const MacRGB16* srcClut = nullptr;
    int srcClutCount = 0;
    bool srcIdentity = false;

    if (src.pixelSize > 1 && src.pixelSize <= 8) {
        if (src.pmTable == 0 || src.pmTable == dst.pmTable) {
            srcIdentity = true;
        } else {
            uint32_t sp = mem_.derefHandle(src.pmTable);
            uint32_t dp = dst.pmTable ? mem_.derefHandle(dst.pmTable) : 0;
            uint32_t srcSeed = sp ? mem_.read32(sp + 0) : 0;
            uint32_t dstSeed = dp ? mem_.read32(dp + 0) : activeClutSeed_;
            if (srcSeed != 0 && srcSeed == dstSeed) {
                srcIdentity = true;
            } else {
                const uint8_t* dummyInv = nullptr;
                if (!resolveCachedColorTable(src.pmTable, false, srcClut, srcClutCount, dummyInv)) {
                    srcIdentity = true;
                }
            }
        }
    }

    bool hasMask = (mask.baseAddr != 0 && mask.rowBytes > 0 && !maskRect.empty());
    blitCore(currentPort,
             nullptr, src.baseAddr, src.rowBytes, src.pixelSize, src.bounds,
             srcClut, srcClutCount, srcIdentity,
             dst, srcRect, dstRect, mode,
             maskRgnH, nullptr, 0,
             nullptr, mask.baseAddr, mask.rowBytes, mask.pixelSize, mask.bounds, maskRect, hasMask,
             mask.pmTable);
}

void ColorQD::blitHostBufferToPort(uint32_t currentPort,
                                   const uint8_t* srcData, int srcRowBytes, int srcPixelSize,
                                   const MacRect& srcBounds,
                                   const MacRGB16* srcClut, int srcClutCount, bool srcClutIsIdentity,
                                   const MacRect& srcRect, const MacRect& dstRect,
                                   int16_t mode,
                                   const uint8_t* maskRgnBytes, size_t maskRgnLen,
                                   const uint8_t* maskBits1Bit, int maskRowBytes,
                                   const MacRect* maskBounds) {
    if (!srcData || srcRowBytes <= 0 || srcRect.empty() || dstRect.empty()) return;

    ResolvedPixMap dst;
    if (currentPort) {
        dst = resolveBitOrPixMap(currentPort + 2);
    }
    // If legacy screen or uninitialized port, target active screen
    if (dst.baseAddr == 0 || dst.rowBytes <= 0) {
        dst.isPixMap  = mem_.indexedColorMode();
        dst.baseAddr  = mem_.activeScreenBase();
        dst.rowBytes  = mem_.activeScreenRowBytes();
        dst.bounds    = {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
        dst.pixelSize = mem_.indexedColorMode() ? 8 : 1;
        dst.pmTable   = mainClutHandle_;
    }

    // Special case: if running in legacy RGB Desktop mode (!indexedColorMode and dst is 1-bit screen),
    // paint RGB directly to QuickDraw's colorFB_ so PICT previews work in Desktop 24-bit mode too!
    if (!mem_.indexedColorMode() && !dst.isPixMap && dst.baseAddr == mem_.screenBase()) {
        syncQuickDrawFromPort(currentPort);
        int sw = srcRect.width(), sh = srcRect.height();
        int dw = dstRect.width(), dh = dstRect.height();
        int srcMaxPxW = (srcRowBytes * 8) / std::max(1, srcPixelSize);
        MacRect mBounds = maskBounds ? *maskBounds : srcBounds;
        for (int dy = 0; dy < dh; ++dy) {
            int sy = srcRect.top + (dy * sh) / dh - srcBounds.top;
            if (sy < 0 || sy >= srcBounds.height()) continue;
            const uint8_t* sRow = srcData + sy * srcRowBytes;
            int gy = dstRect.top + dy - dst.bounds.top;
            for (int dx = 0; dx < dw; ++dx) {
                int sx = srcRect.left + (dx * sw) / dw - srcBounds.left;
                if (sx < 0 || sx >= srcMaxPxW) continue;
                if (maskBits1Bit && maskRowBytes > 0) {
                    int mx = srcRect.left + (dx * sw) / dw - mBounds.left;
                    int my = srcRect.top  + (dy * sh) / dh - mBounds.top;
                    if (mx < 0 || my < 0 || mx >= maskRowBytes * 8 || my >= mBounds.height()) continue;
                    if ((maskBits1Bit[my * maskRowBytes + (mx >> 3)] & (0x80u >> (mx & 7))) == 0) continue;
                }
                uint32_t spix = readPixelFromRow(mem_, sRow, 0, sx, srcPixelSize);
                RGBColor c{0, 0, 0};
                if (srcPixelSize == 1) {
                    if ((mode & 7) == srcOr && spix == 0) continue;
                    c = spix ? qd_.state().foreColor : qd_.state().backColor;
                } else if (srcPixelSize == 16) {
                    c = toRGB8(unpackRGB555_16(static_cast<uint16_t>(spix)));
                } else if (srcPixelSize == 32) {
                    c = {static_cast<uint8_t>((spix >> 16) & 0xFF),
                         static_cast<uint8_t>((spix >> 8) & 0xFF),
                         static_cast<uint8_t>(spix & 0xFF)};
                } else if (srcClut && static_cast<int>(spix) < srcClutCount) {
                    c = toRGB8(srcClut[spix]);
                } else {
                    c = toRGB8(activeClut_[spix & 0xFFu]);
                }
                int gx = dstRect.left + dx - dst.bounds.left;
                qd_.setPixelRGBGlobal(gx, gy, c);
            }
        }
        return;
    }

    MacRect mBounds = maskBounds ? *maskBounds : srcBounds;
    bool hasMask = (maskBits1Bit != nullptr && maskRowBytes > 0);
    blitCore(currentPort,
             srcData, 0, srcRowBytes, srcPixelSize, srcBounds,
             srcClut, srcClutCount, srcClutIsIdentity,
             dst, srcRect, dstRect, mode,
             0, maskRgnBytes, maskRgnLen,
             maskBits1Bit, 0, maskRowBytes, 1, mBounds, srcRect, hasMask);
}

void ColorQD::plotCIcon(uint32_t currentPort, const MacRect& dstRect, uint32_t cIconHandle) {
    if (!cIconHandle || dstRect.empty()) return;
    uint32_t sz = mem_.getHandleSize(cIconHandle);
    uint32_t p = mem_.derefHandle(cIconHandle);
    if (!p || sz < 82) return;

    std::vector<uint8_t> buf(sz);
    mem_.readBytes(p, buf.data(), sz);

    // Mac 'cicn' resource layout:
    //   0..49: iconPMap (PixMap, 50 bytes)
    //  50..63: iconMask (BitMap, 14 bytes)
    //  64..77: iconBMap (BitMap, 14 bytes)
    //  78..81: iconData (Handle placeholder, 4 bytes)
    //  82..  : maskData, bmapData, ColorTable, pixData
    uint16_t pmRB = rd16be(buf.data() + 4) & 0x3FFFu;
    MacRect pmBounds{
        static_cast<int16_t>(rd16be(buf.data() + 6)),
        static_cast<int16_t>(rd16be(buf.data() + 8)),
        static_cast<int16_t>(rd16be(buf.data() + 10)),
        static_cast<int16_t>(rd16be(buf.data() + 12))
    };
    int pixelSize = rd16be(buf.data() + 32);
    if (pixelSize != 1 && pixelSize != 2 && pixelSize != 4 && pixelSize != 8) pixelSize = 8;

    uint16_t maskRB = rd16be(buf.data() + 54) & 0x3FFFu;
    MacRect maskBounds{
        static_cast<int16_t>(rd16be(buf.data() + 56)),
        static_cast<int16_t>(rd16be(buf.data() + 58)),
        static_cast<int16_t>(rd16be(buf.data() + 60)),
        static_cast<int16_t>(rd16be(buf.data() + 62))
    };

    uint16_t bmapRB = rd16be(buf.data() + 68) & 0x3FFFu;
    MacRect bmapBounds{
        static_cast<int16_t>(rd16be(buf.data() + 70)),
        static_cast<int16_t>(rd16be(buf.data() + 72)),
        static_cast<int16_t>(rd16be(buf.data() + 74)),
        static_cast<int16_t>(rd16be(buf.data() + 76))
    };

    size_t pos = 82;
    size_t maskBytes = static_cast<size_t>(maskRB) * static_cast<size_t>(std::max(0, maskBounds.height()));
    size_t bmapBytes = static_cast<size_t>(bmapRB) * static_cast<size_t>(std::max(0, bmapBounds.height()));
    if (pos + maskBytes + bmapBytes + 8 > buf.size()) return;

    const uint8_t* maskData = (maskBytes > 0) ? (buf.data() + pos) : nullptr;
    pos += maskBytes + bmapBytes;

    // ColorTable
    uint16_t ctFlags = rd16be(buf.data() + pos + 4);
    int16_t ctSize = static_cast<int16_t>(rd16be(buf.data() + pos + 6));
    int ctCount = std::clamp<int>(ctSize + 1, 1, 256);
    pos += 8;
    if (pos + static_cast<size_t>(ctCount) * 8u > buf.size()) return;

    MacRGB16 clut[256];
    int dummy = 256;
    fillStandardMacCLUT(8, clut, dummy);
    for (int i = 0; i < ctCount; ++i) {
        uint16_t val = rd16be(buf.data() + pos + static_cast<size_t>(i) * 8u);
        int slot = (ctFlags & 0x8000u) ? i : static_cast<int>(val);
        if (slot >= 0 && slot < 256) {
            clut[slot] = {
                rd16be(buf.data() + pos + static_cast<size_t>(i) * 8u + 2),
                rd16be(buf.data() + pos + static_cast<size_t>(i) * 8u + 4),
                rd16be(buf.data() + pos + static_cast<size_t>(i) * 8u + 6)
            };
        }
    }
    pos += static_cast<size_t>(ctCount) * 8u;

    size_t pixBytes = static_cast<size_t>(pmRB) * static_cast<size_t>(std::max(0, pmBounds.height()));
    if (pos + pixBytes > buf.size() || pmRB == 0 || pmBounds.empty()) return;

    blitHostBufferToPort(currentPort,
                         buf.data() + pos, pmRB, pixelSize, pmBounds,
                         clut, 256, false,
                         pmBounds, dstRect, srcCopy,
                         nullptr, 0,
                         maskData, maskRB, &maskBounds);
}

// =========================================================================
// Full PixPat Color Pattern Decoding & Tiled Shape Fills
// =========================================================================

void ColorQD::buildHostPixPat(const uint8_t* pixData, int rowBytes, int pixelSize,
                              const MacRect& bounds, const MacRGB16* clut, int clutCount,
                              const Pattern& pat1Data, DecodedPixPat& out) {
    out = DecodedPixPat{};
    out.pat1Data = pat1Data;
    int w = bounds.width();
    int h = bounds.height();
    if (!pixData || w <= 0 || h <= 0 || rowBytes <= 0 || w > 512 || h > 512) {
        out.patType = 0;
        return;
    }
    ensureActiveInvTable();
    out.patType = 1;
    out.width   = w;
    out.height  = h;
    out.tileRGB.resize(static_cast<size_t>(w * h));
    out.tileIdx8.resize(static_cast<size_t>(w * h));

    int maxPxW = (rowBytes * 8) / std::max(1, pixelSize);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = pixData + y * rowBytes;
        for (int x = 0; x < w; ++x) {
            MacRGB16 rgb{0xFFFF, 0xFFFF, 0xFFFF};
            if (x < maxPxW) {
                uint32_t v = readPixelFromRow(mem_, row, 0, x, pixelSize);
                if (pixelSize == 16) {
                    rgb = unpackRGB555_16(static_cast<uint16_t>(v));
                } else if (pixelSize == 32) {
                    rgb = toRGB16({static_cast<uint8_t>((v >> 16) & 0xFF),
                                   static_cast<uint8_t>((v >> 8) & 0xFF),
                                   static_cast<uint8_t>(v & 0xFF)});
                } else if (pixelSize == 1) {
                    rgb = v ? MacRGB16{0, 0, 0} : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF};
                } else if (clut && static_cast<int>(v) < clutCount) {
                    rgb = clut[v];
                } else if (static_cast<int>(v) < activeClutCount_) {
                    rgb = activeClut_[v];
                }
            }
            size_t idx = static_cast<size_t>(y * w + x);
            out.tileRGB[idx]  = rgb;
            out.tileIdx8[idx] = lookupInvTable444(invTable444_.data(), rgb);
        }
    }
}

bool ColorQD::decodePixPat(uint32_t ppH, DecodedPixPat& out) {
    out = DecodedPixPat{};
    if (!ppH) return false;
    uint32_t pp = mem_.derefHandle(ppH);
    if (!pp) return false;

    uint16_t patType = mem_.read16(pp + 0);
    mem_.readBytes(pp + 20, out.pat1Data.data(), 8);
    out.patType = static_cast<int>(patType);

    if (patType == 0) {
        return true;
    }

    uint32_t pmH = mem_.read32(pp + 2);
    uint32_t pm  = pmH ? mem_.derefHandle(pmH) : 0u;
    if (patType == 2) {
        uint32_t cTabH = pm ? mem_.read32(pm + 42) : 0u;
        MacRGB16 rgb[256];
        int cnt = 0;
        if (cTabH && readColorTable(cTabH, rgb, cnt) && cnt > 0) {
            out.ditherRGB = rgb[0];
        } else {
            out.ditherRGB = {0, 0, 0};
        }
        return true;
    }

    if (patType == 1 && pm) {
        int rb = static_cast<int>(mem_.read16(pm + 4) & 0x3FFFu);
        MacRect bounds = mem_.readRect(pm + 6);
        int pSize = static_cast<int>(mem_.read16(pm + 32));
        if (pSize != 1 && pSize != 2 && pSize != 4 && pSize != 8 && pSize != 16 && pSize != 32) pSize = 8;
        uint32_t cTabH = mem_.read32(pm + 42);
        uint32_t dataH = mem_.read32(pp + 6);
        uint32_t dataP = dataH ? mem_.derefHandle(dataH) : 0u;
        uint32_t dataSz = dataH ? mem_.getHandleSize(dataH) : 0u;

        int h = bounds.height();
        if (dataP && rb > 0 && h > 0 && static_cast<uint32_t>(rb * h) <= dataSz) {
            const MacRGB16* clut = activeClut_.data();
            int clutCount = activeClutCount_;
            const uint8_t* dummyInv = nullptr;
            if (cTabH) resolveCachedColorTable(cTabH, false, clut, clutCount, dummyInv);

            const uint8_t* hostPtr = resolveHostPtr(dataP, static_cast<uint32_t>(rb * h));
            if (hostPtr) {
                buildHostPixPat(hostPtr, rb, pSize, bounds, clut, clutCount, out.pat1Data, out);
            } else {
                std::vector<uint8_t> tmp(static_cast<size_t>(rb * h));
                mem_.readBytes(dataP, tmp.data(), static_cast<uint32_t>(tmp.size()));
                buildHostPixPat(tmp.data(), rb, pSize, bounds, clut, clutCount, out.pat1Data, out);
            }
            return true;
        }
    }

    out.patType = 0;
    return true;
}

void ColorQD::fillSpanWithPixPat(int ly, int lx0, int lx1, const DecodedPixPat& pp) {
    if (lx0 >= lx1) return;
    if (pp.patType == 0) {
        qd_.fillSpanLocal(ly, lx0, lx1, pp.pat1Data, patCopy);
        return;
    }
    if (pp.patType == 2) {
        GrafState saved = qd_.state();
        RGBColor c8 = toRGB8(pp.ditherRGB);
        qd_.setForeColor(c8);
        qd_.setForeIndex(static_cast<uint8_t>(color2Index(pp.ditherRGB)));
        qd_.fillSpanLocal(ly, lx0, lx1, QuickDraw::PAT_BLACK, patCopy);
        qd_.state() = saved;
        return;
    }
    if (pp.patType != 1 || pp.width <= 0 || pp.height <= 0 ||
        pp.tileRGB.size() < static_cast<size_t>(pp.width * pp.height)) {
        qd_.fillSpanLocal(ly, lx0, lx1, pp.pat1Data, patCopy);
        return;
    }

    const GrafState& st = qd_.state();
    int gy = ly + st.origin.v;
    if (gy < st.clipRect.top || gy >= st.clipRect.bottom) return;
    int gx0 = std::max<int>(lx0 + st.origin.h, st.clipRect.left);
    int gx1 = std::min<int>(lx1 + st.origin.h, st.clipRect.right);
    if (gx0 >= gx1) return;

    int tw = pp.width;
    int th = pp.height;
    int ty = ((gy % th) + th) % th;
    const MacRGB16* rgbRow = pp.tileRGB.data() + static_cast<size_t>(ty * tw);
    const uint8_t*  idxRow = pp.tileIdx8.data() + static_cast<size_t>(ty * tw);

    for (int gx = gx0; gx < gx1; ++gx) {
        int tx = ((gx % tw) + tw) % tw;
        qd_.setCPixelLocal(gx - st.origin.h, ly, toRGB8(rgbRow[tx]), idxRow[tx]);
    }
}

void ColorQD::fillRectWithPixPat(const MacRect& r, const DecodedPixPat& pp) {
    if (r.empty()) return;
    int y0 = std::max<int>(r.top, qd_.state().clipRect.top - qd_.state().origin.v);
    int y1 = std::min<int>(r.bottom, qd_.state().clipRect.bottom - qd_.state().origin.v);
    for (int y = y0; y < y1; ++y) {
        fillSpanWithPixPat(y, r.left, r.right, pp);
    }
}

void ColorQD::fillOvalWithPixPat(const MacRect& r, const DecodedPixPat& pp) {
    if (r.empty()) return;
    int y0 = std::max<int>(r.top, qd_.state().clipRect.top - qd_.state().origin.v);
    int y1 = std::min<int>(r.bottom, qd_.state().clipRect.bottom - qd_.state().origin.v);
    for (int y = y0; y < y1; ++y) {
        int x0 = 0, x1 = 0;
        if (QuickDraw::ovalSpanForRow(y, r, x0, x1)) {
            fillSpanWithPixPat(y, x0, x1, pp);
        }
    }
}

void ColorQD::fillRoundRectWithPixPat(const MacRect& r, int16_t ovalW, int16_t ovalH, const DecodedPixPat& pp) {
    if (r.empty()) return;
    int rx = std::min<int>(std::max<int>(0, ovalW) / 2, r.width() / 2);
    int ry = std::min<int>(std::max<int>(0, ovalH) / 2, r.height() / 2);
    int y0 = std::max<int>(r.top, qd_.state().clipRect.top - qd_.state().origin.v);
    int y1 = std::min<int>(r.bottom, qd_.state().clipRect.bottom - qd_.state().origin.v);
    for (int y = y0; y < y1; ++y) {
        int x0 = 0, x1 = 0;
        if (QuickDraw::roundRectSpanForRow(y, r, rx, ry, x0, x1)) {
            fillSpanWithPixPat(y, x0, x1, pp);
        }
    }
}

void ColorQD::fillArcWithPixPat(const MacRect& r, int16_t startAngle, int16_t arcAngle, const DecodedPixPat& pp) {
    if (r.empty() || arcAngle == 0) return;
    if (std::abs(arcAngle) >= 360) { fillOvalWithPixPat(r, pp); return; }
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
    double invRx = 2.0 / std::max(1, r.width());
    double invRy = 2.0 / std::max(1, r.height());
    constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

    int y0 = std::max<int>(r.top, qd_.state().clipRect.top - qd_.state().origin.v);
    int y1 = std::min<int>(r.bottom, qd_.state().clipRect.bottom - qd_.state().origin.v);
    for (int y = y0; y < y1; ++y) {
        int ox0 = 0, ox1 = 0;
        if (!QuickDraw::ovalSpanForRow(y, r, ox0, ox1)) continue;
        int runStart = ox0;
        bool inRun = false;
        for (int x = ox0; x <= ox1; ++x) {
            bool inside = false;
            if (x < ox1) {
                double dx = (x + 0.5 - cx) * invRx;
                double dy = (y + 0.5 - cy) * invRy;
                double ang = std::atan2(dx, -dy) * kRadToDeg;
                if (ang < 0.0) ang += 360.0;
                double rel = ang - static_cast<double>(start);
                if (rel < 0.0) rel += 360.0;
                inside = (rel <= static_cast<double>(span));
            }
            if (inside && !inRun) { runStart = x; inRun = true; }
            else if (!inside && inRun) { fillSpanWithPixPat(y, runStart, x, pp); inRun = false; }
        }
    }
}

void ColorQD::fillRgnBytesWithPixPat(const uint8_t* rgnData, size_t rgnLen, const DecodedPixPat& pp,
                                     const std::function<int16_t(int32_t)>& mapX,
                                     const std::function<int16_t(int32_t)>& mapY) {
    QuickDraw::rasterizeRegionBytes(rgnData, rgnLen, [&](int y, int x0, int x1) {
        int ly  = mapY ? mapY(y)  : y;
        int lx0 = mapX ? mapX(x0) : x0;
        int lx1 = mapX ? mapX(x1) : x1;
        fillSpanWithPixPat(ly, lx0, lx1, pp);
    });
}

void ColorQD::fillPolyPointsWithPixPat(const MacPoint* pts, size_t count, const DecodedPixPat& pp) {
    if (!pts || count < 3) return;
    QuickDraw::rasterizePolygonSpans(pts, count,
                                     qd_.state().clipRect.top - qd_.state().origin.v,
                                     qd_.state().clipRect.bottom - qd_.state().origin.v,
                                     [&](int y, int x0, int x1) { fillSpanWithPixPat(y, x0, x1, pp); });
}

void ColorQD::fillCRect(uint32_t currentPort, const MacRect& r, uint32_t ppH) {
    if (currentPort) syncQuickDrawFromPort(currentPort);
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) { qd_.fillRect(r, QuickDraw::PAT_BLACK); return; }
    fillRectWithPixPat(r, pp);
}

void ColorQD::fillCOval(uint32_t currentPort, const MacRect& r, uint32_t ppH) {
    if (currentPort) syncQuickDrawFromPort(currentPort);
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) { qd_.fillOval(r, QuickDraw::PAT_BLACK); return; }
    fillOvalWithPixPat(r, pp);
}

void ColorQD::fillCRoundRect(uint32_t currentPort, const MacRect& r, int16_t ovalW, int16_t ovalH, uint32_t ppH) {
    if (currentPort) syncQuickDrawFromPort(currentPort);
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) { qd_.fillRoundRect(r, ovalW, ovalH, QuickDraw::PAT_BLACK); return; }
    fillRoundRectWithPixPat(r, ovalW, ovalH, pp);
}

void ColorQD::fillCArc(uint32_t currentPort, const MacRect& r, int16_t startAngle, int16_t arcAngle, uint32_t ppH) {
    if (currentPort) syncQuickDrawFromPort(currentPort);
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) { qd_.fillArc(r, startAngle, arcAngle, QuickDraw::PAT_BLACK); return; }
    fillArcWithPixPat(r, startAngle, arcAngle, pp);
}

void ColorQD::fillCRgn(uint32_t currentPort, uint32_t rgnH, uint32_t ppH) {
    if (!rgnH) return;
    if (currentPort) syncQuickDrawFromPort(currentPort);
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) { qd_.fillRgn(rgnH, QuickDraw::PAT_BLACK); return; }
    qd_.rasterizeRegion(rgnH, [&](int y, int x0, int x1) {
        fillSpanWithPixPat(y, x0, x1, pp);
    });
}

void ColorQD::fillCPoly(uint32_t currentPort, uint32_t polyH, uint32_t ppH) {
    if (!polyH) return;
    if (currentPort) syncQuickDrawFromPort(currentPort);
    uint32_t p = mem_.derefHandle(polyH);
    if (!p) return;
    uint16_t sz = mem_.read16(p);
    if (sz < 14) return;
    size_t n = (sz - 10) / 4;
    std::vector<MacPoint> pts;
    pts.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        pts.push_back(mem_.readPoint(p + 10u + static_cast<uint32_t>(i * 4)));
    }
    DecodedPixPat pp;
    if (!decodePixPat(ppH, pp)) {
        qd_.drawPolyPoints(pts.data(), pts.size(), false, QuickDraw::PAT_BLACK, patCopy);
        return;
    }
    fillPolyPointsWithPixPat(pts.data(), pts.size(), pp);
}

// =========================================================================
// ScrollRect with Exact Complex Exposed UpdateRgn Computation
// =========================================================================

void ColorQD::scrollRect(uint32_t currentPort, const MacRect& r, int16_t dh, int16_t dv, uint32_t updateRgnH) {
    if (currentPort) syncQuickDrawFromPort(currentPort);
    if (r.empty()) {
        if (updateRgnH) qd_.setEmptyRgn(updateRgnH);
        return;
    }

    // Effective scrolled region is r intersected with active port clip/visRgn
    const GrafState& st = qd_.state();
    MacRect localClip = {
        static_cast<int16_t>(st.clipRect.top    - st.origin.v),
        static_cast<int16_t>(st.clipRect.left   - st.origin.h),
        static_cast<int16_t>(st.clipRect.bottom - st.origin.v),
        static_cast<int16_t>(st.clipRect.right  - st.origin.h)
    };
    MacRect effR = {
        std::max(r.top,    localClip.top),
        std::max(r.left,   localClip.left),
        std::min(r.bottom, localClip.bottom),
        std::min(r.right,  localClip.right)
    };

    if (effR.empty() || (dh == 0 && dv == 0)) {
        if (updateRgnH) qd_.setEmptyRgn(updateRgnH);
        return;
    }

    qd_.scrollRect(effR, dh, dv);

    if (updateRgnH) {
        // Exposed updateRgn = effR \ (offset(effR, dh, dv) ∩ effR) -> exact L-shape for 2D scroll!
        MacRect moved = {
            static_cast<int16_t>(std::max<int32_t>(effR.top,    static_cast<int32_t>(effR.top)    + dv)),
            static_cast<int16_t>(std::max<int32_t>(effR.left,   static_cast<int32_t>(effR.left)   + dh)),
            static_cast<int16_t>(std::min<int32_t>(effR.bottom, static_cast<int32_t>(effR.bottom) + dv)),
            static_cast<int16_t>(std::min<int32_t>(effR.right,  static_cast<int32_t>(effR.right)  + dh))
        };
        std::vector<QuickDraw::RgnBand> baseBands = {{effR.top, effR.bottom, {effR.left, effR.right}}};
        std::vector<QuickDraw::RgnBand> movedBands;
        if (!moved.empty()) {
            movedBands.push_back({moved.top, moved.bottom, {moved.left, moved.right}});
        }
        auto exposed = QuickDraw::combineRegionBands(baseBands, movedBands, QuickDraw::RgnBoolOp::Diff);
        qd_.writeRegionHandle(updateRgnH, exposed);
    }
}

// =========================================================================
// SeedCFill / CalcCMask (MacPaint 2.0 Paint Bucket & Lasso!) + SeedFill/CalcMask
// =========================================================================

void ColorQD::seedCFill(uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                        const MacRect& srcRect, const MacRect& dstRect,
                        int16_t seedH, int16_t seedV, const ColorMatchFn& matchProc) {
    ResolvedPixMap src = resolveBitOrPixMap(srcBitsPtr);
    ResolvedPixMap dst = resolveBitOrPixMap(dstBitsPtr);
    if (src.baseAddr == 0 || dst.baseAddr == 0 || src.rowBytes <= 0 || dst.rowBytes <= 0) return;

    int w = std::min(srcRect.width(), dstRect.width());
    int h = std::min(srcRect.height(), dstRect.height());
    if (w <= 0 || h <= 0) return;

    const MacRGB16* srcClut = activeClut_.data();
    int srcClutCount = activeClutCount_;
    if (src.pixelSize > 1 && src.pixelSize <= 8) {
        const uint8_t* dummyInv = nullptr;
        if (src.pmTable != 0) resolveCachedColorTable(src.pmTable, false, srcClut, srcClutCount, dummyInv);
        else ensureActiveClutSynced();
    }

    int srcSurfH = std::max(1, src.bounds.height());
    int dstSurfH = std::max(1, dst.bounds.height());
    const uint8_t* srcHost = resolveHostPtr(src.baseAddr, static_cast<uint32_t>(srcSurfH * src.rowBytes));
    uint8_t* dstHost = resolveHostPtr(dst.baseAddr, static_cast<uint32_t>(dstSurfH * dst.rowBytes));
    int srcMaxW = (src.rowBytes * 8) / std::max(1, src.pixelSize);
    int dstMaxW = (dst.rowBytes * 8) / std::max(1, dst.pixelSize);

    // Clear destination mask region to 0
    for (int dy = 0; dy < h; ++dy) {
        int gy = dstRect.top + dy - dst.bounds.top;
        if (gy < 0 || gy >= dstSurfH) continue;
        uint8_t* dRow = dstHost ? (dstHost + gy * dst.rowBytes) : nullptr;
        uint32_t dAddr = dst.baseAddr + static_cast<uint32_t>(gy * dst.rowBytes);
        for (int dx = 0; dx < w; ++dx) {
            int gx = dstRect.left + dx - dst.bounds.left;
            if (gx < 0 || gx >= dstMaxW) continue;
            writePixelToRow(mem_, dRow, dAddr, gx, dst.pixelSize, 0u);
        }
    }

    int startX = seedH - srcRect.left;
    int startY = seedV - srcRect.top;
    if (startX < 0 || startX >= w || startY < 0 || startY >= h) return;

    auto readSrcPixelRGB = [&](int lx, int ly, uint32_t& rawVal) -> MacRGB16 {
        int sx = srcRect.left + lx - src.bounds.left;
        int sy = srcRect.top  + ly - src.bounds.top;
        if (sx < 0 || sx >= srcMaxW || sy < 0 || sy >= srcSurfH) { rawVal = 0; return {0, 0, 0}; }
        const uint8_t* sRow = srcHost ? (srcHost + sy * src.rowBytes) : nullptr;
        uint32_t sAddr = src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes);
        rawVal = readPixelFromRow(mem_, sRow, sAddr, sx, src.pixelSize);
        if (src.pixelSize == 16) return unpackRGB555_16(static_cast<uint16_t>(rawVal));
        if (src.pixelSize == 32) {
            return toRGB16({static_cast<uint8_t>((rawVal >> 16) & 0xFF),
                            static_cast<uint8_t>((rawVal >> 8) & 0xFF),
                            static_cast<uint8_t>(rawVal & 0xFF)});
        }
        if (src.pixelSize == 1) return rawVal ? MacRGB16{0, 0, 0} : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF};
        if (srcClut && static_cast<int>(rawVal) < srcClutCount) return srcClut[rawVal];
        return {0, 0, 0};
    };

    uint32_t seedRaw = 0;
    MacRGB16 seedColor = readSrcPixelRGB(startX, startY, seedRaw);

    auto matchesSeed = [&](int lx, int ly) -> bool {
        uint32_t raw = 0;
        MacRGB16 rgb = readSrcPixelRGB(lx, ly, raw);
        if (matchProc) {
            uint32_t pos = 0;
            if (matchProc(rgb, pos)) return pos == 0u;
        }
        if (src.pixelSize <= 8) {
            return raw == seedRaw || (rgb.r == seedColor.r && rgb.g == seedColor.g && rgb.b == seedColor.b);
        }
        return rgb.r == seedColor.r && rgb.g == seedColor.g && rgb.b == seedColor.b;
    };

    if (!matchesSeed(startX, startY)) return;

    std::vector<uint8_t> visited(static_cast<size_t>(w * h), 0);
    std::queue<std::pair<int, int>> q;
    visited[static_cast<size_t>(startY * w + startX)] = 1;
    q.push({startX, startY});

    static constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();

        int gy = dstRect.top  + cy - dst.bounds.top;
        int gx = dstRect.left + cx - dst.bounds.left;
        if (gy >= 0 && gy < dstSurfH && gx >= 0 && gx < dstMaxW) {
            uint8_t* dRow = dstHost ? (dstHost + gy * dst.rowBytes) : nullptr;
            uint32_t dAddr = dst.baseAddr + static_cast<uint32_t>(gy * dst.rowBytes);
            writePixelToRow(mem_, dRow, dAddr, gx, dst.pixelSize, 1u);
        }

        for (const auto& d : kDirs) {
            int nx = cx + d[0];
            int ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            size_t idx = static_cast<size_t>(ny * w + nx);
            if (visited[idx]) continue;
            if (matchesSeed(nx, ny)) {
                visited[idx] = 1;
                q.push({nx, ny});
            }
        }
    }
}

void ColorQD::calcCMask(uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                        const MacRect& srcRect, const MacRect& dstRect,
                        const MacRGB16* seedRGB, const ColorMatchFn& matchProc) {
    ResolvedPixMap src = resolveBitOrPixMap(srcBitsPtr);
    ResolvedPixMap dst = resolveBitOrPixMap(dstBitsPtr);
    if (src.baseAddr == 0 || dst.baseAddr == 0 || src.rowBytes <= 0 || dst.rowBytes <= 0) return;

    int w = std::min(srcRect.width(), dstRect.width());
    int h = std::min(srcRect.height(), dstRect.height());
    if (w <= 0 || h <= 0) return;

    const MacRGB16* srcClut = activeClut_.data();
    int srcClutCount = activeClutCount_;
    if (src.pixelSize > 1 && src.pixelSize <= 8) {
        const uint8_t* dummyInv = nullptr;
        if (src.pmTable != 0) resolveCachedColorTable(src.pmTable, false, srcClut, srcClutCount, dummyInv);
        else ensureActiveClutSynced();
    }

    int srcSurfH = std::max(1, src.bounds.height());
    int dstSurfH = std::max(1, dst.bounds.height());
    const uint8_t* srcHost = resolveHostPtr(src.baseAddr, static_cast<uint32_t>(srcSurfH * src.rowBytes));
    uint8_t* dstHost = resolveHostPtr(dst.baseAddr, static_cast<uint32_t>(dstSurfH * dst.rowBytes));
    int srcMaxW = (src.rowBytes * 8) / std::max(1, src.pixelSize);
    int dstMaxW = (dst.rowBytes * 8) / std::max(1, dst.pixelSize);

    MacRGB16 wallRGB = seedRGB ? *seedRGB : MacRGB16{0, 0, 0};

    auto isBoundaryWall = [&](int lx, int ly) -> bool {
        int sx = srcRect.left + lx - src.bounds.left;
        int sy = srcRect.top  + ly - src.bounds.top;
        if (sx < 0 || sx >= srcMaxW || sy < 0 || sy >= srcSurfH) return false;
        const uint8_t* sRow = srcHost ? (srcHost + sy * src.rowBytes) : nullptr;
        uint32_t sAddr = src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes);
        uint32_t raw = readPixelFromRow(mem_, sRow, sAddr, sx, src.pixelSize);
        MacRGB16 rgb{};
        if (src.pixelSize == 16) rgb = unpackRGB555_16(static_cast<uint16_t>(raw));
        else if (src.pixelSize == 32) {
            rgb = toRGB16({static_cast<uint8_t>((raw >> 16) & 0xFF),
                           static_cast<uint8_t>((raw >> 8) & 0xFF),
                           static_cast<uint8_t>(raw & 0xFF)});
        } else if (src.pixelSize == 1) {
            rgb = raw ? MacRGB16{0, 0, 0} : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF};
        } else if (srcClut && static_cast<int>(raw) < srcClutCount) {
            rgb = srcClut[raw];
        }
        if (matchProc) {
            uint32_t pos = 1u;
            if (matchProc(rgb, pos)) return pos == 0u;
        }
        return (rgb.r >> 8) == (wallRGB.r >> 8) &&
               (rgb.g >> 8) == (wallRGB.g >> 8) &&
               (rgb.b >> 8) == (wallRGB.b >> 8);
    };

    // Classic Mac CalcCMask: leak from outer edges of srcRect through non-wall pixels;
    // everything NOT leaked (walls + enclosed lasso interior) becomes 1 in dstBits!
    std::vector<uint8_t> leaked(static_cast<size_t>(w * h), 0);
    std::queue<std::pair<int, int>> q;

    auto trySeedBorder = [&](int bx, int by) {
        size_t idx = static_cast<size_t>(by * w + bx);
        if (!leaked[idx] && !isBoundaryWall(bx, by)) {
            leaked[idx] = 1;
            q.push({bx, by});
        }
    };
    for (int x = 0; x < w; ++x) {
        trySeedBorder(x, 0);
        trySeedBorder(x, h - 1);
    }
    for (int y = 1; y < h - 1; ++y) {
        trySeedBorder(0, y);
        trySeedBorder(w - 1, y);
    }

    static constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        for (const auto& d : kDirs) {
            int nx = cx + d[0];
            int ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            size_t idx = static_cast<size_t>(ny * w + nx);
            if (leaked[idx]) continue;
            if (!isBoundaryWall(nx, ny)) {
                leaked[idx] = 1;
                q.push({nx, ny});
            }
        }
    }

    for (int dy = 0; dy < h; ++dy) {
        int gy = dstRect.top + dy - dst.bounds.top;
        if (gy < 0 || gy >= dstSurfH) continue;
        uint8_t* dRow = dstHost ? (dstHost + gy * dst.rowBytes) : nullptr;
        uint32_t dAddr = dst.baseAddr + static_cast<uint32_t>(gy * dst.rowBytes);
        for (int dx = 0; dx < w; ++dx) {
            int gx = dstRect.left + dx - dst.bounds.left;
            if (gx < 0 || gx >= dstMaxW) continue;
            uint32_t bit = leaked[static_cast<size_t>(dy * w + dx)] ? 0u : 1u;
            writePixelToRow(mem_, dRow, dAddr, gx, dst.pixelSize, bit);
        }
    }
}

void ColorQD::seedFill(uint32_t srcPtr, uint32_t dstPtr, int16_t srcRow, int16_t dstRow,
                       int16_t height, int16_t words, int16_t seedH, int16_t seedV) {
    if (!srcPtr || !dstPtr || srcRow <= 0 || dstRow <= 0 || height <= 0 || words <= 0) return;
    int w = words * 16;
    int h = height;
    // Clear dst
    for (int y = 0; y < h; ++y) {
        mem_.zeroBytes(dstPtr + static_cast<uint32_t>(y * dstRow), static_cast<uint32_t>(words * 2));
    }
    if (seedH < 0 || seedH >= w || seedV < 0 || seedV >= h) return;

    auto getBit = [&](uint32_t base, int rb, int x, int y) -> bool {
        uint8_t b = mem_.read8(base + static_cast<uint32_t>(y * rb + (x >> 3)));
        return (b & (0x80u >> (x & 7))) != 0u;
    };
    auto setBit = [&](uint32_t base, int rb, int x, int y) {
        uint32_t a = base + static_cast<uint32_t>(y * rb + (x >> 3));
        mem_.write8(a, static_cast<uint8_t>(mem_.read8(a) | (0x80u >> (x & 7))));
    };

    if (getBit(srcPtr, srcRow, seedH, seedV)) return; // SeedFill floods 0-bits enclosed by 1-bits
    std::vector<uint8_t> vis(static_cast<size_t>(w * h), 0);
    std::queue<std::pair<int, int>> q;
    vis[static_cast<size_t>(seedV * w + seedH)] = 1;
    q.push({seedH, seedV});
    static constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        setBit(dstPtr, dstRow, cx, cy);
        for (const auto& d : kDirs) {
            int nx = cx + d[0], ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            size_t idx = static_cast<size_t>(ny * w + nx);
            if (vis[idx] || getBit(srcPtr, srcRow, nx, ny)) continue;
            vis[idx] = 1;
            q.push({nx, ny});
        }
    }
}

void ColorQD::calcMask(uint32_t srcPtr, uint32_t dstPtr, int16_t srcRow, int16_t dstRow,
                       int16_t height, int16_t words) {
    if (!srcPtr || !dstPtr || srcRow <= 0 || dstRow <= 0 || height <= 0 || words <= 0) return;
    int w = words * 16;
    int h = height;
    auto getBit = [&](uint32_t base, int rb, int x, int y) -> bool {
        uint8_t b = mem_.read8(base + static_cast<uint32_t>(y * rb + (x >> 3)));
        return (b & (0x80u >> (x & 7))) != 0u;
    };
    std::vector<uint8_t> leaked(static_cast<size_t>(w * h), 0);
    std::queue<std::pair<int, int>> q;
    auto trySeed = [&](int bx, int by) {
        size_t idx = static_cast<size_t>(by * w + bx);
        if (!leaked[idx] && !getBit(srcPtr, srcRow, bx, by)) {
            leaked[idx] = 1;
            q.push({bx, by});
        }
    };
    for (int x = 0; x < w; ++x) { trySeed(x, 0); trySeed(x, h - 1); }
    for (int y = 1; y < h - 1; ++y) { trySeed(0, y); trySeed(w - 1, y); }
    static constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        for (const auto& d : kDirs) {
            int nx = cx + d[0], ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            size_t idx = static_cast<size_t>(ny * w + nx);
            if (leaked[idx] || getBit(srcPtr, srcRow, nx, ny)) continue;
            leaked[idx] = 1;
            q.push({nx, ny});
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int b = 0; b < words * 2; ++b) {
            uint8_t byte = 0;
            for (int bit = 0; bit < 8; ++bit) {
                int x = b * 8 + bit;
                if (!leaked[static_cast<size_t>(y * w + x)]) byte |= static_cast<uint8_t>(0x80u >> bit);
            }
            mem_.write8(dstPtr + static_cast<uint32_t>(y * dstRow + b), byte);
        }
    }
}

// =========================================================================
// QuickDraw Bottleneck QDProcs / CQDProcs
// =========================================================================

void ColorQD::setStdProcs(uint32_t procsPtr) const {
    if (!procsPtr) return;
    for (int i = 0; i < 13; ++i) {
        mem_.write32(procsPtr + static_cast<uint32_t>(i * 4), stdProcs_[static_cast<size_t>(i)]);
    }
}

void ColorQD::setStdCProcs(uint32_t cProcsPtr) const {
    if (!cProcsPtr) return;
    for (int i = 0; i < 14; ++i) {
        mem_.write32(cProcsPtr + static_cast<uint32_t>(i * 4), stdProcs_[static_cast<size_t>(i)]);
    }
    for (int i = 14; i < 18; ++i) {
        mem_.write32(cProcsPtr + static_cast<uint32_t>(i * 4), 0u);
    }
}

uint32_t ColorQD::customPortProc(uint32_t portPtr, QDProcSlot slot) const {
    if (!portPtr) return 0u;
    uint32_t gp = mem_.read32(portPtr + 104u); // GrafPort/CGrafPort.grafProcs
    if (!gp) return 0u;
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= 14) return 0u;
    uint32_t proc = mem_.read32(gp + static_cast<uint32_t>(idx * 4));
    if (proc == 0u || proc == stdProcs_[static_cast<size_t>(idx)]) return 0u;
    return proc;
}

bool ColorQD::dispatchBottleneck(uint32_t portPtr, QDProcSlot slot,
                                 const uint32_t* args, int nargs, uint32_t& outRet) {
    if (!bottleneckCb_ || bottleneckDepth_ > 4) return false;
    uint32_t proc = customPortProc(portPtr, slot);
    if (!proc) return false;
    ++bottleneckDepth_;
    bool handled = bottleneckCb_(slot, proc, args, nargs, outRet);
    --bottleneckDepth_;
    return handled;
}

void ColorQD::stdText(int16_t byteCount, uint32_t textAddr) {
    if (!textAddr || byteCount <= 0) return;
    std::string s(static_cast<size_t>(byteCount), '\0');
    mem_.readBytes(textAddr, &s[0], static_cast<uint32_t>(byteCount));
    qd_.drawString(s);
}

void ColorQD::stdLine(MacPoint newPt) {
    qd_.lineTo(newPt.h, newPt.v);
}

void ColorQD::stdRect(uint8_t verb, const MacRect& r) {
    switch (verb) {
        case kQDGrafFrame:  qd_.frameRect(r); break;
        case kQDGrafPaint:  qd_.paintRect(r); break;
        case kQDGrafErase:  qd_.eraseRect(r); break;
        case kQDGrafInvert: qd_.invertRect(r); break;
        case kQDGrafFill:   qd_.fillRect(r, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdRRect(uint8_t verb, const MacRect& r, int16_t ovalW, int16_t ovalH) {
    switch (verb) {
        case kQDGrafFrame:  qd_.frameRoundRect(r, ovalW, ovalH); break;
        case kQDGrafPaint:  qd_.paintRoundRect(r, ovalW, ovalH); break;
        case kQDGrafErase:  qd_.eraseRoundRect(r, ovalW, ovalH); break;
        case kQDGrafInvert: qd_.invertRoundRect(r, ovalW, ovalH); break;
        case kQDGrafFill:   qd_.fillRoundRect(r, ovalW, ovalH, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdOval(uint8_t verb, const MacRect& r) {
    switch (verb) {
        case kQDGrafFrame:  qd_.frameOval(r); break;
        case kQDGrafPaint:  qd_.paintOval(r); break;
        case kQDGrafErase:  qd_.eraseOval(r); break;
        case kQDGrafInvert: qd_.invertOval(r); break;
        case kQDGrafFill:   qd_.fillOval(r, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdArc(uint8_t verb, const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    switch (verb) {
        case kQDGrafFrame:  qd_.frameArc(r, startAngle, arcAngle); break;
        case kQDGrafPaint:  qd_.paintArc(r, startAngle, arcAngle); break;
        case kQDGrafErase:  qd_.eraseArc(r, startAngle, arcAngle); break;
        case kQDGrafInvert: qd_.invertArc(r, startAngle, arcAngle); break;
        case kQDGrafFill:   qd_.fillArc(r, startAngle, arcAngle, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdPoly(uint8_t verb, uint32_t polyH) {
    if (picRecording_) { // StdPoly is where QuickDraw spools polygons into an open picture
        picRecordPoly(verb, polyH, verb == kQDGrafFill ? &qd_.state().penPat : nullptr);
        return;
    }
    switch (verb) {
        case kQDGrafFrame:  qd_.framePoly(polyH); break;
        case kQDGrafPaint:  qd_.paintPoly(polyH); break;
        case kQDGrafErase:  qd_.erasePoly(polyH); break;
        case kQDGrafInvert: qd_.invertPoly(polyH); break;
        case kQDGrafFill:   qd_.fillPoly(polyH, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdRgn(uint8_t verb, uint32_t rgnH) {
    switch (verb) {
        case kQDGrafFrame:  qd_.frameRgn(rgnH); break;
        case kQDGrafPaint:  qd_.paintRgn(rgnH); break;
        case kQDGrafErase:  qd_.eraseRgn(rgnH); break;
        case kQDGrafInvert: qd_.invertRgn(rgnH); break;
        case kQDGrafFill:   qd_.fillRgn(rgnH, qd_.state().penPat); break;
        default: break;
    }
}

void ColorQD::stdBits(uint32_t currentPort, uint32_t srcBitsPtr, const MacRect& srcRect,
                      const MacRect& dstRect, int16_t mode, uint32_t maskRgnH) {
    if (!currentPort || !srcBitsPtr) return;
    uint32_t dstBitsPtr = currentPort + 2u;
    copyBits(currentPort, srcBitsPtr, dstBitsPtr, srcRect, dstRect, mode, maskRgnH);
}

void ColorQD::stdComment(int16_t /*kind*/, int16_t /*dataSize*/, uint32_t /*dataHandle*/) {
    // Standard QuickDraw comment proc is a no-op (apps override commentProc to intercept PicComment)
}

int16_t ColorQD::stdTxMeas(int16_t byteCount, uint32_t textAddr, uint32_t infoPtr) {
    int16_t w = 0;
    if (textAddr && byteCount > 0) {
        std::string s(static_cast<size_t>(byteCount), '\0');
        mem_.readBytes(textAddr, &s[0], static_cast<uint32_t>(byteCount));
        w = static_cast<int16_t>(qd_.stringWidth(s));
    }
    if (infoPtr) {
        int16_t asc  = static_cast<int16_t>(BitmapFonts::fontAscent(qd_.state().txFont));
        int16_t desc = static_cast<int16_t>(BitmapFonts::fontDescent(qd_.state().txFont));
        int16_t widMax = static_cast<int16_t>(qd_.charWidth('W'));
        int16_t leading = 2;
        mem_.write16(infoPtr + 0u, static_cast<uint16_t>(asc));
        mem_.write16(infoPtr + 2u, static_cast<uint16_t>(desc));
        mem_.write16(infoPtr + 4u, static_cast<uint16_t>(widMax));
        mem_.write16(infoPtr + 6u, static_cast<uint16_t>(leading));
    }
    return w;
}

// =========================================================================
// QuickDraw PICT v2 Recording (OpenPicture / OpenCPicture / ClosePicture)
// =========================================================================

void ColorQD::picAlign2() {
    if (picBuf_.size() & 1u) picBuf_.push_back(0u);
}

void ColorQD::picU8(uint8_t v) {
    picBuf_.push_back(v);
}

void ColorQD::picU16(uint16_t v) {
    picBuf_.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    picBuf_.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void ColorQD::picU32(uint32_t v) {
    picU16(static_cast<uint16_t>((v >> 16) & 0xFFFFu));
    picU16(static_cast<uint16_t>(v & 0xFFFFu));
}

void ColorQD::picRect(const MacRect& r) {
    picU16(static_cast<uint16_t>(r.top));
    picU16(static_cast<uint16_t>(r.left));
    picU16(static_cast<uint16_t>(r.bottom));
    picU16(static_cast<uint16_t>(r.right));
}

void ColorQD::picPoint(MacPoint pt) {
    picU16(static_cast<uint16_t>(pt.v));
    picU16(static_cast<uint16_t>(pt.h));
}

void ColorQD::picBytes(const void* data, size_t len) {
    if (!data || len == 0u) return;
    const auto* p = static_cast<const uint8_t*>(data);
    picBuf_.insert(picBuf_.end(), p, p + len);
}

uint32_t ColorQD::openPicture(const MacRect& picFrame) {
    if (picRecording_) closePicture();
    picHandle_ = mem_.newHandle(48u, true);
    if (!picHandle_) return 0u;
    picFrame_ = picFrame;
    picBuf_.clear();
    picBuf_.reserve(512u);

    // 10-byte Picture header (picSize filled in closePicture())
    picU16(0u);
    picRect(picFrame_);
    // PICT v2 VersionOp (0x0011 0x02FF)
    picU16(0x0011u);
    picU16(0x02FFu);
    // PICT v2 Extended HeaderOp (0x0C00, 24 bytes: version=-2, 72x72 dpi, srcRect)
    picU16(0x0C00u);
    picU16(0xFFFEu);
    picU16(0x0000u);
    picU32(0x00480000u);
    picU32(0x00480000u);
    picRect(picFrame_);
    picU32(0u);
    // Initial Clip region = picFrame (opcode 0x0001 + 10-byte rect region)
    picU16(0x0001u);
    picU16(10u);
    picRect(picFrame_);

    picRecording_ = true;
    --qd_.state().pnVis; // Inside Macintosh: HidePen while recording picture!
    return picHandle_;
}

uint32_t ColorQD::openCPicture(uint32_t openCPicParamsPtr) {
    MacRect frame{0, 0, 100, 100};
    if (openCPicParamsPtr) {
        frame = mem_.readRect(openCPicParamsPtr + 0u); // OpenCPicParams.srcRect
    }
    return openPicture(frame);
}

void ColorQD::closePicture() {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x00FFu); // OpEndPic

    // Store low 16 bits of total byte length in picSize header
    uint16_t sz16 = static_cast<uint16_t>(picBuf_.size() & 0xFFFFu);
    if (picBuf_.size() >= 2u) {
        picBuf_[0] = static_cast<uint8_t>((sz16 >> 8) & 0xFFu);
        picBuf_[1] = static_cast<uint8_t>(sz16 & 0xFFu);
    }

    if (picHandle_ && mem_.setHandleSize(picHandle_, static_cast<uint32_t>(picBuf_.size()))) {
        uint32_t p = mem_.derefHandle(picHandle_);
        if (p) mem_.writeBytes(p, picBuf_.data(), static_cast<uint32_t>(picBuf_.size()));
    }
    ++qd_.state().pnVis; // Restore pen visibility
    picRecording_ = false;
    picHandle_ = 0u;
    picBuf_.clear();
}

void ColorQD::picRecordRGBForeColor(MacRGB16 rgb) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x001Au);
    picU16(rgb.r); picU16(rgb.g); picU16(rgb.b);
}

void ColorQD::picRecordRGBBackColor(MacRGB16 rgb) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x001Bu);
    picU16(rgb.r); picU16(rgb.g); picU16(rgb.b);
}

void ColorQD::picRecordPenSize(int16_t w, int16_t h) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x0007u);
    picPoint({h, w});
}

void ColorQD::picRecordPenMode(int16_t mode) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x0008u);
    picU16(static_cast<uint16_t>(mode));
}

void ColorQD::picRecordPenPat(const Pattern& pat) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x0009u);
    picBytes(pat.data(), 8u);
}

void ColorQD::picRecordBackPat(const Pattern& pat) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x0002u);
    picBytes(pat.data(), 8u);
}

void ColorQD::picRecordRect(uint8_t verb, const MacRect& r, const Pattern* fillPat) {
    if (!picRecording_ || verb > 4u) return;
    if (verb == kQDGrafFill && fillPat) {
        picAlign2();
        picU16(0x000Au);
        picBytes(fillPat->data(), 8u);
    }
    picAlign2();
    picU16(static_cast<uint16_t>(0x0030u + verb));
    picRect(r);
}

void ColorQD::picRecordRRect(uint8_t verb, const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern* fillPat) {
    if (!picRecording_ || verb > 4u) return;
    picAlign2();
    picU16(0x000Bu);
    picPoint({ovalH, ovalW});
    if (verb == kQDGrafFill && fillPat) {
        picAlign2();
        picU16(0x000Au);
        picBytes(fillPat->data(), 8u);
    }
    picAlign2();
    picU16(static_cast<uint16_t>(0x0040u + verb));
    picRect(r);
}

void ColorQD::picRecordOval(uint8_t verb, const MacRect& r, const Pattern* fillPat) {
    if (!picRecording_ || verb > 4u) return;
    if (verb == kQDGrafFill && fillPat) {
        picAlign2();
        picU16(0x000Au);
        picBytes(fillPat->data(), 8u);
    }
    picAlign2();
    picU16(static_cast<uint16_t>(0x0050u + verb));
    picRect(r);
}

void ColorQD::picRecordArc(uint8_t verb, const MacRect& r, int16_t startAngle, int16_t arcAngle) {
    if (!picRecording_ || verb > 4u) return;
    picAlign2();
    picU16(static_cast<uint16_t>(0x0060u + verb));
    picRect(r);
    picU16(static_cast<uint16_t>(startAngle));
    picU16(static_cast<uint16_t>(arcAngle));
}

void ColorQD::picRecordLine(MacPoint fromPt, MacPoint toPt) {
    if (!picRecording_) return;
    picAlign2();
    picU16(0x0020u);
    picPoint(fromPt);
    picPoint(toPt);
}

void ColorQD::picRecordText(int16_t txFont, int16_t txSize, uint8_t txFace, int16_t txMode,
                            MacPoint penLoc, const std::string& text) {
    if (!picRecording_ || text.empty()) return;
    picAlign2();
    picU16(0x0003u); picU16(static_cast<uint16_t>(txFont));
    picAlign2();
    picU16(0x0004u); picU8(txFace);
    picAlign2();
    picU16(0x0005u); picU16(static_cast<uint16_t>(txMode));
    picAlign2();
    picU16(0x000Du); picU16(static_cast<uint16_t>(txSize));

    size_t off = 0u;
    int16_t curX = penLoc.h;
    while (off < text.size()) {
        size_t chunk = std::min<size_t>(255u, text.size() - off);
        picAlign2();
        picU16(0x0028u); // LongText
        picPoint({penLoc.v, curX});
        picU8(static_cast<uint8_t>(chunk));
        picBytes(text.data() + off, chunk);
        curX = static_cast<int16_t>(curX + QuickDraw::styledStringWidth(txFont, text.substr(off, chunk), txFace));
        off += chunk;
    }
}

void ColorQD::picRecordCopyBits(uint32_t currentPort, uint32_t srcBitsPtr,
                                const MacRect& srcRect, const MacRect& dstRect, int16_t mode) {
    (void)currentPort;
    if (!picRecording_ || !srcBitsPtr || srcRect.empty() || dstRect.empty()) return;
    ResolvedPixMap src = resolveBitOrPixMap(srcBitsPtr);
    if (!src.baseAddr || src.rowBytes <= 0 || src.bounds.empty()) return;

    // Intersect srcRect with src.bounds to capture only the copied sub-image
    MacRect crop{
        std::max(srcRect.top, src.bounds.top),
        std::max(srcRect.left, src.bounds.left),
        std::min(srcRect.bottom, src.bounds.bottom),
        std::min(srcRect.right, src.bounds.right)
    };
    if (crop.empty()) return;
    int w = crop.width(), h = crop.height();
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) return;

    auto packBitsRow = [](const uint8_t* in, int len, std::vector<uint8_t>& out) {
        out.clear();
        int i = 0;
        while (i < len) {
            int run = 1;
            while (i + run < len && run < 128 && in[i + run] == in[i]) ++run;
            if (run >= 3) {
                out.push_back(static_cast<uint8_t>(257 - run));
                out.push_back(in[i]);
                i += run;
            } else {
                int litStart = i;
                int litLen = 0;
                while (i < len && litLen < 128) {
                    int r2 = 1;
                    while (i + r2 < len && r2 < 3 && in[i + r2] == in[i]) ++r2;
                    if (r2 >= 3 && litLen > 0) break;
                    ++i;
                    ++litLen;
                }
                out.push_back(static_cast<uint8_t>(litLen - 1));
                out.insert(out.end(), in + litStart, in + litStart + litLen);
            }
        }
    };

    if (!src.isPixMap && src.pixelSize == 1) {
        // 1-bit BitMap -> Opcode 0x0090 (BitsRect, uncompressed)
        int rb = ((w + 7) / 8 + 1) & ~1;
        if (rb < 2) rb = 2;
        picAlign2();
        picU16(0x0090u);
        picU16(static_cast<uint16_t>(rb));
        picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        picRect(dstRect);
        picU16(static_cast<uint16_t>(mode));
        std::vector<uint8_t> row(static_cast<size_t>(rb), 0u);
        for (int y = 0; y < h; ++y) {
            std::fill(row.begin(), row.end(), 0u);
            int sy = (crop.top + y) - src.bounds.top;
            for (int x = 0; x < w; ++x) {
                int sx = (crop.left + x) - src.bounds.left;
                uint8_t b = mem_.read8(src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes + (sx >> 3)));
                if (b & (0x80u >> (sx & 7))) row[static_cast<size_t>(x >> 3)] |= static_cast<uint8_t>(0x80u >> (x & 7));
            }
            picBytes(row.data(), row.size());
        }
        return;
    }

    if (src.pixelSize == 16 || src.pixelSize == 32) {
        // Direct color PixMap -> Opcode 0x009A (DirectBitsRect). Per Imaging With QuickDraw:
        //   32-bit: packType 4 (PackBits over the R, G, B component planes of each row, alpha dropped)
        //   16-bit: packType 3 (word-wise PackBits of the 5-5-5 pixels)
        //   rowBytes < 8: packType 1 (raw, unpacked rows)
        // Each packed row is preceded by its byte count (u8, or u16 when rowBytes > 250).
        const bool is32 = (src.pixelSize == 32);
        const int bpp = src.pixelSize / 8;
        const int rb = w * bpp;
        const bool packed = rb >= 8;
        const uint16_t packType = !packed ? 1u : (is32 ? 4u : 3u);
        picAlign2();
        picU16(0x009Au);
        picU32(0x000000FFu); // dummy baseAddr
        picU16(static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
        picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        picU16(0u); picU16(packType); picU32(0u); // pmVersion, packType, packSize
        picU32(0x00480000u); picU32(0x00480000u);
        picU16(16u); picU16(static_cast<uint16_t>(src.pixelSize)); // pixelType = RGBDirect
        picU16(3u); picU16(is32 ? 8u : 5u);                          // cmpCount, cmpSize
        picU32(0u); picU32(0u); picU32(0u);
        picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
        picRect(dstRect);
        picU16(static_cast<uint16_t>(mode));

        auto packBitsWords = [](const uint8_t* in, int words, std::vector<uint8_t>& out) {
            out.clear();
            auto wordAt = [in](int i) { return static_cast<uint16_t>((in[i * 2] << 8) | in[i * 2 + 1]); };
            int i = 0;
            while (i < words) {
                int run = 1;
                while (i + run < words && run < 128 && wordAt(i + run) == wordAt(i)) ++run;
                if (run >= 2) {
                    out.push_back(static_cast<uint8_t>(1 - run)); // -(run-1)
                    out.push_back(in[i * 2]);
                    out.push_back(in[i * 2 + 1]);
                    i += run;
                } else {
                    int litStart = i;
                    int litLen = 0;
                    while (i < words && litLen < 128) {
                        if (i + 1 < words && wordAt(i + 1) == wordAt(i) && litLen > 0) break;
                        ++i;
                        ++litLen;
                    }
                    out.push_back(static_cast<uint8_t>(litLen - 1));
                    out.insert(out.end(), in + litStart * 2, in + (litStart + litLen) * 2);
                }
            }
        };

        std::vector<uint8_t> row(static_cast<size_t>(rb), 0u);
        std::vector<uint8_t> planes(static_cast<size_t>(w) * 3u, 0u);
        std::vector<uint8_t> packedRow;
        packedRow.reserve(static_cast<size_t>(rb + rb / 64 + 16));
        const int sxByte = (crop.left - src.bounds.left) * bpp;
        for (int y = 0; y < h; ++y) {
            int sy = (crop.top + y) - src.bounds.top;
            mem_.readBytes(src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes + sxByte),
                           row.data(), static_cast<uint32_t>(rb));
            if (!packed) {
                picBytes(row.data(), row.size());
                continue;
            }
            if (is32) {
                for (int x = 0; x < w; ++x) {
                    planes[static_cast<size_t>(x)]         = row[static_cast<size_t>(x * 4 + 1)];
                    planes[static_cast<size_t>(w + x)]     = row[static_cast<size_t>(x * 4 + 2)];
                    planes[static_cast<size_t>(2 * w + x)] = row[static_cast<size_t>(x * 4 + 3)];
                }
                packBitsRow(planes.data(), w * 3, packedRow);
            } else {
                packBitsWords(row.data(), w, packedRow);
            }
            if (rb > 250) picU16(static_cast<uint16_t>(packedRow.size()));
            else picU8(static_cast<uint8_t>(packedRow.size()));
            picBytes(packedRow.data(), packedRow.size());
        }
        return;
    }

    // Indexed color PixMap (8-bit or promoted 1/2/4-bit -> 8-bit PackBitsRect 0x0098)
    const MacRGB16* clut = activeClut_.data();
    int clutCnt = activeClutCount_;
    if (src.pmTable) {
        const MacRGB16* cached = nullptr;
        int cCnt = 0;
        const uint8_t* dummyInv = nullptr;
        if (resolveCachedColorTable(src.pmTable, false, cached, cCnt, dummyInv) && cached && cCnt > 0) {
            clut = cached;
            clutCnt = cCnt;
        }
    }
    if (clutCnt <= 0) clutCnt = 256;
    if (clutCnt > 256) clutCnt = 256;

    int rb = (w + 1) & ~1;
    if (rb < 2) rb = 2;
    picAlign2();
    picU16(0x0098u); // PackBitsRect
    picU16(static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
    picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
    picU16(0u); picU16(0u); picU32(0u);
    picU32(0x00480000u); picU32(0x00480000u);
    picU16(0u); picU16(8u); picU16(1u); picU16(8u);
    picU32(0u); picU32(0u); picU32(0u);
    // ColorTable
    picU32(0u); picU16(0u); picU16(static_cast<uint16_t>(clutCnt - 1));
    for (int i = 0; i < clutCnt; ++i) {
        picU16(static_cast<uint16_t>(i));
        picU16(clut[i].r); picU16(clut[i].g); picU16(clut[i].b);
    }
    picRect({0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)});
    picRect(dstRect);
    picU16(static_cast<uint16_t>(mode));

    std::vector<uint8_t> row(static_cast<size_t>(rb), 0u);
    std::vector<uint8_t> packed;
    packed.reserve(static_cast<size_t>(rb + 16));
    for (int y = 0; y < h; ++y) {
        std::fill(row.begin(), row.end(), 0u);
        int sy = (crop.top + y) - src.bounds.top;
        if (src.pixelSize == 8) {
            int sx = crop.left - src.bounds.left;
            mem_.readBytes(src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes + sx),
                           row.data(), static_cast<uint32_t>(w));
        } else {
            int ppb = 8 / std::max(1, src.pixelSize);
            int shiftBase = 8 - src.pixelSize;
            uint8_t mask = static_cast<uint8_t>((1u << src.pixelSize) - 1u);
            for (int x = 0; x < w; ++x) {
                int sx = (crop.left + x) - src.bounds.left;
                uint8_t b = mem_.read8(src.baseAddr + static_cast<uint32_t>(sy * src.rowBytes + (sx / ppb)));
                int sh = shiftBase - (sx % ppb) * src.pixelSize;
                row[static_cast<size_t>(x)] = static_cast<uint8_t>((b >> sh) & mask);
            }
        }
        if (rb < 8) {
            picBytes(row.data(), row.size());
        } else {
            packBitsRow(row.data(), rb, packed);
            if (rb > 250) picU16(static_cast<uint16_t>(packed.size()));
            else picU8(static_cast<uint8_t>(packed.size()));
            picBytes(packed.data(), packed.size());
        }
    }
}

void ColorQD::picRecordPolyPoints(uint8_t verb, const MacPoint* pts, size_t count, const Pattern* fillPat) {
    if (!picRecording_ || verb > 4u || !pts || count < 2u) return;
    // Polygon data: polySize (10 + 4n), polyBBox, n points (each v, h). polySize is a 16-bit field.
    count = std::min<size_t>(count, (0x7FFFu - 10u) / 4u);
    MacRect bbox{pts[0].v, pts[0].h, pts[0].v, pts[0].h};
    for (size_t i = 1; i < count; ++i) {
        bbox.top    = std::min(bbox.top, pts[i].v);
        bbox.left   = std::min(bbox.left, pts[i].h);
        bbox.bottom = std::max(bbox.bottom, pts[i].v);
        bbox.right  = std::max(bbox.right, pts[i].h);
    }
    if (verb == kQDGrafFill && fillPat) {
        picAlign2();
        picU16(0x000Au);
        picBytes(fillPat->data(), 8u);
    }
    picAlign2();
    picU16(static_cast<uint16_t>(0x0070u + verb)); // FramePoly / PaintPoly / ErasePoly / InvertPoly / FillPoly
    picU16(static_cast<uint16_t>(10u + count * 4u));
    picRect(bbox);
    for (size_t i = 0; i < count; ++i) picPoint(pts[i]);
}

void ColorQD::picRecordPoly(uint8_t verb, uint32_t polyH, const Pattern* fillPat) {
    if (!picRecording_ || !polyH) return;
    uint32_t p = mem_.derefHandle(polyH);
    if (!p) return;
    uint32_t hSz = mem_.getHandleSize(polyH);
    uint16_t polySize = mem_.read16(p);
    if (polySize < 14u || hSz < 14u) return;
    size_t n = (std::min<uint32_t>(polySize, hSz) - 10u) / 4u;
    std::vector<MacPoint> pts;
    pts.reserve(n);
    for (size_t i = 0; i < n; ++i) pts.push_back(mem_.readPoint(p + 10u + static_cast<uint32_t>(i * 4u)));
    picRecordPolyPoints(verb, pts.data(), pts.size(), fillPat);
}

void ColorQD::picRecordComment(int16_t kind, int16_t dataSize, const uint8_t* data) {
    if (!picRecording_) return;
    picAlign2();
    if (!data || dataSize <= 0) {
        picU16(0x00A0u);
        picU16(static_cast<uint16_t>(kind));
    } else {
        picU16(0x00A1u);
        picU16(static_cast<uint16_t>(kind));
        picU16(static_cast<uint16_t>(dataSize));
        picBytes(data, static_cast<size_t>(dataSize));
    }
}

} // namespace mac
