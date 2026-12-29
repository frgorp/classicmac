#include "Processes.r"
#include "Types.r"

type 'CClc' as 'STR ';

resource 'CClc' (0, "Owner Resource") {
    "Classic Calculator 1.0"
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
    512 * 1024,
    256 * 1024
};

resource 'vers' (1) {
    0x01, 0x00, final, 0x00,
    verUS,
    "1.0",
    "Classic Calculator 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CClc',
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

resource 'ICN#' (128, "Calculator Icon") {
    { /* [1] icon (32x32 clean-room keypad calculator) */
      $"00000000 00FFFF00 01FFFF80 01800180 01800180 01BFFC80 01A00480"
      $"01A00480 01BFFC80 01800180 019CE180 019CE180 01800180 019CE180"
      $"019CE180 01800180 019CE180 019CE180 01800180 019C2180 019C2180"
      $"01800180 019EE180 019EE180 01800180 01FFFF80 00FFFF00 00000000"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 00FFFF00 01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80"
      $"01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80"
      $"01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80"
      $"01FFFF80 01FFFF80 01FFFF80 01FFFF80 01FFFF80 00FFFF00 00000000"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Calculator...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "Clear", noIcon, "C", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
