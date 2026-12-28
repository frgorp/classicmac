#include "pict_decoder.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace mac {

namespace {

struct ByteReader {
    const uint8_t* data = nullptr;
    size_t len = 0;
    size_t pos = 0;

    bool ok(size_t n) const { return pos + n <= len; }
    void align2() { if (pos & 1u) pos++; }
    void skip(size_t n) { pos = std::min(len, pos + n); }

    uint8_t u8() {
        if (!ok(1)) { pos = len; return 0; }
        return data[pos++];
    }
    int8_t s8() { return static_cast<int8_t>(u8()); }
    uint16_t u16() {
        if (!ok(2)) { pos = len; return 0; }
        uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
        pos += 2;
        return v;
    }
    int16_t s16() { return static_cast<int16_t>(u16()); }
    uint32_t u32() {
        uint32_t hi = u16();
        uint32_t lo = u16();
        return (hi << 16) | lo;
    }
    MacRect rect() {
        MacRect r;
        r.top    = s16();
        r.left   = s16();
        r.bottom = s16();
        r.right  = s16();
        return r;
    }
    MacPoint point() {
        MacPoint p;
        p.v = s16();
        p.h = s16();
        return p;
    }
    Pattern pat() {
        Pattern p{};
        for (int i = 0; i < 8; ++i) p[i] = u8();
        return p;
    }
    MacRGB16 rgb16() {
        MacRGB16 c;
        c.r = u16();
        c.g = u16();
        c.b = u16();
        return c;
    }
    std::string pstring() {
        uint8_t n = u8();
        std::string s;
        if (ok(n)) {
            s.assign(reinterpret_cast<const char*>(data + pos), n);
            pos += n;
        } else {
            pos = len;
        }
        return s;
    }
};

// Unpack one byte-wise PackBits scanline into dst[0..rowBytes-1]
void unpackBitsBytes(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t rowBytes) {
    size_t sp = 0, dp = 0;
    while (sp < srcLen && dp < rowBytes) {
        int8_t flag = static_cast<int8_t>(src[sp++]);
        if (flag >= 0) {
            size_t count = static_cast<size_t>(flag) + 1u;
            size_t avail = std::min(count, std::min(srcLen - sp, rowBytes - dp));
            if (avail > 0) std::memcpy(dst + dp, src + sp, avail);
            sp += std::min(count, srcLen - sp);
            dp += avail;
        } else if (flag != -128) {
            size_t count = static_cast<size_t>(1 - static_cast<int>(flag));
            if (sp >= srcLen) break;
            uint8_t val = src[sp++];
            size_t take = std::min(count, rowBytes - dp);
            if (take > 0) std::memset(dst + dp, val, take);
            dp += take;
        }
    }
    if (dp < rowBytes) std::memset(dst + dp, 0, rowBytes - dp);
}

// Unpack one 16-bit word-wise PackBits scanline (DirectBits packType == 3) into dst[0..rowBytes-1]
void unpackBitsWords(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t rowBytes) {
    size_t sp = 0, dp = 0;
    while (sp < srcLen && dp < rowBytes) {
        int8_t flag = static_cast<int8_t>(src[sp++]);
        if (flag >= 0) {
            size_t bytes = (static_cast<size_t>(flag) + 1u) * 2u;
            size_t avail = std::min(bytes, std::min(srcLen - sp, rowBytes - dp));
            if (avail > 0) std::memcpy(dst + dp, src + sp, avail);
            sp += std::min(bytes, srcLen - sp);
            dp += avail;
        } else if (flag != -128) {
            size_t words = static_cast<size_t>(1 - static_cast<int>(flag));
            if (sp + 2 > srcLen) break;
            uint8_t b0 = src[sp++], b1 = src[sp++];
            for (size_t i = 0; i < words && dp + 2 <= rowBytes; ++i) {
                dst[dp++] = b0;
                dst[dp++] = b1;
            }
        }
    }
    if (dp < rowBytes) std::memset(dst + dp, 0, rowBytes - dp);
}

// Parse an inline ColorTable from a PICT stream
bool readPictColorTable(ByteReader& br, MacRGB16 outClut[256], int& outCount) {
    if (!br.ok(8)) return false;
    /*uint32_t ctSeed =*/ br.u32();
    uint16_t ctFlags = br.u16();
    int16_t ctSize   = br.s16();
    if (ctSize < 0) ctSize = 0;
    int n = std::min<int>(256, static_cast<int>(ctSize) + 1);
    size_t totalSpecs = static_cast<size_t>(ctSize) + 1u;
    if (!br.ok(totalSpecs * 8u)) return false;

    int dummy = 256;
    ColorQD::fillStandardMacCLUT(8, outClut, dummy);

    bool isDevice = (ctFlags & 0x8000u) != 0;
    // Determine whether ColorSpec.value holds valid explicit pixel indices.
    // Some Mac authoring tools leave ctFlags=0x8000 on sparse PICT CLUTs (e.g., 3 entries with values 0, 1, 255!),
    // while true device CLUTs often have all-zero or duplicate .value fields.
    bool useExplicitVal = true;
    {
        bool seen[256] = {};
        bool anyNonZero = false;
        for (size_t i = 0; i < totalSpecs; ++i) {
            size_t off = br.pos + i * 8u;
            uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(br.data[off]) << 8) | br.data[off + 1]);
            if (v != 0) anyNonZero = true;
            if (v >= 256 || seen[v]) {
                useExplicitVal = false;
                break;
            }
            seen[v] = true;
        }
        if (totalSpecs > 1 && !anyNonZero) useExplicitVal = false;
        if (isDevice && totalSpecs == 256) useExplicitVal = false;
    }

    int maxSlot = n - 1;
    for (size_t i = 0; i < totalSpecs; ++i) {
        uint16_t val = br.u16();
        MacRGB16 rgb = br.rgb16();
        int slot = useExplicitVal ? static_cast<int>(val) : static_cast<int>(i);
        if (slot >= 0 && slot < 256) {
            outClut[slot] = rgb;
            if (slot > maxSlot) maxSlot = slot;
        }
    }
    outCount = std::max(n, maxSlot + 1);
    return true;
}

