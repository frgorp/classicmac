// Freestanding 32-bit Big-Endian PowerPC Guest Entrypoint for Iron Crusade: Sector 40K
// Packaged by tools/mk_iron_crusade_pkg into a genuine Apple 'Joy!peff' ('pwpc') PEF
// binary importing InterfaceLib TVectors at RTOC (r2) offset +8.
//
// Zero libc, zero libstdc++, zero global mutable state, zero absolute .text relocs!

#include "iron_crusade_core.h"
#include "iron_crusade_sfx.h"

namespace {

struct MacRectBE {
    int16_t top, left, bottom, right;
};

struct MacPointBE {
    int16_t v, h;
};

struct MacEventBE {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    MacPointBE where;
    uint16_t modifiers;
};

// Minimal big-endian Classic Mac OS PixMap (EXACTLY 50 bytes, packed!)
struct __attribute__((packed)) MacPixMapBE {
    uint32_t baseAddr;    // 0
    uint16_t rowBytes;    // 4: 0x8000 | (640 * 4)
    MacRectBE bounds;     // 6
    int16_t  pmVersion;   // 14
    int16_t  packType;    // 16
    int32_t  packSize;    // 18
    int32_t  hRes;        // 22
    int32_t  vRes;        // 26
    int16_t  pixelType;   // 30: 16 = RGBDirect
    int16_t  pixelSize;   // 32: 32
    int16_t  cmpCount;    // 34: 3
    int16_t  cmpSize;     // 36: 8
    int32_t  planeBytes;  // 38
    uint32_t pmTable;     // 42
    int32_t  pmReserved;  // 46
};
static_assert(sizeof(MacPixMapBE) == 50, "Classic Mac PixMap must be exactly 50 bytes");

// Matches the exact InterfaceLib import order emitted by mk_iron_crusade_pkg.cpp
struct ImportSlotTable {
    uint32_t InitGraf;       // 0: r2 + 8
    uint32_t InitWindows;    // 1: r2 + 12
    uint32_t InitCursor;     // 2: r2 + 16
    uint32_t NewCWindow;     // 3: r2 + 20
    uint32_t SetPort;        // 4: r2 + 24
    uint32_t NewPtr;         // 5: r2 + 28
    uint32_t DisposePtr;     // 6: r2 + 32
    uint32_t WaitNextEvent;  // 7: r2 + 36
    uint32_t GetMouse;       // 8: r2 + 40
    uint32_t Button;         // 9: r2 + 44
    uint32_t GetKeys;        // 10: r2 + 48
    uint32_t TickCount;      // 11: r2 + 52
    uint32_t CopyBits;       // 12: r2 + 56
    uint32_t ExitToShell;    // 13: r2 + 60
    uint32_t NewHandle;      // 14: r2 + 64
    uint32_t DisposeHandle;  // 15: r2 + 68
    uint32_t SndNewChannel;  // 16: r2 + 72
    uint32_t SndPlay;        // 17: r2 + 76
};

// PowerPC CFM TVector indirect call helpers (saves/restores caller r2!).
inline uint32_t cfmCall0(uint32_t tv) {
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    register uint32_t r3_ret  __asm__("r3");
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "=r"(r3_ret), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7",
          "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "memory");
    return r3_ret;
}

inline uint32_t cfmCall1(uint32_t tv, uint32_t a0) {
    register uint32_t r3 __asm__("r3") = a0;
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "+r"(r3), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7",
          "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "memory");
    return r3;
}

inline uint32_t cfmCall3(uint32_t tv, uint32_t a0, uint32_t a1, uint32_t a2) {
    register uint32_t r3 __asm__("r3") = a0;
    register uint32_t r4 __asm__("r4") = a1;
    register uint32_t r5 __asm__("r5") = a2;
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7",
          "r6", "r7", "r8", "r9", "r10", "r11", "memory");
    return r3;
}

inline uint32_t cfmCall4(uint32_t tv, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    register uint32_t r3 __asm__("r3") = a0;
    register uint32_t r4 __asm__("r4") = a1;
    register uint32_t r5 __asm__("r5") = a2;
    register uint32_t r6 __asm__("r6") = a3;
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7",
          "r7", "r8", "r9", "r10", "r11", "memory");
    return r3;
}

inline uint32_t cfmCall6(uint32_t tv, uint32_t a0, uint32_t a1, uint32_t a2,
                         uint32_t a3, uint32_t a4, uint32_t a5) {
    register uint32_t r3 __asm__("r3") = a0;
    register uint32_t r4 __asm__("r4") = a1;
    register uint32_t r5 __asm__("r5") = a2;
    register uint32_t r6 __asm__("r6") = a3;
    register uint32_t r7 __asm__("r7") = a4;
    register uint32_t r8 __asm__("r8") = a5;
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7), "+r"(r8), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7", "r9", "r10", "r11", "memory");
    return r3;
}

