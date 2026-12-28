// Standalone freestanding C++ PowerPC sample for the ClassicMac PowerPC SDK.
// Compile with:
//   powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding -nostdlib -static
//     -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables
//     -Iapps/ppc_sdk -Wl,-n -Wl,-Ttext=0x00010000 -Wl,-e,_start
//     -Wl,--build-id=none -s apps/ppc_sdk/hello_ppc.cpp -o hello_ppc.elf
//
// Load and run directly on ClassicMac PPCCPU via PEFLoader::loadELF32().

#include "classicmac_ppc_sdk.h"

namespace {

uint32_t sdkChecksum(const CMRect& r, uint32_t n) {
    uint32_t a = 0u, b = 1u;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t next = a + b;
        a = b;
        b = next;
    }
    uint32_t tag = CM_FOURCC('C', 'M', 'P', 'C');
    uint32_t geom = (static_cast<uint32_t>(static_cast<uint16_t>(r.left)) << 16) |
                     static_cast<uint32_t>(static_cast<uint16_t>(r.top));
    return (geom ^ tag) + a;
}

} // namespace

extern "C" uint32_t _start(uint32_t fibN) {
    CMRect win = cmCenterRect(500, 340, 1400, 800);
    return sdkChecksum(win, fibN);
}
