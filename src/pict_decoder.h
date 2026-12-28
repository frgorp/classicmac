#pragma once

#include "memory.h"
#include "quickdraw.h"
#include "color_qd.h"
#include <cstddef>
#include <cstdint>

namespace mac {

// Classic Macintosh QuickDraw PICT v1, PICT v2, and Extended PICT v2 Decoder.
// Supports BitsRect/BitsRgn (0x90/91), PackBitsRect/PackBitsRgn (0x98/99),
// DirectBitsRect/DirectBitsRgn (0x9A/9B), embedded CLUTs, coordinate scaling,
// clipping, and standard QuickDraw vector/text/shape opcodes into both screen
// and offscreen CGrafPort/GrafPort targets.
class PictDecoder {
public:
    // Decode & render from a PicHandle in emulated Mac RAM into currentPort
    static bool drawPicture(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                            uint32_t currentPort, uint32_t picHandle, const MacRect& dstRect);

    // Decode & render from a raw PICT byte buffer into currentPort
    static bool drawPictureBytes(Memory& mem, QuickDraw& qd, ColorQD& cqd,
                                 uint32_t currentPort, const uint8_t* data, size_t len,
                                 const MacRect& dstRect);
};

} // namespace mac
