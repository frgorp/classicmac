#pragma once

#include "color_qd.h"
#include "disk_loader.h"
#include "mac_audio.h"
#include "mac_vfs.h"
#include "memory.h"
#include "pef_loader.h"
#include "pict_decoder.h"
#include "ppc.h"
#include "quickdraw.h"
#include "resource_mgr.h"
#include <array>
#include <set>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mac {

class WebEngine;

struct PPCColorCursor {
    std::array<uint32_t, 256> rgba{}; // 0xAARRGGBB packed (alpha==0 -> transparent)
    int16_t hotH = 0;
    int16_t hotV = 0;
};

struct PPCEvent {
    uint16_t what      = 0;
    uint32_t message   = 0;
    uint32_t when      = 0;
    MacPoint where     = {0, 0};
    uint16_t modifiers = 0x0080; // btnState = up
    uint32_t evQElPtr  = 0;      // Live 22-byte EvQEl RAM block for PPostEvent
};

struct PPCWindow {
    uint32_t ptr = 0; // WindowPtr in emulated RAM (GrafPort/CGrafPort + WindowRecord = 156 bytes)
    MacRect  contentRect{};
    std::string title;
    bool     visible     = true;
    bool     hilited     = true;
    bool     hasGoAway   = true;
    int16_t  procID      = 0;
    uint32_t refCon      = 0;
    bool     needsUpdate = true;
    bool     isColorPort = false;
    bool     frameDrawn  = false;
    bool     zoomed      = false;
    bool     collapsed   = false;
    uint32_t rootControl = 0;
};

struct PPCMenuItem {
    std::string text;
    char    cmdKey      = 0;
    uint8_t markChar    = 0;
    uint8_t style       = 0;
    uint8_t icon        = 0;
    bool    enabled     = true;
    bool    checked     = false;
    bool    isSeparator = false;
};

struct PPCMenu {
    uint32_t handle = 0;
    int16_t  menuID = 0;
    std::string title;
    std::vector<PPCMenuItem> items;
};

struct PPCControl {
    uint32_t handle        = 0;
    uint32_t windowPtr     = 0;
    uint32_t parentControl = 0;
    MacRect  rect{};
    std::string title;
    bool     visible       = true;
    bool     active        = true;
    int16_t  value         = 0;
    int16_t  minVal        = 0;
    int16_t  maxVal        = 1;
    int16_t  procID        = 0;
    uint8_t  hilite        = 0;
    uint32_t refCon        = 0;
    uint32_t actionProc    = 0;
    uint32_t popupMenuH    = 0;   // popupMenuProc (1008..1023): attached MenuHandle
    int16_t  popupTitleWidth = 0; // popup title column width (from the original max at NewControl)
};

struct PPCDialogItem {
    int16_t  itemType = 0;
    MacRect  box{};
    uint32_t handle   = 0;
    std::string text;
    bool     hidden   = false;
};

struct PPCDialog {
    uint32_t ptr = 0;
    MacRect  bounds{};
    int16_t  procID       = 1;
    std::string title;
    bool     visible      = true;
    uint32_t itemsHandle  = 0;
    int16_t  defaultItem  = 1;
    int16_t  cancelItem   = 0;
    int16_t  activeEditItem = 0;
    bool     tracksCursor = false;
    std::vector<PPCDialogItem> items;
};

struct PPCList {
    uint32_t handle        = 0;
    uint32_t windowPtr     = 0;
    MacRect  rView{};
    MacRect  dataBounds{};
    MacPoint cellSize      = {16, 100};
    int16_t  scrollRow     = 0;
    int16_t  scrollCol     = 0;
    int16_t  lastRow       = -1;
    int16_t  lastCol       = -1;
    uint32_t lastClickTick = 0;
    bool     drawMode      = true;
    bool     active        = true;
    bool     hasVScroll    = false;
    bool     hasHScroll    = false;
    uint8_t  selFlags      = 0;
    std::unordered_map<uint32_t, std::vector<uint8_t>> cells;
    std::unordered_map<uint32_t, bool> selected;
};

struct PPCTERec {
    uint32_t handle        = 0;
    uint32_t hText         = 0;
    uint32_t inPort        = 0;
    MacRect  destRect{};
    MacRect  viewRect{};
    std::string text;
    int32_t  selStart      = 0;
    int32_t  selEnd        = 0;
    int32_t  anchor        = 0;
    int16_t  just          = 0; // 0=left, 1=center, -1=right
    int16_t  txFont        = FONT_GENEVA;
    int16_t  txSize        = 12;
    uint8_t  txFace        = 0;
    int16_t  lineHeight    = 14;
    int16_t  fontAscent    = 11;
    bool     active        = false;
    bool     caretVisible  = true;
    uint32_t lastBlinkTick = 0;
    std::vector<int32_t> lineStarts;
    // Styled TextEdit (TEStyleNew): per-character TextStyle runs + null-selection style
    struct Style {
        int16_t  font  = FONT_GENEVA;
        uint8_t  face  = 0;
        int16_t  size  = 12;
        RGBColor color{0, 0, 0};
        bool operator==(const Style& o) const {
            return font == o.font && face == o.face && size == o.size &&
                   color.r == o.color.r && color.g == o.color.g && color.b == o.color.b;
        }
    };
    bool     styled = false;
    bool     autoView = false;
    uint16_t featureFlags = 0;
    std::vector<Style> charStyles;   // parallel to text when styled
    Style              nullStyle{};
    bool               hasNullStyle = false;
};

struct PPCAppleEventDesc {
    uint32_t descType = 0;
    std::vector<uint8_t> data;
    std::unordered_map<uint32_t, PPCAppleEventDesc> params;
    std::vector<PPCAppleEventDesc> items;
};

struct PPCDragFlavor {
    uint32_t type  = 0;
    uint32_t flags = 0;
    std::vector<uint8_t> data;
};

struct PPCDragItem {
    uint32_t itemRef = 0;
    MacRect  bounds{};
    std::vector<PPCDragFlavor> flavors;
};

