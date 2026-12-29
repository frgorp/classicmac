/*
 * browser/resources/macweb.r
 * Clean-room Classic Mac OS (Retro68 PowerPC & 68k) Rez resource definitions
 * for MacWeb 7.5.5 standalone application bundle.
 */

#include "Types.r"
#include "SysTypes.r"

/* Application signature & file type */
type 'MWEB' as 'STR ';
resource 'MWEB' (0, "Owner Resource") {
    "MacWeb 7.5.5 (litehtml + QuickJS) - Classic Mac Web Browser"
};

/* MultiFinder / System 7.5.5 SIZE resource: 8 MB preferred, 4 MB minimum */
resource 'SIZE' (-1) {
    dontSaveScreen,
    acceptSuspendResumeEvents,
    enableOptionSwitch,
    canBackground,
    multiFinderAware,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    isHighLevelEventAware,
    localAndRemoteHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    8388608,   /* 8 MB preferred partition */
    4194304    /* 4 MB minimum partition */
};

/* Version resource (Finder Get Info) */
resource 'vers' (1) {
    0x07, 0x55,
    release,
    0x00,
    verUS,
    "7.5.5",
    "7.5.5, MacWeb Classic Mac Web Browser (clean-room)"
};

resource 'vers' (2) {
    0x07, 0x55,
    release,
    0x00,
    verUS,
    "7.5.5",
    "MacWeb for Classic Mac OS (PowerPC & 68k)"
};

/* File reference for application ('APPL') and HTML documents ('TEXT') */
resource 'FREF' (128) {
    'APPL',
    0,
    ""
};

resource 'FREF' (129) {
    'TEXT',
    1,
    ""
};

/* Bundle connecting creator 'MWEB' to icon list & file references */
resource 'BNDL' (128) {
    'MWEB',
    0,
    {
        'ICN#', { 0, 128, 1, 129 },
        'FREF', { 0, 128, 1, 129 }
    }
};

/* Clean-room 32x32 1-bit Classic MacWeb Globe Icon ('ICN#' 128) + mask */
resource 'ICN#' (128, "MacWeb App Icon") {
    {
        /* 32x32 icon bitmap */
        $"0000 0000 000F F000 0030 0C00 00C1 8300"
        $"0106 6080 0208 1040 0410 0820 0820 0410"
        $"0820 0410 107F FE08 1040 0208 2081 8104"
        $"2081 8104 20FF FF04 4100 0082 4100 0082"
        $"41FF FF82 4100 0082 20FF FF04 2081 8104"
        $"2081 8104 1040 0208 107F FE08 0820 0410"
        $"0820 0410 0410 0820 0208 1040 0106 6080"
        $"00C1 8300 0030 0C00 000F F000 0000 0000",
        /* 32x32 circular icon mask */
        $"0000 0000 000F F000 003F FC00 00FF FF00"
        $"01FF FF80 03FF FFC0 07FF FFE0 0FFF FFF0"
        $"0FFF FFF0 1FFF FFF8 1FFF FFF8 3FFF FFFC"
        $"3FFF FFFC 3FFF FFFC 7FFF FFFE 7FFF FFFE"
        $"7FFF FFFE 7FFF FFFE 3FFF FFFC 3FFF FFFC"
        $"3FFF FFFC 1FFF FFF8 1FFF FFF8 0FFF FFF0"
        $"0FFF FFF0 07FF FFE0 03FF FFC0 01FF FF80"
        $"00FF FF00 003F FC00 000F F000 0000 0000"
    }
};

/* Clean-room 32x32 HTML Document Icon ('ICN#' 129) + mask */
resource 'ICN#' (129, "HTML Doc Icon") {
    {
        $"0FFF F000 0800 1800 0800 1400 0800 1200"
        $"0800 1F00 0800 0100 0800 0100 083C 0100"
        $"0842 0100 0881 0100 08FF 0100 0881 0100"
        $"0842 0100 083C 0100 0800 0100 08FF F100"
        $"0800 0100 08FF C100 0800 0100 08FF F100"
        $"0800 0100 08FE 0100 0800 0100 0800 0100"
        $"0800 0100 0800 0100 0800 0100 0800 0100"
        $"0800 0100 0800 0100 0FFF FF00 0000 0000",
        $"0FFF F000 0FFF F800 0FFF FC00 0FFF FE00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0FFF FF00"
        $"0FFF FF00 0FFF FF00 0FFF FF00 0000 0000"
    }
};

