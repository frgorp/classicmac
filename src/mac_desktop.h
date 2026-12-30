#pragma once

#include "memory.h"
#include "m68k.h"
#include "ppc.h"
#include "ppc_toolbox.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "disk_loader.h"
#include <array>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mac {

enum class DeskWinKind {
    FinderHD,
    FinderVolume,
    FinderTrash,       // Mac OS 7.5.5 Trash window
    MacPaint,
    TeachText,         // SimpleText (Mac OS 7.5.5)
    Calculator,
    Puzzle,
    NotePad,
    Stickies,          // Mac OS 7.5.5 Stickies!
    WebBrowser,        // Mac OS 7.5.5 Embedded MacWeb (litehtml + QuickJS)!
    ControlPanel,
    AboutMac,
    GetInfo,           // Finder Get Info (Cmd+I)
    FindFile,          // Mac OS 7.5.5 Find File (Cmd+F)
    EmptyTrashConfirm, // Authentic Empty Trash confirmation dialog
    KeyCaps,           // Classic Mac OS 7.5.5 Key Caps Desk Accessory
    AlarmClock,        // Classic Mac OS 7.5.5 Alarm Clock Desk Accessory
    Scrapbook,         // Classic Mac OS 7.5.5 Scrapbook Desk Accessory
    Chooser,           // Classic Mac OS 7.5.5 Chooser Desk Accessory
    StickyCloseConfirm,// Mac OS 7.5.5 Stickies close-note confirmation dialog
    RestartConfirm,    // Authentic Special -> Restart... confirmation dialog
    ShutDownConfirm,   // Authentic Special -> Shut Down... confirmation dialog
    ExtensionsManager, // Mac OS 7.5.5 Extensions Manager
    SystemFolder,      // Classic Macintosh HD -> System Folder window
    TextClipping,      // Mac OS 7.5.5 Desktop Text Clipping viewer window
    AudioCDPlayer,     // Mac OS 7.5.5 AppleCD Audio Player Desk Accessory
    EraseDiskConfirm,  // Authentic Special -> Erase Disk... confirmation dialog
    JigsawPuzzle,      // Mac OS 7.5.5 Jigsaw Puzzle Desk Accessory
    Launcher,          // Mac OS 7.5.5 1-Click Floating Launcher Palette
    SimpleSound,       // Mac OS 7.5.5 SimpleSound Alert Selector & Recorder
    DiskFirstAid,      // Mac OS 7.5.5 Disk First Aid HFS Volume Verifier/Repair
    MapDA,             // Classic Mac Map Desk Accessory (cities, lat/long, time zones, distance)
    MacGuide,          // Mac OS 7.5.5 Macintosh Guide (Apple Guide) interactive help viewer
    ScreenSaverCP,     // Classic Mac Screen Saver control panel (module picker, live preview, idle timeout)
    FinderFolder,      // User-created folder window on Macintosh HD (New Folder / Cmd+N)
    ScriptEditor,      // Mac OS 7.5.5 Script Editor (clean-room mini AppleScript runner)
    ScriptDialog,      // AppleScript "display dialog" alert
    PageSetupDialog,   // File -> Page Setup... (paper size, orientation, scale)
    PrintDialog,       // File -> Print... (copies, page range, destination)
    PrintMonitor,      // Background print spooler (progress + waiting queue)
    MouseKeyboardCP,   // Mouse & Keyboard control panel (double-click speed, key repeat)
    SystemProfiler,    // Mac OS 7.5.5 Apple System Profiler live diagnostic utility
    SharingSetup,      // Mac OS 7.5.5 Sharing Setup control panel
    EnergySaver,       // Mac OS 7.5.5 Energy Saver control panel
    TcpIp,             // Mac OS 7.5.5 Open Transport TCP/IP control panel
    LabelsCP,          // Mac OS 7.5.5 Labels control panel (7 custom names & colors)
    NumbersCP,         // Mac OS 7.5.5 Numbers control panel (region/decimal/currency/units)
    StartupItems,      // Mac OS 7.5.5 Startup Items auto-launch manager
    ColorCP,           // Mac OS 7.5.5 Color control panel (highlight & window tint)
    DesktopPatterns,   // Mac OS 7.5.5 Desktop Patterns Gallery (12 color 8x8 tileable patterns)
    SpeechCP,          // Mac OS 7.5.5 Speech control panel (PlainTalk voice, rate, talking alerts)
    AppleMenuOpt,      // Mac OS 7.5.5 Apple Menu Options control panel (submenus & recent limits)
    EasyAccessCP,      // Mac OS 7.5.5 Easy Access control panel (Sticky/Slow/Mouse Keys & CloseView 2x)
    FontSuitcase,      // Classic Mac Font Suitcase specimen viewer
    WindowShadeCP,     // Mac OS 7.5.5 WindowShade control panel (enable, clicks, sound)
    MoviePlayer,       // Mac OS 7.5.5 QuickTime 2.5 MoviePlayer (3 clean-room animated clips)
    ModemCP,           // Mac OS 7.5.5 Modem control panel (port, speed, tone/pulse, AT dial test)
    TextCP,            // Mac OS 7.5.5 Text control panel (behavior, smart quotes, tab width)
    ShowClipboard,     // Finder Edit -> Show Clipboard live scrap viewer
    PCExchangeCP,      // Mac OS 7.5.5 PC Exchange control panel (extension -> Creator/Type)
    AppleTalkCP,       // Mac OS 7.5.5 AppleTalk control panel (Active/Zone/Port/Network ID)
    StartupDiskCP,     // Mac OS 7.5.5 Startup Disk control panel (boot volume & chime)
    UsersGroupsCP,     // Mac OS 7.5.5 Users & Groups control panel (owner, guest, extra users)
    FileSharingMon,    // Mac OS 7.5.5 File Sharing Monitor (Shared Items, Connected Users, Activity)
    QuickTimeCP,       // Mac OS 7.5.5 QuickTime Settings (AutoPlay, Music synth, Quality, Loop)
    KeyboardCP         // Mac OS 7.5.5 Keyboard control panel (layout, repeat rate, delay)
};

struct PCExchangeMapping {
    std::string ext;      // e.g. ".TXT"
    std::string creator;  // 4CC e.g. "ttxt"
    std::string type;     // 4CC e.g. "TEXT"
    bool enabled = true;
};

struct PrintJobInfo {
    std::string docName;
    std::string source;   // "SimpleText", "Note Pad", "MacPaint", "Stickies", "MacWeb"
    int pages = 1;
    int copies = 1;
    int totalSheets = 1;
    int sheetsDone = 0;
    int tickInSheet = 0;
    bool toFile = false;  // PostScript File destination
};

struct AlertSoundEntry {
    std::string id;
    std::string name;
    std::vector<float> notesHz;
    bool custom = false;
};

struct WebBookmark {
    std::string title;
    std::string url;
};

struct DesktopClipping {
    int id = 1;
    std::string name;
    std::string text;
};

struct JigsawPiece {
    int id = 0;
    int targetRow = 0;
    int targetCol = 0;
    int x = 0;
    int y = 0;
    bool placed = false;
};

struct WebBrowserTab {
    std::string url = "about:home";
    std::string title = "Home";
    int scrollY = 0;
    std::string customHtml; // Generated page (View Source / Page Info) restored on tab switch
};

struct SystemExtensionInfo {
    std::string id;          // Canonical ID (e.g. "color_qd", "csm_sound")
    std::string name;        // Display name
    std::string category;    // "System Extension" or "Control Strip Module"
    std::string description;
    bool enabled = true;
    bool baseSet = true;
    int iconKind = 0;
};

struct FinderListRow {
    std::string displayName;
    std::string folderKey;
    int itemIndex = -1; // Index into hdItems_ / mv.files / trashItems_ (-1 for virtual parent folder)
    int depth = 0;      // Indentation level for nested folders
    bool isFolder = false;
    bool expanded = false;
    bool isAlias = false;
    uint32_t sizeBytes = 0;
    std::string kindLabel;
    uint8_t labelIdx = 0;
    bool locked = false;
};

enum class FinderSortCol {
    Name = 0,
    Size = 1,
    Kind = 2,
    Label = 3,
    Date = 4
};

struct MemoryReportEntry {
    std::string name;
    uint32_t allocK = 0;
    uint32_t usedK = 0;
    bool isSystem = false;
};

struct MemoryReport {
    uint32_t builtInK = 8192;
    uint32_t totalK = 8192;
    uint32_t largestUnusedK = 0;
    std::vector<MemoryReportEntry> entries;
};

struct GetInfoTarget {
    enum class Source { None, HDItem, VolumeFile, DesktopIcon, TrashItem };
    Source source = Source::None;
    int volumeIndex = -1;
    int itemIndex = -1;
    std::string metaKey;
    std::string name;
    std::string kind;
    std::string where;
    uint32_t fileType = 0;
    uint32_t creator = 0;
    uint32_t dataBytes = 0;
    uint32_t rsrcBytes = 0;
    int iconType = 0;
    bool isApp = false;
    bool isFolder = false;
    bool isDesktopIcon = false;
    int desktopIconKind = 0;
};

struct FindFileResult {
    enum class Source { HDItem, VolumeFile, DesktopVolume };
    Source source = Source::HDItem;
    int volumeIndex = -1;
    int itemIndex = -1;
    std::string name;
    std::string where;
    std::string kind;
    int iconType = 0;
};

struct DeskWindow {
    int id = 0;
    DeskWinKind kind = DeskWinKind::FinderHD;
    std::string title;
    MacRect rect; // Content rect (title bar is 19px above rect.top)
    MacRect savedRect{}; // Saved rect before Zoom
    bool visible = true;
    bool hasClose = true;
    bool hasZoom = false;
    bool shaded = false; // Mac OS 7.5.5 WindowShade!
    bool zoomed = false;
    int volumeIndex = -1; // For FinderVolume
    int selectedItem = -1;
    std::unordered_set<int> selectedItems; // Multi-select set (Marquee & Shift+Click)
    bool selectedAll = false; // Cmd+A multi-select in Finder windows
    int stickyNoteId = 0; // Backing StickyNote id for DeskWinKind::Stickies
    int clippingId = -1;  // Backing DesktopClipping id for DeskWinKind::TextClipping
    int scrollY = 0;      // Vertical scroll offset (px) for Finder, SimpleText, Stickies
    int scrollX = 0;      // Horizontal scroll offset (px) for resizable Finder/document windows
};

struct HDItem {
    std::string name;
    int iconType = 0; // 0=App, 1=Paint, 2=Doc, 3=68kApp, 4=DA, 5=Folder
    std::string actionId;
    uint32_t fileType = 0;
    uint32_t creator = 0;
    uint32_t sizeBytes = 0;
    bool isFolder = false;
    bool isAlias = false;
    bool userCreated = false; // New Folder / Duplicate / Make Alias (renamable)
    int folderId = 0;         // > 0 for user folders (key into folderContents_)
    std::string clippingText; // Text Clippings filed inside user folders
    std::string aliasTargetName{};
    std::string aliasTargetActionId{};
    int aliasTargetVolIdx = -1;
    std::string aliasTargetVolFile{};
    bool hasCopiedFile = false;
    MacFileRecord copiedFile{};
};

struct DesktopIcon {
    std::string label;
    int x = 0;
    int y = 0;
    int iconKind = 0; // 0=HD, 1=Trash, 2=Floppy/Mounted Volume, 3=Desktop Text Clipping, 4=Desktop Finder Item
    int volumeIndex = -1;
    int clippingId = -1;
    bool selected = false;
    HDItem finderItem{};
    int origFolderId = 0; // 0=Macintosh HD, >0=user folderId, -2=copied from mounted volume
    int origVolIdx = -1;
    std::string origWhere = "Macintosh HD";
};

enum class PaintTool {
    Pencil = 0,
    Brush,
    Spray,
    Line,
    Rect,
    FillRect,
    Oval,
    FillOval,
    Bucket,
    Eraser
};

enum class ArchPref {
    Auto = 0, // Prefer PowerPC on Fat binaries, fall back to 68k
    PPC,
    M68k
};

class MacDesktop {
public:
    MacDesktop(Memory& mem, M68kCPU& cpu, QuickDraw& qd, Toolbox& tb);

    void reset(bool fastBoot = false, bool extensionsOff = false);
    void tick(); // Called at 60 Hz
    void render();

    // Host input events (in active Mac screen coordinates)
    void onMouseDown(int x, int y, bool shift, bool cmd, bool doubleClick);
    void onRightClick(int x, int y);
    void onMouseMove(int x, int y, bool buttonDown);
    void onMouseUp(int x, int y);
    void onMouseWheel(int deltaY);
    void onKeyDown(uint8_t ascii, uint8_t macKeyCode, bool shift, bool cmd);
    void onKeyUp(uint8_t ascii, uint8_t macKeyCode);
    // Update Classic Mac 128-bit KeyMap ($0174) for real-time GetKeys() games (Wolf3D, etc.)
    // without injecting spurious keyDown/keyUp events into the event queue!
    void setKeyMapBit(uint8_t macVk, bool down);

    // Optional host directory for persisting MacVFS Preferences / saved files across runs
    // (empty by default so headless runs & unit tests stay 100% hermetic!)
    void setVfsPersistDir(const std::string& dir);
    const std::string& vfsPersistDir() const { return vfsPersistDir_; }
    void flushAllSaves();
    uint32_t totalPersistSeq() const {
        return hostPersistSeq_ + tb_.vfs().persistSeq() + ppcTb_.vfs().persistSeq();
    }

    // Step the active guest CPU (PowerPC if a PPC app is running, else 68000) for debugger F10/F11
    void stepDebugCPU(int n);

    // Cross-host <-> emulator clipboard actions (synced via Toolbox::onGetClipboard / onSetClipboard)
    bool copyToHostClipboard();
    bool cutToHostClipboard();
    bool pasteFromHostClipboard();

    // Mount an external disk image / StuffIt (.sit/.sea) / BinHex (.hqx) / MacBinary / rsrc / raw PEF / ELF32
    // onto the desktop, smartly auto-launching the primary APPL when autoLaunchApp is true.
    bool mountExternalFile(const std::string& path, std::string& statusMsg, bool autoLaunchApp = true);