struct PPCDrag {
    uint32_t ref        = 0;
    MacPoint mouse{};
    int16_t  modifiers  = 0;
    uint32_t attributes = 0; // bit 0: kDragHasLeftSenderWindow
    std::vector<PPCDragItem> items;
};

struct PPCMissingImport {
    std::string library;
    std::string symbol;
    uint64_t    callCount = 0;
};

struct PPCImportInfo {
    std::string library;
    std::string symbol;
    uint64_t    callCount = 0;
    bool        missing   = false;
};

struct PPCCallLogEntry {
    uint32_t    pc = 0;
    uint32_t    lr = 0;
    std::string library;
    std::string symbol;
    uint32_t    count = 1;
    uint64_t    seq   = 0;
    bool        idle  = false;
};

// Classic Mac OS PowerPC CFM Runtime & ABI Bridge:
// Implements InterfaceLib, ControlsLib, WindowsLib, MenusLib, DialogsLib, AppearanceLib,
// SoundLib, DrawSprocketLib, ThreadsLib, StdCLib, MathLib, and Mixed Mode Manager.
class PPCToolbox {
public:
    PPCToolbox(Memory& mem, PPCCPU& cpu, QuickDraw& qd);

    void reset();
    void setAudio(MacAudio* audio) { audio_ = audio; }
    void setWebEngine(WebEngine* web) { web_ = web; }
    WebEngine* webEngine() const { return web_; }

    // Launch a PowerPC or Fat 68k+PPC Mac OS application from dataFork + ResourceFork
    bool launchApplication(const std::string& appName,
                           const std::vector<uint8_t>& dataFork,
                           const ResourceFork& rsrc,
                           std::string& errorMsg,
                           const MountedVolume* mountedVol = nullptr);

    // Launch a pre-built raw PEF container directly (great for tests & direct PEF loading)
    bool launchPEF(const std::string& appName,
                   const std::vector<uint8_t>& pefData,
                   const ResourceFork& rsrc,
                   std::string& errorMsg);

    // Launch a built-in native PowerPC PEF/CFM demo ("graphcalc-ppc", "browser-ppc",
    // "mandelbrot-ppc", "quickdraw-ppc", "bounce-ppc")
    bool launchDemo(const std::string& name, std::string& errorMsg);
    bool launchDemo(const std::string& name) {
        std::string ignoredErr;
        return launchDemo(name, ignoredErr);
    }

    // Register a custom or standard import stub manually (returns stubId, emits [sc;blr;'STUB';id] + TVector)
    uint32_t registerImportStub(const std::string& library, const std::string& symbol,
                                uint32_t* outStubAddr = nullptr, uint32_t* outTvecAddr = nullptr);

    // Create a PEFImportResolver bound to this PPCToolbox instance
    PEFImportResolver makeImportResolver();

    void stopApplication();
    bool isAppRunning() const { return appRunning_; }
    bool isAppCrashed() const { return appCrashed_; }
    const std::string& currentAppName() const { return appName_; }
    const LoadedFragment& loadedFragment() const { return fragment_; }

    // Advance one 60 Hz frame (runs PPC CPU slice up to maxCycles, yields on WaitNextEvent idle)
    void tickFrame(uint32_t maxCycles = 2000000u);

