/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

enum {
    gestaltSystemVersion   = 0x73797376u, /* 'sysv' */
    gestaltPhysicalRAMSize = 0x72616D20u, /* 'ram ' */
    gestaltSysArchitecture = 0x73797361u, /* 'sysa' */
    gestaltQuickdrawVersion= 0x71642020u, /* 'qd  ' */
    gestaltMachineType     = 0x6D616368u  /* 'mach' */
};

extern "C" {
OSErr Gestalt(OSType selector, long* response);
}