// Parse a full inline PICT v2 PixPat (opcodes 0x0012 BkPixPat, 0x0013 PnPixPat, 0x0014 FillPixPat)
// including patType == 1 full color PixMap + ColorTable + PackBits/raw tile data and patType == 2 RGB dither!
bool readPictPixPat(ByteReader& br, ColorQD& cqd, DecodedPixPat& outPat) {
    outPat = DecodedPixPat{};
    if (!br.ok(10)) return false;
    uint16_t patType = br.u16();
    outPat.pat1Data = br.pat();
    if (patType == 2) {
        // RGB dither pattern: 6-byte RGBColor
        if (!br.ok(6)) return false;
        outPat.patType   = 2;
        outPat.ditherRGB = br.rgb16();
        return true;
    }
    if (patType == 1) {
        // Full Color PixPat: 46-byte PixMap (no baseAddr) + ColorTable + pixel data
        if (!br.ok(46)) return false;
        uint16_t rbRaw = br.u16();
        int rowBytes   = static_cast<int>(rbRaw & 0x3FFFu);
        MacRect bounds = br.rect();
        /*pmVersion*/ br.s16();
        int packType = br.s16();
        /*packSize*/ br.u32();
        /*hRes, vRes*/ br.u32(); br.u32();
        /*pixelType*/ br.s16();
        int pixelSize = br.s16();
        /*cmpCount, cmpSize*/ br.s16(); br.s16();
        /*planeBytes, pmTable, pmReserved*/ br.u32(); br.u32(); br.u32();
        if (pixelSize != 1 && pixelSize != 2 && pixelSize != 4 && pixelSize != 8 && pixelSize != 16 && pixelSize != 32) {
            pixelSize = 8;
        }

        MacRGB16 tmpClut[256];
        int tmpCnt = 0;
        if (!readPictColorTable(br, tmpClut, tmpCnt)) return false;

        int h = std::max(0, bounds.height());
        if (rowBytes <= 0 || h <= 0 || h > 512 || rowBytes > 4096) return false;

        std::vector<uint8_t> pixels(static_cast<size_t>(h) * static_cast<size_t>(rowBytes), 0);
        if (rowBytes < 8) {
            size_t total = static_cast<size_t>(h) * static_cast<size_t>(rowBytes);
            if (!br.ok(total)) return false;
            std::memcpy(pixels.data(), br.data + br.pos, total);
            br.pos += total;
        } else {
            for (int y = 0; y < h; ++y) {
                size_t cnt = (rowBytes > 250) ? br.u16() : br.u8();
                if (!br.ok(cnt)) return false;
                uint8_t* dstRow = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(rowBytes);
                if (pixelSize == 16 && packType == 3) {
                    unpackBitsWords(br.data + br.pos, cnt, dstRow, static_cast<size_t>(rowBytes));
                } else {
                    unpackBitsBytes(br.data + br.pos, cnt, dstRow, static_cast<size_t>(rowBytes));
                }
                br.pos += cnt;
            }
        }
        cqd.buildHostPixPat(pixels.data(), rowBytes, pixelSize, bounds, tmpClut, tmpCnt, outPat.pat1Data, outPat);
        return true;
    }
    return false;
}

void writeRectRegion10(uint8_t out[10], const MacRect& r) {
    auto w16 = [&](int off, int16_t v) {
        out[off + 0] = static_cast<uint8_t>((static_cast<uint16_t>(v) >> 8) & 0xFF);
        out[off + 1] = static_cast<uint8_t>(static_cast<uint16_t>(v) & 0xFF);
    };
    w16(0, 10);
    w16(2, r.top);
    w16(4, r.left);
    w16(6, r.bottom);
    w16(8, r.right);
}

} // namespace

bool PictDecoder::drawPicture(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                              uint32_t currentPort, uint32_t picHandle, const MacRect& dstRect,
                              PictStats* stats) {
    if (!picHandle || dstRect.empty()) return false;
    uint32_t sz = mem.getHandleSize(picHandle);
    uint32_t p  = mem.derefHandle(picHandle);
    if (!p || sz < 12) return false;

    std::vector<uint8_t> buf(sz);
    mem.readBytes(p, buf.data(), sz);
    return drawPictureBytes(mem, qd, cqd, currentPort, buf.data(), buf.size(), dstRect, stats);
}

namespace {
// Peek-only opcode census for Picture Utilities (never consumes bytes from the interpreter stream)
void accumulatePictStats(uint16_t op, const uint8_t* d, size_t avail, PictStats& st) {
    auto s16 = [&](size_t o) -> int16_t {
        return (o + 2 <= avail) ? static_cast<int16_t>((d[o] << 8) | d[o + 1]) : 0;
    };
    auto u16 = [&](size_t o) -> uint16_t { return static_cast<uint16_t>(s16(o)); };
    auto u32 = [&](size_t o) -> uint32_t {
        return (o + 4 <= avail) ? (static_cast<uint32_t>(d[o]) << 24) | (static_cast<uint32_t>(d[o + 1]) << 16) |
                                  (static_cast<uint32_t>(d[o + 2]) << 8) | d[o + 3] : 0u;
    };
    auto inFamily = [&](uint16_t base) { return (op >= base && op <= base + 4u) || (op >= base + 8u && op <= base + 12u); };
    if (op >= 0x0020 && op <= 0x0023) ++st.lineCount;
    else if (op >= 0x0028 && op <= 0x002B) ++st.textCount;
    else if (inFamily(0x0030)) ++st.rectCount;
    else if (inFamily(0x0040)) ++st.rRectCount;
    else if (inFamily(0x0050)) ++st.ovalCount;
    else if (inFamily(0x0060)) ++st.arcCount;
    else if (inFamily(0x0070)) ++st.polyCount;
    else if (inFamily(0x0080)) ++st.regionCount;
    else if (op == 0x0090 || op == 0x0091 || op == 0x0098 || op == 0x0099) {
        uint16_t rb = u16(0);
        if (rb & 0x8000u) {
            ++st.pixMapCount;
            st.maxDepth = std::max<int16_t>(st.maxDepth, s16(28)); // rowBytes,bounds,pmVersion,packType,packSize,hRes,vRes,pixelType -> pixelSize
        } else {
            ++st.bitMapCount;
        }
    } else if (op == 0x009A || op == 0x009B) {
        ++st.pixMapCount;
        st.maxDepth = std::max<int16_t>(st.maxDepth, s16(4 + 28)); // baseAddr(4) precedes the PixMap header
    } else if (op == 0x00A0 || op == 0x00A1) {
        ++st.commentCount;
        st.commentKinds.insert(s16(0));
    } else if (op == 0x0003) {
        st.fontIds.insert(s16(0));
    } else if (op == 0x002C) {
        st.fontIds.insert(s16(2));
    } else if (op == 0x0C00) {
        if (s16(0) == -2) { st.hRes = u32(4); st.vRes = u32(8); }
    }
}
} // namespace

