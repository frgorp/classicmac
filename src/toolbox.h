#pragma once

#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "color_qd.h"
#include "pict_decoder.h"
#include "resource_mgr.h"
#include "sane_fp.h"
#include "mac_vfs.h"
#include "mac_audio.h"
#include "web_engine.h"
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mac {

// Classic Macintosh Event Types
enum MacEventWhat : uint16_t {
    nullEvent       = 0,
    mouseDown       = 1,
    mouseUp         = 2,
    keyDown         = 3,
    keyUp           = 4,
    autoKey         = 5,
    updateEvt       = 6,
    diskEvt         = 7,
    activateEvt     = 8,
    osEvt           = 15,
    kHighLevelEvent = 23
};

// Classic Macintosh FindWindow Part Codes
enum FindWindowPart : int16_t {
    inDesk       = 0,
    inMenuBar    = 1,
    inSysWindow  = 2,
    inContent    = 3,
    inDrag       = 4,
    inGrow       = 5,
    inGoAway     = 6,
    inZoomIn     = 7,
    inZoomOut    = 8
};

struct MacEvent {
    uint16_t what = nullEvent;
    uint32_t message = 0;
    uint32_t when = 0;
    MacPoint where = {0, 0};
    uint16_t modifiers = 0x0080; // btnState = up
    uint32_t evQElPtr = 0;       // Live RAM EvQEl pointer for _PPostEvent (0xA12F)
};

struct HLEWindow {
    uint32_t ptr = 0;          // WindowPtr in emulated RAM (GrafPort + WindowRecord = 156 bytes)
    MacRect  contentRect;      // Global content rect
    std::string title;
    bool visible = true;
    bool hilited = true;
    bool hasGoAway = true;
    int16_t procID = 0;
    uint32_t refCon = 0;
    bool needsUpdate = true;
    bool isColorPort = false;
    bool frameDrawn = false;
    uint32_t wdefHandle = 0;   // Custom 68k WDEF resource handle (0 = built-in Mac OS 7.5.5 WDEF 0)
    bool wdefFailed = false;   // Set if custom WDEF faulted -> safe fallback to built-in WDEF 0
    uint32_t titleHandle = 0;  // StringHandle at WindowRecord +134
};

struct HLEMenuItem {
    std::string text;
    char cmdKey = 0;       // Command shortcut char, or 0x1B (hMenuCmd) for hierarchical submenu
    uint8_t markChar = 0;  // Mark char (0x12 = checkmark; if cmdKey == 0x1B, submenu menuID)
    uint8_t style = 0;     // QuickDraw TextStyleFlags
    uint8_t iconIndex = 0; // Menu item icon index (1..255 = ICON 256+iconIndex)
    bool enabled = true;
    bool checked = false;
    bool isSeparator = false;
};

struct HLEMenu {
    uint32_t handle = 0;
    int16_t menuID = 0;
    std::string title;
    std::vector<HLEMenuItem> items;
    uint32_t enableFlags = 0xFFFFFFFFu;
    bool inMenuBar = false;
};

struct HLEControl {
    uint32_t handle = 0;
    uint32_t windowPtr = 0;
    MacRect rect;
    std::string title;
    bool visible = true;
    int16_t value = 0;
    int16_t minVal = 0;
    int16_t maxVal = 1;
    int16_t procID = 0; // 0=pushButton, 1=checkBox, 2=radioButton, 16=scrollBar
    uint8_t hilite = 0;
    uint32_t refCon = 0;
    uint32_t actionProc = 0;
    uint32_t defProcHandle = 0;
};

struct HLEList {
    uint32_t handle = 0;
    uint32_t windowPtr = 0;
    MacRect rView;
    MacRect dataBounds; // left..right = cols, top..bottom = rows
    MacPoint cellSize = {16, 100};
    int16_t scrollRow = 0;
    int16_t scrollCol = 0;
    bool hasVScroll = false;
    bool hasHScroll = false;
    bool hasGrow = false;
    bool active = true;
    bool doDraw = true;
    uint8_t selFlags = 0;
    int16_t lastClickRow = -1;
    int16_t lastClickCol = -1;
    uint32_t lastClickTick = 0;
    uint32_t ldefHandle = 0;
    uint32_t cellsHandle = 0;
    bool ldefFailed = false;
    // Key = (uint32_t(uint16_t(row)) << 16) | uint16_t(col)
    std::unordered_map<uint32_t, std::vector<uint8_t>> cells;
    std::unordered_map<uint32_t, int16_t> cellOffsets;
    std::unordered_map<uint32_t, bool> selected;
};

struct HLEDialogItem {
    int16_t itemType = 0;
    MacRect box;
    uint32_t handle = 0;
    std::string text;
    bool hidden = false;
};

struct HLEDialog {
    uint32_t ptr = 0;
    MacRect bounds;
    int16_t procID = 1;
    std::string title;
    bool visible = true;
    uint32_t itemsHandle = 0;
    int16_t defaultItem = 1;
    int16_t cancelItem = 0;
    int16_t activeEditItem = 0;
    bool tracksCursor = false;
    std::vector<HLEDialogItem> items;
};

struct TrapLogEntry {
    uint32_t pc = 0;
    uint16_t trap = 0;
    std::string name;
    std::string detail;
    uint32_t count = 1;
    uint64_t seq = 0;
};

class Toolbox {
public:
    Toolbox(Memory& mem, M68kCPU& cpu, QuickDraw& qd);

    void reset();

    // Launch a 68000 Macintosh application from a ResourceFork (CODE 0 + CODE 1 + resources)
    bool launchApplication(const std::string& appName, const ResourceFork& rsrc, std::string& errorMsg,
                           const MountedVolume* volume = nullptr,
                           const std::vector<uint8_t>& dataFork = {},
                           uint32_t creator = 0);
    void stopApplication();
    bool isAppRunning() const { return appRunning_; }
    // Shutdown Manager (_ShutDown 0xA895): 0 = none, 1 = ShutDwnPower requested, 2 = ShutDwnStart (restart) requested
    int shutdownRequested() const { return shutdownRequested_; }
    void clearShutdownRequest() { shutdownRequested_ = 0; }
    // Vertical Retrace Manager & Speech Manager introspection (diagnostics / tests)
    size_t vblTaskCount() const { return vblTasks_.size(); }
    uint64_t vblCallbackCount() const { return vblCallbackCount_; }
    const std::string& lastSpokenText() const { return lastSpokenText_; }
    uint64_t speechUtteranceCount() const { return speechUtteranceCount_; }
    // AppleEvents engine & Icon Utilities introspection (diagnostics / tests)
    size_t aeDescCount() const { return aeDescs_.size(); }
    uint64_t aeSendCount() const { return aeSendCount_; }
    uint64_t aeDispatchCount() const { return aeDispatchCount_; }
    size_t iconSuiteCount() const { return iconSuites_.size(); }
    uint64_t stdFileFilterCalls() const { return sfFilterCalls_; }
    size_t soundConverterCount() const { return soundConverters_.size(); }
    bool isPopupControl(uint32_t ctlHandle) const { return popupCtls_.count(ctlHandle & 0x00FFFFFFu) != 0; }
    uint64_t iconPlotCount() const { return iconPlotCount_; }
    static bool coerceAEData(uint32_t fromType, const std::vector<uint8_t>& in,
                             uint32_t toType, std::vector<uint8_t>& out);
    bool isAppCrashed() const { return appCrashed_; }
    bool currentAppSupportsHiRes() const { return appHasHiResHeader_; }
    bool isResolutionFallbackActive() const { return resolutionFallbackActive_; }
    bool isSpeedUnlocked() const { return appRunning_ && qd_.hiResMode() && appHasHiResHeader_; }
    void setTurboSpeed(bool enabled) { turboSpeed_ = enabled; }
    bool turboSpeed() const { return turboSpeed_; }
    void setForce640x480(bool enabled) { force640x480_ = enabled; }
    bool force640x480() const { return force640x480_; }
    bool isColorQD640Active() const { return colorQD640Active_; }
    const std::string& currentAppName() const { return appName_; }

    // Wire host audio mixer (for Sound Manager PCM 'snd ' playback) & inspect subsystems
    void setAudio(MacAudio* audio) { audio_ = audio; }
    MacAudio* audio() const { return audio_; }
    MacVFS& vfs() { return vfs_; }
    const MacVFS& vfs() const { return vfs_; }
    SaneFP& sane() { return sane_; }
    ColorQD& colorQD() { return colorQD_; }
    const ColorQD& colorQD() const { return colorQD_; }

    // Active custom 16x16 Macintosh CURS bitmap (set via _SetCursor) and visibility (_HideCursor/_ShowCursor)
    const MacCursor* activeCustomCursor() const { return hasCustomCursor_ ? &customCursor_ : nullptr; }
    const std::string& webCursorName() const { return webCursorName_; }
    bool isCursorHidden() const { return cursorHidden_; }

    // Advance one frame (60 Hz): update Ticks, run 68k CPU slice (full unlocked speed in HRES mode,
    // or classic ~16 MHz cap otherwise), and composite desktop corners
    void tickFrame(int maxInstructions = 50000);

    // Input injection from host (FLTK)
    void postMouseDown(int x, int y, uint16_t modifiers);
    void postMouseUp(int x, int y, uint16_t modifiers);
    void postMouseMove(int x, int y, bool buttonDown);
    void postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers);
    void postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers);
    // Update Classic Mac 128-bit KeyMap (lm::KeyMap = $0174) directly without queuing keyDown/keyUp events
    // (macVk in 0..127 Apple ADB virtual keycode space; macKeyCode == 0xFF in postKeyDown/Up leaves KeyMap untouched)
    void setKeyMapBit(uint8_t macVk, bool down);

    // Dispatch an A-line trap (0xA000-0xAFFF)
    void handleTrap(uint16_t opcode);

    // Human-readable name of any A-line trap
    static const char* trapName(uint16_t opcode);

    // Inspect state for debugger (lazily materialized from zero-alloc POD ring buffer)
    const std::deque<TrapLogEntry>& trapLog() const;
    void clearTrapLog();
    std::string formatCrashDiagnostics() const;
    uint32_t ticks() const { return ticks_; }
    bool beepRequested() { bool b = beepPending_; beepPending_ = false; return b; }

    // Debugger "Break on Next Real Event" & idle-loop inspection hooks
    void setBreakOnEvent(bool enabled) {
        breakOnEvent_ = enabled;
        if (!enabled) breakOnEventHit_ = false;
    }
    bool breakOnEvent() const { return breakOnEvent_; }
    bool consumeBreakOnEventHit() {
        bool hit = breakOnEventHit_;
        breakOnEventHit_ = false;
        return hit;
    }
    uint32_t lastActiveTrapPC() const { return lastActiveTrapPC_; }
    uint16_t lastActiveTrapOp() const { return lastActiveTrapOp_; }
    bool isIdleEventLoop() const { return idleYieldFrame_; }

    // Callback when an app calls _ExitToShell
    std::function<void()> onExitToShell;

    // Mixed Mode PPC <-> 68k bridge support (allows PPC apps like Wolfenstein 3D to invoke
    // 68k sound drivers / callbacks such as MDRV #11 and pump 68k double-buffer audio per frame!)
    void prepareForMixedModeBridge(const ResourceFork& rsrc, const MountedVolume* volume = nullptr);
    uint32_t call68kMixedMode(uint32_t proc68k, uint32_t procInfo, const uint32_t* args, int nargs);
    void pumpMixedModeFrame();
    std::function<bool(uint32_t rdAddr, const uint32_t* args, uint32_t argCount, uint32_t& outResult)> onInvokePPCDescriptor;

    // Host OS clipboard bridge callbacks (wired to SDL_GetClipboardText / SDL_SetClipboardText)
    std::function<std::string()> onGetClipboard;
    std::function<void(const std::string&)> onSetClipboard;

    // Immersive fullscreen mode hook (adds "Exit Immersive Mode" to running 68k app's Apple Menu)
    void setImmersiveMode(bool active) { immersiveMode_ = active; }
    bool isImmersiveMode() const { return immersiveMode_; }
    std::function<void()> onExitImmersive;

    std::string getHostClipboardText() const;
    void setHostClipboardText(const std::string& text);

    // Render current 68k app's menu bar and window frames (called on redraw / updates)
    void drawAppChrome();
    void drawAppMenuBar();
    void drawCrashDialog();

    // Shared litehtml + QuickJS web engine (used by both OS-embedded browser & 68k MacWeb app!)
    WebEngine& webEngine() { return web_; }
    const WebEngine& webEngine() const { return web_; }

    // Access active mouse position
    MacPoint mousePos() const { return mousePos_; }
    bool mouseDown() const { return mouseBtnDown_; }

    // Standard File (_Pack3) & Alert interaction mode:
    // Auto = interactive when host GUI clipboard bridge is wired, headless fallback otherwise.
    enum class StdFileMode : uint8_t {
        Auto = 0,
        Interactive = 1,
        Headless = 2
    };
    void setStdFileMode(StdFileMode mode) { stdFileMode_ = mode; }
    StdFileMode stdFileMode() const { return stdFileMode_; }
    int16_t hilitedMenuID() const { return hilitedMenuID_; }

    // AppleEvents & Notification Manager / Color Picker host hooks
    void postAppleEvent(uint32_t eventClass, uint32_t eventID,
                        const std::vector<std::pair<uint32_t, std::pair<uint32_t, std::vector<uint8_t>>>>& params = {});
    void postOpenDocumentsAppleEvent(const std::vector<std::string>& docNames);
    bool requestQuitViaAppleEvent();
    size_t activeNotificationCount() const { return nmQueue_.size(); }
    const std::string& lastNotificationText() const { return lastNotificationText_; }
    int16_t lastNotificationMark() const { return lastNotificationMark_; }
    uint32_t lastNotificationIcon() const { return lastNotificationIcon_; }
    size_t deferredTaskCount() const { return dtQueue_.size(); }
    uint64_t deferredTaskRunCount() const { return dtRunCount_; }
    void setColorPickerOverride(bool enabled, bool accept, MacRGB16 chosenColor = {0, 0, 0}) {
        cpOverrideEnabled_ = enabled;
        cpOverrideAccept_ = accept;
        cpOverrideColor_ = chosenColor;
    }
    void setPrintDialogAcceptOverride(bool enabled, bool accept = true) {
        prDialogOverrideEnabled_ = enabled;
        prDialogOverrideAccept_ = accept;
    }
    int16_t printError() const { return prErr_; }
    int printPagesClosed() const { return prPagesClosed_; }
    bool isWebUrlFocused() const { return webUrlFocused_; }
    const std::string& webUrlEditText() const { return webUrlEditText_; }
    size_t webUrlSelStart() const { return std::min(webUrlSelAnchor_, webUrlCursorPos_); }
    size_t webUrlSelEnd() const { return std::max(webUrlSelAnchor_, webUrlCursorPos_); }
    bool sysBeepEnabled() const { return sysBeepEnabled_; }
    uint32_t defaultOutputVolume() const { return outputVolume_; }