inline uint32_t cfmCall8(uint32_t tv, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                         uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7) {
    register uint32_t r3 __asm__("r3") = a0;
    register uint32_t r4 __asm__("r4") = a1;
    register uint32_t r5 __asm__("r5") = a2;
    register uint32_t r6 __asm__("r6") = a3;
    register uint32_t r7 __asm__("r7") = a4;
    register uint32_t r8 __asm__("r8") = a5;
    register uint32_t r9 __asm__("r9") = a6;
    register uint32_t r10 __asm__("r10") = a7;
    register uint32_t r0_code __asm__("r0") = *reinterpret_cast<const uint32_t*>(tv);
    register uint32_t r12_tv  __asm__("r12") = tv;
    __asm__ volatile(
        "mtctr 0\n\t"
        "stw 2, 20(1)\n\t"
        "lwz 2, 4(12)\n\t"
        "bctrl\n\t"
        "lwz 2, 20(1)"
        : "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7), "+r"(r8), "+r"(r9), "+r"(r10), "+r"(r12_tv), "+r"(r0_code)
        :
        : "ctr", "lr", "cr0", "cr1", "cr5", "cr6", "cr7", "r11", "memory");
    return r3;
}

inline bool kmDown(const uint32_t km[4], unsigned vk) {
    return (km[vk >> 5] & (1u << (31u - (vk & 31u)))) != 0u;
}

} // namespace

extern "C" void* memset(void* dst, int val, unsigned long len) {
    auto* p = reinterpret_cast<uint8_t*>(dst);
    for (unsigned long i = 0; i < len; ++i) p[i] = static_cast<uint8_t>(val);
    return dst;
}