bool PictDecoder::drawPictureBytes(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                                   uint32_t currentPort, const uint8_t* data, size_t len,
                                   const MacRect& dstRect, PictStats* stats) {
    (void)mem;
    if (!data || len < 12 || dstRect.empty()) return false;

    ByteReader br{data, len, 0};
    /*uint16_t picSize =*/ br.u16();
    MacRect picFrame = br.rect();
    if (picFrame.empty()) return false;
    if (stats) stats->frame = picFrame;

    // Detect PICT v1 vs PICT v2
    bool isV2 = false;
    if (br.ok(4) && br.data[br.pos] == 0x00 && br.data[br.pos + 1] == 0x11 &&
        br.data[br.pos + 2] == 0x02 && br.data[br.pos + 3] == 0xFF) {
        isV2 = true;
        br.pos += 4;
    } else if (br.ok(2) && br.data[br.pos] == 0x11 && br.data[br.pos + 1] == 0x01) {
        isV2 = false;
        br.pos += 2;
    } else {
        // Scan past leading NOPs
        while (br.ok(2) && br.data[br.pos] == 0x00 && br.data[br.pos + 1] == 0x00) br.pos += 2;
        if (br.ok(4) && br.data[br.pos] == 0x00 && br.data[br.pos + 1] == 0x11 &&
            br.data[br.pos + 2] == 0x02 && br.data[br.pos + 3] == 0xFF) {
            isV2 = true;
            br.pos += 4;
        } else if (br.ok(2) && br.data[br.pos] == 0x11 && br.data[br.pos + 1] == 0x01) {
            isV2 = false;
            br.pos += 2;
        }
    }

    // Sync QuickDraw from active port & save full state to restore on exit
    cqd.syncQuickDrawFromPort(currentPort);
    GrafState savedQD = qd.state();
    PortSurface savedSurf = qd.targetSurface();
    MacRGB16 savedFg = cqd.getRGBForeColor(currentPort);
    MacRGB16 savedBk = cqd.getRGBBackColor(currentPort);

    const int32_t picW = picFrame.width();
    const int32_t picH = picFrame.height();
    const int32_t dstW = dstRect.width();
    const int32_t dstH = dstRect.height();
    const bool identityScale = (picW == dstW && picH == dstH &&
                                picFrame.left == dstRect.left && picFrame.top == dstRect.top);

    int32_t originShiftX = 0;
    int32_t originShiftY = 0;

    auto mapX = [&](int32_t x) -> int16_t {
        int32_t adj = x - originShiftX;
        int32_t v = dstRect.left + ((adj - picFrame.left) * dstW) / picW;
        return static_cast<int16_t>(std::clamp<int32_t>(v, -32000, 32000));
    };
    auto mapY = [&](int32_t y) -> int16_t {
        int32_t adj = y - originShiftY;
        int32_t v = dstRect.top + ((adj - picFrame.top) * dstH) / picH;
        return static_cast<int16_t>(std::clamp<int32_t>(v, -32000, 32000));
    };
    auto mapRect = [&](const MacRect& r) -> MacRect {
        return {mapY(r.top), mapX(r.left), mapY(r.bottom), mapX(r.right)};
    };

    // Local PICT drawing state (with full Color PixPat support for BkPixPat/PnPixPat/FillPixPat)
    Pattern fillPat = QuickDraw::PAT_BLACK;
    DecodedPixPat bkPixPat{}, pnPixPat{}, fillPixPat{};
    bool useBkPixPat = false, usePnPixPat = false, useFillPixPat = false;
    MacPoint ovSize = {0, 0};
    MacPoint curPen = {0, 0};
    MacRect lastRect{};
    MacRect lastRRect{};
    MacRect lastOval{};
    MacRect lastArc{};
    std::vector<MacPoint> lastPoly;
    std::vector<uint8_t> lastRgn;

    // PICT-local clip region (intersected with port clip)
    const MacRect baseClipSurface = savedQD.clipRect;
    bool hasPictClip = false;
    MacRect pictClipLocal{};

    auto applyPictClip = [&](const MacRect& rLocal) {
        pictClipLocal = rLocal;
        hasPictClip = true;
        MacRect gClip = {
            static_cast<int16_t>(std::clamp<int32_t>(rLocal.top + qd.state().origin.v, -32000, 32000)),
            static_cast<int16_t>(std::clamp<int32_t>(rLocal.left + qd.state().origin.h, -32000, 32000)),
            static_cast<int16_t>(std::clamp<int32_t>(rLocal.bottom + qd.state().origin.v, -32000, 32000)),
            static_cast<int16_t>(std::clamp<int32_t>(rLocal.right + qd.state().origin.h, -32000, 32000))
        };
        MacRect eff = {
            std::max(baseClipSurface.top, gClip.top),
            std::max(baseClipSurface.left, gClip.left),
            std::min(baseClipSurface.bottom, gClip.bottom),
            std::min(baseClipSurface.right, gClip.right)
        };
        qd.setClipRect(eff);
    };

    // Helper to decode BitsRect / BitsRgn / PackBitsRect / PackBitsRgn / DirectBitsRect / DirectBitsRgn
    auto decodeBitmapOpcode = [&](uint16_t op) -> bool {
        bool isDirect = (op == 0x009A || op == 0x009B);
        bool isPacked = (op == 0x0098 || op == 0x0099 || isDirect);
        bool hasRgn   = (op == 0x0091 || op == 0x0099 || op == 0x009B);

        if (isDirect) {
            if (!br.ok(4)) return false;
            br.u32(); // dummy baseAddr (0x000000FF)
        }
        if (!br.ok(2)) return false;
        uint16_t rbRaw = br.u16();
        bool isPixMap = isDirect || ((rbRaw & 0x8000u) != 0);
        int rowBytes = static_cast<int>(rbRaw & 0x3FFFu);

        MacRect pmBounds{};
        int packType = 0;
        int pixelSize = 1;
        int cmpCount = 1;
        int cmpSize = 1;

        if (isPixMap) {
            if (!br.ok(44)) return false;
            pmBounds   = br.rect();
            /*int16_t pmVersion =*/ br.s16();
            packType   = br.s16();
            /*uint32_t packSize =*/ br.u32();
            /*uint32_t hRes     =*/ br.u32();
            /*uint32_t vRes     =*/ br.u32();
            /*int16_t pixelType =*/ br.s16();
            pixelSize  = br.s16();
            cmpCount   = br.s16();
            cmpSize    = br.s16();
            /*uint32_t planeBytes =*/ br.u32();
            /*uint32_t pmTable  =*/ br.u32();
            /*uint32_t pmRes    =*/ br.u32();
        } else {
            if (!br.ok(8)) return false;
            pmBounds = br.rect();
            pixelSize = 1;
        }

        MacRGB16 clut[256];
        int clutCount = 0;
        bool hasClut = false;
        if (isPixMap && !isDirect) {
            if (!readPictColorTable(br, clut, clutCount)) return false;
            hasClut = true;
        }

        if (!br.ok(18)) return false;
        MacRect srcR = br.rect();
        MacRect dstR = br.rect();
        int16_t mode = br.s16();

        const uint8_t* maskRgnPtr = nullptr;
        size_t maskRgnLen = 0;
        std::vector<uint8_t> mappedMaskRgn;
        if (hasRgn) {
            if (!br.ok(2)) return false;
            size_t rgnStart = br.pos;
            uint16_t rgnSz = br.u16();
            if (rgnSz < 10 || rgnStart + rgnSz > br.len) return false;
            br.pos = rgnStart + rgnSz;
            if (identityScale && originShiftX == 0 && originShiftY == 0) {
                maskRgnPtr = br.data + rgnStart;
                maskRgnLen = rgnSz;
            } else {
                // Preserve full complex non-rectangular maskRgn through origin shift & scaling!
                mappedMaskRgn = QuickDraw::mapRegionBytes(br.data + rgnStart, rgnSz,
                                                          picFrame, dstRect, originShiftX, originShiftY);
                maskRgnPtr = mappedMaskRgn.data();
                maskRgnLen = mappedMaskRgn.size();
            }
        }

        int height = std::max(0, pmBounds.height());
        int width  = std::max(0, pmBounds.width());
        if (height <= 0 || width <= 0 || rowBytes <= 0 || height > 8192 || rowBytes > 32768) {
            return false;
        }

        int effPixelSize = pixelSize;
        int effRowBytes = rowBytes;
        std::vector<uint8_t> pixels;

        if (isDirect && (pixelSize == 32 || (cmpCount >= 3 && cmpSize == 8))) {
            effPixelSize = 32;
            effRowBytes = width * 4;
            pixels.assign(static_cast<size_t>(height) * static_cast<size_t>(effRowBytes), 0);
            int planes = (cmpCount == 4) ? 4 : 3;
            std::vector<uint8_t> scanBuf(static_cast<size_t>(planes) * static_cast<size_t>(width), 0);

            for (int y = 0; y < height; ++y) {
                uint8_t* dstRow = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(effRowBytes);
                if (packType == 4 && rowBytes >= 8) {
                    size_t cnt = (rowBytes > 250) ? br.u16() : br.u8();
                    if (!br.ok(cnt)) return false;
                    unpackBitsBytes(br.data + br.pos, cnt, scanBuf.data(), scanBuf.size());
                    br.pos += cnt;
                    int rOff = (planes == 4) ? width : 0;
                    int gOff = rOff + width;
                    int bOff = gOff + width;
                    for (int x = 0; x < width; ++x) {
                        dstRow[x * 4 + 0] = 0;
                        dstRow[x * 4 + 1] = scanBuf[static_cast<size_t>(rOff + x)];
                        dstRow[x * 4 + 2] = scanBuf[static_cast<size_t>(gOff + x)];
                        dstRow[x * 4 + 3] = scanBuf[static_cast<size_t>(bOff + x)];
                    }
                } else if (packType == 2 || (pixelSize == 24 && rowBytes == width * 3)) {
                    size_t row24 = static_cast<size_t>(width) * 3u;
                    if (!br.ok(row24)) return false;
                    const uint8_t* s = br.data + br.pos;
                    br.pos += row24;
                    for (int x = 0; x < width; ++x) {
                        dstRow[x * 4 + 0] = 0;
                        dstRow[x * 4 + 1] = s[x * 3 + 0];
                        dstRow[x * 4 + 2] = s[x * 3 + 1];
                        dstRow[x * 4 + 3] = s[x * 3 + 2];
                    }
                } else {
                    if (!br.ok(static_cast<size_t>(rowBytes))) return false;
                    size_t copyLen = std::min(static_cast<size_t>(rowBytes), static_cast<size_t>(effRowBytes));
                    std::memcpy(dstRow, br.data + br.pos, copyLen);
                    br.pos += static_cast<size_t>(rowBytes);
                }
            }
        } else if (isDirect && pixelSize == 16) {
            effPixelSize = 16;
            effRowBytes = rowBytes;
            pixels.assign(static_cast<size_t>(height) * static_cast<size_t>(rowBytes), 0);
            for (int y = 0; y < height; ++y) {
                uint8_t* dstRow = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(rowBytes);
                if (packType == 3 && rowBytes >= 8) {
                    size_t cnt = (rowBytes > 250) ? br.u16() : br.u8();
                    if (!br.ok(cnt)) return false;
                    unpackBitsWords(br.data + br.pos, cnt, dstRow, static_cast<size_t>(rowBytes));
                    br.pos += cnt;
                } else {
                    if (!br.ok(static_cast<size_t>(rowBytes))) return false;
                    std::memcpy(dstRow, br.data + br.pos, static_cast<size_t>(rowBytes));
                    br.pos += static_cast<size_t>(rowBytes);
                }
            }
        } else {
            // Indexed (1/2/4/8-bit) BitMap or PixMap
            pixels.assign(static_cast<size_t>(height) * static_cast<size_t>(rowBytes), 0);
            for (int y = 0; y < height; ++y) {
                uint8_t* dstRow = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(rowBytes);
                if (!isPacked || rowBytes < 8) {
                    if (!br.ok(static_cast<size_t>(rowBytes))) return false;
                    std::memcpy(dstRow, br.data + br.pos, static_cast<size_t>(rowBytes));
                    br.pos += static_cast<size_t>(rowBytes);
                } else {
                    size_t cnt = (rowBytes > 250) ? br.u16() : br.u8();
                    if (!br.ok(cnt)) return false;
                    unpackBitsBytes(br.data + br.pos, cnt, dstRow, static_cast<size_t>(rowBytes));
                    br.pos += cnt;
                }
            }
        }

        // If PICT set an explicit clip rect (and no inline maskRgn), pass it cleanly without distorting scaling!
        uint8_t clipRgn10[10];
        if (!maskRgnPtr && hasPictClip) {
            writeRectRegion10(clipRgn10, pictClipLocal);
            maskRgnPtr = clipRgn10;
            maskRgnLen = 10;
        }

        MacRect mappedDst = mapRect(dstR);
        cqd.blitHostBufferToPort(currentPort,
                                 pixels.data(), effRowBytes, effPixelSize, pmBounds,
                                 hasClut ? clut : nullptr, clutCount, !hasClut,
                                 srcR, mappedDst, mode,
                                 maskRgnPtr, maskRgnLen);
        return true;
    };

    // Main PICT opcode interpreter loop
    int guard = 0;
    while (br.pos < br.len && guard++ < 100000) {
        if (isV2) br.align2();
        if (isV2 ? !br.ok(2) : !br.ok(1)) break;

        uint16_t op = isV2 ? br.u16() : br.u8();
        if (op == 0x00FF) break; // OpEndPic
        if (stats) {
            stats->isV2 = isV2;
            accumulatePictStats(op, br.data + br.pos, br.len - br.pos, *stats);
        }

        switch (op) {
            case 0x0000: // NOP
                break;

            case 0x0001: { // Clip (Region)
                if (!br.ok(2)) goto done;
                size_t start = br.pos;
                uint16_t sz = br.u16();
                if (sz < 10 || start + sz > br.len) goto done;
                MacRect r = br.rect();
                br.pos = start + sz;
                // Ignore infinite clip (-32768..32767)
                if (!(r.left <= -32000 && r.top <= -32000 && r.right >= 32000 && r.bottom >= 32000)) {
                    applyPictClip(mapRect(r));
                }
                break;
            }
            case 0x0002: // BkPat
                qd.state().backPat = br.pat();
                useBkPixPat = false;
                break;
            case 0x0003: // TxFont
                qd.state().txFont = br.s16();
                break;
            case 0x0004: // TxFace
                qd.state().txFace = br.u8();
                break;
            case 0x0005: // TxMode
                qd.state().txMode = br.s16();
                break;
            case 0x0006: // SpExtra
                br.skip(4);
                break;
            case 0x0007: { // PnSize
                MacPoint p = br.point();
                qd.state().penH = std::max<int16_t>(1, p.v);
                qd.state().penW = std::max<int16_t>(1, p.h);
                break;
            }
            case 0x0008: // PnMode
                qd.state().penMode = br.s16();
                break;
            case 0x0009: // PnPat
                qd.state().penPat = br.pat();
                usePnPixPat = false;
                break;
            case 0x000A: // FillPat
                fillPat = br.pat();
                useFillPixPat = false;
                break;
            case 0x000B: // OvSize
                ovSize = br.point();
                break;
            case 0x000C: { // Origin (dh, dv)
                int16_t dh = br.s16();
                int16_t dv = br.s16();
                originShiftX += dh;
                originShiftY += dv;
                break;
            }
            case 0x000D: // TxSize
                qd.state().txSize = br.s16();
                break;
            case 0x000E: // FgColor (old QD)
                cqd.setOldForeColor(currentPort, static_cast<int32_t>(br.u32()));
                break;
            case 0x000F: // BkColor (old QD)
                cqd.setOldBackColor(currentPort, static_cast<int32_t>(br.u32()));
                break;
            case 0x0010: // TxRatio
                br.skip(8);
                break;
            case 0x0011: // VersionOp (in v1 already handled; skip version byte/word)
                if (isV2) br.skip(2);
                else br.skip(1);
                break;
            case 0x0012: { // BkPixPat (full color PixPat tile or RGB dither!)
                if (!readPictPixPat(br, cqd, bkPixPat)) goto done;
                qd.state().backPat = bkPixPat.pat1Data;
                useBkPixPat = (bkPixPat.patType == 1 || bkPixPat.patType == 2);
                if (bkPixPat.patType == 2) cqd.setRGBBackColor(currentPort, bkPixPat.ditherRGB);
                break;
            }
            case 0x0013: { // PnPixPat (full color PixPat tile or RGB dither!)
                if (!readPictPixPat(br, cqd, pnPixPat)) goto done;
                qd.state().penPat = pnPixPat.pat1Data;
                usePnPixPat = (pnPixPat.patType == 1 || pnPixPat.patType == 2);
                if (pnPixPat.patType == 2) cqd.setRGBForeColor(currentPort, pnPixPat.ditherRGB);
                break;
            }
            case 0x0014: { // FillPixPat (full color PixPat tile or RGB dither!)
                if (!readPictPixPat(br, cqd, fillPixPat)) goto done;
                fillPat = fillPixPat.pat1Data;
                useFillPixPat = (fillPixPat.patType == 1 || fillPixPat.patType == 2);
                if (fillPixPat.patType == 2) cqd.setRGBForeColor(currentPort, fillPixPat.ditherRGB);
                break;
            }
            case 0x0015: // PnLocHFrac
            case 0x0016: // ChExtra
                br.skip(2);
                break;
            case 0x001A: // RGBFgCol
                cqd.setRGBForeColor(currentPort, br.rgb16());
                break;
            case 0x001B: // RGBBkCol
                cqd.setRGBBackColor(currentPort, br.rgb16());
                break;
            case 0x001C: // HiliteMode
            case 0x001E: // DefHilite
                break;
            case 0x001D: // HiliteColor
                cqd.setHiliteColor(currentPort, br.rgb16());
                break;
            case 0x001F: // OpColor
                cqd.setOpColor(currentPort, br.rgb16());
                break;

            // --- Lines ---
            case 0x0020: { // Line(pnLoc, newPt)
                MacPoint p0 = br.point();
                MacPoint p1 = br.point();
                curPen = p1;
                qd.moveTo(mapX(p0.h), mapY(p0.v));
                qd.lineTo(mapX(p1.h), mapY(p1.v));
                break;
            }
            case 0x0021: { // LineFrom(newPt)
                MacPoint p1 = br.point();
                qd.moveTo(mapX(curPen.h), mapY(curPen.v));
                qd.lineTo(mapX(p1.h), mapY(p1.v));
                curPen = p1;
                break;
            }
            case 0x0022: { // ShortLine(pnLoc, dh:int8, dv:int8)
                MacPoint p0 = br.point();
                int8_t dh = br.s8();
                int8_t dv = br.s8();
                curPen = {static_cast<int16_t>(p0.v + dv), static_cast<int16_t>(p0.h + dh)};
                qd.moveTo(mapX(p0.h), mapY(p0.v));
                qd.lineTo(mapX(curPen.h), mapY(curPen.v));
                break;
            }
            case 0x0023: { // ShortLineFrom(dh:int8, dv:int8)
                int8_t dh = br.s8();
                int8_t dv = br.s8();
                MacPoint p0 = curPen;
                curPen = {static_cast<int16_t>(p0.v + dv), static_cast<int16_t>(p0.h + dh)};
                qd.moveTo(mapX(p0.h), mapY(p0.v));
                qd.lineTo(mapX(curPen.h), mapY(curPen.v));
                break;
            }

            // --- Text ---
            case 0x0028: { // LongText(txLoc, count, text)
                curPen = br.point();
                std::string s = br.pstring();
                qd.drawStringAt(mapX(curPen.h), mapY(curPen.v), s);
                break;
            }
            case 0x0029: { // DHText(dh:uint8, count, text)
                curPen.h = static_cast<int16_t>(curPen.h + br.u8());
                std::string s = br.pstring();
                qd.drawStringAt(mapX(curPen.h), mapY(curPen.v), s);
                break;
            }
            case 0x002A: { // DVText(dv:uint8, count, text)
                curPen.v = static_cast<int16_t>(curPen.v + br.u8());
                std::string s = br.pstring();
                qd.drawStringAt(mapX(curPen.h), mapY(curPen.v), s);
                break;
            }
            case 0x002B: { // DHDVText(dh:uint8, dv:uint8, count, text)
                curPen.h = static_cast<int16_t>(curPen.h + br.u8());
                curPen.v = static_cast<int16_t>(curPen.v + br.u8());
                std::string s = br.pstring();
                qd.drawStringAt(mapX(curPen.h), mapY(curPen.v), s);
                break;
            }
            case 0x002C: // FontName (2B dataLen + data)
            case 0x002E: { // GlyphState (2B dataLen + data)
                uint16_t sz = br.u16();
                br.skip(sz);
                break;
            }
            case 0x002D: // LineJustify (10 bytes)
                br.skip(10);
                break;

            // --- Rectangles ---
            case 0x0030: lastRect = br.rect(); qd.frameRect(mapRect(lastRect)); break;
            case 0x0031: lastRect = br.rect(); if (usePnPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), pnPixPat); else qd.paintRect(mapRect(lastRect)); break;
            case 0x0032: lastRect = br.rect(); if (useBkPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), bkPixPat); else qd.eraseRect(mapRect(lastRect)); break;
            case 0x0033: lastRect = br.rect(); qd.invertRect(mapRect(lastRect)); break;
            case 0x0034: lastRect = br.rect(); if (useFillPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), fillPixPat); else qd.fillRect(mapRect(lastRect), fillPat); break;
            case 0x0038: qd.frameRect(mapRect(lastRect)); break;
            case 0x0039: if (usePnPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), pnPixPat); else qd.paintRect(mapRect(lastRect)); break;
            case 0x003A: if (useBkPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), bkPixPat); else qd.eraseRect(mapRect(lastRect)); break;
            case 0x003B: qd.invertRect(mapRect(lastRect)); break;
            case 0x003C: if (useFillPixPat) cqd.fillRectWithPixPat(mapRect(lastRect), fillPixPat); else qd.fillRect(mapRect(lastRect), fillPat); break;

            // --- Rounded Rectangles ---
            case 0x0040: lastRRect = br.rect(); qd.frameRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x0041: lastRRect = br.rect(); if (usePnPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, pnPixPat); else qd.paintRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x0042: lastRRect = br.rect(); if (useBkPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, bkPixPat); else qd.eraseRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x0043: lastRRect = br.rect(); qd.invertRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x0044: lastRRect = br.rect(); if (useFillPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, fillPixPat); else qd.fillRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v, fillPat); break;
            case 0x0048: qd.frameRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x0049: if (usePnPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, pnPixPat); else qd.paintRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x004A: if (useBkPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, bkPixPat); else qd.eraseRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x004B: qd.invertRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v); break;
            case 0x004C: if (useFillPixPat) cqd.fillRoundRectWithPixPat(mapRect(lastRRect), ovSize.h, ovSize.v, fillPixPat); else qd.fillRoundRect(mapRect(lastRRect), ovSize.h, ovSize.v, fillPat); break;

            // --- Ovals ---
            case 0x0050: lastOval = br.rect(); qd.frameOval(mapRect(lastOval)); break;
            case 0x0051: lastOval = br.rect(); if (usePnPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), pnPixPat); else qd.paintOval(mapRect(lastOval)); break;
            case 0x0052: lastOval = br.rect(); if (useBkPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), bkPixPat); else qd.eraseOval(mapRect(lastOval)); break;
            case 0x0053: lastOval = br.rect(); qd.invertOval(mapRect(lastOval)); break;
            case 0x0054: lastOval = br.rect(); if (useFillPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), fillPixPat); else qd.fillOval(mapRect(lastOval), fillPat); break;
            case 0x0058: qd.frameOval(mapRect(lastOval)); break;
            case 0x0059: if (usePnPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), pnPixPat); else qd.paintOval(mapRect(lastOval)); break;
            case 0x005A: if (useBkPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), bkPixPat); else qd.eraseOval(mapRect(lastOval)); break;
            case 0x005B: qd.invertOval(mapRect(lastOval)); break;
            case 0x005C: if (useFillPixPat) cqd.fillOvalWithPixPat(mapRect(lastOval), fillPixPat); else qd.fillOval(mapRect(lastOval), fillPat); break;

            // --- Arcs ---
            case 0x0060: { lastArc = br.rect(); int16_t sa = br.s16(), aa = br.s16(); qd.frameArc(mapRect(lastArc), sa, aa); break; }
            case 0x0061: { lastArc = br.rect(); int16_t sa = br.s16(), aa = br.s16(); if (usePnPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, pnPixPat); else qd.paintArc(mapRect(lastArc), sa, aa); break; }
            case 0x0062: { lastArc = br.rect(); int16_t sa = br.s16(), aa = br.s16(); if (useBkPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, bkPixPat); else qd.eraseArc(mapRect(lastArc), sa, aa); break; }
            case 0x0063: { lastArc = br.rect(); int16_t sa = br.s16(), aa = br.s16(); qd.invertArc(mapRect(lastArc), sa, aa); break; }
            case 0x0064: { lastArc = br.rect(); int16_t sa = br.s16(), aa = br.s16(); if (useFillPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, fillPixPat); else qd.fillArc(mapRect(lastArc), sa, aa, fillPat); break; }
            case 0x0068: { int16_t sa = br.s16(), aa = br.s16(); qd.frameArc(mapRect(lastArc), sa, aa); break; }
            case 0x0069: { int16_t sa = br.s16(), aa = br.s16(); if (usePnPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, pnPixPat); else qd.paintArc(mapRect(lastArc), sa, aa); break; }
            case 0x006A: { int16_t sa = br.s16(), aa = br.s16(); if (useBkPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, bkPixPat); else qd.eraseArc(mapRect(lastArc), sa, aa); break; }
            case 0x006B: { int16_t sa = br.s16(), aa = br.s16(); qd.invertArc(mapRect(lastArc), sa, aa); break; }
            case 0x006C: { int16_t sa = br.s16(), aa = br.s16(); if (useFillPixPat) cqd.fillArcWithPixPat(mapRect(lastArc), sa, aa, fillPixPat); else qd.fillArc(mapRect(lastArc), sa, aa, fillPat); break; }

            // --- Polygons ---
            case 0x0070: case 0x0071: case 0x0072: case 0x0073: case 0x0074: {
                if (!br.ok(2)) goto done;
                size_t start = br.pos;
                uint16_t sz = br.u16();
                if (sz < 10 || start + sz > br.len) goto done;
                br.rect(); // polyBBox
                lastPoly.clear();
                size_t n = (sz - 10) / 4;
                lastPoly.reserve(n);
                for (size_t i = 0; i < n; ++i) {
                    MacPoint pt = br.point();
                    lastPoly.push_back({mapY(pt.v), mapX(pt.h)});
                }
                br.pos = start + sz;
                if (op == 0x0070) qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), true, qd.state().penPat, qd.state().penMode);
                else if (op == 0x0071) { if (usePnPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), pnPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, qd.state().penPat, qd.state().penMode); }
                else if (op == 0x0072) { if (useBkPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), bkPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, qd.state().backPat, patCopy); }
                else if (op == 0x0073) qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, QuickDraw::PAT_BLACK, patXor);
                else if (op == 0x0074) { if (useFillPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), fillPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, fillPat, patCopy); }
                break;
            }
            case 0x0078: qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), true, qd.state().penPat, qd.state().penMode); break;
            case 0x0079: if (usePnPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), pnPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, qd.state().penPat, qd.state().penMode); break;
            case 0x007A: if (useBkPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), bkPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, qd.state().backPat, patCopy); break;
            case 0x007B: qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, QuickDraw::PAT_BLACK, patXor); break;
            case 0x007C: if (useFillPixPat) cqd.fillPolyPointsWithPixPat(lastPoly.data(), lastPoly.size(), fillPixPat); else qd.drawPolyPoints(lastPoly.data(), lastPoly.size(), false, fillPat, patCopy); break;

            // --- Regions ---
            case 0x0080: case 0x0081: case 0x0082: case 0x0083: case 0x0084:
            case 0x0088: case 0x0089: case 0x008A: case 0x008B: case 0x008C: {
                if (op <= 0x0084) {
                    if (!br.ok(2)) goto done;
                    size_t start = br.pos;
                    uint16_t sz = br.u16();
                    if (sz < 10 || start + sz > br.len) goto done;
                    lastRgn.assign(br.data + start, br.data + start + sz);
                    br.pos = start + sz;
                }
                if (lastRgn.size() >= 10) {
                    uint16_t kind = op & 0x07u; // 0=frame, 1=paint, 2=erase, 3=invert, 4=fill
                    if (kind == 1 && usePnPixPat) {
                        cqd.fillRgnBytesWithPixPat(lastRgn.data(), lastRgn.size(), pnPixPat, mapX, mapY);
                    } else if (kind == 2 && useBkPixPat) {
                        cqd.fillRgnBytesWithPixPat(lastRgn.data(), lastRgn.size(), bkPixPat, mapX, mapY);
                    } else if (kind == 4 && useFillPixPat) {
                        cqd.fillRgnBytesWithPixPat(lastRgn.data(), lastRgn.size(), fillPixPat, mapX, mapY);
                    } else {
                        const Pattern& p = (kind == 2) ? qd.state().backPat
                                         : (kind == 3) ? QuickDraw::PAT_BLACK
                                         : (kind == 4) ? fillPat
                                                       : qd.state().penPat;
                        int16_t m = (kind == 2 || kind == 4) ? static_cast<int16_t>(patCopy)
                                  : (kind == 3) ? static_cast<int16_t>(patXor)
                                                : qd.state().penMode;
                        QuickDraw::rasterizeRegionBytes(lastRgn.data(), lastRgn.size(), [&](int y, int x0, int x1) {
                            qd.fillSpanLocal(mapY(y), mapX(x0), mapX(x1), p, m);
                        });
                    }
                }
                break;
            }

            // --- BitMaps & PixMaps ---
            case 0x0090: // BitsRect
            case 0x0091: // BitsRgn
            case 0x0098: // PackBitsRect
            case 0x0099: // PackBitsRgn
            case 0x009A: // DirectBitsRect
            case 0x009B: // DirectBitsRgn
                if (!decodeBitmapOpcode(op)) goto done;
                break;

            // --- Comments & HeaderOp ---
            case 0x00A0: // ShortComment (2B kind)
                br.skip(2);
                break;
            case 0x00A1: { // LongComment (2B kind + 2B size + data)
                br.skip(2);
                uint16_t sz = br.u16();
                br.skip(sz);
                break;
            }
            case 0x0C00: // PICT v2 HeaderOp (24 bytes; handle malformed 16-byte duplicate header prefix seen in MECC PICT 201!)
                if (br.ok(40) && std::memcmp(br.data + br.pos, br.data + br.pos + 16, 16) == 0 &&
                    br.data[br.pos] == 0xFF && br.data[br.pos + 1] == 0xFF) {
                    br.skip(40);
                } else {
                    br.skip(24);
                }
                break;

            default: {
                // Apple Inside Macintosh PICT v2 standard skip-length table for reserved/unknown opcodes
                if (op >= 0x0100 && op <= 0x7FFF) {
                    br.skip(static_cast<size_t>((op >> 8) * 2u));
                } else if (op >= 0x8000 && op <= 0x80FF) {
                    // 0 bytes of data
                } else if (op >= 0x8100) {
                    // 4-byte length prefix (includes 0x8200 CompressedQuickTime!)
                    uint32_t sz = br.u32();
                    br.skip(sz);
                } else if ((op >= 0x0024 && op <= 0x0027) || op == 0x002F ||
                           (op >= 0x0092 && op <= 0x0097) || (op >= 0x009C && op <= 0x009F) ||
                           (op >= 0x00A2 && op <= 0x00AF)) {
                    uint16_t sz = br.u16();
                    br.skip(sz);
                } else if (op >= 0x00D0 && op <= 0x00FE) {
                    uint32_t sz = br.u32();
                    br.skip(sz);
                } else if (op >= 0x00B0 && op <= 0x00CF) {
                    // 0 bytes
                } else if (op >= 0x0035 && op <= 0x0037) {
                    br.skip(8);
                } else if (op >= 0x0045 && op <= 0x0047) {
                    br.skip(8);
                } else if (op >= 0x0055 && op <= 0x0057) {
                    br.skip(8);
                } else if (op >= 0x0065 && op <= 0x0067) {
                    br.skip(12);
                } else if (op >= 0x0075 && op <= 0x0077) {
                    uint16_t sz = br.u16();
                    if (sz >= 2) br.skip(sz - 2);
                } else if (op >= 0x0085 && op <= 0x0087) {
                    uint16_t sz = br.u16();
                    if (sz >= 2) br.skip(sz - 2);
                } else if (!isV2) {
                    // Unknown v1 opcode: bail safely
                    goto done;
                }
                break;
            }
        }
    }

done:
    // Restore original QuickDraw & port colors
    cqd.setRGBForeColor(currentPort, savedFg);
    cqd.setRGBBackColor(currentPort, savedBk);
    qd.state() = savedQD;
    qd.setTargetSurface(savedSurf);
    return true;
}

} // namespace mac