private:
    Memory& mem_;
    M68kCPU& cpu_;
    QuickDraw& qd_;
    ColorQD colorQD_;
    SaneFP sane_;
    MacVFS vfs_;
    MacAudio* audio_ = nullptr;
    WebEngine web_;

    std::string appName_;
    uint32_t processLaunchDate_ = 0;
    bool appRunning_ = false;
    bool appCrashed_ = false;
    bool crashDialogDrawn_ = false;
    bool appHasHiResHeader_ = false;
    bool savedDesktopHiRes_ = false;
    bool resolutionFallbackActive_ = false;
    bool turboSpeed_ = false;
    bool force640x480_ = false;
    bool colorQD640Active_ = false;
    bool immersiveMode_ = false;
    int consecutiveNullEvents_ = 0;
    int consecutiveTickPolls_ = 0;
    bool idleYieldFrame_ = false;
    bool beepPending_ = false;
    uint32_t ticks_ = 0;
    uint32_t lastModalDrawTick_ = 0xFFFFFFFFu;
    uint32_t lastModalDialogPtr_ = 0;

    // QuickDraw globals & current GrafPort pointer in emulated RAM
    uint32_t qdGlobalsPtr_ = 0; // Address of thePort (A5-relative usually)
    uint32_t currentPort_  = 0;
    uint32_t screenPort_   = 0;
    uint32_t mainGDeviceHandle_ = 0;
    uint32_t mainPixMapHandle_  = 0;
    bool resLoadEnabled_   = true;
    struct CachedResMap {
        uint32_t handle = 0;
        std::vector<uint8_t> mapBytes;
    };
    std::unordered_map<int16_t, CachedResMap> resMapHandles_;
    void syncResMapChain();
    MountedVolume lastVolume_{};
    bool hasLastVolume_    = false;

    // Active custom 68k Mac cursor state (debounced hide eliminates mid-blit cursor flicker!)
    static constexpr int kCursorHideDebounceFrames = 5;
    MacCursor customCursor_{};
    bool hasCustomCursor_ = false;
    bool cursorHidden_ = false;
    int cursorHideLevel_ = 0;
    int cursorHiddenConsecutiveFrames_ = 0;

    // Live keyboard bitmap (lm::KeyMap, 128 bits = 16 bytes)
    std::array<uint8_t, 16> keyMap_{};

    // Window / Menu / Control / Dialog / List tables
    std::vector<HLEWindow> windows_;
    std::vector<HLEMenu> menus_;
    std::unordered_map<uint32_t, std::vector<HLEMenu>> savedMenuBars_;
    std::vector<HLEControl> controls_;
    std::vector<HLEDialog> dialogs_;
    std::vector<HLEList> lists_;
    std::string paramText_[4];
    int16_t hilitedMenuID_ = 0;
    int openMenuIdx_ = -1;
    uint32_t outputVolume_ = 0x01000100u;
    uint32_t sysBeepVolume_ = 0x01000100u;
    bool sysBeepEnabled_ = true;
    int32_t smFontForce_ = 0;
    int32_t smIntlForce_ = 0;
    int32_t smKeyScript_ = 0;

    // Segment loader & runtime trap patching tables (_SetTrapAddress / _NSetTrapAddress)
    std::unordered_map<int16_t, uint32_t> loadedSegments_;
    std::unordered_map<int16_t, uint32_t> loadedSegHandles_;
    std::vector<uint8_t> jtInitialBytes_;
    std::unordered_map<uint16_t, uint32_t> patchedTraps_;
    uint32_t maskTableAddr_ = 0;
    std::array<uint32_t, 32> evQElPool_{};
    size_t evQElCursor_ = 0;
    uint32_t trampolineReturnPC_ = 0;
    uint32_t loadSegFinishTramp_ = 0;
    uint32_t cdefFinishTramp_ = 0;
    uint32_t dbBackFinishTramp_ = 0;
    uint32_t userItemFinishTramp_ = 0;
    uint32_t sndCallBackFinishTramp_ = 0;
    int sndCallBackDepth_ = 0;
    bool sndCallBackReturned_ = false;
    uint32_t mdefFinishTramp_ = 0;
    uint32_t mixedModeFinishTramp_ = 0;
    uint32_t actionFinishTramp_ = 0;
    uint32_t tmFinishTramp_ = 0;
    uint32_t wdefFinishTramp_ = 0;
    uint32_t aeFinishTramp_ = 0;
    uint32_t aeMainFinishTramp_ = 0;
    struct PendingAEMainFrame {
        uint32_t callerPC = 0;
        uint32_t prevType = 0;
        uint32_t prevH = 0;
        uint32_t aeDescPtr = 0;
        uint32_t replyDescPtr = 0;
    };
    std::vector<PendingAEMainFrame> aeMainStack_;
    uint32_t nmFinishTramp_ = 0;
    uint32_t ldefFinishTramp_ = 0;
    uint32_t guestProcFinishTramp_ = 0;
    uint32_t stdFilterStub_ = 0;
    std::unordered_map<uint32_t, uint32_t> auxWinHandles_;
    uint32_t defaultAuxWinH_ = 0;
    uint32_t deskCPatHandle_ = 0; // 0xAE73: generic register-based guest proc (VBL / Shutdown / Sleep)
    int guestProcDepth_ = 0;
    bool guestProcReturned_ = false;
    bool mixedModeActive_ = false;
    int cdefDepth_ = 0;
    bool cdefReturned_ = false;
    int dbBackDepth_ = 0;
    bool dbBackReturned_ = false;
    int userItemDepth_ = 0;
    bool userItemReturned_ = false;
    int mdefDepth_ = 0;
    bool mdefReturned_ = false;
    int mixedModeDepth_ = 0;
    bool mixedModeReturned_ = false;
    int actionDepth_ = 0;
    bool actionReturned_ = false;
    int tmDepth_ = 0;
    bool tmReturned_ = false;
    int wdefDepth_ = 0;
    bool wdefReturned_ = false;
    int aeDepth_ = 0;
    bool aeReturned_ = false;
    int nmDepth_ = 0;
    bool nmReturned_ = false;
    int ldefDepth_ = 0;
    bool ldefReturned_ = false;
    std::unordered_set<uint32_t> classicGrafPorts_;
    struct MenuTrackState {
        bool active = false;
        bool isPopUp = false;
        size_t menuIdx = 0;
        uint32_t menuHandle = 0;
        uint32_t mdefProc = 0;
        int16_t menuID = 0;
        int16_t chosenItem = 0;
        MacRect menuRect{};
        uint32_t rectRamAddr = 0;
        uint32_t itemRamAddr = 0;
        bool hasSavedPixels = false;
        MacRect savedRect{};
        std::vector<uint8_t> savedVram;
        // Hierarchical submenu state (cmdKey == 0x1B, markChar == subMenuID)
        bool subActive = false;
        size_t subMenuIdx = 0;
        int16_t subMenuID = 0;
        int16_t subChosenItem = 0;
        MacRect subMenuRect{};
        bool hasSavedSubPixels = false;
        MacRect savedSubRect{};
        std::vector<uint8_t> savedSubVram;
        int16_t exitImmersiveItem = 0;
    };
    MenuTrackState menuTrack_{};
    struct ControlTrackState {
        bool active = false;
        uint32_t handle = 0;
        uint32_t actionProc = 0;
        int16_t startPart = 0;
        int16_t curPart = 0;
        int16_t thumbOffset = 0;
        int16_t origValue = 0;
        uint32_t startTick = 0;
        uint32_t lastActionTick = 0;
        bool isHoriz = false;
    };
    ControlTrackState ctrlTrack_{};
    struct TimeMgrTask {
        uint32_t taskPtr = 0;
        bool extended = false;
        bool active = false;
        bool primedInMicros = false;
        int64_t remainingUs = 0;
    };
    std::vector<TimeMgrTask> tmTasks_;
    StdFileMode stdFileMode_ = StdFileMode::Auto;
    struct StdFileEntry {
        int32_t nodeId = 0;
        std::string name;
        bool isDir = false;
        uint32_t fileType = 0;
    };
    struct StdFileTrackState {
        bool active = false;
        int16_t sel = 0;
        bool isPut = false;
        bool isStd7 = false;
        uint32_t replyPtr = 0;
        int32_t curDirId = MacVFS::PREFS_DIR_ID;
        std::string prompt;
        std::string filename;
        std::vector<uint32_t> wantedTypes;
        std::vector<StdFileEntry> entries;
        int selectedIdx = 0;
        int scrollTop = 0;
        uint32_t lastClickTick = 0;
        int lastClickIdx = -1;
        bool needsRedraw = true;
        uint32_t fileFilter = 0; // FileFilter(YD)ProcPtr: TRUE hides the file
        uint32_t dlgHook = 0;    // DlgHookYDProcPtr (CustomGetFile / CustomPutFile)
        uint32_t yourData = 0;
        bool filterYD = false;
        bool hookCancel = false;
    };
    StdFileTrackState stdFile_{};
    uint32_t sfHookDialog_ = 0;
    uint64_t sfFilterCalls_ = 0;
    bool stdFileFilterHides(const MacVFS::VfsNode& n, uint32_t filter, uint32_t yourData, bool yd);
    int16_t callStdFileDlgHook(uint32_t hook, int16_t item, uint32_t yourData);
    // Generic guest Pascal FUNCTION call (args pushed left-to-right; each 2 or 4 bytes; result 0/2/4 bytes)
    int32_t callGuestPascalFunction(uint32_t procAddr, const std::vector<std::pair<uint32_t, uint8_t>>& args,
                                    uint8_t resultBytes, bool* ok = nullptr);
    // System 7 pop-up menu control (CDEF 63, procID 1008..1023) rendered & tracked by the HLE toolbox
    struct PopupCtlInfo {
        int16_t menuID = 0;
        int16_t titleWidth = 0;
        uint16_t titleStyle = 0;
        uint32_t menuH = 0;
        uint32_t dataH = 0;
    };
    struct PopupCtlTrack {
        bool active = false;
        uint32_t ctlH = 0;
        size_t menuIdx = 0;
        MacRect menuRect{};
        int16_t hiItem = 0;
    };
    std::unordered_map<uint32_t, PopupCtlInfo> popupCtls_;
    PopupCtlTrack popupCtlTrack_{};
    void parseMenuBytes(const uint8_t* data, size_t len, HLEMenu& m);
    void initPopupControl(HLEControl& c);
    MacRect popupBoxRect(const HLEControl& c) const;
    void drawPopupControlBody(HLEControl& c);
    bool trackPopupControlFrame();
    struct AlertTrackState {
        bool active = false;
        uint16_t trapOp = 0;
        int16_t alertID = 0;
        MacRect bounds{};
        std::vector<HLEDialogItem> items;
        bool drawn = false;
    };
    AlertTrackState alertTrack_{};
    struct GrowTrackState {
        bool active = false;
        uint32_t windowPtr = 0;
        MacRect origRect{};
        MacPoint startPt{};
        int16_t titleH = 19;
        int16_t minW = 64;
        int16_t minH = 64;
        int16_t maxW = SCREEN_WIDTH;
        int16_t maxH = SCREEN_HEIGHT;
        int16_t curW = 0;
        int16_t curH = 0;
        bool outlineDrawn = false;
        MacRect drawnRect{};
    };
    GrowTrackState growTrack_{};
    struct DragTrackState {
        bool active = false;
        uint32_t windowPtr = 0;
        MacRect origRect{};
        MacRect limitRect{};
        MacPoint startPt{};
        int16_t titleH = 19;
        bool outlineDrawn = false;
        MacRect drawnRect{};
    };
    DragTrackState dragTrack_{};
    struct TEClickTrackState {
        bool active = false;
        uint32_t hTE = 0;
        int16_t anchorStart = 0;
        int16_t anchorEnd = 0;
        bool wordMode = false;
    };
    TEClickTrackState teClickTrack_{};
    uint32_t lastTEClickTick_ = 0;
    MacPoint lastTEClickPt_{};
    std::string teScrapText_;

    // Native 68k MacWeb live auto-refresh, editable URL bar & text selection state
    bool webUsedInApp_ = false;
    bool webNeedsRepaint_ = false;
    MacRect webViewportLocal_{};
    MacRect webViewportGlobal_{};
    uint32_t lastWebClickTick_ = 0;
    MacPoint lastWebClickPt_{};
    bool webUrlFocused_ = false;
    bool webUrlDragging_ = false;
    bool webUrlDragMoved_ = false;
    int webUrlDragStartX_ = 0;
    std::string webUrlEditText_;
    size_t webUrlSelAnchor_ = 0;
    size_t webUrlCursorPos_ = 0;
    int webUrlScrollX_ = 0;
    MacRect webUrlRectLocal_{};
    MacRect webUrlRectGlobal_{};
    std::string webCursorName_ = "default";
    bool webHoverCursor_ = false;
    uint32_t updateWebCursorAt(int vx, int vy);
    uint32_t webUrlBlinkStartTick_ = 0;
    uint32_t webUrlLastBlinkPhase_ = 0;
    uint32_t lastWebUrlClickTick_ = 0;
    int lastWebUrlClickX_ = 0;
    int webUrlClickCount_ = 0;
    std::string lastWebUrl_;
    std::string lastWebTitle_;
    std::string lastWebStatus_;
    size_t lastWebHtmlSize_ = 0;
    int lastWebContentH_ = 0;
    int lastWebScrollY_ = 0;
    bool pollWebEngineChanges();
    void snapshotWebEngineState();
    size_t hitTestWebUrlCharIndex(int globalX) const;
    void focusWebUrlBar(int mode, int clickGlobalX = -1);
    int handleWebUrlKey(uint8_t ascii, uint16_t modifiers);
    void drawWebUrlBar(const MacRect& rect);
    struct DoubleBufferStream {
        bool active = false;
        uint32_t chan = 0;
        uint32_t headerPtr = 0;
        int numChannels = 1;
        int sampleSize = 8;
        double sampleRate = 22254.54545;
        uint32_t bufPtr[2] = {0, 0};
        uint32_t doubleBackProc = 0;
        int nextBuf = 0;
    };
    DoubleBufferStream dbStream_{};
    uint32_t soundDriverAsyncPB_ = 0;
    struct PendingLoadSeg {
        bool active = false;
        int16_t segID = 0;
        uint32_t jtEntry = 0;
        bool fromJT = false;
        uint32_t callerPC = 0;
    };
    PendingLoadSeg pendingLoadSeg_{};
    uint32_t jtAddr_ = 0;
    uint32_t jtSize_ = 0;

    // Font Manager state
    bool fScaleDisable_ = false;
    bool fractEnable_ = false;
    uint32_t fmOutPtr_ = 0;
    uint32_t widthTabHandle_ = 0;

    // Multi-Flavor Scrap Manager (Macintosh Clipboard <-> Host Clipboard) state
    struct ScrapEntry {
        uint32_t type = 0;
        std::vector<uint8_t> data;
    };
    std::vector<ScrapEntry> scrapEntries_;
    std::vector<ScrapEntry> unloadedScrapEntries_;
    std::string scrapText_;
    std::string lastSyncedHostClip_;
    int16_t scrapCount_ = 1;
    int16_t scrapState_ = 1; // >0 = in memory, 0 = unloaded to virtual Clipboard File
    uint32_t scrapHandle_ = 0;
    uint32_t scrapInfoPtr_ = 0;
    uint32_t scrapNamePtr_ = 0;
    bool syncHostClipboardToScrap();
    void rebuildScrapHandle();

    // AppleEvents Core (_Pack8 / 0xA816) state
    struct AEHandlerEntry {
        uint32_t eventClass = 0;
        uint32_t eventID = 0;
        uint32_t procAddr = 0;
        uint32_t refCon = 0;
        bool isSysHandler = false;
    };
    struct AEDescItem {
        uint32_t keyword = 0; // 0 for positional AEDescList items
        uint32_t descType = 0;
        std::vector<uint8_t> data;
        uint32_t childHandle = 0; // non-zero when item itself is a nested AEDescList/AERecord
    };
    struct AEDescStore {
        uint32_t descType = 0;
        bool isList = false;
        bool isRecord = false;
        std::vector<uint8_t> rawData;
        std::vector<AEDescItem> items;
        std::vector<AEDescItem> attrs; // extra AppleEvent attributes ('addr', 'miss', custom keys)
        // Event attributes (when descType == 'aevt')
        uint32_t eventClass = 0;
        uint32_t eventID = 0;
        int16_t returnID = 0;
        int32_t transactionID = 0;
    };
    struct QueuedAppleEvent {
        uint32_t eventClass = 0;
        uint32_t eventID = 0;
        std::vector<AEDescItem> params;
    };
    std::vector<AEHandlerEntry> aeHandlers_;
    std::unordered_map<uint32_t, AEDescStore> aeDescs_;
    std::deque<QueuedAppleEvent> pendingAEEvents_;
    bool oappAutoQueued_ = false;

    // Notification Manager (NMInstall 0xA05E / NMRemove 0xA05F) state
    struct NMQueueEntry {
        uint32_t recPtr = 0;
        uint32_t respProc = 0;
        std::string message;
        int16_t mark = 0;
        uint32_t iconHandle = 0;
        bool fired = false;
    };
    std::vector<NMQueueEntry> nmQueue_;
    std::string lastNotificationText_;
    int16_t lastNotificationMark_ = 0;
    uint32_t lastNotificationIcon_ = 0;

    // Color Picker (_Pack12 0xA82E / GetColor 0xAA80) state
    struct ColorPickerTrackState {
        bool active = false;
        bool viaPack12 = false;
        uint32_t outColorPtr = 0;
        std::string prompt;
        MacRGB16 inColor{0, 0, 0};
        MacRGB16 curColor{0, 0, 0};
        int selectedSwatch = -1;
        bool needsRedraw = true;
    };
    ColorPickerTrackState colorPicker_{};
    bool cpOverrideEnabled_ = false;
    bool cpOverrideAccept_ = true;
    MacRGB16 cpOverrideColor_{0, 0, 0};

    // Printing Manager (_PrGlue / 0xA8FD) state
    bool prOpen_ = false;
    bool prDocOpen_ = false;
    int16_t prErr_ = 0;
    uint32_t prActivePort_ = 0;
    uint32_t prSavedPort_ = 0;
    bool prOwnedPort_ = false;
    int prPagesOpened_ = 0;
    int prPagesClosed_ = 0;
    bool prDialogOverrideEnabled_ = false;
    bool prDialogOverrideAccept_ = false;

    // Component Manager (_ComponentDispatch / 0xA82A) state
    struct MacComponentRecord {
        uint32_t id = 0;
        uint32_t type = 0;
        uint32_t subType = 0;
        uint32_t manufacturer = 0;
        uint32_t flags = 0;
        uint32_t flagsMask = 0;
        uint32_t entryPoint = 0;
        int32_t refCon = 0;
        int32_t version = 0x00010000;
        std::string name;
        std::string info;
        bool builtin = false;
    };
    struct MacComponentInstance {
        uint32_t id = 0;
        uint32_t componentId = 0;
        uint32_t storageHandle = 0;
        uint32_t a5 = 0;
        int16_t lastError = 0;
    };
    struct OSAScriptRecord {
        uint32_t id = 0;
        std::string source;
        std::string result;
        bool isValue = false;
    };
    std::vector<MacComponentRecord> components_;
    std::vector<MacComponentInstance> componentInstances_;
    std::unordered_map<uint32_t, OSAScriptRecord> osaScripts_;
    uint32_t nextComponentId_ = 0x00010001u;
    uint32_t nextComponentInstId_ = 0x00020001u;
    uint32_t nextOsaId_ = 1u;
    int32_t componentListModSeed_ = 1;
    void initBuiltinComponents();

    // Event queue & input state
    std::deque<MacEvent> events_;
    MacPoint mousePos_ = {171, 256};
    bool mouseBtnDown_ = false;
    uint16_t curModifiers_ = 0x0080;
    uint16_t lastKeyDownModifiers_ = 0;

    // Zero-allocation POD trap history ring buffer (materialized lazily in trapLog())
    struct RawTrapLogEntry {
        uint32_t pc = 0;
        uint16_t trap = 0;
        uint32_t count = 1;
        uint64_t seq = 0;
    };
    static constexpr size_t kTrapLogCap = 200;
    std::array<RawTrapLogEntry, kTrapLogCap> rawTrapLog_{};
    size_t rawTrapHead_ = 0;
    size_t rawTrapCount_ = 0;
    uint64_t trapSeq_ = 0;
    uint32_t lastActiveTrapPC_ = 0;
    uint16_t lastActiveTrapOp_ = 0;
    bool breakOnEvent_ = false;
    bool breakOnEventHit_ = false;
    mutable std::deque<TrapLogEntry> trapLogCache_;
    mutable bool trapLogDirty_ = true;

    // Sync GrafPort structs between emulated RAM and QuickDraw engine
    void initGrafPortStruct(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect, bool isColor = false);
    void syncQuickDrawFromPort(uint32_t portPtr);
    void syncPortFromQuickDraw(uint32_t portPtr);
    void syncControlRecordToRam(const HLEControl& c);
    void syncControlRecordFromRam(HLEControl& c);
    int32_t callControlDefProc(HLEControl& c, int16_t message, uint32_t param, bool* okOut = nullptr);
    void initWindowDefProc(HLEWindow& w);
    void syncWindowRecordToRam(const HLEWindow& w);
    void syncWindowRegionsFromWDEF(HLEWindow& w);
    int32_t callWindowDefProc(HLEWindow& w, int16_t message, uint32_t param, bool* okOut = nullptr);
    bool callListDefProc(HLEList& lst, int16_t message, bool selected,
                         const MacRect* cellRect, uint32_t cellVal,
                         int16_t dataOffset, int16_t dataLen);
    void drawControl(HLEControl& c);
    void drawWindowChrome(HLEWindow& w, bool active, bool eraseContent);
    void drawGrowIcon(HLEWindow& w, bool active);
    void syncListRecordToRam(HLEList& lst);
    void syncWindowListLinks();
    void clampListScroll(HLEList& lst);
    void drawList(HLEList& lst);

    // Font Manager metrics & lookup helpers
    int16_t resolveFontNum(const std::string& name) const;
    std::string resolveFontName(int16_t fontNum) const;
    bool isRealFont(int16_t fontNum, int16_t size) const;
    const ResourceEntry* findAppFontResource(int16_t fontID, int16_t txSize) const;
    bool queryAppFontCharMetrics(int16_t fontID, int16_t txSize, uint8_t ch,
                                 int16_t& outWidth, uint16_t* outFRectH = nullptr,
                                 uint16_t* outAscent = nullptr, int16_t* outDescent = nullptr,
                                 int16_t* outLeading = nullptr, int16_t* outWidMax = nullptr) const;
    bool tryDrawAppFontGlyph(uint8_t ch);
    int measureCharWidth(int16_t font, int16_t size, uint8_t face, uint8_t ch) const;
    int measureTextWidth(int16_t font, int16_t size, uint8_t face, const uint8_t* bytes, size_t len) const;
    void computeFontInfo(int16_t font, int16_t size, uint8_t face,
                         int16_t& ascent, int16_t& descent, int16_t& widMax, int16_t& leading) const;

    HLEWindow* findWindowByPtr(uint32_t ptr);
    HLEWindow* frontWindow();
    HLEDialog* findDialogByPtr(uint32_t ptr);
    HLEList* findListByHandle(uint32_t h);
    uint32_t createDialogInternal(uint32_t dStorage, const MacRect& bounds, const std::string& title,
                                  bool visible, int16_t procID, bool goAway, uint32_t refCon,
                                  uint32_t itemsHandle, const std::vector<uint8_t>* rawDitl);
    void parseDitlItems(HLEDialog& dlg, const uint8_t* data, size_t len,
                        bool append = false, int16_t dx = 0, int16_t dy = 0);
    bool callStdFilterProc(uint32_t dlgPtr, uint32_t evPtr, uint32_t itemHitPtr);
    bool handleDialogDispatch();
    void initWindowStateData(const HLEWindow& w);
    void applyWindowResize(uint32_t wPtr, const MacRect& newContent, bool fUpdate, bool bringToFront);
    void invalWindowRect(HLEWindow& w, const MacRect& r, bool isLocal);
    void validWindowRect(HLEWindow& w, const MacRect& r, bool isLocal);
    void drawDialog(uint32_t dlgPtr);
    void redrawDesktopAndWindows();
    const ResourceEntry* findAppResource(uint32_t type, int16_t id) const;
    uint32_t loadCodeSegment(int16_t segID);
    uint32_t finalizeLoadedCodeSegment(int16_t segID, uint32_t codeHandle);
    uint32_t loadResourceHandle(uint32_t type, int16_t id);
    uint16_t resolveGetSetTrapKey(uint16_t op, uint16_t d0) const;
    static uint32_t romTrampolineForTrap(uint16_t fullOp);
    void dispatchSoundCommand(uint32_t chan, uint32_t cmdPtr);
    void invokeSndCallBackProc(uint32_t procAddr, uint32_t chan, uint32_t cmdPtr);
    void initDeviceUnitTable();
    uint32_t findDCtlEntry(int16_t refNum) const;
    void updateDCtlFlags(int16_t refNum, uint16_t setMask, uint16_t clearMask, bool touchTicks = false);
    void invokeDoubleBackProc(uint32_t procAddr, uint32_t chan, uint32_t dbPtr);
    void callUserItemProc(uint32_t procAddr, uint32_t dlgPtr, int16_t itemNo);
    bool callMenuDefProc(uint32_t procAddr, int16_t msg, uint32_t menuH,
                         uint32_t rectPtr, uint32_t hitPt, uint32_t whichItemPtr);
    void callControlActionProc(uint32_t procAddr, uint32_t ctrlHandle, int16_t partCode, bool noArgs = false);
    void callTimeMgrProc(uint32_t procAddr, uint32_t tmTaskPtr);
    int16_t invokeAEHandlerProc(uint32_t procAddr, uint32_t aePtr, uint32_t replyPtr, uint32_t refCon);
    void invokeNMResponseProc(uint32_t procAddr, uint32_t nmRecPtr);
    void pumpTimeManagerTasks();
    void pumpNotifications();
    void pumpDoubleBufferAudio();
    uint32_t createAEDescHandle(const AEDescStore& store);
    void disposeAEDescRecursive(uint32_t h);
    uint32_t cloneAEDescHandle(uint32_t h);
    bool readAEDescItem(uint32_t descPtr, AEDescItem& out);
    uint32_t makeAEDescHandleFromItem(const AEDescItem& item);
    int16_t dispatchAppleEventDesc(uint32_t aeDescPtr, uint32_t replyDescPtr, uint32_t evClass, uint32_t evID);
    struct AECoercionEntry {
        uint32_t fromType = 0;
        uint32_t toType = 0;
        uint32_t proc = 0;
        uint32_t refCon = 0;
        bool fromIsDesc = false;
        bool isSys = false;
    };
    struct AESpecialEntry {
        uint32_t functionClass = 0;
        uint32_t proc = 0;
        bool isSys = false;
    };
    std::vector<AECoercionEntry> aeCoercionHandlers_;
    std::vector<AESpecialEntry> aeSpecialHandlers_;
    uint32_t aeCurrentEventType_ = 0;
    uint32_t aeCurrentEventHandle_ = 0;
    uint8_t aeInteractionLevel_ = 0;
    uint64_t aeSendCount_ = 0;
    uint64_t aeDispatchCount_ = 0;

    // Icon Utilities (_IconDispatch 0xABC9): icon suites, Finder labels, plotting & hit-testing
    struct IconSuiteRec {
        std::vector<std::pair<uint32_t, uint32_t>> icons; // (ResType, data handle)
        std::vector<uint32_t> resHandles;                  // handles owned by the Resource Manager
        int16_t label = 0;
    };
    struct FinderLabel {
        uint16_t r = 0, g = 0, b = 0;
        std::string name;
    };
    using IconFamilyBytes = std::vector<std::pair<uint32_t, std::vector<uint8_t>>>;
    std::unordered_map<uint32_t, IconSuiteRec> iconSuites_;
    std::array<FinderLabel, 8> finderLabels_{};
    uint64_t iconPlotCount_ = 0;
    void resetFinderLabels();
    IconFamilyBytes iconFamilyFromID(int16_t resID);
    IconFamilyBytes iconFamilyFromSuite(uint32_t suite);
    bool plotIconFamily(const MacRect& rect, int16_t align, int16_t transform,
                        const IconFamilyBytes& fam, int16_t suiteLabel);
    bool iconFamilyHitMask(const MacRect& iconRect, int16_t align, const IconFamilyBytes& fam,
                           MacRect& dst, std::vector<uint8_t>& mask, int& size) const;
    bool handleIconDispatch();
    // Sound Manager 3.x SoundConverter instances (_SoundDispatch 0xA800, selectors 0x0018) & Palette update flags
    std::unordered_map<uint32_t, MacAudio::SoundConverterState> soundConverters_;
    uint32_t nextSoundConverter_ = 0x53430001u; // 'SC' tagged opaque refs
    std::unordered_map<uint32_t, int16_t> paletteUpdates_;
    bool handleSoundConverter(uint32_t d0);
    void drawColorPickerDialog();
    bool handlePack12ColorPicker();
    bool handleGetColorCommon(bool viaPack12);

    bool isInteractiveModal() const;
    int16_t hitTestControlPart(const HLEControl& c, int16_t lh, int16_t lv) const;
    MacRect computeMenuRect(const HLEMenu& m, int left, int top, int minW) const;
    void drawStandardMenuBox(const HLEMenu& m, const MacRect& mr, int16_t hiItem);
    void saveMenuPixels(const MacRect& r, bool isSub);
    void restoreMenuPixels(bool isSub);
    void drawAlertBox(uint16_t trapOp, const MacRect& bounds, const std::vector<HLEDialogItem>& items);
    void refreshStdFileEntries();
    void drawStdFileDialog();
    void writeStdFileReply(uint32_t replyPtr, bool isPut, bool isStd7, bool good,
                           int32_t dirId, const std::string& name, uint32_t fileType);

    // Live TextEdit (TE*) helpers
    struct TELine {
        size_t start = 0;
        size_t end = 0;
        int16_t yTop = 0;
        int16_t height = 0; // styled TE: tallest style on the line (0 => TERec.lineHeight)
        int16_t ascent = 0; // styled TE: largest ascent on the line
    };
    // Styled TextEdit (TEStyleNew 0xA83E / _TEDispatch 0xA83D): one TextStyle per character, mirrored into
    // the guest TEStyleRec (runs + styleTab + lhTab + nullStyle) after every edit.
    struct TEStyleEntry {
        int16_t font = 0;
        uint8_t face = 0;
        int16_t size = 12;
        uint16_t r = 0, g = 0, b = 0;
        bool operator==(const TEStyleEntry& o) const {
            return font == o.font && face == o.face && size == o.size && r == o.r && g == o.g && b == o.b;
        }
    };
    struct TEStyleState {
        std::vector<TEStyleEntry> chars;
        TEStyleEntry base;
        TEStyleEntry nullStyle;
        bool hasNullStyle = false;
        std::string lastText;
        uint32_t styleH = 0, styleTabH = 0, lhTabH = 0, nullStH = 0, nullScrapH = 0;
        uint16_t features = 0;
        std::unordered_map<int16_t, uint32_t> hooks;
    };
    std::unordered_map<uint32_t, TEStyleState> teStyles_;
    std::unordered_map<uint32_t, bool> teAutoView_;
    std::vector<TEStyleEntry> teStyleScrap_;
    std::string teStyleScrapText_;
    uint16_t teUnstyledFeatures_ = 0;
    bool teIsStyled(uint32_t hTE) const { return teStyles_.count(hTE & 0x00FFFFFFu) != 0; }
    TEStyleEntry teStyleAt(uint32_t hTE, size_t off) const;
    void teStyleMetrics(const TEStyleEntry& s, int16_t& height, int16_t& ascent) const;
    int teOffsetX(uint32_t hTE, const std::string& text, const TELine& ln, size_t off) const;
    void teStyleSyncText(uint32_t hTE, const std::string& newText);
    void teStyleWriteGuest(uint32_t hTE);
    void teStyleReadGuest(uint32_t hTE, uint32_t styleH);
    void teCaptureStyleScrap(uint32_t hTE, size_t a, size_t b);
    void teDisposeStyles(uint32_t hTE);
    std::vector<TELine> teLayoutLinesStyled(uint32_t hTE, const std::string& text) const;
    void teDrawStyledLines(uint32_t hTE, const std::string& text, const std::vector<TELine>& lines,
                           const MacRect& dest, int16_t just, size_t selStart, size_t selEnd, bool active);
    std::string teReadText(uint32_t hTE) const;
    void teWriteText(uint32_t hTE, const std::string& text);
    std::vector<TELine> teLayoutLines(uint32_t hTE, const std::string& text) const;
    int16_t tePointToOffset(uint32_t hTE, MacPoint localPt) const;
    void teDraw(uint32_t hTE, const MacRect* updateRect = nullptr);

    // Helper to convert QuickDraw Region handle -> bounding MacRect
    MacRect regionToRect(uint32_t rgnHandle) const;
    uint32_t createRectRegion(const MacRect& r);
    void setRegionRect(uint32_t rgnHandle, const MacRect& r);

    // Trap category handlers
    bool handleOSTrap(uint16_t op);
    bool handleQuickDrawTrap(uint16_t op);
    bool handleWindowTrap(uint16_t op);
    bool handleMenuTrap(uint16_t op);
    bool handleEventTrap(uint16_t op);
    bool handleResourceTrap(uint16_t op);
    bool handleControlDialogTrap(uint16_t op);
    bool handleUtilityTrap(uint16_t op);

    // Drag Manager (_DragDispatch / 0xABED) state
    struct DragFlavorData {
        uint32_t flavorType = 0;
        uint32_t flags = 0;
        std::vector<uint8_t> data;
    };
    struct DragItemRecord {
        uint32_t itemRef = 0;
        MacRect bounds{};
        std::vector<DragFlavorData> flavors;
    };
    struct DragSessionRecord {
        uint32_t id = 0;
        uint32_t attrs = 0;
        MacPoint mousePt{};
        std::vector<DragItemRecord> items;
    };
    std::unordered_map<uint32_t, DragSessionRecord> dragSessions_;
    uint32_t nextDragRef_ = 0x00400001u;
    uint32_t intl0Handle_ = 0;
    uint32_t intl1Handle_ = 0;
    uint32_t intl2Handle_ = 0;
    uint32_t intl4Handle_ = 0;

    // Classic Mac OS 7.5.5 Sound Manager per-channel state
    struct SndChannelState {
        uint32_t ptr = 0;
        uint16_t synth = 0;
        uint32_t init = 0;
        uint32_t callBackProc = 0;
        uint32_t volume = 0x01000100u; // right<<16 | left (1.0 / 1.0)
        uint32_t rate = 0x00010000u;   // Fixed 16.16 (1.0x)
        bool busy = false;
        bool paused = false;
        bool disposed = false;
        bool owned = false;
    };
    std::unordered_map<uint32_t, SndChannelState> soundChannels_;

    // Classic Mac OS 7.5.5 Device Manager Unit Table (UTableBase $011C / UnitNtryCnt $01D2)
    static constexpr uint16_t kUnitTableCount = 64;
    uint32_t uTableBase_ = 0;

    // Balloon Help Manager (_Pack14 / 0xA830) state
    bool hmBalloonsEnabled_ = false;
    bool hmBalloonVisible_ = false;
    int16_t hmFont_ = FONT_GENEVA;
    uint16_t hmFontSize_ = 9;
    uint32_t hmHelpMenuHandle_ = 0;
    uint32_t hmBalloonWindowPtr_ = 0;
    std::string hmBalloonText_;
    MacRect hmBalloonRect_{};
    int16_t hmDialogResID_ = -1;
    std::unordered_map<int16_t, int16_t> hmMenuResIDs_;

    // Edition Manager (_EditionMgr / 0xA82D) state
    struct EditionSectionInfo {
        uint32_t handle = 0;
        int8_t kind = 0; // 0 = stSubscriber, 1 = stPublisher
        int16_t mode = 0;
        int32_t sectionID = 0;
        uint32_t mdDate = 0;
        bool registered = false;
        int16_t vRefNum = MacVFS::DEFAULT_VREFNUM;
        int32_t parID = MacVFS::ROOT_DIR_ID;
        std::string fileName;
        int16_t docVRef = MacVFS::DEFAULT_VREFNUM;
        int32_t docParID = MacVFS::ROOT_DIR_ID;
        std::string docName;
    };
    struct EditionContainerData {
        uint32_t crDate = 0;
        uint32_t mdDate = 0;
        uint32_t creator = 0;
        uint32_t type = 0x65647470u; // 'edtp'
        std::unordered_map<uint32_t, std::vector<uint8_t>> formats;
    };
    struct OpenEditionHandle {
        uint32_t refNum = 0; // authentic 32-bit EditionRefNum Handle
        std::string key;
        bool forWrite = false;
        uint32_t sectionHandle = 0;
        std::unordered_map<uint32_t, uint32_t> marks;
        std::unordered_map<uint32_t, std::vector<uint8_t>> stagedFormats;
    };
    bool editionMgrInited_ = false;
    std::unordered_map<uint32_t, EditionSectionInfo> editionSections_;
    std::unordered_map<std::string, EditionContainerData> editionContainers_;
    std::unordered_map<uint32_t, OpenEditionHandle> openEditions_;

    // QuickTime Movie Toolbox (_MovieToolbox / 0xAAAA) state
    struct HLEMovie {
        uint32_t id = 0;
        int32_t timeScale = 600;
        int32_t duration = 6000;
        int32_t timeValue = 0;
        bool playing = false;
        bool done = false;
        int16_t volume = 0x0100;
        MacRect box{0, 0, 240, 320};
        uint32_t gworld = 0;
        uint32_t gdHandle = 0;
        uint32_t lastTaskTick = 0;
    };
    bool moviesEntered_ = false;
    int16_t moviesLastErr_ = 0;
    int16_t moviesStickyErr_ = 0;
    std::unordered_map<uint32_t, HLEMovie> movies_;
    uint32_t nextMovieId_ = 0x00500001u;
    std::unordered_map<int16_t, std::string> openMovieFiles_;
    int16_t nextMovieFileRef_ = 300;

    // 68k Threads Manager (_ThreadDispatch / 0xABF2) state
    struct MacThreadRecord {
        uint32_t id = 0;
        uint32_t style = 1; // kCooperativeThread
        uint32_t entry = 0;
        uint32_t param = 0;
        uint32_t stackSize = 16384;
        uint16_t state = 0; // 0=kReadyThreadState, 1=kStoppedThreadState, 2=kRunningThreadState
    };
    std::unordered_map<uint32_t, MacThreadRecord> threads_;
    uint32_t currentThreadId_ = 2; // kApplicationThreadID
    uint32_t nextThreadId_ = 3;
    int threadCriticalDepth_ = 0;
    uint32_t threadPoolCount_ = 0;
    void resetThreadsState();

    // Classic Serial / Comm Driver state (.AIn=-6, .AOut=-7, .BIn=-8, .BOut=-9)
    struct SerialPortConfig {
        uint16_t baudConfig = 0;
        uint32_t baudRate = 9600;
        bool dtrAsserted = false;
        bool breakAsserted = false;
        std::array<uint8_t, 8> handshake{};
    };
    SerialPortConfig serialPorts_[2]{}; // 0 = Modem (.AIn/.AOut), 1 = Printer (.BIn/.BOut)

    // Offscreen GWorld (_QDExtensions / 0xAB1D) state (1/2/4/8/16/32-bit depths)
    struct HLEGWorld {
        uint32_t gwPtr = 0;
        uint32_t pmHandle = 0;
        uint32_t gdHandle = 0;
        bool ownsGDevice = false;
        uint32_t pixBuf = 0;
        int16_t pixelDepth = 8;
        uint32_t rowBytes = 0;
        MacRect bounds{};
    };
    std::unordered_map<uint32_t, HLEGWorld> gworlds_;
    std::unordered_map<uint32_t, uint32_t> pixMapStates_;

    // Text Services Manager (_TSMDispatch / 0xAA54) state
    struct TSMDocumentRecord {
        uint32_t id = 0;
        bool active = false;
        bool useInputWindow = false;
        uint32_t refCon = 0;
    };
    bool tsmAwareApp_ = false;
    std::unordered_map<uint32_t, TSMDocumentRecord> tsmDocs_;
    uint32_t activeTsmDocId_ = 0;
    uint32_t nextTsmDocId_ = 0x00700001u;
    int16_t tsmScript_ = 0;
    int16_t tsmLang_ = 0;

    // MacTCP .IPP (-10), Slot Manager (0xA06E), & .Display_Video (-49) state
    struct MacTCPStream {
        uint32_t streamPtr = 0;
        uint8_t state = 0; // 0 = closed, 2 = listen
        uint32_t remoteHost = 0;
        uint16_t remotePort = 0;
        uint16_t localPort = 0;
    };
    std::unordered_map<uint32_t, MacTCPStream> tcpStreams_;
    uint16_t videoDriverMode_ = 131; // 128=1bpp..131=8bpp, 132=16bpp, 133=32bpp
    bool videoDriverGray_ = false;
    uint32_t videoDriverGammaPtr_ = 0;
    uint32_t slotVideoRsrcPtr_ = 0;

    // Picture Utilities Package (_PictUtilDispatch / 0xA831) state
    struct PictInfoSession {
        uint32_t id = 0;
        uint16_t verb = 0;
        int16_t colorsRequested = 256;
        int16_t maxDepth = 1;
        uint32_t maxHRes = 0x00480000u;
        uint32_t maxVRes = 0x00480000u;
        bool hasRect = false;
        MacRect bounds{};
        uint32_t textCount = 0;
        uint32_t lineCount = 0;
        uint32_t rectCount = 0;
        uint32_t rRectCount = 0;
        uint32_t ovalCount = 0;
        uint32_t arcCount = 0;
        uint32_t polyCount = 0;
        uint32_t regionCount = 0;
        uint32_t bitMapCount = 0;
        uint32_t pixMapCount = 0;
        uint32_t commentCount = 0;
        std::vector<MacRGB16> uniquePalette;
    };
    std::unordered_map<uint32_t, PictInfoSession> pictInfoSessions_;
    uint32_t nextPictInfoId_ = 0x00900001u;

    // AppleTalk (.MPP=-12, .ATP=-11, .XPP=-41) & CommToolbox (0xA08B) state
    struct NBPNameEntry {
        uint32_t ntQElPtr = 0;
        std::string obj;
        std::string type;
        std::string zone;
        uint8_t socket = 128;
    };
    std::vector<NBPNameEntry> nbpNames_;
    bool atalkSelfSend_ = false;
    uint8_t nextAtalkSkt_ = 128;
    std::vector<uint32_t> crmQueue_;
    uint32_t crmHeaderPtr_ = 0;
    bool crmInited_ = false;
    bool cmInited_ = false;
    bool tmInited_ = false;
    bool ftInited_ = false;

    // Vertical Retrace Manager (_VInstall/_VRemove/_SlotVInstall/_SlotVRemove, VBLQueue @ 0x0160)
    struct VBLTaskEntry {
        uint32_t taskPtr = 0;
        int16_t slot = -1; // -1 = system VBL queue
    };
    std::vector<VBLTaskEntry> vblTasks_;
    uint32_t sysVblNode_ = 0; // Resident system VBLTask at head of VBLQueue (0x0160)
    uint64_t vblCallbackCount_ = 0;
    void pumpVBLTasks();
    void syncVBLQueueHeader();
    bool callGuestRegisterProc(uint32_t procAddr, uint32_t a0, uint32_t d0, int budget = 250000);

    // Deferred Task Manager (_DTInstall 0xA082, DTQueue @ 0x0D92)
    struct DeferredTaskEntry {
        uint32_t taskPtr = 0;
        uint32_t dtAddr = 0;
        uint32_t dtParam = 0;
    };
    std::vector<DeferredTaskEntry> dtQueue_;
    uint64_t dtRunCount_ = 0;
    void syncDTQueueHeader();
    void pumpDeferredTasks();
    bool callDeferredTaskProc(uint32_t procAddr, uint32_t dtParam, int budget = 250000);

    // Speech Synthesis Manager (_SoundDispatch 0xA800, D0.low = 0x000C)
    struct SpeechChannelRec {
        uint32_t id = 0;            // SpeechChannel pointer (0 = system channel used by SpeakString)
        int audioIndex = 0;
        int voiceIdx = 0;
        uint32_t rate = 0x00B40000u;  // Fixed words-per-minute (180.0)
        uint32_t pitch = 0x002E0000u; // Fixed MIDI pitch (46.0)
        uint32_t busyUntilTick = 0;
        uint32_t startTick = 0;
        bool paused = false;
        uint32_t pausedRemainTicks = 0;
        std::string text;
        uint32_t refCon = 0;
    };
    std::unordered_map<uint32_t, SpeechChannelRec> speechChannels_;
    SpeechChannelRec systemSpeech_{};
    int nextSpeechAudioIndex_ = 1;
    std::string lastSpokenText_;
    uint64_t speechUtteranceCount_ = 0;
    bool handleSpeechManager();
    void startSpeaking(SpeechChannelRec& ch, const std::string& text);
    void stopSpeaking(SpeechChannelRec& ch);
    bool isSpeechActive(const SpeechChannelRec& ch) const;

    // Shutdown Manager (_ShutDown 0xA895) & Power Manager (_PMgrOp 0xA085, _SleepQ 0xA08A, _PowerDispatch 0xA09E)
    struct ShutdownProcEntry {
        uint32_t proc = 0;
        uint16_t flags = 0;
    };
    std::vector<ShutdownProcEntry> shutdownProcs_;
    int shutdownRequested_ = 0;
    std::vector<uint32_t> sleepQueue_;
    bool cpuIdleEnabled_ = true;
    uint32_t lastIdleUpdateTick_ = 0;
    bool serialPowerA_ = true;
    bool serialPowerB_ = true;
    uint8_t sleepTimeout_ = 15;
    uint8_t hardDiskTimeout_ = 10;
    bool handleShutDown();

    bool isAppleMenu(const HLEMenu& m) const;
    HLEMenu effectiveMenuForDisplay(const HLEMenu& m) const;

    // Specialized dispatcher helpers
    bool handleQDExtensions();
    bool handleTSMDispatch();
    bool handleSlotManager();
    bool handlePictUtilDispatch();
    bool handleCommToolboxDispatch();
    bool handleAliasDispatch();
    bool handleDisplayDispatch();
    bool handleDragDispatch();
    bool handlePack6Intl();
    bool handlePack14Help();
    bool handleEditionMgr();
    bool handleMovieToolbox();
    bool handleThreadDispatch();
    bool handlePack0ListMgr();
    bool handlePrGlue();
    bool handleComponentDispatch();
    bool handleAppleEvents();
    bool handleScriptUtil();
    bool handleSoundDispatch();
    bool handlePaletteDispatch();
    bool handleCompressionDispatch();
    bool handlePack3StdFile();
    bool handleTEDispatch();
};

} // namespace mac