/* Classic Mac Menu Bar matching setupClassicMenus() in browser/src/ppc_macos_main.cpp */
resource 'MBAR' (128, preload) {
    { 128, 129, 130, 131, 132, 133, 134, 135 }
};

resource 'MENU' (128, "File", preload) {
    128, textMenuProc, allEnabled, enabled, "File",
    {
        "New Tab",                 noIcon, "T",  noMark, plain,
        "Duplicate Tab",           noIcon, noKey, noMark, plain,
        "Reopen Closed Tab",       noIcon, noKey, noMark, plain,
        "Close Tab",               noIcon, "W",  noMark, plain,
        "Next Tab",                noIcon, "]",  noMark, plain,
        "Prev Tab",                noIcon, "[",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Open Location...",        noIcon, "O",  noMark, plain,
        "Save Page As HTML...",    noIcon, "S",  noMark, plain,
        "Export Bookmarks HTML...", noIcon, noKey, noMark, plain,
        "Print Page...",           noIcon, "P",  noMark, plain,
        "Reload",                  noIcon, "R",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Quit",                    noIcon, "Q",  noMark, plain
    }
};

resource 'MENU' (129, "Edit", preload) {
    129, textMenuProc, allEnabled, enabled, "Edit",
    {
        "Cut",                     noIcon, "X",  noMark, plain,
        "Copy",                    noIcon, "C",  noMark, plain,
        "Paste",                   noIcon, "V",  noMark, plain,
        "Select All",              noIcon, "A",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Find...",                 noIcon, "F",  noMark, plain,
        "Find Next",               noIcon, "G",  noMark, plain,
        "Find Previous",           noIcon, noKey, noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Copy URL",                noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (130, "View", preload) {
    130, textMenuProc, allEnabled, enabled, "View",
    {
        "Zoom In",                 noIcon, "+",  noMark, plain,
        "Zoom Out",                noIcon, "-",  noMark, plain,
        "Actual Size",             noIcon, "0",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Reader Mode",             noIcon, noKey, noMark, plain,
        "View Source",             noIcon, "U",  noMark, plain,
        "Page Info",               noIcon, "I",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Prefer Dark Mode",        noIcon, noKey, noMark, plain,
        "Reload Fresh",            noIcon, noKey, noMark, plain,
        "Load Images",             noIcon, noKey, noMark, plain,
        "Show Status Bar",         noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (131, "Go", preload) {
    131, textMenuProc, allEnabled, enabled, "Go",
    {
        "Back",                    noIcon, noKey, noMark, plain,
        "Forward",                 noIcon, noKey, noMark, plain,
        "Home",                    noIcon, noKey, noMark, plain,
        "Set Home Page",           noIcon, noKey, noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "About MacWeb",            noIcon, noKey, noMark, plain,
        "Cookies & Storage",       noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (132, "Bookmarks", preload) {
    132, textMenuProc, allEnabled, enabled, "Bookmarks",
    {
        "Add Bookmark...",         noIcon, "D",  noMark, plain,
        "-",                       noIcon, noKey, noMark, plain,
        "Macintosh Repository",    noIcon, noKey, noMark, plain,
        "Wikipedia (Macintosh)",   noIcon, noKey, noMark, plain,
        "Hacker News",             noIcon, noKey, noMark, plain,
        "Google Search",           noIcon, noKey, noMark, plain,
        "QuickJS Demo",            noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (133, "History", preload) {
    133, textMenuProc, allEnabled, enabled, "History",
    {
        "Clear History",           noIcon, noKey, noMark, plain,
        "-",                       noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (134, "Debug", preload) {
    134, textMenuProc, allEnabled, enabled, "Debug",
    {
        "JS Console",              noIcon, noKey, noMark, plain,
        "Toggle JavaScript",       noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (135, "Window", preload) {
    135, textMenuProc, allEnabled, enabled, "Window",
    {
        "Zoom Window",             noIcon, "M",  noMark, plain,
        "Standard Size",           noIcon, noKey, noMark, plain
    }
};
