#include "Processes.r"
#include "Types.r"

type 'CMvP' as 'STR ';

resource 'CMvP' (0, "Owner Resource") {
    "Classic MoviePlayer 1.0"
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
    2048 * 1024,
    1024 * 1024
};

resource 'vers' (1) {
    0x01, 0x00, final, 0x00,
    verUS,
    "1.0",
    "Classic MoviePlayer 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CMvP',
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

resource 'ICN#' (128, "MoviePlayer Icon") {
    { /* [1] icon (32x32 clean-room film frame & play button) */
      $"00000000 3FFFFFFC 24000024 3FFFFFFC 24000024 24000024 24000024"
      $"24040024 24060024 24070024 24078024 2407C024 2407E024 2407F024"
      $"2407E024 2407C024 24078024 24070024 24060024 24040024 24000024"
      $"24000024 24000024 3FFFFFFC 24000024 3FFFFFFC 00000000 00000000"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC"
      $"3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC"
      $"3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC"
      $"3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 00000000 00000000"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About MoviePlayer...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "Play/Pause", noIcon, "P", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