    // Single-app direct-launch mode (--single-app / --app)
    bool singleAppMode() const { return singleAppMode_; }
    void setSingleAppMode(bool enabled);
    std::string activeAppName() const;

    // Bind a host filesystem directory as a persistent mounted Classic Mac volume
    bool mountHostDirectory(const std::string& dirPath, const std::string& volumeName, std::string& statusMsg,
                            bool openWindow = false);

    // Extract an in-memory Classic Mac archive (.sit/.sea/.hqx/.bin) and mount the extracted volume
    bool extractArchiveBuffer(const std::vector<uint8_t>& raw, const std::string& filename, std::string& statusMsg);

    // Toggle/set the executable bit (+x / APPL) on a file inside a mounted volume
    bool setVolumeFileExecutable(int volIdx, int fileIdx, bool executable, std::string& statusMsg);

    // Save current SimpleText document back to host storage if bound to a host volume
    bool saveCurrentTextDocument(std::string& statusMsg);

    // Query mounted volumes & context menu state (for UI & tests)
    const std::vector<MountedVolume>& mountedVolumes() const { return mountedVolumes_; }
    bool isContextMenuOpen() const { return contextMenu_.open; }
    int desktopPattern() const { return deskPatternIdx_; }
    void setDesktopPattern(int idx) { deskPatternIdx_ = ((idx % 16) + 16) % 16; useCustomDesktopPattern_ = false; useDesktopPatternPreset_ = false; wallpaper_.clear(); wallpaperCacheKey_.clear(); render(); }
    bool isUsingCustomDesktopPattern() const { return useCustomDesktopPattern_; }
    std::string customDesktopPatternHex() const;
    bool setCustomDesktopPatternHex(const std::string& hex);
    void toggleCustomDesktopPatternPixel(int row, int col);
    int customPatternFgIndex() const { return customPatternFgIdx_; }
    int customPatternBgIndex() const { return customPatternBgIdx_; }
    void setCustomPatternColors(int fgIdx, int bgIdx);
    static RGBColor customPatternPaletteColor(int idx);

    // Launch one of the built-in 68000 native apps by name ("bounce", "qd", "moire", "hello", "browser")
    // (Also delegates "browser-ppc" / "macweb-ppc" to launchBuiltinPPCApp!)
    bool launchBuiltin68kApp(const std::string& id);

    // Launch one of the built-in native PowerPC PEF/CFM apps by name ("browser-ppc" / "macweb-ppc")
    bool launchBuiltinPPCApp(const std::string& id);

    // Force-quit a running 68k app back to Finder
    void forceQuitApp();

    // State queries
    bool isBooting() const { return bootPhase_ < 2; }
    bool isShutDown() const { return shutDownScreen_; }
    bool extensionsOffBoot() const { return extensionsOffBoot_; }
    int bootExtensionsShownCount() const { return bootExtShownCount_; }
    bool isRunning68kApp() const { return tb_.isAppRunning() || ppcTb_.isAppRunning(); }
    bool isRunningPPCApp() const { return ppcTb_.isAppRunning(); }
    PPCCPU& ppcCpu() { return ppcCpu_; }
    const PPCCPU& ppcCpu() const { return ppcCpu_; }
    PPCToolbox& ppcToolbox() { return ppcTb_; }
    const PPCToolbox& ppcToolbox() const { return ppcTb_; }
    void setArchPref(ArchPref pref) { archPref_ = pref; }
    ArchPref archPref() const { return archPref_; }
    static void setDefaultArchPref(ArchPref pref);
    static ArchPref defaultArchPref();
    static void setDefaultArchPrefFromCli(bool fromCli);
    static bool defaultArchPrefFromCli();

