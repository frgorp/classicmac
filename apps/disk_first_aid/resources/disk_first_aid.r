#include "Processes.r"
#include "Types.r"

type 'CDFA' as 'STR ';

resource 'CDFA' (0, "Owner Resource") {
    "Classic Disk First Aid 1.0"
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
    "Classic Disk First Aid 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CDFA',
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

resource 'ICN#' (128, "Disk First Aid Icon") {
    { /* [1] icon (32x32 clean-room disk with medical cross) */
      $"00000000 1FFFFFF0 20700018 20700014 20700012 20700011 27FFFFF1"
      $"20000001 20018001 20018001 20018001 201FF801 201FF801 20018001"
      $"20018001 20018001 20000001 20FFFF01 20800101 20800101 20800101"
      $"20800101 20800101 20800101 20FFFF01 20000001 1FFFFFFF 00000000"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 1FFFFFF0 3FFFFFF8 3FFFFFFC 3FFFFFFE 3FFFFFFF 3FFFFFFF"
      $"3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF"
      $"3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF"
      $"3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 3FFFFFFF 1FFFFFFF 00000000"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Disk First Aid...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "Disk") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "Disk",
    {
        "Verify", noIcon, "V", noMark, plain,
        "Repair", noIcon, "R", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