// Must be placed first in .text (offset 0x00000000) via linker order / entry!
extern "C" __attribute__((section(".text.entry"))) void _iron_crusade_ppc_start() {
    uint32_t tocBase = 0;
    __asm__ volatile("mr %0, 2" : "=r"(tocBase));
    const auto* api = reinterpret_cast<const ImportSlotTable*>(tocBase + 8u);

    uint32_t dummyPort = 0;
    cfmCall1(api->InitGraf, reinterpret_cast<uint32_t>(&dummyPort));
    cfmCall0(api->InitWindows);
    cfmCall0(api->InitCursor);

    // Build Pascal title string on stack (zero .rodata relocs!)
    uint8_t title[25];
    title[0] = 24;
    title[1] = 'I'; title[2] = 'r'; title[3] = 'o'; title[4] = 'n'; title[5] = ' ';
    title[6] = 'C'; title[7] = 'r'; title[8] = 'u'; title[9] = 's'; title[10] = 'a';
    title[11] = 'd'; title[12] = 'e'; title[13] = ':'; title[14] = ' ';
    title[15] = 'S'; title[16] = 'e'; title[17] = 'c'; title[18] = 't'; title[19] = 'o';
    title[20] = 'r'; title[21] = ' '; title[22] = '4'; title[23] = '0'; title[24] = 'K';

    MacRectBE bounds = {20, 0, 500, 640};
    uint32_t win = cfmCall8(api->NewCWindow, 0u,
                            reinterpret_cast<uint32_t>(&bounds),
                            reinterpret_cast<uint32_t>(title),
                            1u, 4u /* noGrowDocProc */, 0xFFFFFFFFu, 1u, 0u);
    if (!win) {
        cfmCall0(api->ExitToShell);
        return;
    }
    cfmCall1(api->SetPort, win);

    uint32_t statePtr = cfmCall1(api->NewPtr, static_cast<uint32_t>(sizeof(iron_crusade::GameState)));
    if (!statePtr) {
        cfmCall0(api->ExitToShell);
        return;
    }
    auto* st = reinterpret_cast<iron_crusade::GameState*>(statePtr);
    iron_crusade::initGame(st, 0x40C01998u, true, iron_crusade::kArmyAllied);

    // Initialize 4 polyphonic Sound Manager channels and 9 Format 1 'snd ' handles.
    uint32_t sndChans[4] = {0u, 0u, 0u, 0u};
    for (uint32_t c = 0; c < 4u; ++c) {
        cfmCall4(api->SndNewChannel, reinterpret_cast<uint32_t>(&sndChans[c]), 0u, 0u, 0u);
    }
    uint32_t sndHandles[iron_crusade::kSfxCount];
    uint8_t sfxCd[iron_crusade::kSfxCount];
    for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
        sndHandles[i] = 0u;
        sfxCd[i] = 0u;
        uint32_t pcmLen = iron_crusade::sfxClipLen(i);
        uint32_t h = cfmCall1(api->NewHandle, 42u + pcmLen);
        if (h) {
            uint32_t dataPtr = *reinterpret_cast<const uint32_t*>(h);
            if (dataPtr) {
                iron_crusade::writeMacSndFormat1(i, reinterpret_cast<uint8_t*>(dataPtr));
                sndHandles[i] = h;
            } else {
                cfmCall1(api->DisposeHandle, h);
            }
        }
    }
    uint32_t nextSndChan = 0u;

    // Set up 32-bit direct RGB PixMap pointing straight at st->framebuffer (big-endian 0x00RRGGBB!)
    MacPixMapBE pm{};
    pm.baseAddr  = reinterpret_cast<uint32_t>(st->framebuffer);
    pm.rowBytes  = static_cast<uint16_t>(0x8000u | (iron_crusade::kScreenW * 4));
    pm.bounds    = {0, 0, iron_crusade::kScreenH, iron_crusade::kScreenW};
    pm.hRes      = 0x00480000;
    pm.vRes      = 0x00480000;
    pm.pixelType = 16; // RGBDirect
    pm.pixelSize = 32;
    pm.cmpCount  = 3;
    pm.cmpSize   = 8;

    MacRectBE fullR = {0, 0, iron_crusade::kScreenH, iron_crusade::kScreenW};
    // CGrafPort->portBits is at offset +2 in classic Mac Window/CGrafPort struct
    uint32_t dstBitsPtr = win + 2u;

    int running = 1;
    while (running) {
        iron_crusade::InputState in{};
        MacEventBE ev{};
        while (cfmCall4(api->WaitNextEvent, 0xFFFFu, reinterpret_cast<uint32_t>(&ev), 0u, 0u) & 0xFFu) {
            if (ev.what == 3u /* keyDown */ || ev.what == 5u /* autoKey */) {
                char ch = static_cast<char>(ev.message & 0xFFu);
                if (ch == 27 || ((ev.modifiers & 0x0100u) && (ch == 'q' || ch == 'Q'))) {
                    running = 0;
                } else if (ch >= 'a' && ch <= 'z') {
                    in.keyPressed = static_cast<uint8_t>(ch - 'a' + 'A');
                } else if (ch >= 'A' && ch <= 'Z') {
                    in.keyPressed = static_cast<uint8_t>(ch);
                } else if (ch >= '1' && ch <= '3') {
                    in.keyPressed = static_cast<uint8_t>(ch);
                }
            } else if (ev.what == 1u /* mouseDown */ && ev.where.v < 20) {
                // Click on menu bar closes cleanly only via Cmd+Q; ignore title clicks
            }
        }

        MacPointBE mp{};
        cfmCall1(api->GetMouse, reinterpret_cast<uint32_t>(&mp));
        in.mouseX = mp.h;
        in.mouseY = mp.v;
        uint32_t km[4] = {0, 0, 0, 0};
        cfmCall1(api->GetKeys, reinterpret_cast<uint32_t>(km));
        in.mouseDown = (cfmCall0(api->Button) & 0xFFu) ? 1 : 0;
        in.rightDown = kmDown(km, 58) ? 1 : 0;
        in.keyLeft   = kmDown(km, 123) ? 1 : 0;
        in.keyRight  = kmDown(km, 124) ? 1 : 0;
        in.keyDown   = kmDown(km, 125) ? 1 : 0;
        in.keyUp     = kmDown(km, 126) ? 1 : 0;

        iron_crusade::stepGame(st, in);
        for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
            if (sfxCd[i] > 0u) --sfxCd[i];
            if ((st->sfxFlags & (1u << i)) != 0u && sfxCd[i] == 0u && sndHandles[i] != 0u) {
                uint32_t ch = sndChans[nextSndChan & 3u];
                ++nextSndChan;
                if (ch != 0u) {
                    cfmCall3(api->SndPlay, ch, sndHandles[i], 1u);
                }
                sfxCd[i] = iron_crusade::sfxCooldownTicks(i);
            }
        }
        iron_crusade::renderGame(st);

        cfmCall6(api->CopyBits,
                 reinterpret_cast<uint32_t>(&pm),
                 dstBitsPtr,
                 reinterpret_cast<uint32_t>(&fullR),
                 reinterpret_cast<uint32_t>(&fullR),
                 0u /* srcCopy */, 0u);
    }

    for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
        if (sndHandles[i] != 0u) cfmCall1(api->DisposeHandle, sndHandles[i]);
    }
    cfmCall1(api->DisposePtr, statePtr);
    cfmCall0(api->ExitToShell);
}
