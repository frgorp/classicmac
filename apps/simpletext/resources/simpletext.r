#include "Processes.r"
#include "Types.r"

type 'CSTx' as 'STR ';

resource 'CSTx' (0, "Owner Resource") {
    "Classic SimpleText 1.0"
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
    "Classic SimpleText 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CSTx',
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

resource 'ICN#' (128, "SimpleText Icon") {
    { /* [1] icon (32x32 clean-room folded page with text lines) */
      $"00000000 03FFFF00 02000180 02000140 02000120 020001F0 02000010"
      $"027FF010 02000010 027FFE10 02000010 027FFE10 02000010 027FFE10"
      $"02000010 027FE010 02000010 027FFE10 02000010 027FFE10 02000010"
      $"027FFC10 02000010 027FF010 02000010 02000010 02000010 03FFFFF0"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 03FFFF00 03FFFF80 03FFFFC0 03FFFFE0 03FFFFF0 03FFFFF0"
      $"03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0"
      $"03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0"
      $"03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0 03FFFFF0"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About SimpleText...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "New", noIcon, "N", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