    // Input injection from host
    void postMouseDown(int x, int y, uint16_t modifiers = 0);
    void postMouseUp(int x, int y, uint16_t modifiers = 0);
    void postMouseMove(int x, int y, bool buttonDown);
    void postMouseWheel(int deltaY);
    void postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers = 0);
    void postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers = 0);
    // Directly update a Mac ADB virtual keycode bit (0x00..0x7F) in lm::KeyMap without queuing keyDown/keyUp
    void setKeyMapBit(uint8_t macVk, bool down);

    // Optional host directory for persisting MacVFS Preferences/saved files (empty = purely in-memory)
    void setVfsPersistDir(const std::string& dir) { vfs_.setHostPersistDir(dir); }

    // Direct dispatch entry point (installed on PPCCPU::setImportHandler)
    void handleImportCall(uint32_t stubId);

    // Accessors for subsystems & diagnostics
    ColorQD& colorQD() { return cqd_; }
    const ColorQD& colorQD() const { return cqd_; }
    MacVFS& vfs() { return vfs_; }
    const MacVFS& vfs() const { return vfs_; }
    uint32_t qdGlobalsAddr() const { return qdGlobalsAddr_; }
    uint32_t currentPort() const { return currentPort_; }
    uint32_t ticks() const { return ticks_; }
    const std::string& stdoutBuffer() const { return stdoutBuf_; }
    void clearStdoutBuffer() { stdoutBuf_.clear(); }
    std::vector<PPCMissingImport> missingImports() const;
    std::vector<PPCImportInfo> loadedImports() const;
    std::string formatDiagnostics() const;

    // Active custom 1-bit / color cursor, I-beam text hover & visibility
    const MacCursor* activeCustomCursor() const { return hasCustomCursor_ ? &customCursor_ : nullptr; }
    const PPCColorCursor* activeColorCursor() const { return hasColorCursor_ ? &colorCursor_ : nullptr; }
    bool isOverSelectableText() const;
    const std::string& lastWebCursorName() const { return lastWebCursorName_; }
    bool isCursorHidden() const { return cursorHidden_; }

    // Cross-host <-> PowerPC clipboard callbacks
    std::function<std::string()> onGetClipboard;
    std::function<void(const std::string&)> onSetClipboard;

    // Callback when PPC app calls ExitToShell / exit()
    std::function<void()> onExitToShell;

    // Immersive Fullscreen Mode: injects "Exit Immersive Mode" into running PPC app Apple menu
    void setImmersiveMode(bool active) { immersiveMode_ = active; }
    bool isImmersiveMode() const { return immersiveMode_; }
    std::function<void()> onExitImmersive;

    // Control Strip Manager visibility state (synchronized with SBShowHideControlStrip)
    void setControlStripVisible(bool visible) { controlStripVisible_ = visible; }
    bool isControlStripVisible() const { return controlStripVisible_; }

    // Live CFM Import Call Log (deduplicated idle calls with live xN counter) & Break-on-Event hook
    static constexpr size_t kCallLogCap = 128u;
    const std::deque<PPCCallLogEntry>& callLog() const { return callLog_; }
    // MacWeb (PPC) Bookmarks (title, url) + menu lookup for tests / host UI
    const std::vector<std::pair<std::string, std::string>>& webBookmarks() const { return webBookmarks_; }
    const PPCMenu* menuByID(int16_t id) const {
        for (const auto& m : menus_) if (m.menuID == id) return &m;
        return nullptr;
    }
    void clearCallLog() { callLog_.clear(); }
    bool isIdleInEventLoop() const { return idleInEventLoop_; }
    void setBreakOnEvent(bool enabled) { breakOnEvent_ = enabled; if (!enabled) breakOnEventHit_ = false; }
    bool breakOnEvent() const { return breakOnEvent_; }
    bool consumeBreakOnEventHit() { bool hit = breakOnEventHit_; breakOnEventHit_ = false; return hit; }

    // Mixed Mode PPC -> 68k callback bridge (invoked when CallUniversalProc targets a 68k ProcPtr
    // or a RoutineDescriptor with ISA == kM68kISA (0), such as Wolfenstein 3D's 68k MDRV #11 synth!)
    using M68kCallBridge = std::function<uint32_t(uint32_t proc68k, uint32_t procInfo,
                                                  const uint32_t* args, int nargs)>;
    void setM68kCallBridge(M68kCallBridge bridge) { m68kCallBridge_ = std::move(bridge); }
    // Optional per-frame 68k tick hook (pumps 68k MDRV double-buffer music/VBL while PPC app runs)
    void setM68kFrameTick(std::function<void()> hook) { m68kFrameTick_ = std::move(hook); }
    // Reverse Mixed Mode (68k -> PPC): invoke a PPC RoutineDescriptor (0xAAFE) hit by M68kCPU
    bool invokePPCRoutineDescriptor(uint32_t rdAddr, const uint32_t* args, uint32_t argCount, uint32_t& outResult);

    // PowerPC CFM ABI argument / return helpers (public for modular dispatch helpers)
    inline uint32_t argU32(uint32_t idx) const {
        if (idx < 8u) return cpu_.gpr[3u + idx];
        return mem_.read32(cpu_.gpr[1] + 24u + idx * 4u);
    }
    inline int32_t  argI32(uint32_t idx) const { return static_cast<int32_t>(argU32(idx)); }
    inline uint16_t argU16(uint32_t idx) const { return static_cast<uint16_t>(argU32(idx) & 0xFFFFu); }
    inline int16_t  argI16(uint32_t idx) const { return static_cast<int16_t>(argU32(idx) & 0xFFFFu); }
    inline bool     argBool(uint32_t idx) const { return (argU32(idx) & 0xFFu) != 0u; }
    inline double   argF64(uint32_t fpIdx) const { return cpu_.fpr[1u + (fpIdx & 15u)]; }
    inline float    argF32(uint32_t fpIdx) const { return static_cast<float>(cpu_.fpr[1u + (fpIdx & 15u)]); }

    inline void retU32(uint32_t v) { cpu_.gpr[3] = v; }
    inline void retI32(int32_t v)  { cpu_.gpr[3] = static_cast<uint32_t>(v); }
    inline void retI16(int16_t v)  { cpu_.gpr[3] = static_cast<uint32_t>(static_cast<int32_t>(v)); }
    inline void retBool(bool v)    { cpu_.gpr[3] = v ? 1u : 0u; }
    inline void retU64(uint64_t v) { cpu_.gpr[3] = static_cast<uint32_t>(v >> 32); cpu_.gpr[4] = static_cast<uint32_t>(v & 0xFFFFFFFFu); }
    inline void retI64(int64_t v)  { retU64(static_cast<uint64_t>(v)); }
    inline void retF64(double d)   { cpu_.fpr[1] = d; }
    inline void retF32(float f)    { cpu_.fpr[1] = static_cast<double>(f); }

    // Read/write null-terminated C strings in emulated RAM
    std::string readCString(uint32_t addr, size_t maxLen = 65536) const;
    void writeCString(uint32_t addr, const std::string& s, size_t maxBufSize = 0);

    // Mixed Mode helpers: unwrap a RoutineDescriptor UPP (0xAAFE) to PPC TVector or 68k ProcPtr
    uint32_t resolveUPPToTVector(uint32_t upp) const;
    bool     resolveUPPToM68k(uint32_t upp, uint32_t fallbackProcInfo,
                              uint32_t& outProc68k, uint32_t& outProcInfo) const;
    uint32_t createRoutineDescriptor(uint32_t tvecAddr, uint32_t procInfo, uint8_t isa = 1u);
    uint32_t createFatRoutineDescriptor(uint32_t m68kProc, uint32_t ppcProc, uint32_t procInfo);

    // Draw app chrome (menu bar + windows)
    void drawAppChrome();
    void drawAppMenuBar();

