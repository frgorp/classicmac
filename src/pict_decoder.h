#pragma once

#include "memory.h"
#include "quickdraw.h"
#include "color_qd.h"
#include <cstddef>
#include <cstdint>
#include <set>

namespace mac {

// Picture Utilities (GetPictInfo / RecordPictInfo) opcode census gathered while decoding a PICT.
struct PictStats {
    uint32_t textCount = 0, lineCount = 0, rectCount = 0, rRectCount = 0, ovalCount = 0, arcCount = 0;
    uint32_t polyCount = 0, regionCount = 0, bitMapCount = 0, pixMapCount = 0, commentCount = 0;
    std::set<int16_t> commentKinds;
    std::set<int16_t> fontIds;
    int16_t  maxDepth = 1;
    uint32_t hRes = 0x00480000u, vRes = 0x00480000u; // 72 dpi Fixed
    MacRect  frame{};
    bool     isV2 = false;
};

// Classic Macintosh QuickDraw PICT v1, PICT v2, and Extended PICT v2 Decoder.
// Supports BitsRect/BitsRgn (0x90/91), PackBitsRect/PackBitsRgn (0x98/99),
// DirectBitsRect/DirectBitsRgn (0x9A/9B), embedded CLUTs, coordinate scaling,
// clipping, and standard QuickDraw vector/text/shape opcodes into both screen
// and offscreen CGrafPort/GrafPort targets.
class PictDecoder {
public:
    // Decode & render from a PicHandle in emulated Mac RAM into currentPort
    static bool drawPicture(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                            uint32_t currentPort, uint32_t picHandle, const MacRect& dstRect,
                            PictStats* stats = nullptr);

    // Decode & render from a raw PICT byte buffer into currentPort (optionally gathering opcode stats)
    static bool drawPictureBytes(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                                 uint32_t currentPort, const uint8_t* data, size_t len,
                                 const MacRect& dstRect, PictStats* stats = nullptr);
};

} // namespace mac
