/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Windows.h"

enum {
    nullEvent = 0, mouseDown = 1, mouseUp = 2, keyDown = 3, keyUp = 4,
    autoKey = 5, updateEvt = 6, diskEvt = 7, activateEvt = 8, osEvt = 15,
    everyEvent = 0xFFFF
};
enum {
    activeFlag = 0x0001, btnState = 0x0080, cmdKey = 0x0100,
    shiftKey = 0x0200, alphaLock = 0x0400, optionKey = 0x0800, controlKey = 0x1000
};
enum { charCodeMask = 0x000000FFu, keyCodeMask = 0x0000FF00u };

extern "C" {
Boolean WaitNextEvent(uint16_t eventMask, EventRecord* theEvent, uint32_t sleep, RgnHandle mouseRgn);
uint32_t TickCount(void);
uint32_t GetDblTime(void);
}