private:
    using HandlerFn = void (*)(PPCToolbox&);

    struct StubBinding {
        std::string library;
        std::string symbol;
        HandlerFn   fn        = nullptr;
        uint64_t    callCount = 0;
        bool        missing   = false;
    };

    struct StdioFile {
        uint32_t ptr = 0; // Emulated RAM FILE* address
        int16_t  vfsRefNum = 0;
        bool     isMemory = false;
        bool     readable = true;
        bool     writable = false;
        bool     eof = false;
        bool     err = false;
        int      ungetChar = -1;
        uint32_t memPos = 0;
        std::vector<uint8_t> memBuf;
    };

    Memory&    mem_;
    PPCCPU&    cpu_;
    QuickDraw& qd_;
    ColorQD    cqd_;
    MacVFS     vfs_;
    MacAudio*  audio_ = nullptr;
    WebEngine* web_   = nullptr;

    LoadedFragment fragment_;
    std::vector<CfrgMember> appCfrgMembers_;
    std::vector<uint8_t> appDataFork_;
    std::unordered_map<std::string, std::pair<uint32_t, uint32_t>> loadedSubFrags_; // name -> (connID, mainTvec)
    std::string    appName_;
    bool           appRunning_ = false;
    bool           appCrashed_ = false;
    uint32_t       ticks_      = 0;
    std::chrono::steady_clock::time_point launchTime_{};
    int            consecutiveNullEvents_ = 0;

    // Dense 1-based stub table (index == stubId) for O(1) dispatch
    std::vector<StubBinding> stubs_;
    // Registry of canonical symbol name -> HandlerFn
    std::unordered_map<std::string, HandlerFn> handlerTable_;

    // QuickDraw & global data exports in emulated RAM
    uint32_t qdGlobalsAddr_ = 0; // 206-byte QDGlobals (thePort at +202)
    uint32_t errnoAddr_     = 0;
    uint32_t stdFilesAddr_  = 0; // stdin/stdout/stderr FILE structs
    uint32_t piConstAddr_   = 0;
    uint32_t nanConstAddr_  = 0;
    uint32_t infConstAddr_  = 0;
    uint32_t currentPort_   = 0;
    uint32_t screenPort_    = 0;
    uint32_t wMgrPort_      = 0;
    bool     resLoadEnabled_ = true;

    // Standard Mac UI state
    std::vector<PPCWindow>  windows_;
    std::vector<PPCMenu>    menus_;       // All loaded/created menus
    std::vector<uint32_t>   menuBar_;     // Menu handles inserted into top menu bar (beforeID != -1)
    std::vector<PPCControl> controls_;
    std::vector<PPCDialog>  dialogs_;
    std::unordered_map<uint32_t, uint32_t> winColorTables_; // winPtr (0=default) -> WCTabHandle
    std::unordered_map<uint32_t, uint32_t> auxWinHandles_;  // winPtr (0=default) -> AuxWinHandle
    std::unordered_map<uint32_t, uint32_t> pixMapStates_;   // PixMapHandle -> GWorld pixels state flags
    uint32_t                deskCPatHandle_ = 0;
    uint32_t                stdFilterTVec_  = 0;
    std::vector<PPCList>    lists_;
    std::string             paramText_[4];
    std::deque<PPCEvent>    events_;
    MacPoint                mousePos_     = {171, 256};
    bool                    mouseBtnDown_ = false;
    uint16_t                curModifiers_ = 0x0080;
    std::array<uint8_t, 16> keyMap_{};
    MacCursor               customCursor_{};
    bool                    hasCustomCursor_ = false;
    PPCColorCursor          colorCursor_{};
    bool                    hasColorCursor_  = false;
    bool                    cursorHidden_    = false;
    int                     cursorHideLevel_ = 0;
    uint32_t                lastClickTick_   = 0;
    MacPoint                lastClickPos_{0, 0};
    bool                    lastClickWasDouble_ = false;
    MacRect                 webLastViewport_{};
    uint32_t                webLastWindowPtr_   = 0;
    bool                    webLastHasScrollbar_ = true;
    bool                    webHasRendered_     = false;
    bool                    webNeedsRepaint_    = false;
    std::string             lastWebCursorName_  = "default";
    int                     updateWebCursorAt(int vx, int vy);
    bool                    webUrlBarHovered_   = false;
    bool                    webViewportHovered_ = false;
    bool                    webUrlBarFocused_   = false;
    std::string             webLastUrl_;
    // Host-generated pages (View Page Source / Page Info) keyed by pseudo-URL so folder tabs can restore them
    std::unordered_map<std::string, std::string> webCustomPages_;
    std::vector<std::pair<std::string, std::string>> webBookmarks_; // (title, url)
    uint32_t                stdcTmPtr_      = 0;  // StdCLib static struct tm (localtime/gmtime)
    uint32_t                stdcAscBufPtr_  = 0;  // StdCLib static asctime/ctime buffer
    std::string             webFlashStatus_;      // transient status-bar message (e.g. "Bookmarked: ...")
    uint32_t                webFlashUntilTick_ = 0;
    size_t                  webLastHtmlHash_    = 0;
    int                     webLastScrollY_     = 0;
    std::string             scrapText_;
    std::unordered_map<uint32_t, std::vector<uint8_t>> scrapFlavors_;
    uint32_t                scrapHandle_ = 0;
    int16_t                 scrapCount_      = 1;
    uint32_t                scrapInfoPtr_    = 0;

    // StdCLib runtime state
    uint32_t randSeed_ = 1u;
    uint32_t strtokState_ = 0;
    std::string stdoutBuf_;
    std::unordered_map<uint32_t, StdioFile> stdioFiles_;
    std::unordered_map<uint32_t, uint32_t>  mallocSizes_; // ptr -> requested size (for realloc)
    std::vector<uint32_t> atexitHandlers_;
    uint32_t tmBufAddr_ = 0;

    // Region / Poly / GWorld / Sound tracking
    struct PPCDoubleBufStream {
        uint32_t chanPtr = 0;
        int      channelId = 0;
        int      numChannels = 1;
        int      sampleSize = 8;
        double   sampleRate = 22254.54545;
        uint32_t bufPtr[2] = {0, 0};
        uint32_t doubleBackUPP = 0;
        int      curBuf = 0;
        bool     active = false;
    };

    uint32_t openRgnHandle_  = 0;
    uint32_t openPolyHandle_ = 0;
    std::vector<MacPoint> polyPoints_;

    // Interactive GrowWindow / DragWindow / MenuSelect / TrackControl / TrackBox state
    struct GrowTrackState {
        bool     active       = false;
        uint32_t windowPtr    = 0;
        int16_t  procID       = 0;
        MacRect  outlineRect{};
        bool     outlineDrawn = false;
    };
    GrowTrackState growTrack_{};
    GrowTrackState dragTrack_{};

    struct MenuTrackState {
        bool     active      = false;
        bool     isPopup     = false;
        int16_t  openMenuID  = 0;
        uint32_t openMenuH   = 0;
        MacRect  popupRect{};
        int      hoverItem   = 0;
        MacRect  savedRect{};
        std::vector<uint8_t> savedPixels;
        std::vector<uint8_t> savedBits1;
    };
    MenuTrackState menuTrack_{};
    // Palette Manager pmUpdates per PaletteHandle + SoundLib SoundConverter instances
    std::unordered_map<uint32_t, int16_t> paletteUpdates_;
    std::unordered_map<uint32_t, MacAudio::SoundConverterState> soundConverters_;
    uint32_t nextSoundConverter_ = 0x53430001u; // 'SC' + serial
    int16_t hilitedMenuID_ = 0;
    int16_t curVRefOverride_ = 0;
    int32_t curDirOverride_  = 0;

    struct ControlTrackState {
        bool     active      = false;
        uint32_t ctrlHandle  = 0;
        int16_t  initialPart = 0;
        int      thumbGrabOff = 0;
        int      tickCount   = 0;
    };
    ControlTrackState ctrlTrack_{};

    struct BoxTrackState {
        bool     active    = false;
        uint32_t windowPtr = 0;
        int16_t  partCode  = 0;
    };
    BoxTrackState boxTrack_{};

    bool appearanceRegistered_ = false;
    std::unordered_map<uint64_t, uint32_t> sysResCache_; // ((uint64_t(type)<<16)|uint16_t(id)) -> Handle
    int nextSndChannelId_ = 1;
    std::unordered_map<uint32_t, int> sndChannels_;
    std::unordered_map<uint32_t, uint32_t> sndCallbacks_;
    struct PendingSndCallBack {
        uint16_t cmd          = 13u;
        uint16_t param1       = 0;
        uint32_t param2       = 0;
        uint32_t cmdPtr       = 0;
        uint32_t queuedAtTick = 0;
    };
    struct PPCSndChanState {
        uint32_t volume        = 0x01000100u; // (right<<16)|left, 0x0100 = 1.0
        uint32_t rate          = 0x00010000u; // Fixed 1.0
        uint16_t amp           = 255u;
        bool     paused        = false;
        uint32_t cmdScratchPtr = 0u;
        std::vector<PendingSndCallBack> pendingCallBacks;
    };
    std::unordered_map<uint32_t, PPCSndChanState> sndStates_;
    int sndCallbackDepth_   = 0;
    int callUniversalDepth_ = 0;
    uint32_t uTableBase_ = 0u;
    std::unordered_map<int16_t, uint32_t> intlCache_;
    void initDeviceUnitTable();
    uint32_t findDCtlHandle(int16_t refNum) const;
    std::unordered_map<uint32_t, PPCDoubleBufStream> doubleBufStreams_;
    uint32_t outputVolume_ = 0x01000100u;
    uint32_t sysBeepVolume_ = 0x01000100u;
    int16_t  sysBeepState_ = 1; // sysBeepEnable = 1

    // Printing Manager state
    bool     prOpen_    = false;
    int16_t  prLastErr_ = 0;

    // Component Manager built-in registry & open instances
    struct PPCComponentDesc {
        uint32_t id           = 0;
        uint32_t type         = 0;
        uint32_t subType      = 0;
        uint32_t manufacturer = 0;
        uint32_t flags        = 0;
        uint32_t version      = 0x00010000u;
        std::string name;
        std::string info;
    };
    struct PPCComponentInstance {
        uint32_t instId  = 0;
        uint32_t compId  = 0;
        uint32_t storage = 0;
        int32_t  lastErr = 0;
    };
    std::vector<PPCComponentDesc> components_;
    std::unordered_map<uint32_t, PPCComponentInstance> componentInstances_;
    uint32_t nextComponentId_     = 0x00800100u;
    uint32_t nextComponentInstId_ = 0x00810001u;
    uint32_t componentModSeed_    = 1u;
    uint32_t theZone_             = HEAP_BASE;
    uint32_t processLaunchDate_   = 1u;
    bool     fractEnable_         = false;
    uint32_t widthTabHandle_      = 0u;
    void initBuiltinComponents();

    void pumpDoubleBufferStream(PPCDoubleBufStream& stream);
    void pumpDoubleBufferStreams();
    void pumpPendingSoundCallbacks();
    void tickVBLTasks();
    uint32_t invokeAsyncTVector(uint32_t tvecAddr, const uint32_t* args, uint32_t argCount);

    // DrawSprocketLib rich context state (front/back CGrafPorts, gamma fade CLUT snapshot)
    struct DSpContextObj {
        uint32_t ref          = 0;
        uint32_t width        = 640;
        uint32_t height       = 480;
        uint32_t backDepth    = 8;
        uint32_t displayDepth = 8;
        uint32_t pageCount    = 2;
        uint32_t state        = 2; // 0=Active, 1=Paused, 2=Inactive
        bool     reserved     = false;
        uint32_t backPortPtr  = 0;
        uint32_t backPixMapH  = 0;
        uint32_t backPixels   = 0;
        uint32_t backRowBytes = 0;
        int32_t  gammaPercent = 100;
        bool     hasSavedClut = false;
        std::array<MacRGB16, 256> savedClut{};
    };
    bool dspStarted_ = false;
    std::unordered_map<uint32_t, DSpContextObj> dspContexts_;
    uint32_t dspContextPtr_ = 0;
    uint32_t dspBackBufGWorld_ = 0;
    uint32_t dspState_ = 2; // 0=active, 1=paused, 2=inactive

    // OpenTransportLib / OpenTptInternetLib state
    struct OTEndpointObj {
        uint32_t ref         = 0;
        std::string config;
        int32_t  state       = 1; // 1=T_UNBND, 2=T_IDLE, 5=T_DATAXFER
        bool     synchronous = true;
        bool     blocking    = false;
        bool     isInetSvc   = false;
    };
    bool otInitialized_ = false;
    std::unordered_map<uint32_t, OTEndpointObj> otProviders_;
    std::unordered_map<uint32_t, std::string>   otConfigs_;

    // Extended Time Manager task tracking (for high-precision InsTime/PrimeTime/RmvTime)
    struct PPCTMTask {
        uint32_t addr = 0;
        int32_t  initialCount = 0;
        bool     active = false;
        bool     extended = false;
        std::chrono::steady_clock::time_point startTime{};
    };
    std::unordered_map<uint32_t, PPCTMTask> tmTasks_;
    std::vector<uint32_t> vblTasks_;
    std::vector<uint32_t> nmQueue_;
    std::vector<uint32_t> dtQueue_;
    uint32_t sysOwnerNameHandle_ = 0;
    bool     sysResErrClear_     = false;

    // Mixed Mode PPC -> 68k bridge & per-frame tick hook
    M68kCallBridge m68kCallBridge_;
    std::function<void()> m68kFrameTick_;

    // AppleEvent handlers (key = (uint64_t(eventClass)<<32) | eventID) & live descriptor store
    std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> aeHandlers_;
    std::unordered_map<uint32_t, PPCAppleEventDesc> aeDescs_;
    // Icon Utilities: IconSuiteRef handle -> {ResType -> icon data Handle} + suite label
    struct PPCIconSuite {
        std::unordered_map<uint32_t, uint32_t> icons;
        int16_t label = 0;
    };
    std::unordered_map<uint32_t, PPCIconSuite> iconSuites_;
    struct PPCFinderLabel { uint16_t r = 0, g = 0, b = 0; std::string name; };
    std::array<PPCFinderLabel, 8> finderLabels_{};
    bool finderLabelsInit_ = false;
    // Picture Utilities: PictInfoID -> accumulated census + RGB histogram
    struct PPCPictInfoAccum {
        int16_t verb = 0, colorsRequested = 0, colorPickMethod = 0, version = 0;
        uint32_t textCount = 0, lineCount = 0, rectCount = 0, rRectCount = 0, ovalCount = 0, arcCount = 0;
        uint32_t polyCount = 0, regionCount = 0, bitMapCount = 0, pixMapCount = 0, commentCount = 0;
        std::set<int16_t> commentKinds, fontIds;
        int16_t  depth = 1;
        uint32_t hRes = 0x00480000u, vRes = 0x00480000u;
        MacRect  bounds{};
        bool     hasBounds = false;
        std::unordered_map<uint32_t, uint32_t> hist; // 0x00RRGGBB -> pixel count
    };
    std::unordered_map<uint32_t, PPCPictInfoAccum> pictInfos_;
    uint32_t nextPictInfoID_ = 0x50490001u;
    bool oappPosted_ = false;

    // PowerPC TextEdit records & Drag Manager state
    std::vector<PPCTERec> teRecs_;
    std::unordered_map<uint32_t, PPCDrag> drags_;
    uint32_t nextDragRef_ = 1u;
    struct PPCDragHandlerEntry { uint32_t upp = 0; uint32_t winPtr = 0; uint32_t refCon = 0; };
    std::vector<PPCDragHandlerEntry> dragTrackHandlers_;
    std::vector<PPCDragHandlerEntry> dragReceiveHandlers_;
    std::array<uint32_t, 14> stdProcTvecs_{};
    bool immersiveMode_ = false;
    bool controlStripVisible_ = true;
    std::deque<PPCCallLogEntry> callLog_;
    uint64_t callLogSeq_ = 0;
    bool idleInEventLoop_ = false;
    bool breakOnEvent_ = false;
    bool breakOnEventHit_ = false;
    uint32_t lastModalDialogPtr_ = 0;
    uint32_t lastModalDrawTick_ = 0xFFFFFFFFu;
    uint32_t lastModalNullFilterTick_ = 0xFFFFFFFFu;
    uint32_t consecutiveTickPolls_ = 0;
    struct PendingAEFrame {
        uint32_t callerLr  = 0;
        uint32_t callerToc = 0;
        uint32_t callerSp  = 0;
        uint32_t aeBuf     = 0;
        uint32_t evH       = 0;
        uint32_t repH      = 0;
    };
    std::vector<PendingAEFrame> aeCallStack_;
    uint32_t aeFinishStubAddr_ = 0;

    // Threads Manager (ThreadsLib), QuickTime (QuickTimeLib), Speech (SpeechLib) & Balloon Help state
    struct PPCThread {
        uint32_t id = 0;
        uint32_t entryTvec = 0;
        uint32_t param = 0;
        uint16_t state = 0; // 0 = kReadyThreadState, 1 = kStoppedThreadState, 2 = kRunningThreadState
        uint32_t stackSize = 0;
        uint32_t result = 0;
        bool     isMain = false;
        uint32_t stackBase = 0;
        uint32_t resultPtr = 0;
        bool     started = false;
        bool     hasContext = false;
        uint32_t gpr[32]{};
        double   fpr[32]{};
        uint32_t cr = 0;
        uint32_t lr = 0;
        uint32_t ctr = 0;
        uint32_t xer = 0;
        uint32_t fpscr = 0;
        uint32_t pc = 0;
    };
    struct PPCMovie {
        uint32_t ptr = 0;
        MacRect  box = {0, 0, 240, 320};
        int32_t  timeScale = 600;
        int32_t  duration = 6000;
        int32_t  curTime = 0;
        int16_t  volume = 256;
        bool     playing = false;
    };
    std::vector<PPCThread> threads_;
    uint32_t nextThreadId_ = 2u; // 1 == kApplicationThreadID
    uint32_t currentThreadId_ = 1u;
    uint32_t threadExitStubAddr_ = 0u;
    int32_t  criticalDepth_ = 0;
    bool     moviesEntered_ = false;
    int16_t  moviesLastErr_ = 0;
    int16_t  moviesStickyErr_ = 0;
    std::unordered_map<uint32_t, PPCMovie> movies_;
    bool     balloonsEnabled_ = false;
    bool     balloonShowing_ = false;
    std::string lastSpokenText_;
    std::unordered_map<uint32_t, bool> speechChannels_;
    int32_t  smFontForce_ = 0;
    int32_t  smIntlForce_ = 0;
    int32_t  smKeyScript_ = 0;
    bool     hasSavedDesktopState_ = false;
    int      savedDesktopW_ = 640;
    int      savedDesktopH_ = 480;
    int      savedDesktopDepth_ = 1;
    bool     savedColorMode_ = true;
    bool     centerDemoWindows_ = false;
    void     restoreDesktopStateOnExit();

    // Initialization & registration
    void initHandlerTable();
    void registerInterfaceLibHandlers();
    void registerStdCLibHandlers();
    void registerMathLibHandlers();
    void registerFixMathHandlers();
    void registerMixedModeHandlers();
    void initDataExports();
    void initStdQDProcs();
    HandlerFn lookupHandler(const std::string& lib, const std::string& sym) const;
    uint32_t lookupDataExport(const std::string& lib, const std::string& sym);

    // Internal helpers
    uint32_t createRectRegion(const MacRect& r);
    MacRect  regionToRect(uint32_t rgnHandle) const;
    void     setRegionRect(uint32_t rgnHandle, const MacRect& r);
    PPCWindow* findWindow(uint32_t ptr);
    PPCWindow* frontWindow();
    void     syncWindowListLinks();
    PPCDialog* findDialog(uint32_t ptr);
    static bool windowHasGrowBox(int16_t procID);
    static bool windowHasZoomBox(int16_t procID);
    static MacRect windowZoomRect(const PPCWindow& w);
    static bool isScrollbarControl(const PPCControl& c);
    void     drawWindowChrome(const PPCWindow& w, bool active, bool eraseContent);
    void     drawGrowOutlineXOR(const MacRect& contentRect, int16_t procID, bool showGrowGuides = true);
    void     drawGrowIconInternal(uint32_t winPtr);
    void     moveWindowInternal(uint32_t winPtr, int16_t hGlobal, int16_t vGlobal, bool bringFront);
    void     sizeWindowInternal(uint32_t winPtr, int16_t newW, int16_t newH, bool fUpdate);
    void     zoomWindowInternal(uint32_t winPtr, int16_t partCode, bool bringFront);
    void     handleGrowWindow();
    void     handleDragWindow();
    void     handleTrackBox();
    void     saveScreenRect(const MacRect& r, MacRect& outClamped,
                            std::vector<uint8_t>& outPixels, std::vector<uint8_t>& outBits1);
    void     restoreScreenRect(const MacRect& r, const std::vector<uint8_t>& pixels,
                               const std::vector<uint8_t>& bits1);
    struct MenuBarSlot { uint32_t handle = 0; int16_t menuID = 0; MacRect rect{}; std::string label; };
    std::vector<MenuBarSlot> computeMenuBarSlots() const;
    PPCMenu* findMenuByHandle(uint32_t h);
    PPCMenu* findMenuByID(int16_t id);
    MacRect  computeDropdownRect(const PPCMenu& m, int16_t left, int16_t top) const;
    void     drawMenuDropdown(const PPCMenu& m, const MacRect& box, int hoverItem);
    int      hitTestMenuItem(const PPCMenu& m, const MacRect& box, MacPoint pt) const;
    void     handleMenuSelect();
    void     handlePopUpMenuSelect();
    void     insertMenuItemsSpec(PPCMenu& m, const std::string& spec, int16_t afterItem);
    void     appendResMenuItems(PPCMenu& m, uint32_t resType, int16_t afterItem);
    PPCControl* findControlByHandle(uint32_t h);
    void     syncControlRecordToRam(const PPCControl& c);
    int16_t  hitTestControlPart(const PPCControl& c, MacPoint localPt) const;
    void     handleTrackControl();
    uint32_t loadSystemFallbackResource(uint32_t type, int16_t id);
    bool     isSystemFallbackHandle(uint32_t h) const;
    void     drawControl(const PPCControl& c);
    void     drawDialog(uint32_t dlgPtr);
    void     parseDitlItems(PPCDialog& dlg, const uint8_t* data, size_t len);
    void     parseDitlItemsAppend(PPCDialog& dlg, const uint8_t* data, size_t len, int16_t dx, int16_t dy,
                                  MacRect* outAddedBounds = nullptr);
    bool     runStdDialogFilter(uint32_t dlgPtr, uint32_t evtPtr, uint32_t itemHitPtr);
    void     invalWindowRect(PPCWindow& w, const MacRect& localR);
    void     validWindowRect(PPCWindow& w, const MacRect& localR);
    void     invalWindowRgn(PPCWindow& w, uint32_t rgnH);
    void     validWindowRgn(PPCWindow& w, uint32_t rgnH);
    uint32_t ensureDefaultWinColorTable();
    uint32_t ensureAuxWinHandle(uint32_t winPtr, uint32_t ctabH);
    uint32_t createWindowInternal(uint32_t wStorage, const MacRect& bounds, const std::string& title,
                                  bool visible, int16_t procID, bool goAway, uint32_t refCon, bool isColor);
    uint32_t createDialogInternal(uint32_t dStorage, const MacRect& bounds, const std::string& title,
                                  bool visible, int16_t procID, bool goAway, uint32_t refCon,
                                  uint32_t itemsHandle, const std::vector<uint8_t>* rawDitl);
    bool     nextEventInternal(uint16_t mask, uint32_t evtPtr, bool removeFromQueue);
    int      formatPrintf(char* outBuf, size_t outCap, const std::string& fmt,
                          uint32_t firstArgSlot, uint32_t vaListAddr, bool useVaList);
    int      parseSscanf(const std::string& input, const std::string& fmt, uint32_t firstArgSlot);
    uint32_t allocStdioFile(StdioFile&& f);
    StdioFile* findStdioFile(uint32_t ptr);

    // List Manager helpers
    PPCList* findList(uint32_t h);
    void syncListToRam(const PPCList& l);
    void drawListCell(const PPCList& l, int16_t row, int16_t col);
    void drawList(const PPCList& l);

    // PowerPC TextEdit helpers
    PPCTERec* findTE(uint32_t h);
    void teSyncToRam(PPCTERec& te);
    void teCalText(PPCTERec& te);
    void teDraw(PPCTERec& te, const MacRect* clipOverride = nullptr);
    int32_t tePointToOffset(const PPCTERec& te, MacPoint pt);
    int  teCharWidth(const PPCTERec& te, int32_t off);
    void teLineMetrics(const PPCTERec& te, size_t li, int& height, int& ascent) const;
    int  teLineTop(const PPCTERec& te, size_t li) const;
    PPCTERec::Style teStyleAt(const PPCTERec& te, int32_t off) const;
    void teDrawStyled(PPCTERec& te, const MacRect& rClip);
    void drawPopupControl(const PPCControl& c);
    void trackPopupControl(PPCControl& c, uint32_t ctlH);
    void teReplaceSelection(PPCTERec& te, const std::string& ins);

    // AppleEvent descriptor helpers
    uint32_t allocAEDesc(const PPCAppleEventDesc& desc, uint32_t descStructPtr);
};