    // Window state & geometry inspection (for UI & tests)
    const std::vector<DeskWindow>& windows() const { return windows_; }
    const DeskWindow* activeWindow() const {
        for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
            if (windows_[i].visible) return &windows_[i];
        }
        return nullptr;
    }
    bool isResizingWindow() const { return resizeWinId_ >= 0; }
    bool isDraggingWindow() const { return dragWinId_ >= 0 && dragOutlineActive_; }
    MacRect dragOutlineRect() const { return dragOutlineRect_; }
    bool isDraggingDesktopIcon() const { return dragIconIdx_ >= 0 && dragIconOutlineActive_; }
    MacPoint dragDesktopIconOutlinePos() const {
        return {static_cast<int16_t>(dragIconOutlineY_), static_cast<int16_t>(dragIconOutlineX_)};
    }
    const std::vector<DesktopIcon>& desktopIcons() const { return desktopIcons_; }
    bool windowHasGrowBox(const DeskWindow& w) const;
    MacRect windowGrowRect(const DeskWindow& w) const;
    bool windowHasVScrollBar(const DeskWindow& w) const;
    MacRect windowVScrollRect(const DeskWindow& w) const;
    bool windowHasHScrollBar(const DeskWindow& w) const;
    MacRect windowHScrollRect(const DeskWindow& w) const;

    // Mac OS 7.5.5 Finder & System state inspection (for UI & tests)
    MemoryReport computeMemoryReport() const;
    bool balloonHelpEnabled() const { return balloonHelpEnabled_; }
    void setBalloonHelpEnabled(bool on) { balloonHelpEnabled_ = on; dirty_ = true; }
    bool isFinderHidden() const { return finderHidden_; }
    int openMenu() const { return openMenu_; }
    int openSubmenu() const { return openSubmenu_; }
    MacRect openSubmenuRect() const { return activeSubmenuRect(); }
    bool listView() const { return listView_; }
    FinderSortCol finderSortCol() const { return finderSortCol_; }
    bool finderSortAsc() const { return finderSortAsc_; }
    std::vector<FinderListRow> finderListRows(const DeskWindow& w) const;
    bool isFolderExpanded(const std::string& folderKey) const { return expandedFolders_.count(folderKey) > 0; }
    bool duplicateSelectionInActiveFinder();
    bool makeAliasForSelectionInActiveFinder();
    bool isHDItemAlias(int idx) const;
    bool isVolumeFileAlias(int volIdx, int fileIdx) const;
    uint8_t itemLabel(const std::string& metaKey) const;
    bool itemLocked(const std::string& metaKey) const;
    int trashItemCount() const { return static_cast<int>(trashItems_.size()); }
    const GetInfoTarget& getInfoTarget() const { return getInfoTarget_; }
    const std::vector<FindFileResult>& findResults() const { return findResults_; }
    const std::string& findQuery() const { return findQuery_; }
    std::vector<int> sortedFinderIndicesForWindow(const DeskWindow& w) const;
    std::string finderItemNameAt(const DeskWindow& w, int itemIdx) const;
    bool openGetInfoForSelection();
    void openFindFile();
    void runFindFileSearch();
    static RGBColor labelColor(uint8_t labelIdx);
    static const char* labelName(uint8_t labelIdx);
    void setColorMode(bool enabled) { qd_.setColorMode(enabled); render(); }
    bool colorMode() const { return qd_.colorMode(); }
    void setHiResMode(bool hiRes);
    bool hiResMode() const { return qd_.hiResMode(); }
    void applyDisplayResolution(int width, int height);
    void setImmersiveMode(bool active);
    bool isImmersiveMode() const { return immersiveMode_; }

    // System Extensions Manager & Modular Control Strip APIs
    const std::vector<SystemExtensionInfo>& extensions() const { return extensions_; }
    bool isExtensionEnabled(const std::string& id) const;
    void setExtensionEnabled(const std::string& id, bool enabled);
    std::string serializeDisabledExtensions() const;
    void applyDisabledExtensions(const std::string& csv);
    void applyExtensionPreset(int preset); // 0=Mac OS 7.5.5 All, 1=Base Set, 2=All Off
    bool isControlStripVisible() const;
    std::vector<std::string> visibleControlStripModuleIds() const;
    int openControlStripModule() const { return openStripModuleIdx_; }
    MacRect activeStripPopupRect() const;
    bool controlStripTileRect(const std::string& moduleId, MacRect& outRect) const;
    std::string statusText() const;
    MacPoint cursorPos() const { return mousePos_; }
    CursorType activeCursor() const;
    const MacCursor* activeCustomCursor() const;
    std::string webCursorName() const;
    bool isCursorHidden() const {
        if (ppcTb_.isAppRunning()) return ppcTb_.isCursorHidden();
        return tb_.isAppRunning() && tb_.isCursorHidden();
    }
    void setTurboSpeed(bool enabled) { tb_.setTurboSpeed(enabled); }
    bool turboSpeed() const { return tb_.turboSpeed(); }
    void setForce640x480(bool enabled) { force640x480_ = enabled; tb_.setForce640x480(enabled); }
    bool force640x480() const { return force640x480_; }

    // Text selection & Desk Accessories / Control Panel inspection (for UI & tests)
    std::string selectedTeachText() const;
    std::string selectedStickiesText() const;
    const std::string& keyCapsText() const { return keyCapsText_; }
    bool alarmClockExpanded() const { return alarmExpanded_; }
    bool alarmClockEnabled() const { return alarmEnabled_; }
    int controlPanelTab() const { return controlPanelTab_; }

    // Scrapbook Desk Accessory inspection
    int scrapbookCount() const { return static_cast<int>(scrapbookItems_.size()); }
    int scrapbookPage() const { return scrapbookItems_.empty() ? -1 : scrapbookIndex_; }
    std::string scrapbookCurrentText() const;
    std::string scrapbookCurrentType() const;

    // Apple Menu Recent Applications & Recent Documents (deduplicated MRU, max 8)
    std::vector<std::string> recentApplicationNames() const;
    std::vector<std::string> recentDocumentNames() const;

    // Finder multi-select (Marquee & Shift+Click) inspection
    bool isFinderItemSelected(const DeskWindow& w, int itemIdx) const;
    std::vector<int> selectedFinderItems(const DeskWindow& w) const;
    int selectedFinderItemCount(const DeskWindow& w) const;
    bool isMarqueeSelecting() const { return marqueeWinId_ >= 0 && marqueeActive_; }
    MacRect marqueeRect() const;

    // Chooser Desk Accessory inspection & persistence helpers
    int chooserDriverIndex() const { return chooserDriverIdx_; }
    std::string chooserDriverName() const;
    std::string chooserSelectedDevice() const;
    bool appleTalkActive() const { return appleTalkActive_; }
    void setAppleTalkActive(bool on);
    const std::string& chooserUserName() const { return chooserUserName_; }
    void setChooserUserName(const std::string& name) { chooserUserName_ = name; chooserUserCursor_ = chooserUserName_.size(); }

    // Stickies 6-color & multi-note management
    int stickyNoteCount() const { return static_cast<int>(stickyNotes_.size()); }
    int activeStickyColor() const;
    static const char* stickyColorName(int colorIdx);
    DeskWindow* createNewStickyNote(const std::string& initialText = "", int colorIdx = -1);

    // Embedded MacWeb Find-in-Page, URL Focus & Auto-Refresh inspection
    bool isWebFindOpen() const { return webFindOpen_; }
    const std::string& webFindQuery() const { return webFindInput_; }
    std::string selectedWebFindText() const;
    bool isWebUrlFocused() const { return webUrlFocused_; }
    bool isWebUrlAllSelected() const;
    const std::string& webUrlText() const { return webUrlInput_; }
    std::string selectedWebUrlText() const;
    uint32_t webAutoRefreshCount() const { return webAutoRefreshCount_; }

    // Finder View -> Clean Up by Name / Selection
    void cleanUpActiveFinderByName();
    void cleanUpActiveFinderSelection();

    // Monitors & Sound Alert Volume (0..7) & Classic Alert Sounds
    void setAlertVolume(int level);
    int alertVolume() const { return alertVolume_; }
    void setAlertSound(const std::string& soundId);
    const std::string& alertSound() const { return alertSound_; }
    static const char* alertSoundDisplayName(const std::string& soundId);
    void playAlertSound();

    // Mac OS 7.5.5 Views Control Panel Tab (List View columns, Snap to Grid, Icon Size, Folder Sizes)
    bool viewShowSize() const { return viewShowSize_; }
    void setViewShowSize(bool v) { viewShowSize_ = v; dirty_ = true; }
    bool viewShowKind() const { return viewShowKind_; }
    void setViewShowKind(bool v) { viewShowKind_ = v; dirty_ = true; }
    bool viewShowLabel() const { return viewShowLabel_; }
    void setViewShowLabel(bool v) { viewShowLabel_ = v; dirty_ = true; }
    bool viewShowDate() const { return viewShowDate_; }
    void setViewShowDate(bool v) { viewShowDate_ = v; dirty_ = true; }
    bool viewSnapToGrid() const { return viewSnapToGrid_; }
    void setViewSnapToGrid(bool v) { viewSnapToGrid_ = v; dirty_ = true; }
    bool confirmEmptyTrashEnabled() const { return confirmEmptyTrash_; }
    void setConfirmEmptyTrashEnabled(bool v) { confirmEmptyTrash_ = v; dirty_ = true; }
    bool viewSmallIcons() const { return viewSmallIcons_; }
    void setViewSmallIcons(bool v) { viewSmallIcons_ = v; dirty_ = true; }
    bool viewCalcFolderSizes() const { return viewCalcFolderSizes_; }
    void setViewCalcFolderSizes(bool v) { viewCalcFolderSizes_ = v; dirty_ = true; }

    // Mac OS 7.5.5 Desktop Clipping Files (Text Clipping)
    bool createDesktopTextClipping(const std::string& overrideText = "");
    const std::vector<DesktopClipping>& desktopClippings() const { return desktopClippings_; }
    const DesktopClipping* findDesktopClipping(int clippingId) const;

    // Mac OS 7.5.5 AppleCD Audio Player DA inspection
    bool cdIsPlaying() const { return cdPlaying_ && !cdPaused_ && cdDiscInserted_; }
    bool cdIsPaused() const { return cdPaused_; }
    bool cdDiscInserted() const { return cdDiscInserted_; }
    bool cdShuffle() const { return cdShuffle_; }
    bool cdRepeat() const { return cdRepeat_; }
    int cdTrackIndex() const { return cdTrackIdx_; }
    int cdTrackCount() const { return 5; }
    int cdElapsedSeconds() const { return cdElapsedTicks_ / 60; }
    int cdVolume() const { return cdVolume_; }
    std::string cdCurrentTrackTitle() const;

    // Special -> Eject (Cmd+E) & Erase Disk...
    bool ejectSelectedDisk();
    bool requestEraseSelectedDisk();
    int pendingEraseVolumeIndex() const { return pendingEraseVolIdx_; }

    // Mac OS 7.5.5 Jigsaw Puzzle DA inspection & controls
    int jigsawGridSize() const { return jigsawGrid_; }
    int jigsawPictureIndex() const { return jigsawPic_; }
    bool jigsawIsSolved() const { return jigsawSolved_; }
    int jigsawPlacedCount() const;
    const std::vector<JigsawPiece>& jigsawPieces() const { return jigsawPieces_; }
    void initJigsawPuzzle(int gridSize, int picIdx);
    void solveJigsawPuzzle();

    // Mac OS 7.5.5 Launcher Palette inspection
    int launcherCategory() const { return launcherTab_; }
    void setLauncherCategory(int tab) { launcherTab_ = ((tab % 4) + 4) % 4; dirty_ = true; }

    // Interactive Menu Bar Clock & Date & Time Control Panel Tab
    bool menuBarShowingDate() const { return menuBarShowDate_; }
    void toggleMenuBarClockDisplay() { menuBarShowDate_ = !menuBarShowDate_; dirty_ = true; }
    MacRect menuBarClockRect() const;
    std::string formatMenuBarClock() const;
    bool clock24Hour() const { return dt24Hour_; }
    void setClock24Hour(bool v) { dt24Hour_ = v; dirty_ = true; }
    bool clockShowSeconds() const { return dtShowSeconds_; }
    void setClockShowSeconds(bool v) { dtShowSeconds_ = v; dirty_ = true; }
    bool clockShowDayOfWeek() const { return dtShowDayOfWeek_; }
    void setClockShowDayOfWeek(bool v) { dtShowDayOfWeek_ = v; dirty_ = true; }
    bool clockFlashSeparators() const { return dtFlashSeparators_; }
    void setClockFlashSeparators(bool v) { dtFlashSeparators_ = v; dirty_ = true; }

    // Embedded MacWeb 7.5 Tabbed Browsing, Reader Mode & Bookmarks
    int webTabCount() const { return static_cast<int>(webTabs_.size()); }
    int activeWebTabIndex() const { return activeWebTab_; }
    const std::vector<WebBrowserTab>& webTabs() const { return webTabs_; }
    int newWebTab(const std::string& url = "about:home");
    bool switchWebTab(int index);
    bool closeWebTab(int index);
    bool isWebReaderMode() const { return tb_.webEngine().isReaderMode(); }
    bool toggleWebReaderMode();
    bool isWebBookmarksOpen() const { return webBookmarksOpen_; }
    const std::vector<WebBookmark>& webBookmarks() const { return webBookmarks_; }
    bool addCurrentWebBookmark();
    void addWebBookmark(const std::string& title, const std::string& url);
    void setWebBookmarks(const std::vector<std::pair<std::string, std::string>>& items);
    std::vector<std::pair<std::string, std::string>> exportWebBookmarks() const;
    bool openWebViewSource();   // Cmd+U: syntax-highlighted page source in a new tab
    bool openWebPageInfo();     // Cmd+I (in MacWeb): Page Info report in a new tab
    bool isWebHistoryOpen() const { return webHistoryOpen_; }
    const std::vector<WebBookmark>& webHistory() const { return webHistory_; }
    void clearWebHistory() { webHistory_.clear(); dirty_ = true; }
    bool isWebThrobberAnimating() const {
        return tb_.webEngine().isTransferring() || webThrobberPulseFrames_ > 0;
    }
    int webThrobberPhase() const { return webThrobberPhase_; }
    void triggerWebThrobberPulse(int frames = 42) {
        if (frames > webThrobberPulseFrames_) webThrobberPulseFrames_ = frames;
        webThrobberTickAccum_ = 0;
        dirty_ = true;
    }

    // Classic Mac Map Desk Accessory
    int mapCityCount() const;
    std::string mapCityName(int idx) const;
    int mapSelectedCity() const { return mapCityIdx_; }
    int mapHomeCity() const { return mapHomeIdx_; }
    std::string mapLocationName() const { return mapLocName_; }
    std::string mapHomeCityName() const { return mapCityName(mapHomeIdx_); }
    double mapLatitude() const { return mapLat_; }
    double mapLongitude() const { return mapLon_; }
    int mapUtcOffsetHours() const { return mapTzOffset_; }
    std::string mapLocalTimeString() const;
    double mapDistanceFromHome(bool km) const;
    bool mapUseKm() const { return mapUseKm_; }
    const std::string& mapQuery() const { return mapQuery_; }
    bool mapFindCity(const std::string& query);
    void mapSetHomeToSelected();

    // Mac OS 7.5.5 Macintosh Guide (Apple Guide)
    void openMacintoshGuide();
    int guideTab() const { return guideTab_; }
    int guideTopic() const { return guideTopic_; }
    int guideArticle() const { return guideArticle_; }
    int guideArticleCount() const;
    std::string guideArticleTitle(int idx) const;
    const std::string& guideQuery() const { return guideQuery_; }
    std::vector<int> guideSearchResults() const;
    bool guideShowMe();
    bool guideCoachMarkActive() const { return guideCoachTimer_ > 0; }

    // Last built-in PowerPC launch request (e.g. "raytrace-ppc")
    const std::string& lastBuiltinPPCRequest() const { return lastPPCRequest_; }

    // SimpleText PlainTalk Speech, Font/Style & inline Find
    int16_t simpleTextFont() const { return textFont_; }
    uint8_t simpleTextFace() const { return textFace_; }
    void setSimpleTextFace(uint8_t face) { textFace_ = face; dirty_ = true; }
    const std::string& simpleTextDocument() const { return textDoc_; }
    void setSimpleTextDocument(const std::string& text);
    size_t simpleTextSelStart() const { return std::min(textCursor_, textSelAnchor_); }
    size_t simpleTextSelEnd() const { return std::max(textCursor_, textSelAnchor_); }
    int simpleTextVoice() const { return speechVoice_; }
    void setSimpleTextVoice(int voice);
    static const char* speechVoiceName(int voice);
    bool speakSimpleText();
    bool isSimpleTextSpeaking() const { return speakingTicks_ > 0; }
    const std::string& lastSpokenText() const { return lastSpokenText_; }
    bool isTextFindOpen() const { return textFindOpen_; }
    const std::string& textFindQuery() const { return textFindQuery_; }
    std::vector<size_t> textFindMatches() const;
    int textFindCurrent() const { return textFindIdx_; }
    void openTextFind();
    void closeTextFind();
    bool textFindNext(bool backwards = false);

    // Classic Mac Screen Saver (Paper Planes / Starfield Warp / Bouncing Macs)
    void startScreenSaver();
    void stopScreenSaver();
    bool isScreenSaverActive() const { return screenSaverActive_; }
    int screenSaverMode() const { return screenSaverMode_; }
    void setScreenSaverMode(int mode);
    static const char* screenSaverModeName(int mode);
    static const char* screenSaverModeId(int mode);
    bool setScreenSaverModeById(const std::string& id);
    int screenSaverTimeoutMin() const { return screenSaverTimeoutMin_; }
    void setScreenSaverTimeoutMin(int minutes);
    int screenSaverFrame() const { return screenSaverFrame_; }
    int idleTicks() const { return idleTicks_; }
    void openScreenSaverControlPanel();

    // Finder "Date Modified" (deterministic per item; drives View -> by Date)
    static int finderItemModDays(const std::string& name);
    static std::string finderItemModDate(const std::string& name);

    // Upgraded Color MacPaint (16 colors, brush sizes, scanline Bucket, swap Undo)
    uint8_t paintPixel(int x, int y) const;
    int paintToolIndex() const { return static_cast<int>(paintTool_); }
    int paintColorIndex() const { return paintColorIdx_; }
    int paintBrushSize() const { return paintBrushSize_; }
    int paintCountPixels(uint8_t value) const;
    void paintUndoSwap();
    static constexpr int paintCanvasWidth() { return PAINT_W; }
    static constexpr int paintCanvasHeight() { return PAINT_H; }

    // Finder inline rename (Return on a user folder / alias / duplicate / Desktop Text Clipping)
    bool isRenaming() const { return renameActive_; }
    const std::string& renameBuffer() const { return renameBuffer_; }
    bool beginRenameSelection();
    bool commitRename();
    void cancelRename();
    bool isRenamableHDItem(int idx) const;
    void openUserFolder(const std::string& name);

    // Embedded MacWeb 7.5 Dark Mode (prefers-color-scheme)
    bool isWebDarkMode() const { return tb_.webEngine().prefersDarkMode(); }
    void setWebDarkMode(bool on);

    // Real nested user folders (drag into / out of folders)
    int userFolderIdByName(const std::string& name) const;
    std::vector<std::string> userFolderItemNames(int folderId) const;
    int userFolderItemCount(int folderId) const;
    bool moveHDItemIntoFolder(int hdIdx, int folderId);
    bool moveFolderItemOut(int folderId, int itemIdx, int destFolderId); // destFolderId 0 = Macintosh HD
    bool moveFolderItemToTrash(int folderId, int itemIdx);

    // Mac OS 7.5.5 Script Editor (clean-room mini AppleScript)
    void openScriptEditor();
    const std::string& scriptSource() const { return scriptSource_; }
    void setScriptSource(const std::string& src);
    bool checkScriptSyntax();
    bool runScript();
    void stopScript();
    void loadScriptPreset(int idx);
    int scriptPresetIndex() const { return scriptPreset_; }
    static int scriptPresetCount();
    const std::string& scriptResult() const { return scriptResult_; }
    const std::string& scriptError() const { return scriptError_; }
    int scriptErrorLine() const { return scriptErrorLine_; }
    const std::vector<std::string>& scriptLog() const { return scriptLog_; }
    std::string scriptVariable(const std::string& name) const;
    int scriptBeepCount() const { return scriptBeeps_; }
    const std::string& lastScriptSpeech() const { return scriptLastSpeech_; }
    const std::string& lastScriptDialog() const { return scriptLastDialog_; }

    // General Controls: Menu Blinking, Insertion Point Blink, Show Launcher at startup
    int menuBlinkCount() const { return menuBlink_; }
    void setMenuBlinkCount(int n) { menuBlink_ = std::clamp(n, 0, 3); dirty_ = true; }
    int caretBlinkRate() const { return caretBlink_; } // 0 Slow, 1 Medium, 2 Fast
    void setCaretBlinkRate(int r) { caretBlink_ = std::clamp(r, 0, 2); dirty_ = true; }
    int caretBlinkPeriodTicks() const { return caretBlink_ == 0 ? 32 : (caretBlink_ == 1 ? 20 : 10); }
    bool caretVisible() const { return ((frameCount_ / static_cast<uint64_t>(caretBlinkPeriodTicks())) & 1) == 0; }
    bool showLauncherAtStartup() const { return showLauncherAtStartup_; }
    void setShowLauncherAtStartup(bool on) { showLauncherAtStartup_ = on; dirty_ = true; }
    bool isMenuBlinking() const { return menuBlinkTicks_ > 0; }

    // Page Setup / Print / PrintMonitor background spooler
    void openPageSetup();
    bool openPrintDialog();
    int paperSize() const { return paperSize_; }          // 0 US Letter, 1 A4, 2 Legal
    void setPaperSize(int p) { paperSize_ = std::clamp(p, 0, 2); dirty_ = true; }
    bool pageLandscape() const { return pageLandscape_; }
    int printScale() const { return printScale_; }
    int printCopies() const { return printCopies_; }
    void setPrintCopies(int n) { printCopies_ = std::clamp(n, 1, 99); dirty_ = true; }
    bool printAllPages() const { return printAllPages_; }
    int printFromPage() const { return printFrom_; }
    int printToPage() const { return printTo_; }
    bool printToFile() const { return printToFile_; }
    bool submitPrintJob();
    bool cancelCurrentPrintJob();
    const std::vector<PrintJobInfo>& printQueue() const { return printQueue_; }
    int printJobsCompleted() const { return printJobsCompleted_; }
    int printJobsCancelled() const { return printJobsCancelled_; }
    static constexpr int kTicksPerPrintedSheet = 30;

    // Mouse & Keyboard control panel
    void openMouseKeyboardPanel();
    int doubleClickSpeed() const { return dblClickSpeed_; }   // 0 Slow, 1 Medium, 2 Fast
    void setDoubleClickSpeed(int s) { dblClickSpeed_ = std::clamp(s, 0, 2); dirty_ = true; }
    int doubleClickTicks() const { return dblClickSpeed_ == 0 ? 48 : (dblClickSpeed_ == 1 ? 30 : 18); }
    bool registerClickAndCheckDouble(int x, int y); // Host helper: true if this click completes a double-click
    int keyRepeatRate() const { return keyRepeatRate_; }       // 0 Slow, 1 Medium, 2 Fast
    void setKeyRepeatRate(int r) { keyRepeatRate_ = std::clamp(r, 0, 2); dirty_ = true; }
    int keyRepeatDelay() const { return keyRepeatDelay_; }     // 0 Long, 1 Medium, 2 Short
    void setKeyRepeatDelay(int d) { keyRepeatDelay_ = std::clamp(d, 0, 2); dirty_ = true; }
    int keyRepeatIntervalMs() const { return keyRepeatRate_ == 0 ? 120 : (keyRepeatRate_ == 1 ? 66 : 33); }
    int keyRepeatDelayMs() const { return keyRepeatDelay_ == 0 ? 750 : (keyRepeatDelay_ == 1 ? 500 : 250); }
    int doubleClickTestCount() const { return dblTestCount_; }
    const std::string& keyboardTestText() const { return keyTestText_; }

    // Embedded MacWeb 7.5 Load Images (Text-Only mode)
    bool isWebLoadImages() const { return tb_.webEngine().loadImages(); }
    void setWebLoadImages(bool on);

    // Mac OS 7.5.5 Apple System Profiler utility
    void openSystemProfiler();
    int systemProfilerTab() const { return sysProfTab_; }
    void setSystemProfilerTab(int tab) { sysProfTab_ = std::clamp(tab, 0, 3); sysProfScroll_ = 0; dirty_ = true; }
    std::string buildSystemProfilerReport() const;
    bool copySystemProfilerReport();

    // Calculator Paper Tape history (Cmd+T)
    bool isCalculatorTapeOpen() const { return calcTapeOpen_; }
    void setCalculatorTapeOpen(bool on);
    void toggleCalculatorTape() { setCalculatorTapeOpen(!calcTapeOpen_); }
    const std::vector<std::string>& calculatorTape() const { return calcTape_; }
    void clearCalculatorTape() { calcTape_.clear(); calcTapeScroll_ = 0; dirty_ = true; }
    bool copyCalculatorTape();

    // Key Caps live modifier state (Shift / Option / Shift+Option)
    bool keyCapsShift() const { return keyCapsShift_; }
    bool keyCapsOption() const { return keyCapsOption_; }
    void setKeyCapsModifiers(bool shift, bool option) { keyCapsShift_ = shift; keyCapsOption_ = option; dirty_ = true; }
    uint8_t keyCapsCharAt(int row, int col) const;

    // Embedded MacWeb 7.5 Cookies & Storage Inspector (about:storage) & Export Bookmarks HTML
    bool openWebStorageInspector(bool newTab = true);
    std::string exportWebBookmarksToHD();
    const std::string& lastExportedBookmarksHtml() const { return lastExportedBookmarksHtml_; }

    // Mac OS 7.5.5 Sharing Setup Control Panel
    void openSharingSetup();
    const std::string& ownerName() const { return chooserUserName_; }
    void setOwnerName(const std::string& name);
    const std::string& macintoshName() const { return sharingMacName_; }
    void setMacintoshName(const std::string& name);
    const std::string& ownerPassword() const { return sharingOwnerPassword_; }
    bool isFileSharingActive() const { return fileSharingActive_; }
    void setFileSharingActive(bool on);
    bool isProgramLinkingActive() const { return programLinkingActive_; }
    void setProgramLinkingActive(bool on);
    int sharingFocusField() const { return sharingFocusField_; }

    // Window cycling (Cmd+` / Cmd+~) & WindowShade audio feedback counter
    int cycleWindows(bool forward = true);
    int windowShadeSoundCount() const { return windowShadeSoundCount_; }

    // Mac OS 7.5.5 Energy Saver control panel & Special -> Sleep
    void openEnergySaver();
    int systemSleepMin() const { return sysSleepMin_; }
    void setSystemSleepMin(int m);
    int displaySleepMin() const { return dispSleepMin_; }
    void setDisplaySleepMin(int m);
    bool separateDisplaySleep() const { return separateDispSleep_; }
    void setSeparateDisplaySleep(bool on);
    bool isSleeping() const { return sleeping_; }
    void enterSleep();
    void wakeFromSleep();

    // SimpleText Save-to-Macintosh HD & reopen (preserves text, font & B/I/U style)
    std::string saveSimpleTextToHD(const std::string& requestedName = "");
    bool openSavedSimpleTextDoc(const std::string& name);
    const std::string& simpleTextTitle() const { return textDocTitle_; }

    // Application Menu helper: hide current active window/app
    bool hideActiveWindow();

    // Mac OS 7.5.5 Open Transport TCP/IP Control Panel
    void openTcpIp();
    const std::string& tcpConnectVia() const { return tcpConnectVia_; }
    void setTcpConnectVia(const std::string& v) { tcpConnectVia_ = v; dirty_ = true; }
    const std::string& tcpConfigure() const { return tcpConfigure_; }
    void setTcpConfigure(const std::string& v) { tcpConfigure_ = v; dirty_ = true; }
    const std::string& tcpIpAddress() const { return tcpIpAddress_; }
    void setTcpIpAddress(const std::string& v) { tcpIpAddress_ = v; dirty_ = true; }
    const std::string& tcpSubnetMask() const { return tcpSubnetMask_; }
    void setTcpSubnetMask(const std::string& v) { tcpSubnetMask_ = v; dirty_ = true; }
    const std::string& tcpRouter() const { return tcpRouter_; }
    void setTcpRouter(const std::string& v) { tcpRouter_ = v; dirty_ = true; }
    const std::string& tcpNameServers() const { return tcpNameServers_; }
    void setTcpNameServers(const std::string& v) { tcpNameServers_ = v; dirty_ = true; }
    int tcpFocusField() const { return tcpFocusField_; }
    std::string testTcpIpConnection();
    const std::string& tcpStatusMessage() const { return tcpStatusMsg_; }

    // Mac OS 7.5.5 Labels Control Panel (live-synced with Label menu & Get Info)
    void openLabelsPanel();
    std::string customLabelName(int idx) const;
    void setCustomLabelName(int idx, const std::string& name);
    uint8_t customLabelColorIdx(int idx) const;
    void setCustomLabelColorIdx(int idx, uint8_t colorIdx);
    const std::array<std::string, 7>& labelNames() const { return labelNames_; }
    const std::array<uint8_t, 7>& labelColorIndices() const { return labelColorIdx_; }

    // Finder Get Info Memory Requirements (Suggested / Minimum / Preferred KB)
    uint32_t getInfoMinMemK() const;
    uint32_t getInfoPrefMemK() const;
    void setGetInfoMemory(uint32_t minK, uint32_t prefK);
    int getInfoFocusField() const { return getInfoFocusField_; }

    // Embedded MacWeb 7.5 Duplicate Tab (Cmd+Shift+D)
    bool duplicateWebTab();

    // Recent files persistence (max 8)
    const std::vector<std::string>& recentFiles() const { return recentFiles_; }
    void addRecentFile(const std::string& path);
    void setRecentFiles(const std::vector<std::string>& files);

    // Mac OS 7.5.5 Numbers Control Panel (live-synced to Calculator & System Profiler)
    void openNumbersPanel();
    const std::string& numFormatRegion() const { return numFormatRegion_; }
    char numDecimalSep() const { return numDecimalSep_; }
    char numThousandsSep() const { return numThousandsSep_; }
    const std::string& numCurrencySym() const { return numCurrencySym_; }
    bool numCurrencyPrefix() const { return numCurrencyPrefix_; }
    bool numMetricUnits() const { return numMetricUnits_; }
    void applyNumberRegionPreset(const std::string& region);
    void setNumberFormat(const std::string& region, char decSep, char thouSep,
                         const std::string& currSym, bool prefix, bool metric);
    std::string formatLocalizedNumber(double value, int decimals = 2) const;
    std::string formatLocalizedCurrency(double value) const;
    std::string formatCalcDisplayLocalized() const;

    // Mac OS 7.5.5 Startup Items Manager (auto-launch on boot, skipped with Shift / Extensions Off)
    void openStartupItems();
    const std::vector<std::string>& startupItems() const { return startupItems_; }
    void setStartupItems(const std::vector<std::string>& items);
    bool isStartupItemEnabled(const std::string& name) const;
    void setStartupItemEnabled(const std::string& name, bool enabled);
    int runStartupItemsIfAllowed(); // Returns number of items launched (0 if Extensions Off / Shift)

    // Finder Put Away (Cmd+Y) restoring trashed items to original location
    bool putAwaySelectedTrash();

    // Embedded MacWeb 7.5 Reopen Closed Tab (Cmd+Shift+T)
    bool reopenClosedWebTab();
    size_t closedWebTabCount() const { return webClosedTabs_.size(); }

    // Mac OS 7.5.5 Desktop Patterns Gallery (12 clean-room multi-color 8x8 tileable patterns)
    void openDesktopPatterns();
    static constexpr int desktopPatternPresetCount() { return 12; }
    int desktopPatternPresetIndex() const { return desktopPatternPresetIdx_; }
    int desktopPatternBrowserIndex() const { return patternBrowserIdx_; }
    static const char* desktopPatternPresetNameAt(int idx);
    std::string desktopPatternPresetName() const;
    void setDesktopPatternPreset(int idx);
    bool setDesktopPatternPresetByName(const std::string& name);
    bool isUsingDesktopPatternPreset() const { return useDesktopPatternPreset_; }

    // Mac OS 7.5.5 Centered Window Placement (menu bar + title bar + Control Strip aware)
    MacPoint centeredWindowPos(int w, int h, int cascadeIdx = 0) const;

    // Mac OS 7.5.5 Desktop Pictures / Wallpapers (8 clean-room procedural presets + custom image)
    static constexpr int wallpaperPresetCount() { return 9; }
    static const char* wallpaperPresetIdAt(int idx);
    static const char* wallpaperPresetNameAt(int idx);
    const std::string& wallpaper() const { return wallpaper_; }
    const std::string& wallpaperMode() const { return wallpaperMode_; }
    bool setWallpaper(const std::string& idOrPath);
    void setWallpaperMode(const std::string& mode);
    void clearWallpaper();
    bool isUsingWallpaper() const { return !wallpaper_.empty() && wallpaper_ != "none"; }
    int desktopPatternsTab() const { return patternsTab_; }
    void setDesktopPatternsTab(int tab);
    int wallpaperBrowserIndex() const { return wallpaperBrowserIdx_; }
    void setWallpapersDir(const std::string& dir);
    const std::string& wallpapersDir() const { return wallpapersDir_; }
    void refreshDiscoveredWallpapers();
    const std::vector<std::string>& discoveredWallpaperPaths() const { return discoveredWallpaperPaths_; }
    const std::vector<std::string>& discoveredWallpaperNames() const { return discoveredWallpaperNames_; }
    void setExternalAppsDir(const std::string& dir);
    const std::string& externalAppsDir() const { return externalAppsDir_; }
    void discoverExternalApps();

    // Mac OS 7.5.5 General Controls Folder Protection & Preferences
    bool protectSystemFolder() const { return protectSystemFolder_; }
    void setProtectSystemFolder(bool on) { protectSystemFolder_ = on; dirty_ = true; }
    bool protectAppsFolder() const { return protectAppsFolder_; }
    void setProtectAppsFolder(bool on) { protectAppsFolder_ = on; dirty_ = true; }
    bool warnImproperShutdown() const { return warnImproperShutdown_; }
    void setWarnImproperShutdown(bool on) { warnImproperShutdown_ = on; dirty_ = true; }
    bool showDesktopInBackground() const { return showDesktopInBackground_; }
    void setShowDesktopInBackground(bool on) { showDesktopInBackground_ = on; dirty_ = true; }
    std::vector<std::string> contextMenuLabels() const;

    // Mac OS 7.5.5 Keyboard Control Panel (layout synced with Key Caps, repeat rate, delay)
    void openKeyboardPanel();
    static constexpr int keyboardLayoutCount() { return 6; }
    static const char* keyboardLayoutNameAt(int idx);
    const std::string& keyboardLayout() const { return keyboardLayout_; }
    void setKeyboardLayout(const std::string& layout);
    int kbRepeatRate() const { return kbRepeatRate_; }
    void setKbRepeatRate(int rate);
    int kbRepeatDelay() const { return kbRepeatDelay_; }
    void setKbRepeatDelay(int delay);
    std::string balloonHelpAt(int x, int y) const { return balloonTextAt(x, y); }

    // Mac OS 7.5.5 Speech Control Panel (PlainTalk Voice, Speaking Rate & Talking Alerts)
    void openSpeechPanel();
    int speechRateWpm() const { return speechRate_; }
    void setSpeechRateWpm(int wpm);
    bool speakAlertsEnabled() const { return speakAlerts_; }
    void setSpeakAlertsEnabled(bool on) { speakAlerts_ = on; dirty_ = true; }
    void setSimpleTextVoiceByName(const std::string& name);
    bool testSpeechVoice();
    int spokenAlertCount() const { return spokenAlertCount_; }

    // Mac OS 7.5.5 Apple Menu Options Control Panel
    void openAppleMenuOptions();
    bool appleSubmenusEnabled() const { return appleSubmenus_; }
    void setAppleSubmenusEnabled(bool on);
    int recentAppsMax() const { return recentAppsMax_; }
    void setRecentAppsMax(int maxItems);
    int recentDocsMax() const { return recentDocsMax_; }
    void setRecentDocsMax(int maxItems);

    // Mac OS 7.5.5 Easy Access Control Panel & CloseView 2x Magnifier
    void openEasyAccessPanel();
    bool stickyKeysEnabled() const { return stickyKeys_; }
    void setStickyKeysEnabled(bool on);
    bool isStickyShiftLatched() const { return stickyShiftLatched_; }
    bool isStickyCmdLatched() const { return stickyCmdLatched_; }
    bool slowKeysEnabled() const { return slowKeys_; }
    void setSlowKeysEnabled(bool on) { slowKeys_ = on; dirty_ = true; }
    bool mouseKeysEnabled() const { return mouseKeys_; }
    void setMouseKeysEnabled(bool on) { mouseKeys_ = on; dirty_ = true; }
    bool closeView2xEnabled() const { return closeView2x_; }
    void setCloseView2xEnabled(bool on) { closeView2x_ = on; dirty_ = true; }
    MacPoint mousePos() const { return mousePos_; }

    // Classic Mac Font Suitcase Specimen Viewer
    void openFontSuitcase();
    static constexpr int fontSuitcaseCount() { return 7; }
    int fontSuitcaseSelectedIndex() const { return fontSuitcaseSel_; }
    void setFontSuitcaseSelectedIndex(int idx);
    static const char* fontSuitcaseNameAt(int idx);

    // Mac OS 7.5.5 WindowShade Control Panel
    void openWindowShadePanel();
    bool windowShadeEnabled() const { return wsEnabled_; }
    void setWindowShadeEnabled(bool on) { wsEnabled_ = on; dirty_ = true; }
    int windowShadeClickCount() const { return wsClickCount_; }
    void setWindowShadeClickCount(int count) { wsClickCount_ = (count >= 3) ? 3 : 2; dirty_ = true; }

    // Mac OS 7.5.5 QuickTime 2.5 MoviePlayer
    void openMoviePlayer();
    bool isMoviePlaying() const { return qtPlaying_; }
    void setMoviePlaying(bool on) { qtPlaying_ = on; dirty_ = true; }
    int movieClipIndex() const { return qtClipIdx_; }
    void setMovieClipIndex(int idx);
    static const char* movieClipNameAt(int idx);
    int movieFrame() const { return qtFrame_; }
    void setMovieFrame(int frame);
    static constexpr int movieTotalFrames() { return 300; }
    bool movieLoopEnabled() const { return qtLoopMovies_; }
    void setMovieLoopEnabled(bool on) { qtLoopMovies_ = on; dirty_ = true; }
    bool movieMuted() const { return qtMuted_; }
    void setMovieMuted(bool on) { qtMuted_ = on; dirty_ = true; }
    int movieQuality() const { return qtQuality_; }
    void setMovieQuality(int q) { qtQuality_ = std::clamp(q, 0, 2); dirty_ = true; }
    bool movieAutoPlayEnabled() const { return qtAutoPlay_; }
    void setMovieAutoPlayEnabled(bool on) { qtAutoPlay_ = on; dirty_ = true; }
    std::string formatMovieTimecode() const;

    // Mac OS 7.5.5 Modem Control Panel
    void openModemPanel();
    const std::string& modemPort() const { return modemPort_; }
    void setModemPort(const std::string& port) { modemPort_ = port; dirty_ = true; }
    int modemBaud() const { return modemBaud_; }
    void setModemBaud(int baud);
    bool modemSpeakerEnabled() const { return modemSpeaker_; }
    void setModemSpeakerEnabled(bool on) { modemSpeaker_ = on; dirty_ = true; }
    bool modemToneDialEnabled() const { return modemToneDial_; }
    void setModemToneDialEnabled(bool on) { modemToneDial_ = on; dirty_ = true; }
    void startModemDialTest();
    int modemDialStage() const { return modemDialStage_; }
    std::string modemStatusLog() const;

    // Mac OS 7.5.5 Text Control Panel (Behavior, Smart Quotes & Tab Width)
    void openTextPanel();
    const std::string& textBehavior() const { return textBehavior_; }
    void setTextBehavior(const std::string& b) { textBehavior_ = b; dirty_ = true; }
    bool smartQuotesEnabled() const { return smartQuotes_; }
    void setSmartQuotesEnabled(bool on) { smartQuotes_ = on; dirty_ = true; }
    int tabWidthSpaces() const { return tabWidthSpaces_; }
    void setTabWidthSpaces(int spaces);

    // Finder Edit -> Show Clipboard live window
    void openShowClipboard();

    // Mac OS 7.5.5 PC Exchange Control Panel
    void openPCExchangePanel();
    bool pcExchangeEnabled() const { return pcExchangeEnabled_; }
    void setPCExchangeEnabled(bool on) { pcExchangeEnabled_ = on; dirty_ = true; }
    const std::vector<PCExchangeMapping>& pcExchangeMappings() const { return pcMappings_; }
    bool resolvePCExchangeMapping(const std::string& filename, uint32_t& outCreator, uint32_t& outType) const;
    void addPCExchangePreset();
    void removePCExchangeSelected();

    // Mac OS 7.5.5 AppleTalk Control Panel (live-synced with Control Strip, Chooser & Profiler)
    void openAppleTalkPanel();
    const std::string& appleTalkZone() const { return appleTalkZone_; }
    void setAppleTalkZone(const std::string& zone) { appleTalkZone_ = zone; dirty_ = true; }
    const std::string& appleTalkPort() const { return appleTalkPort_; }
    void setAppleTalkPort(const std::string& port) { appleTalkPort_ = port; dirty_ = true; }
    static constexpr int appleTalkNetworkId() { return 42; }
    static constexpr int appleTalkNodeId() { return 128; }

    // Live mountable RAM Disk (Control Panels -> Memory)
    bool ramDiskEnabled() const { return ramDiskEnabled_; }
    void setRamDiskEnabled(bool on);
    int findRamDiskVolumeIndex() const;
    void openRamDisk();

    // Mac OS 7.5.5 Startup Disk Control Panel
    void openStartupDiskPanel();
    const std::string& startupVolume() const { return startupVolume_; }
    void setStartupVolume(const std::string& name) { startupVolume_ = name; dirty_ = true; }
    bool playBootChimeEnabled() const { return playBootChime_; }
    void setPlayBootChimeEnabled(bool on) { playBootChime_ = on; dirty_ = true; }

    // Mac OS 7.5.5 Users & Groups Control Panel (owner synced live with Sharing Setup)
    void openUsersGroupsPanel();
    bool guestAccessEnabled() const { return guestAccessEnabled_; }
    void setGuestAccessEnabled(bool on) { guestAccessEnabled_ = on; dirty_ = true; }
    const std::vector<std::string>& extraUsers() const { return extraUsers_; }
    void addExtraUser(const std::string& name);
    void removeExtraUser(int idx);
    void setExtraUsers(const std::vector<std::string>& users) { extraUsers_ = users; dirty_ = true; }

    // Finder Type-Select active prefix buffer
    const std::string& finderTypeSelectBuffer() const { return typeSelectBuf_; }

    // Mac OS 7.5.5 File Sharing Monitor Control Panel
    void openFileSharingMonitor();
    std::vector<std::string> connectedFileSharingUsers() const;
    void disconnectSelectedSharingUser();
    const std::vector<int>& fileSharingActivityBars() const { return fsActivityBars_; }

    // Mac OS 7.5.5 QuickTime Settings Control Panel (synced live with MoviePlayer)
    void openQuickTimeSettings();
    bool qtAudioCDAutoPlayEnabled() const { return qtAudioCDAutoPlay_; }
    void setQtAudioCDAutoPlayEnabled(bool on) { qtAudioCDAutoPlay_ = on; dirty_ = true; }
    bool qtCdRomAutoPlayEnabled() const { return qtCdRomAutoPlay_; }
    void setQtCdRomAutoPlayEnabled(bool on) { qtCdRomAutoPlay_ = on; dirty_ = true; }
    const std::string& qtMusicSynth() const { return qtMusicSynth_; }
    void setQtMusicSynth(const std::string& synth) { qtMusicSynth_ = synth; dirty_ = true; }

    // Mac OS 7.5.5 Color Control Panel (Highlight & Window tint + WindowShade sound toggle)
    void openColorPanel();
    const std::string& highlightColorName() const { return highlightColorName_; }
    void setHighlightColorName(const std::string& name);
    RGBColor highlightColorRGB() const;
    const std::string& windowColorName() const { return windowColorName_; }
    void setWindowColorName(const std::string& name);
    RGBColor windowColorRGB() const;
    bool windowShadeSoundEnabled() const { return windowShadeSoundEnabled_; }
    void setWindowShadeSoundEnabled(bool on) { windowShadeSoundEnabled_ = on; dirty_ = true; }

    // Mac OS 7.5.5 SimpleSound App inspection & controls
    const std::vector<AlertSoundEntry>& simpleSounds() const { return simpleSounds_; }
    bool isSoundRecording() const { return soundRecording_; }
    const std::vector<float>& recordedSoundNotes() const { return soundRecordedNotes_; }
    bool addRecordedSoundToAlerts(const std::string& customName = "");

    // Mac OS 7.5.5 Disk First Aid inspection & actions
    int diskFirstAidSelectedVolume() const { return dfaSelectedVol_; }
    const std::vector<std::string>& diskFirstAidLog() const { return dfaLog_; }
    const std::string& diskFirstAidStatus() const { return dfaStatus_; }
    void runDiskFirstAid(bool repair);

    // Host notification callbacks
    std::function<void()> onBeep;
    std::function<void()> onRequestExtractArchive;
    std::function<void()> onRequestOpenFile;
    std::function<void()> onRequestMountHostFolder;
    std::function<void(bool)> onRequestImmersiveMode;
    std::function<void(int, int)> onRequestResolution;
    std::function<std::string()> onBrowseWallpaperImage;
    std::function<void()> onAppExited;
    std::function<void()> onSingleAppExit;

