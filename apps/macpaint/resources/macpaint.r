#include "Processes.r"
#include "Types.r"

type 'CMPt' as 'STR ';

resource 'CMPt' (0, "Owner Resource") {
    "Classic MacPaint 1.0"
};

resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
    canBackground,
    doesActivateOnFGSwitch,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreAppDiedEvents,
    is32BitCompatible,
    isHighLevelEventAware,
    localAndRemoteHLEvents,
    isStationeryAware,
    useTextEditServices,
    reserved,
    reserved,
    reserved,
    1024 * 1024,
    512 * 1024
};

resource 'vers' (1) {
    0x01, 0x00, final, 0x00,
    verUS,
    "1.0",
    "Classic MacPaint 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CMPt',
    0,
    {
        'ICN#', { 0, 128 },
        'FREF', { 0, 128 }
    }
};

resource 'FREF' (128) {
    'APPL',
    0,
    ""
};

resource 'ICN#' (128, "MacPaint Icon") {
    { /* array: 2 elements */
      /* [1] icon (32x32 clean-room canvas & brush) */
      $"00000000 0FFFFFF0 08000010 08000030 08000070 080000E0 080001C0"
      $"08000380 08000700 08000E00 08001C00 08003800 0801F000 0803E000"
      $"0807C000 080F8000 081F0000 081E0000 083C0000 08380000 08300000"
      $"08200000 08000000 08000000 08000000 08000000 08000000 0FFFFFF0"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0"
      $"0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0"
      $"0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0"
      $"0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0 0FFFFFF0"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Classic MacPaint...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "New", noIcon, "N", noMark, plain,
        "Clear Canvas", noIcon, "K", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
