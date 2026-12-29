#include "Processes.r"
#include "Types.r"

type 'IR40' as 'STR ';

resource 'IR40' (0, "Owner Resource") {
    "Iron Crusade: Sector 40K"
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
    4 * 1024 * 1024,
    3 * 1024 * 1024
};

resource 'vers' (1) {
    0x01, 0x00, final, 0x00,
    verUS,
    "1.0",
    "Iron Crusade: Sector 40K (Clean-Room ClassicMac RTS)"
};

resource 'BNDL' (128) {
    'IR40',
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

resource 'ICN#' (128, "Iron Crusade Helmet Icon") {
    { /* Clean-room 32x32 grimdark gothic visor helmet */
      $"00000000 003FFC00 00FFFF00 01C00380 0387E1C0 071FF8E0 0E3FFC70"
      $"0E7FFE70 1C700E38 1C67E638 1C7FFE38 1C3C3C38 1C181838 1C000038"
      $"0E0FF070 0E181870 073BDCE0 03A5A5C0 01C00380 03E007C0 07F81FE0"
      $"0FE7E7F0 1FCFF3F8 3F9FF9FC 3F3FFCFC 3E7FFE7C 3E7FFE7C 3C3FFC3C"
      $"381FF81C 10000008 00000000 00000000",
      $"00000000 003FFC00 00FFFF00 01FFFF80 03FFFFC0 07FFFFE0 0FFFFFF0"
      $"0FFFFFF0 1FFFFFF8 1FFFFFF8 1FFFFFF8 1FFFFFF8 1FFFFFF8 1FFFFFF8"
      $"0FFFFFF0 0FFFFFF0 07FFFFE0 03FFFFC0 01FFFF80 03FFFFC0 07FFFFE0"
      $"0FFFFFF0 1FFFFFF8 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC 3FFFFFFC"
      $"3FFFFFFC 1FFFFFF8 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About Iron Crusade 40K...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "New Skirmish", noIcon, "N", noMark, plain,
        "Toggle Auto-Cmd", noIcon, "A", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