private:
    Memory& mem_;
    M68kCPU& cpu_;
    QuickDraw& qd_;
    Toolbox& tb_;
    PPCCPU ppcCpu_;
    PPCToolbox ppcTb_;
    ArchPref archPref_ = ArchPref::Auto;
    std::string vfsPersistDir_;
    uint32_t hostPersistSeq_ = 0;

    int bootPhase_ = 0; // 0=HappyMac, 1=WelcomeToMac, 2=Desktop
    int bootTimer_ = 0;
    bool extensionsOffBoot_ = false;
    int bootExtShownCount_ = 0;
    bool shutDownScreen_ = false; // Authentic "It is now safe to switch off your Macintosh." screen
    bool immersiveMode_ = false;  // Fullscreen Immersive Mode (shows Apple -> Exit Immersive Mode)
    uint32_t frameCount_ = 0;

    int deskPatternIdx_ = 2; // Classic 50% gray
    bool useCustomDesktopPattern_ = false;
    Pattern customDesktopPattern_{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55};
    int customPatternFgIdx_ = 2;
    int customPatternBgIdx_ = 1;
    bool dragPatternEditor_ = false;
    bool dragPatternDrawBit_ = true;
    bool listView_ = false;
    FinderSortCol finderSortCol_ = FinderSortCol::Name;
    bool finderSortAsc_ = true;
    bool balloonHelpEnabled_ = false;
    bool finderHidden_ = false;

    MacPoint mousePos_ = {171, 256};
    bool mouseDown_ = false;
    int openMenu_ = -1;     // -1=none, 0=Apple, 1=File, 2=Edit, 3=View, 4=Label, 5=Special, 6=Help(?), 7=AppMenu
    int hoverMenuItem_ = -1;
    int openSubmenu_ = -1;  // -1=none, 0=Recent Applications, 1=Recent Documents
    int hoverSubmenuItem_ = -1;

    // Window, resize, drag-to-trash & scrollbar dragging state
    int dragWinId_ = -1;
    int dragOffX_ = 0;
    int dragOffY_ = 0;
    bool dragOutlineActive_ = false;
    MacRect dragOutlineRect_{};
    int resizeWinId_ = -1;
    int resizeOffX_ = 0;
    int resizeOffY_ = 0;
    int dragIconIdx_ = -1;
    bool dragIconOutlineActive_ = false;
    int dragIconOutlineX_ = 0;
    int dragIconOutlineY_ = 0;
    int dragIconStartX_ = 0;
    int dragIconStartY_ = 0;
    bool dragAlertVolSlider_ = false;
    int dragFinderWinId_ = -1;
    int dragFinderItemIdx_ = -1;
    int dragFinderStartX_ = 0;
    int dragFinderStartY_ = 0;
    bool dragFinderActive_ = false;
    int marqueeWinId_ = -1;
    int marqueeStartX_ = 0;
    int marqueeStartY_ = 0;
    int marqueeCurX_ = 0;
    int marqueeCurY_ = 0;
    bool marqueeActive_ = false;
    int dragScrollWinId_ = -1;
    int dragScrollGrabY_ = 0;
    int holdScrollWinId_ = -1;
    int holdScrollPart_ = 0; // 1=upArrow, 2=downArrow, 3=pageUp, 4=pageDown
    int holdScrollTimer_ = 0;
    int dragHScrollWinId_ = -1;
    int dragHScrollGrabX_ = 0;
    int holdHScrollWinId_ = -1;
    int holdHScrollPart_ = 0; // 1=leftArrow, 2=rightArrow, 3=pageLeft, 4=pageRight
    int holdHScrollTimer_ = 0;

    std::vector<DesktopIcon> desktopIcons_;
    std::vector<DeskWindow> windows_;
    int nextWinId_ = 1;

    // Mounted external volumes
    std::vector<MountedVolume> mountedVolumes_;

    // Built-in HD items
    using HDItem = ::mac::HDItem;
    std::vector<HDItem> hdItems_;

    // Expanded subfolder keys in Finder List View (e.g. "V:0:DinoPark", "HD:untitled folder")
    std::unordered_set<std::string> expandedFolders_;

    // Scrapbook Desk Accessory multi-page clippings
    struct ScrapbookItem {
        std::string title;
        std::string typeTag; // "TEXT" or "PICT"
        std::string text;
        int pictKind = 0;    // 0=none, 1=Mac OS 7.5.5 Pattern/Graphic Art
    };
    std::vector<ScrapbookItem> scrapbookItems_;
    int scrapbookIndex_ = 0;

    // Apple Menu Recent Applications & Recent Documents (MRU, max 8 each)
    struct RecentEntry {
        std::string name;
        std::string actionKind; // "hd" | "desk_win" | "vol_file" | "builtin_68k" | "builtin_ppc"
        std::string actionId;
        int volumeIndex = -1;
        int fileIndex = -1;
        int deskWinKind = -1;
    };
    static constexpr size_t MAX_RECENT_ITEMS = 8;
    std::vector<RecentEntry> recentApps_;
    std::vector<RecentEntry> recentDocs_;

    // Persistent Finder metadata (Label 0..7, Locked, Comments) keyed by canonical item key
    struct FinderItemMeta {
        uint8_t label = 0;
        bool locked = false;
        std::string comments;
        uint32_t minMemK = 512;
        uint32_t prefMemK = 1024;
    };
    std::unordered_map<std::string, FinderItemMeta> itemMeta_;

    // Trashed items (Drag-to-Trash + Trash window + Empty Trash confirmation)
    struct TrashedItem {
        std::string name;
        int iconType = 2;
        std::string actionId;
        uint32_t fileType = 0;
        uint32_t creator = 0;
        uint32_t sizeBytes = 0;
        bool isFolder = false;
        std::string origWhere;
        int origVolIdx = -1;
        MacFileRecord fileRecord{};
    };
    std::vector<TrashedItem> trashItems_;

    // Get Info (Cmd+I) & Find File (Cmd+F) states
    GetInfoTarget getInfoTarget_{};
    std::string findQuery_;
    size_t findQueryCursor_ = 0;
    std::vector<FindFileResult> findResults_;
    int findSelectedResult_ = -1;
    bool findExecuted_ = false;
    int findScrollY_ = 0;

    // Finder type-to-select prefix state
    std::string typeSelectBuf_;
    uint32_t typeSelectLastTick_ = 0;

    // --- Built-in App States ---
    // MacPaint (290 x 180 1-bit pixel canvas)
    static constexpr int PAINT_W = 290;
    static constexpr int PAINT_H = 180;
    std::vector<uint8_t> paintCanvas_;
    std::vector<uint8_t> paintUndo_;
    PaintTool paintTool_ = PaintTool::Pencil;
    int paintPatIdx_ = 1; // Black (or color index in Color Mode)
    int paintColorIdx_ = 1; // Active color index (1=Black, 2..15=Classic Mac colors)
    bool paintDrawing_ = false;
    int paintStartX_ = 0, paintStartY_ = 0;
    int paintLastX_ = 0, paintLastY_ = 0;

    // TeachText
    std::string textDocTitle_ = "Read Me";
    std::string textDoc_;
    std::string textDocHostPath_;
    int textDocVolumeIdx_ = -1;
    size_t textCursor_ = 0;
    size_t textSelAnchor_ = 0;
    bool textSelecting_ = false;
    int16_t textFont_ = FONT_GENEVA;

    // Calculator
    std::string calcDisplay_ = "0";
    double calcAcc_ = 0.0;
    char calcOp_ = 0;
    bool calcClearOnNext_ = true;
    bool calcTapeOpen_ = false;
    std::vector<std::string> calcTape_;
    int calcTapeScroll_ = 0;

    // Puzzle (4x4: 1..15, 0=blank)
    std::array<int, 16> puzzleTiles_{};
    int puzzleMoves_ = 0;
    bool puzzleSolved_ = false;

    // Note Pad (8 pages)
    std::array<std::string, 8> notePages_;
    std::array<size_t, 8> noteCursors_{};
    std::array<size_t, 8> noteSelAnchors_{};
    bool noteSelecting_ = false;
    int notePage_ = 0;

    // Mac OS 7.5.5 Stickies (6 classic pastel colors + multi-note management)
    struct StickyNote {
        int id = 1;
        std::string text;
        size_t cursor = 0;
        size_t selAnchor = 0;
        int color = 0; // 0=Yellow, 1=Blue, 2=Green, 3=Pink, 4=Purple, 5=Gray
    };
    std::vector<StickyNote> stickyNotes_;
    int nextStickyNoteId_ = 1;
    bool stickySelecting_ = false;
    int pendingCloseStickyWinId_ = -1;

    // Mac OS 7.5.5 Chooser Desk Accessory
    int chooserDriverIdx_ = 0; // 0=LaserWriter 8, 1=StyleWriter II, 2=ImageWriter, 3=AppleShare, 4=MacWeb Proxy
    std::array<int, 5> chooserDeviceIdx_{0, 0, 0, 0, 0};
    bool appleTalkActive_ = true;
    std::string chooserUserName_ = "Macintosh User";
    size_t chooserUserCursor_ = 14;
    bool chooserUserFocused_ = false;

    // Mac OS 7.5.5 Key Caps Desk Accessory
    std::string keyCapsText_;
    int16_t keyCapsFont_ = FONT_CHICAGO;
    bool keyCapsShift_ = false;
    bool keyCapsOption_ = false;
    char keyCapsHighlightChar_ = 0;
    int keyCapsHighlightTimer_ = 0;

    // Mac OS 7.5.5 Alarm Clock Desk Accessory
    bool alarmExpanded_ = false;
    bool alarmEnabled_ = false;
    int alarmHour_ = 12;
    int alarmMinute_ = 0;
    bool alarmRinging_ = false;

    // Mac OS 7.5.5 Multi-Tab Control Panels (0=General, 1=Monitors & Sound, 2=Memory, 3=Views)
    int controlPanelTab_ = 0;
    bool force640x480_ = false;
    int alertVolume_ = 6;                // 0..7 System 7.5.5 Alert Volume
    std::string alertSound_ = "sosumi";  // "simple_beep" | "sosumi" | "quack" | "wild_eep" | "droplet"
    bool viewShowSize_ = true;
    bool viewShowKind_ = true;
    bool viewShowLabel_ = true;
    bool viewShowDate_ = false;
    bool viewSnapToGrid_ = false;
    bool viewSmallIcons_ = false;
    bool viewCalcFolderSizes_ = false;

    // Mac OS 7.5.5 Desktop Clipping Files
    std::vector<DesktopClipping> desktopClippings_;
    int nextClippingId_ = 1;

    // Mac OS 7.5.5 AppleCD Audio Player Desk Accessory state
    bool cdPlaying_ = false;
    bool cdPaused_ = false;
    bool cdDiscInserted_ = true;
    bool cdShuffle_ = false;
    bool cdRepeat_ = false;
    int cdTrackIdx_ = 0;
    int cdElapsedTicks_ = 0;
    int cdVolume_ = 6;
    int cdNoteStep_ = 0;

    // Special -> Erase Disk... pending target volume index
    int pendingEraseVolIdx_ = -1;

    // Mac OS 7.5.5 Jigsaw Puzzle DA state
    int jigsawGrid_ = 3;          // 2=Large 2x2, 3=Medium 3x3, 4=Small 4x4
    int jigsawPic_ = 0;           // 0=World Map, 1=Rainbow Mac, 2=Geometric Sunset
    std::vector<JigsawPiece> jigsawPieces_;
    int jigsawDragPieceIdx_ = -1; // Index into jigsawPieces_ currently being dragged
    int jigsawDragOffX_ = 0;
    int jigsawDragOffY_ = 0;
    bool jigsawSolved_ = false;

    // Mac OS 7.5.5 Launcher Palette state
    int launcherTab_ = 0; // 0=Applications, 1=Internet, 2=PowerPC, 3=Utilities

    // Interactive Menu Bar Clock & Date & Time Control Panel Tab
    bool menuBarShowDate_ = false;
    bool dt24Hour_ = false;
    bool dtShowSeconds_ = false;
    bool dtShowDayOfWeek_ = false;
    bool dtFlashSeparators_ = false;

    // Embedded MacWeb 7.5 Multi-Tab & Bookmarks state
    std::vector<WebBrowserTab> webTabs_;
    int activeWebTab_ = 0;
    std::vector<WebBookmark> webBookmarks_;
    bool webBookmarksOpen_ = false;
    int webBookmarkHover_ = -1;
    std::vector<WebBookmark> webHistory_; // Most-recent-first
    std::string lastExportedBookmarksHtml_;

    // Apple System Profiler state
    int sysProfTab_ = 0; // 0=System Overview, 1=Memory & Display, 2=Volumes & Printers, 3=Extensions
    int sysProfScroll_ = 0;

    // Sharing Setup Control Panel state (Owner Name shares chooserUserName_ with Chooser)
    std::string sharingMacName_ = "Macintosh";
    std::string sharingOwnerPassword_;
    bool fileSharingActive_ = false;
    bool programLinkingActive_ = false;
    int sharingFocusField_ = 0; // 0=Owner Name, 1=Owner Password, 2=Macintosh Name
    int windowShadeSoundCount_ = 0;

    // Energy Saver control panel & Sleep screen state
    int sysSleepMin_ = 0;       // 0=Never, 5, 15, 30, 60
    int dispSleepMin_ = 0;      // 0=Never, 5, 15, 30, 60
    bool separateDispSleep_ = false;
    bool sleeping_ = false;
    int sleepFrame_ = 0;

    // SimpleText documents saved onto Macintosh HD (with font & style metadata)
    struct SavedTextDoc {
        std::string name;
        std::string text;
        int16_t fontId = FONT_GENEVA;
        uint8_t face = STYLE_PLAIN;
    };
    std::unordered_map<std::string, SavedTextDoc> savedTextDocs_;

    // Open Transport TCP/IP control panel state
    std::string tcpConnectVia_ = "Ethernet";
    std::string tcpConfigure_ = "Using DHCP Server";
    std::string tcpIpAddress_ = "192.168.1.42";
    std::string tcpSubnetMask_ = "255.255.255.0";
    std::string tcpRouter_ = "192.168.1.1";
    std::string tcpNameServers_ = "192.168.1.1";
    std::string tcpStatusMsg_ = "Ready. Click Test Connection to verify link.";
    int tcpFocusField_ = 0; // 0=IP, 1=Subnet, 2=Router, 3=Name Server

    // Labels control panel state (7 customizable Finder labels)
    std::array<std::string, 7> labelNames_ = {
        "Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"
    };
    std::array<uint8_t, 7> labelColorIdx_ = {0, 1, 2, 3, 4, 5, 6};
    int labelsFocusIdx_ = -1;

    // Get Info Memory Requirements editing state
    int getInfoFocusField_ = -1; // -1=none, 0=Minimum, 1=Preferred
    std::string getInfoMemBuf_;

    // Persistent recent files list (max 8)
    std::vector<std::string> recentFiles_;

    // Numbers control panel state
    std::string numFormatRegion_ = "U.S.";
    char numDecimalSep_ = '.';
    char numThousandsSep_ = ',';
    std::string numCurrencySym_ = "$";
    bool numCurrencyPrefix_ = true;
    bool numMetricUnits_ = false;

    // Startup Items auto-launch list
    std::vector<std::string> startupItems_;

    // Embedded MacWeb 7.5 closed-tab stack for Cmd+Shift+T
    std::vector<WebBrowserTab> webClosedTabs_;

    // Color control panel appearance state
    std::string highlightColorName_ = "Sky Blue";
    std::string windowColorName_ = "Platinum";
    bool windowShadeSoundEnabled_ = true;

    // Desktop Patterns Gallery & Wallpapers state
    bool useDesktopPatternPreset_ = false;
    int desktopPatternPresetIdx_ = 0;
    int patternBrowserIdx_ = 0;
    int patternsTab_ = 0; // 0 = Patterns, 1 = Wallpapers
    int wallpaperBrowserIdx_ = 0;
    std::string wallpaper_;
    std::string wallpaperMode_ = "fill";
    std::vector<uint8_t> wallpaperCache_;
    std::string wallpaperCacheKey_;
    int wallpaperCacheW_ = 0;
    int wallpaperCacheH_ = 0;
    std::vector<uint8_t> customWallpaperRGB_;
    int customWallpaperW_ = 0;
    int customWallpaperH_ = 0;
    std::string customWallpaperPath_;
    std::string wallpapersDir_;
    std::string externalAppsDir_;
    std::vector<std::string> discoveredWallpaperPaths_;
    std::vector<std::string> discoveredWallpaperNames_;
    bool wallpapersScanned_ = false;
    int wallpaperListScroll_ = 0;
    bool appDisplaySaved_ = false;
    bool singleAppMode_ = false;
    bool switchingApp_ = false;
    int savedAppDisplayW_ = 512;
    int savedAppDisplayH_ = 342;
    bool savedAppColorMode_ = true;
    bool protectSystemFolder_ = false;
    bool protectAppsFolder_ = false;
    bool warnImproperShutdown_ = false;
    bool showDesktopInBackground_ = true;
    std::string keyboardLayout_ = "U.S.";
    int kbRepeatRate_ = 3;   // 0 = Off .. 5 = Fast
    int kbRepeatDelay_ = 2;  // 0 = Long .. 3 = Short
    bool confirmEmptyTrash_ = true;

    // Speech control panel state
    int speechRate_ = 180;
    bool speakAlerts_ = false;
    bool dragSpeechRateSlider_ = false;
    int spokenAlertCount_ = 0;

    // Apple Menu Options control panel state
    bool appleSubmenus_ = true;
    int recentAppsMax_ = 8; // Preserves historical MRU=8 default; configurable 5..20
    int recentDocsMax_ = 8;

    // Easy Access & CloseView 2x state
    bool stickyKeys_ = false;
    bool stickyShiftLatched_ = false;
    bool stickyCmdLatched_ = false;
    bool slowKeys_ = false;
    int slowKeysCooldown_ = 0;
    uint8_t slowKeysLastCode_ = 0;
    bool mouseKeys_ = false;
    bool closeView2x_ = false;

    // Font Suitcase viewer state
    int fontSuitcaseSel_ = 0;

    // WindowShade control panel state
    bool wsEnabled_ = true;
    int wsClickCount_ = 2;
    int wsLastWinId_ = -1;
    int wsClickStreak_ = 0;
    uint64_t wsLastClickFrame_ = 0;

    // QuickTime 2.5 MoviePlayer state
    bool qtAutoPlay_ = true;
    bool qtPlaying_ = false;
    bool qtLoopMovies_ = false;
    bool qtMuted_ = false;
    int qtQuality_ = 2;
    int qtClipIdx_ = 0;
    int qtFrame_ = 0;
    bool qtScrubDragging_ = false;

    // Modem control panel state
    std::string modemPort_ = "Modem Port";
    int modemBaud_ = 28800;
    bool modemSpeaker_ = true;
    bool modemToneDial_ = true;
    int modemDialStage_ = 0; // 0=idle, 1=ATZ, 2=OK, 3=ATDT, 4=CONNECT
    int modemDialTicks_ = 0;

    // Text control panel state
    std::string textBehavior_ = "U.S.";
    bool smartQuotes_ = false;
    int tabWidthSpaces_ = 4;

    // PC Exchange control panel state
    bool pcExchangeEnabled_ = true;
    std::vector<PCExchangeMapping> pcMappings_;
    int pcSelectedIdx_ = 0;
    int pcNextPresetIdx_ = 0;

    // AppleTalk control panel extra state
    std::string appleTalkZone_ = "ClassicNet";
    std::string appleTalkPort_ = "Ethernet";

    // RAM Disk state
    bool ramDiskEnabled_ = false;

    // Startup Disk control panel state
    std::string startupVolume_ = "Macintosh HD";
    bool playBootChime_ = true;

    // Users & Groups control panel state
    bool guestAccessEnabled_ = true;
    std::vector<std::string> extraUsers_;
    int usersSelectedIdx_ = -1; // -2=Owner, -1=Guest, 0..N-1=extraUsers_
    int nextUserNum_ = 1;

    // File Sharing Monitor state
    std::vector<std::string> fsDisconnectedUsers_;
    int fsSelectedUserIdx_ = 0;
    std::vector<int> fsActivityBars_;
    int fsActivityTick_ = 0;

    // QuickTime Settings extra state
    bool qtAudioCDAutoPlay_ = true;
    bool qtCdRomAutoPlay_ = true;
    std::string qtMusicSynth_ = "QuickTime Musical Instruments";
    bool webHistoryOpen_ = false;
    int webHistoryHover_ = -1;
    std::string lastPPCRequest_;

    // Classic Mac Map DA state
    int mapCityIdx_ = 0;      // -1 = arbitrary clicked location
    int mapHomeIdx_ = 0;      // Cupertino
    double mapLat_ = 0.0;
    double mapLon_ = 0.0;
    int mapTzOffset_ = 0;
    std::string mapLocName_;
    bool mapUseKm_ = false;
    std::string mapQuery_;

    // Macintosh Guide state
    int guideTab_ = 0;        // 0 = Topics, 1 = Index, 2 = Look For
    int guideTopic_ = 0;
    int guideArticle_ = -1;   // -1 = browsing lists
    std::string guideQuery_;
    bool guideSearched_ = false;
    int guideCoachTimer_ = 0;
    MacRect guideCoachRect_{};

    // SimpleText Speech / Style / Find state
    uint8_t textFace_ = 0;      // STYLE_BOLD | STYLE_ITALIC | STYLE_UNDERLINE
    int speechVoice_ = 0;       // 0 Fred, 1 Victoria, 2 Zarvox, 3 Trinoids
    std::string lastSpokenText_;
    int speakingTicks_ = 0;
    bool textFindOpen_ = false;
    bool textFindFocused_ = false;
    std::string textFindQuery_;
    int textFindIdx_ = -1;

    // Classic Mac Screen Saver state
    bool screenSaverActive_ = false;
    int screenSaverMode_ = 0;
    int screenSaverTimeoutMin_ = 0;
    int screenSaverFrame_ = 0;
    int screenSaverGrace_ = 0;
    int idleTicks_ = 0;
    MacPoint screenSaverAnchor_{};

    // MacPaint brush size & Finder inline rename state
    int paintBrushSize_ = 1;  // 1, 3, or 6 px
    bool renameActive_ = false;
    int renameKind_ = 0;      // 1 = Macintosh HD item, 2 = Desktop Text Clipping
    int renameIndex_ = -1;    // hdItems_ index or desktopClippings_ index
    int renameWinId_ = -1;
    std::string renameBuffer_;
    std::string renameOriginal_;
    std::string userFolderName_;

    // Nested user folder state
    std::unordered_map<int, std::vector<HDItem>> folderContents_;
    int nextFolderId_ = 1;
    int folderDragWin_ = -1;
    int folderDragIdx_ = -1;
    bool folderDragActive_ = false;
    int folderDragStartX_ = 0, folderDragStartY_ = 0;

    // Script Editor state
    std::string scriptSource_;
    size_t scriptCursor_ = 0;
    int scriptScrollLine_ = 0;
    int scriptPreset_ = 0;
    std::string scriptResult_;
    std::string scriptError_;
    int scriptErrorLine_ = 0;
    std::vector<std::string> scriptLog_;
    std::vector<std::pair<std::string, std::string>> scriptVars_; // name -> formatted value
    int scriptBeeps_ = 0;
    std::string scriptLastSpeech_;
    std::string scriptLastDialog_;
    std::string scriptStatus_ = "Ready";

    // General Controls state (persisted via EmulatorConfig [general])
    int menuBlink_ = 1;
    int caretBlink_ = 1;
    bool showLauncherAtStartup_ = false;
    int menuBlinkTicks_ = 0;
    int menuBlinkMenu_ = -1;
    int menuBlinkItem_ = -1;
    MacRect menuBlinkRect_{};
    std::string menuBlinkLabel_;

    // Printing state
    int paperSize_ = 0;
    bool pageLandscape_ = false;
    int printScale_ = 100;
    int printCopies_ = 1;
    bool printAllPages_ = true;
    int printFrom_ = 1;
    int printTo_ = 1;
    bool printToFile_ = false;
    std::string printDocName_;
    std::string printSource_;
    int printDocPages_ = 1;
    std::vector<PrintJobInfo> printQueue_;
    int printJobsCompleted_ = 0;
    int printJobsCancelled_ = 0;

    // Mouse & Keyboard state
    int dblClickSpeed_ = 1;
    int keyRepeatRate_ = 1;
    int keyRepeatDelay_ = 1;
    uint32_t lastClickFrame_ = 0;
    int lastClickX_ = -1000, lastClickY_ = -1000;
    bool lastClickValid_ = false;
    int dblTestCount_ = 0;
    int dblTestFlash_ = 0;
    std::string keyTestText_;

    // Mac OS 7.5.5 SimpleSound App state
    std::vector<AlertSoundEntry> simpleSounds_;
    int simpleSoundSel_ = 1; // Default "Sosumi"
    bool soundRecording_ = false;
    std::vector<float> soundRecordedNotes_;
    int soundLastKeyIdx_ = -1;
    int soundKeyFlashTimer_ = 0;
    int customSoundSeq_ = 1;

    // Mac OS 7.5.5 Disk First Aid state
    int dfaSelectedVol_ = 0; // 0 = Macintosh HD, 1..N = mountedVolumes_[i-1]
    std::vector<std::string> dfaLog_;
    std::string dfaStatus_ = "Ready";
    int dfaLogScroll_ = 0;

    // Mac OS 7.5.5 System Extensions Manager & Modular Control Strip
    std::vector<SystemExtensionInfo> extensions_;
    int extMgrScrollY_ = 0;
    int extMgrSelected_ = -1;
    bool controlStripExpanded_ = true;
    int controlStripScrollOff_ = 0;
    int openStripModuleIdx_ = -1;      // Index into visible Control Strip modules (-1 = closed)
    int hoverStripPopupItem_ = -1;
    int systemFolderSelected_ = -1;

    // Embedded MacWeb 7.5 URL bar, Find-in-Page bar, auto-refresh & text selection state
    std::string webUrlInput_ = "about:home";
    size_t webUrlCursor_ = 10;
    size_t webUrlSelAnchor_ = 10;
    size_t webUrlViewStart_ = 0;
    bool webUrlFocused_ = false;
    bool webUrlSelecting_ = false;
    int webUrlClickCount_ = 0;
    uint32_t webUrlLastClickFrame_ = 0;
    bool webFindOpen_ = false;
    bool webFindFocused_ = false;
    std::string webFindInput_;
    size_t webFindCursor_ = 0;
    size_t webFindSelAnchor_ = 0;
    size_t webFindViewStart_ = 0;
    bool webFindSelecting_ = false;
    int webFindClickCount_ = 0;
    uint32_t webFindLastClickFrame_ = 0;
    bool webSelecting_ = false;
    MacRect webLastVp_{};
    std::string webSnapUrl_;
    std::string webSnapStatus_;
    int webSnapContentH_ = 0;
    int webSnapScrollY_ = 0;
    uint32_t webSnapNavSeq_ = 0;
    int webThrobberPulseFrames_ = 0;
    int webThrobberTickAccum_ = 0;
    int webThrobberPhase_ = 0;
    uint32_t webAutoRefreshCount_ = 0;

    // Status message toast
    std::string toastMsg_;
    int toastTimer_ = 0;
    bool dirty_ = true;
    int lastBlinkPhase_ = -1;

    // Right-click contextual menu (Extract Archive, Open, Get Info, Eject, etc.)
    struct ContextMenuItem {
        std::string label;
        std::string action;
        bool enabled = true;
        bool separatorAfter = false;
    };
    struct ContextMenuState {
        bool open = false;
        int x = 0;
        int y = 0;
        int width = 160;
        int hoverIndex = -1;
        int targetVolumeIdx = -1;
        int targetFileIdx = -1;
        std::vector<ContextMenuItem> items;
    };
    ContextMenuState contextMenu_;

    // Helpers
    DeskWindow* openOrFocusWindow(DeskWinKind kind, const std::string& title, MacRect rect, int volIdx = -1);
    MacRect defaultRectForKind(DeskWinKind kind) const;
    void repositionDesktopIconsForScreen();
    DeskWindow* findWindowById(int id);
    DeskWindow* topWindow();
    void bringToFront(int id);
    void closeWindow(int id);

    // Rendering helpers
    void saveAppDisplayMode();
    void restoreDesktopColors();
    bool loadCustomWallpaperImage(const std::string& path);
    void rebuildWallpaperCacheIfNeeded();
    void renderWallpaperBackground(int16_t topY);
    void renderWallpaperPreview(const MacRect& rect, int presetIdx, const std::string& mode);
    void renderBootScreen();
    void renderShutDownScreen();
    void renderDesktopBackground();
    void renderMenuBar();
    void renderOpenDropdown();
    void renderContextMenu();
    void renderDesktopIcons();
    void renderWindow(const DeskWindow& w, bool active);
    void renderFinderWindow(const DeskWindow& w, bool active);
    void renderMacPaint(const DeskWindow& w);
    void renderTeachText(const DeskWindow& w, bool active);
    void renderCalculator(const DeskWindow& w);
    void renderPuzzle(const DeskWindow& w);
    void renderNotePad(const DeskWindow& w, bool active);
    void renderStickies(const DeskWindow& w, bool active);
    void renderWebBrowser(const DeskWindow& w, bool active);
    void renderControlStrip();
    void renderControlPanel(const DeskWindow& w);
    void renderAboutMac(const DeskWindow& w);
    void renderGetInfo(const DeskWindow& w);
    void renderFindFile(const DeskWindow& w, bool active);
    void renderEmptyTrashConfirm(const DeskWindow& w);
    void renderKeyCaps(const DeskWindow& w, bool active);
    void renderAlarmClock(const DeskWindow& w);
    void renderScrapbook(const DeskWindow& w);
    void renderChooser(const DeskWindow& w, bool active);
    void renderStickyCloseConfirm(const DeskWindow& w);
    void renderRestartConfirm(const DeskWindow& w);
    void renderShutDownConfirm(const DeskWindow& w);
    void renderExtensionsManager(const DeskWindow& w);
    void renderSystemFolder(const DeskWindow& w);
    void renderTextClipping(const DeskWindow& w);
    void renderAudioCDPlayer(const DeskWindow& w);
    void renderEraseDiskConfirm(const DeskWindow& w);
    void renderJigsawPuzzle(const DeskWindow& w);
    void renderLauncher(const DeskWindow& w);
    void renderSimpleSound(const DeskWindow& w);
    void renderDiskFirstAid(const DeskWindow& w);
    void renderWebBookmarksDropdown();
    void renderWebHistoryDropdown();
    void renderMapDA(const DeskWindow& w);
    void renderMacGuide(const DeskWindow& w);
    void renderGuideCoachMark();
    void renderRenameOverlay();
    void renderUserFolder(const DeskWindow& w);
    void handleUserFolderClick(DeskWindow& w, int lx, int ly, bool dbl);
    int hitTestUserFolderItem(const DeskWindow& w, int lx, int ly) const;
    void openUserFolderById(int folderId, const std::string& name);
    bool folderContainsFolder(int ancestorId, int folderId) const;
    std::vector<HDItem>* folderItems(int folderId);
    const std::vector<HDItem>* folderItems(int folderId) const;
    bool userFolderExists(int folderId) const;
    void renderScriptEditor(const DeskWindow& w, bool active);
    void handleScriptEditorClick(const DeskWindow& w, int lx, int ly);
    void handleScriptEditorKey(uint8_t ascii);
    void renderScriptDialog(const DeskWindow& w);
    void renderMenuBlink();
    void renderPageSetup(const DeskWindow& w);
    void handlePageSetupClick(const DeskWindow& w, int lx, int ly);
    void renderPrintDialog(const DeskWindow& w);
    void handlePrintDialogClick(const DeskWindow& w, int lx, int ly);
    void renderPrintMonitor(const DeskWindow& w);
    void handlePrintMonitorClick(const DeskWindow& w, int lx, int ly);
    void tickPrintMonitor();
    void renderMouseKeyboard(const DeskWindow& w, bool active);
    void handleMouseKeyboardClick(const DeskWindow& w, int lx, int ly);
    void renderSystemProfiler(const DeskWindow& w);
    void handleSystemProfilerClick(const DeskWindow& w, int lx, int ly);
    void renderSharingSetup(const DeskWindow& w, bool active);
    void handleSharingSetupClick(const DeskWindow& w, int lx, int ly);
    void handleSharingSetupKey(uint8_t ascii);
    void renderEnergySaver(const DeskWindow& w);
    void handleEnergySaverClick(const DeskWindow& w, int lx, int ly);
    void renderSleepScreen();
    void renderTcpIp(const DeskWindow& w, bool active);
    void handleTcpIpClick(const DeskWindow& w, int lx, int ly);
    void handleTcpIpKey(uint8_t ascii);
    void renderLabelsPanel(const DeskWindow& w, bool active);
    void handleLabelsPanelClick(const DeskWindow& w, int lx, int ly);
    void handleLabelsPanelKey(uint8_t ascii);
    void handleGetInfoKey(uint8_t ascii);
    void renderNumbersPanel(const DeskWindow& w);
    void handleNumbersPanelClick(const DeskWindow& w, int lx, int ly);
    void renderStartupItems(const DeskWindow& w);
    void handleStartupItemsClick(const DeskWindow& w, int lx, int ly);
    void renderColorPanel(const DeskWindow& w);
    void handleColorPanelClick(const DeskWindow& w, int lx, int ly);
    void renderDesktopPatterns(const DeskWindow& w);
    void handleDesktopPatternsClick(const DeskWindow& w, int lx, int ly);
    void handleDesktopPatternsKey(uint8_t ascii, int keyCode);
    void renderSpeechPanel(const DeskWindow& w);
    void handleSpeechPanelClick(const DeskWindow& w, int lx, int ly);
    void updateSpeechRateSliderAt(int lx);
    void renderAppleMenuOptions(const DeskWindow& w);
    void handleAppleMenuOptionsClick(const DeskWindow& w, int lx, int ly);
    void renderEasyAccessPanel(const DeskWindow& w);
    void handleEasyAccessPanelClick(const DeskWindow& w, int lx, int ly);
    void renderFontSuitcase(const DeskWindow& w);
    void handleFontSuitcaseClick(const DeskWindow& w, int lx, int ly);
    void renderWindowShadePanel(const DeskWindow& w);
    void handleWindowShadePanelClick(const DeskWindow& w, int lx, int ly);
    void renderMoviePlayer(const DeskWindow& w);
    void handleMoviePlayerClick(const DeskWindow& w, int lx, int ly);
    void handleMoviePlayerKey(uint8_t ascii, int keyCode);
    void updateMovieScrubberAt(int lx, int width);
    void renderModemPanel(const DeskWindow& w);
    void handleModemPanelClick(const DeskWindow& w, int lx, int ly);
    void renderTextPanel(const DeskWindow& w);
    void handleTextPanelClick(const DeskWindow& w, int lx, int ly);
    void renderShowClipboard(const DeskWindow& w);
    void renderPCExchangePanel(const DeskWindow& w);
    void handlePCExchangePanelClick(const DeskWindow& w, int lx, int ly);
    void renderAppleTalkPanel(const DeskWindow& w);
    void handleAppleTalkPanelClick(const DeskWindow& w, int lx, int ly);
    void renderStartupDiskPanel(const DeskWindow& w);
    void handleStartupDiskPanelClick(const DeskWindow& w, int lx, int ly);
    void renderUsersGroupsPanel(const DeskWindow& w);
    void handleUsersGroupsPanelClick(const DeskWindow& w, int lx, int ly);
    void renderFileSharingMonitor(const DeskWindow& w);
    void handleFileSharingMonitorClick(const DeskWindow& w, int lx, int ly);
    void renderQuickTimeSettings(const DeskWindow& w);
    void handleQuickTimeSettingsClick(const DeskWindow& w, int lx, int ly);
    void renderKeyboardPanel(const DeskWindow& w);
    void handleKeyboardPanelClick(const DeskWindow& w, int lx, int ly);
    void handleKeyboardPanelKey(uint8_t ascii, int keyCode);
    void renderCloseViewLens();
    bool printableSourceForTopWindow(std::string& docName, std::string& source, int& pages) const;
    void renderScreenSaverScene(const MacRect& area, int frame, int mode, double scale);
    void renderScreenSaverCP(const DeskWindow& w);
    void handleScreenSaverCPClick(const DeskWindow& w, int lx, int ly);
    void renderTextFindBar(const DeskWindow& w, bool active);
    bool handleTextFindKey(uint8_t ascii, bool shift);
    void renderControlStripPopup();
    void renderOpenSubmenu();
    void renderWindowDragOutline();
    void renderDragPreview();
    void renderBalloonHelp();
    void renderCursor();

    // Menu actions
    struct MenuDef {
        std::string title;
        int x;
        int w;
        std::vector<std::string> items;
        bool rightAligned = false;
    };
    std::vector<MenuDef> getMenus() const;
    MacRect dropdownRectForMenu(const MenuDef& m) const;
    MacRect activeSubmenuRect() const;
    std::vector<std::string> activeSubmenuLabels() const;
    void executeMenuAction(int menuIdx, int itemIdx);
    void executeSubmenuAction(int submenuIdx, int itemIdx);
    void recordRecentApp(const RecentEntry& entry);
    void recordRecentDoc(const RecentEntry& entry);
    void relaunchRecentEntry(const RecentEntry& entry);
    void seedScrapbookDefaults();

    // App interactions
    void handleFinderClick(DeskWindow& w, int lx, int ly, bool shift, bool dbl);
    void handleMacPaintDown(const DeskWindow& w, int lx, int ly);
    void handleMacPaintDrag(const DeskWindow& w, int lx, int ly);
    void handleMacPaintUp(const DeskWindow& w, int lx, int ly);
    void handleCalculatorClick(const DeskWindow& w, int lx, int ly);
    void handleCalculatorKey(char ch);
    void handlePuzzleClick(const DeskWindow& w, int lx, int ly);
    void handleNotePadClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl);
    void handleStickiesClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl);
    void handleWebBrowserClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl);
    size_t hitTestSingleLineField(const std::string& text, int clickLocalX, int textStartX, size_t viewStart) const;
    void renderSingleLineFieldText(const std::string& text, size_t cursor, size_t anchor,
                                   bool focused, bool active, MacRect box, int textX, int baselineY,
                                   size_t& outViewStart);
    bool handleControlStripClick(int x, int y);
    void handleControlPanelClick(const DeskWindow& w, int lx, int ly);
    void handleAboutClick(const DeskWindow& w, int lx, int ly);
    void handleGetInfoClick(const DeskWindow& w, int lx, int ly);
    void handleFindFileClick(const DeskWindow& w, int lx, int ly, bool dbl);
    void handleEmptyTrashConfirmClick(const DeskWindow& w, int lx, int ly);
    void handleKeyCapsClick(const DeskWindow& w, int lx, int ly);
    void handleAlarmClockClick(const DeskWindow& w, int lx, int ly);
    void handleScrapbookClick(const DeskWindow& w, int lx, int ly);
    void handleChooserClick(const DeskWindow& w, int lx, int ly);
    void handleStickyCloseConfirmClick(const DeskWindow& w, int lx, int ly);
    void handleRestartConfirmClick(const DeskWindow& w, int lx, int ly);
    void handleShutDownConfirmClick(const DeskWindow& w, int lx, int ly);
    void handleExtensionsManagerClick(const DeskWindow& w, int lx, int ly);
    void handleSystemFolderClick(const DeskWindow& w, int lx, int ly, bool dbl);
    void handleTextClippingClick(const DeskWindow& w, int lx, int ly);
    void handleAudioCDPlayerClick(const DeskWindow& w, int lx, int ly);
    void handleEraseDiskConfirmClick(const DeskWindow& w, int lx, int ly);
    void handleJigsawPuzzleDown(const DeskWindow& w, int lx, int ly);
    void handleJigsawPuzzleDrag(const DeskWindow& w, int lx, int ly);
    void handleJigsawPuzzleUp(const DeskWindow& w, int lx, int ly);
    void handleLauncherClick(const DeskWindow& w, int lx, int ly);
    void handleSimpleSoundClick(const DeskWindow& w, int lx, int ly);
    void handleDiskFirstAidClick(const DeskWindow& w, int lx, int ly);
    MacRect webBookmarksDropdownRect() const;
    bool handleWebBookmarksClick(int x, int y);
    MacRect webHistoryDropdownRect() const;
    bool handleWebHistoryClick(int x, int y);
    int webHistoryItemAt(int x, int y) const;
    void noteWebHistoryVisit();
    bool openWebGeneratedTab(const std::string& url, const std::string& html);
    void handleMapClick(const DeskWindow& w, int lx, int ly);
    void handleMapKey(uint8_t ascii);
    void mapSelectCity(int idx);
    void handleMacGuideClick(const DeskWindow& w, int lx, int ly);
    void handleMacGuideKey(uint8_t ascii);
    void seedSimpleSounds();
    void seedDefaultBookmarks();
    void syncActiveWebTabFromEngine();
    void tickAudioCDPlayer();
    void playAudioCDNote(int trackIdx, int stepIdx);
    int selectedDiskTarget(bool& isStartupHD) const;
    void confirmEraseDisk();
    void handleTeachTextClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl);
    void seedDefaultExtensions();
    struct StripPopupItem { std::string label; std::string action; bool checked = false; bool separator = false; };
    std::vector<StripPopupItem> stripPopupItemsForModule(const std::string& modId) const;
    void executeStripPopupAction(const std::string& modId, const std::string& action);
    bool handleControlStripPopupClick(int x, int y);
    void performRestartWithChime();
    void performShutDown();
    void updateControlPanelAlertVolumeAt(int lx);
    void requestCloseWindow(int id);
    StickyNote* stickyNoteForWindow(const DeskWindow& w);
    const StickyNote* stickyNoteForWindow(const DeskWindow& w) const;
    void updateMarqueeSelection(DeskWindow& w);
    bool moveSelectedFinderItemsToTrash(DeskWindow& w);
    static std::vector<std::string> chooserDevicesForDriver(int driverIdx);

    // Mac OS 7.5.5 Finder metadata, labels, sorting, trash & folders
    std::string metaKeyForHDItem(int idx) const;
    std::string metaKeyForVolumeFile(int volIdx, int fileIdx) const;
    std::string metaKeyForDesktopIcon(int iconIdx) const;
    std::string metaKeyForTrashItem(int idx) const;
    void applyLabelToSelection(uint8_t labelIdx);
    uint8_t currentSelectionLabel() const;
    void createNewFolderInActiveFinder();
    void requestEmptyTrash();
    void confirmEmptyTrash();
    bool moveFinderItemToTrash(DeskWindow& w, int itemIdx);
    bool isPointOverTrash(int x, int y) const;
    bool isPointOverHDIcon(int x, int y) const;
    MacPoint clampDesktopDropPos(int x, int y) const;
    HDItem makeHDItemFromVolumeFile(const MacFileRecord& f) const;
    void placeItemOnDesktop(HDItem item, int x, int y, int origFolderId, const std::string& origWhere,
                            int origVolIdx = -1);
    bool moveDesktopItemToTrash(int iconIdx);
    bool moveDesktopItemToHD(int iconIdx, int destFolderId);
    bool copyVolumeFileToHD(int volIdx, int fileIdx, int destFolderId = 0);
    bool putAwaySelectedDesktopIcon();
    void openFindResult(int resIdx);
    void openSelectedInFinderOrDesktop();
    void setFinderWindowsVisible(bool visible);
    void hideOtherWindows(int keepId);
    void showAllWindows();
    std::string balloonTextAt(int x, int y) const;

    // Scrollbar, resize & text layout helpers
    void getWindowMinSize(const DeskWindow& w, int& minW, int& minH) const;
    void getWindowScrollMetrics(const DeskWindow& w, int& scrollPos, int& maxScroll, int& pageSize) const;
    void setWindowScrollY(DeskWindow& w, int newScrollY);
    void scrollWindowBy(DeskWindow& w, int deltaY);
    bool handleVScrollBarDown(DeskWindow& w, int gx, int gy);
    void handleVScrollBarDrag(DeskWindow& w, int gy);
    void getWindowHScrollMetrics(const DeskWindow& w, int& scrollPos, int& maxScroll, int& pageSize) const;
    void setWindowScrollX(DeskWindow& w, int newScrollX);
    bool handleHScrollBarDown(DeskWindow& w, int gx, int gy);
    void handleHScrollBarDrag(DeskWindow& w, int gx);
    int computeWrappedTextHeight(const std::string& text, int16_t fontId, int maxX) const;
    size_t moveTextCursorVertically(const std::string& text, size_t cursor, int dir, int16_t fontId, int maxX) const;
    size_t hitTestTextCursor(const std::string& text, int clickX, int clickY, int16_t fontId, int startY, int maxX, int scrollY) const;
    void ensureTextCursorVisible(DeskWindow& w, const std::string& text, size_t cursor, int16_t fontId, int startY, int maxX, int viewH);

    // Paint primitives on paintCanvas_
    void paintPlot(int x, int y, bool usePat = true);
    void paintLine(int x0, int y0, int x1, int y1, bool thick = false, bool erase = false);
    void paintFloodFill(int x, int y);
    void shufflePuzzle();
    void launchHDItem(const HDItem& item);
    bool launchMacAppRecord(const MacFileRecord& f, const MountedVolume* vol, std::string& statusOut);
    void launchVolumeFile(const MacFileRecord& f, const MountedVolume* vol = nullptr);
    bool handleContextMenuClick(int x, int y);
    void updateContextMenuHover(int x, int y);
    void executeContextMenuAction(const ContextMenuItem& item);
    void ejectVolume(int volIdx);
    int findFirstHostVolumeIndex() const;
    int hitTestFinderItem(const DeskWindow& w, int lx, int ly) const;
    void showToast(const std::string& msg);
};

