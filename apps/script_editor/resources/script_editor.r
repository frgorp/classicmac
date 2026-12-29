#include "Processes.r"
#include "Types.r"

type 'CScE' as 'STR ';

resource 'CScE' (0, "Owner Resource") {
    "Classic Script Editor 1.0"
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
    "Classic Script Editor 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CScE',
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

resource 'ICN#' (128, "Script Editor Icon") {
    { /* [1] icon (32x32 clean-room scroll sheet) */
      $"00000000 03FFFFE0 04000010 04000010 03FFFFE0 02000020 027FF020"
      $"02000020 027FFC20 02000020 020FF820 02000020 027FFC20 02000020"
      $"027FE020 02000020 027FF820 02000020 0207F020 02000020 027FFC20"
      $"02000020 02000020 07FFFFE0 08000010 08000010 07FFFFE0 00000000"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 03FFFFE0 07FFFFF0 07FFFFF0 03FFFFE0 03FFFFE0 03FFFFE0"
      $"03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0"
      $"03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0 03FFFFE0"
      $"03FFFFE0 03FFFFE0 07FFFFE0 0FFFFFF0 0FFFFFF0 07FFFFE0 00000000"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Script Editor...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "Script") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "Script",
    {
        "Check Syntax", noIcon, "K", noMark, plain,
        "Run", noIcon, "R", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