// Build the built-in genuine 32-bit Big-Endian PowerPC PEF/CFM MacWeb (PPC) browser application
// (data fork = Joy!peff pwpc binary; resource fork = 'cfrg' ID 0 + 'HRES' ID 0 + 'SIZE' ID -1).
bool buildMacWebPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Build the built-in genuine 32-bit Big-Endian PowerPC FPU showcase app: Mandelbrot (PPC)
// (uses IEEE-754 PPC FPU math: fmul/fadd/fsub/fmadd/fcmpu, click-to-zoom, P palette cycle, R reset).
bool buildMandelbrotPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in PowerPC QuickDraw Styled Text & Color Shapes showcase + Bounce + Graphing Calculator demos
bool buildQuickDrawPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildBouncePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildGraphingCalcPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine PowerPC G3 IEEE-754 FPU Raytracer (PPC): reflective spheres, shadows, 1-bounce
// reflections, checkerboard floor + sky rendered into a 32-bit xRGB8888 GWorld (kRaytracerPPCRenderW x
// kRaytracerPPCRenderH) and blitted via CopyBits (optional ditherCopy). launchDemo("raytrace-ppc").
constexpr int kRaytracerPPCRenderW = 320;
constexpr int kRaytracerPPCRenderH = 200;
bool buildRaytracerPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC FPU + MathLib::sin + SoundLib Synth & Oscilloscope (PPC):
// 4 waveforms (Sine/Square/Saw/Triangle), 8-key playable piano (C4..C5 / A..K), phosphor-green CRT scope,
// 16-band harmonic spectrum analyzer, and stdSH PCM audio playback. launchDemo("synth-ppc").
bool buildSynthPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Conway's Life Lab (PPC):
// 96x64 toroidal B3/S23 cellular automata with cell-age color heatmap (cyan -> gold -> magenta),
// 5 presets (Glider Gun, Pulsar, R-Pentomino, Random Soup, Acorn), click-to-paint, Space/S/C,
// live HUD (Gen, Pop, Preset, Rule B3/S23, PPC MIPS). launchDemo("life-ppc").
bool buildLifePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC 3D Solid Renderer (PPC):
// IEEE-754 FPU perspective projection, backface culling, painter's algorithm depth sort,
// flat-shaded Lambertian diffuse + specular rim rasterizer + wireframe mode into a 32-bit GWorld.
// 4 meshes (Cube, Octahedron, Icosahedron, Torus), mouse drag trackball, +/- zoom, W/Space.
bool buildCube3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Demoscene Plasma & Fire Lab (PPC):
// 4 real-time pixel effects (Plasma, Fire, Vortex Tunnel, Metaballs) rendered directly in PPC
// machine code into a 160x106 32-bit GWorld scaled to 576x384 via CopyBits.
// P cycles 4 palettes (Sunset, Cyberpunk, Ocean, Emerald), Space pauses, click sparks/stirs.
bool buildPlasmaPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Particle Physics Lab (PPC):
// 512 IEEE-754 single-precision FPU particles with phosphor fade motion trails rendered into a
// 288x192 32-bit GWorld scaled 2x via CopyBits.
// 4 modes (Galaxy, Fountain, Attractor, Fireworks), T trails, G gravity flip, Space pause, click-drag.
bool buildParticlesPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC 3D Textured Maze Raycaster (PPC):
// Wolf3D-style DDA raycaster with 4 procedural 16x16 wall textures (Red Brick, Stone Ashlar,
// Blue Tech Panel, Gold Exit Portal), N/S vs E/W lighting + depth fog, twilight ceiling & floor,
// live corner 2D minimap (M toggle), Auto-Pilot explorer (A), 3 maze maps (1-3), WASD/Arrows.
bool buildMaze3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Brick Breaker Arcade (PPC):
// 6 rainbow rows of beveled 3D bricks (metallic multi-hit silver + glowing bonus gold),
// smooth mouse/arrow paddle, glowing ball with phosphor motion trail, exploding colored sparks,
// SysBeep bounce/break SFX, 3 levels (Classic, Fortress, Diamond), Auto-Demo AI (A), Space/R.
bool buildBreakoutPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Falling Blocks Arcade (PPC):
// Clean-room 10x20 tetromino arcade game in a 288x192 32-bit GWorld scaled 2x via CopyBits:
// 7 vibrant 3D beveled pieces (I,O,T,S,Z,J,L), ghost landing preview, NEXT & HOLD (C) panels,
// line-clear glow animation, smart Auto-Play AI (A, ON by default), P Pause, R Reset, live HUD.
bool buildBlocksPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Space Rocks Vector Arcade (PPC):
// IEEE-754 FPU (MathLib::sin/cos, fmadd, fsqrt) glowing vector-phosphor space shooter in a
// 288x192 32-bit GWorld scaled 2x via CopyBits: rotating cyan ship + exhaust flame, 3 sizes
// of splitting jagged asteroids, plasma bolts, phosphor trail fade, neon sparks, Auto-Pilot (A).
bool buildAsteroidsPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Classic Reversi AI (PPC):
// 8x8 emerald baize board with beveled mahogany border, 3D obsidian/ivory discs, legal-move dots,
// gold last-move ring, corner-weighted positional AI, AI vs AI (A) / Human (H), Undo (U), New (N).
bool buildReversiPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

// Built-in genuine 32-bit Big-Endian PowerPC Neon Snake & Maze Nibbles (PPC):
// 32x22 cyber-grid in a 288x192 32-bit GWorld scaled 2x via CopyBits: beveled emerald-to-cyan
// segmented neon snake with eyes, pulsing ruby apples + timed golden bonus stars, 3 arenas
// (Open, Box Walls, Cross Maze), radial sparkle bursts, Smart look-ahead Auto-Play AI (A).
bool buildSnakePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

} // namespace mac