// Internal shared helpers across mac_desktop.cpp, desktop_wallpapers.cpp,
// desktop_control_panels.cpp, and desktop_accessories.cpp.
namespace desk_internal {

struct Icon32 {
    uint8_t img[128];
    uint8_t mask[128];
};

const Icon32& iconHappyMac();
const Icon32& iconHardDisk();
const Icon32& iconFloppy();
const Icon32& iconTrash();
const Icon32& iconAppDiamond();
const Icon32& iconPaintApp();
const Icon32& icon68kChip();
const Icon32& iconDocument();
const Icon32& iconFolder();
const Icon32& iconTrashFull();
const Icon32& iconTextClipping();

const char* const* colorArtHappyMac();
const char* const* colorArtHardDisk();
const char* const* colorArtFloppy();
const char* const* colorArtTrash();
const char* const* colorArtPaintApp();
const char* const* colorArt68kChip();
const char* const* colorArtAppDiamond();
const char* const* colorArtDocument();
const char* const* colorArtFolder();
const char* const* colorArtTrashFull();
const char* const* colorArtTextClipping();

std::string toLowerCopy(const std::string& s);
std::string formatWithCommas(uint64_t v);
std::string formatSizeK(uint32_t bytes, bool isFolder, bool calcFolderSizes = false);
extern const int kPaintPalette16[16];
int finderModDays(const std::string& name);
std::string finderModDateString(const std::string& name);
void desktopPatternColors(int idx, RGBColor& fg, RGBColor& bg);

struct DeskPatternPreset {
    const char* name;
    uint8_t rows[8][8];
    RGBColor pal[4];
};
const DeskPatternPreset& deskPatternPresetAt(int idx);
void fillDeskPatternPreset(QuickDraw& qd, const MacRect& r, const DeskPatternPreset& p);

extern const RGBColor kLabelSwatchPalette[8];
extern std::array<std::string, 7> gLiveLabelNames;
extern std::array<uint8_t, 7> gLiveLabelColors;
void drawTintedColorIcon32(QuickDraw& qd, const char* const* art, const Icon32& mono,
                           int x, int y, bool selected, uint8_t labelIdx);
void selectWordAtPos(const std::string& doc, size_t pos, size_t& outStart, size_t& outEnd);

} // namespace desk_internal

} // namespace mac
