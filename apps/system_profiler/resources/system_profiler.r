#include "Processes.r"
#include "Types.r"

type 'CSyP' as 'STR ';

resource 'CSyP' (0, "Owner Resource") {
    "Classic System Profiler 1.0"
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
    "Classic System Profiler 1.0 (ClassicMac)"
};

resource 'BNDL' (128) {
    'CSyP',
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

resource 'ICN#' (128, "System Profiler Icon") {
    { /* [1] icon (32x32 clean-room compact Mac CRT with diagnostic pulse) */
      $"00000000 03FFFFC0 04000020 04FFFF20 04800120 04840120 048A0120"
      $"04910120 04A08120 04804120 04800120 04800120 04FFFF20 04000020"
      $"04000020 04000020 043E0020 04000020 04007C20 04000020 04000020"
      $"07FFFFE0 02000040 02000040 03FFFFC0 00000000 00000000 00000000"
      $"00000000 00000000 00000000 00000000",
      /* [2] mask */
      $"00000000 03FFFFC0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0"
      $"07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0"
      $"07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0 07FFFFE0"
      $"07FFFFE0 03FFFFC0 03FFFFC0 03FFFFC0 00000000 00000000 00000000"
      $"00000000 00000000 00000000 00000000"
    }
};

resource 'MBAR' (128) {
    { 128, 129 }
};

resource 'MENU' (128, "Apple") {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About System Profiler...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, "File") {
    129, textMenuProc, 0xFFFFFFFF, enabled, "File",
    {
        "Copy Report", noIcon, "C", noMark, plain,
        "Export Report...", noIcon, "S", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};
