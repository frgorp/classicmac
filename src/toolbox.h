#pragma once

#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "resource_mgr.h"
#include "web_engine.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace mac {

// Classic Macintosh Event Types
enum MacEventWhat : uint16_t {
    nullEvent    = 0,
    mouseDown    = 1,
    mouseUp      = 2,
    keyDown      = 3,
    keyUp        = 4,
    autoKey      = 5,
    updateEvt    = 6,
    diskEvt      = 7,
    activateEvt  = 8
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
};

struct HLEMenuItem {
    std::string text;
    char cmdKey = 0;
    bool enabled = true;
    bool checked = false;
    bool isSeparator = false;
};

struct HLEMenu {
    uint32_t handle = 0;
    int16_t menuID = 0;
    std::string title;
    std::vector<HLEMenuItem> items;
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
    uint32_t refCon = 0;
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
    std::vector<HLEDialogItem> items;
};

struct TrapLogEntry {
    uint32_t pc = 0;
    uint16_t trap = 0;
    std::string name;
    std::string detail;
};

class Toolbox {
public:
    Toolbox(Memory& mem, M68kCPU& cpu, QuickDraw& qd);

    void reset();

    // Launch a 68000 Macintosh application from a ResourceFork (CODE 0 + CODE 1 + resources)
    bool launchApplication(const std::string& appName, const ResourceFork& rsrc, std::string& errorMsg);
    void stopApplication();
    bool isAppRunning() const { return appRunning_; }
    bool isAppCrashed() const { return appCrashed_; }
    bool currentAppSupportsHiRes() const { return appHasHiResHeader_; }
    bool isResolutionFallbackActive() const { return resolutionFallbackActive_; }
    bool isSpeedUnlocked() const { return appRunning_ && qd_.hiResMode() && appHasHiResHeader_; }
    const std::string& currentAppName() const { return appName_; }

    // Advance one frame (60 Hz): update Ticks, run 68k CPU slice (full unlocked speed in HRES mode,
    // or classic ~16 MHz cap otherwise), and composite desktop corners
    void tickFrame(int maxInstructions = 50000);

    // Input injection from host (FLTK)
    void postMouseDown(int x, int y, uint16_t modifiers);
    void postMouseUp(int x, int y, uint16_t modifiers);
    void postMouseMove(int x, int y, bool buttonDown);
    void postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers);
    void postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers);

    // Dispatch an A-line trap (0xA000-0xAFFF)
    void handleTrap(uint16_t opcode);

    // Human-readable name of any A-line trap
    static const char* trapName(uint16_t opcode);

    // Inspect state for debugger
    const std::deque<TrapLogEntry>& trapLog() const { return trapLog_; }
    void clearTrapLog() { trapLog_.clear(); }
    std::string formatCrashDiagnostics() const;
    uint32_t ticks() const { return ticks_; }
    bool beepRequested() { bool b = beepPending_; beepPending_ = false; return b; }

    // Callback when an app calls _ExitToShell
    std::function<void()> onExitToShell;

    // Host OS clipboard bridge callbacks (wired to SDL_GetClipboardText / SDL_SetClipboardText)
    std::function<std::string()> onGetClipboard;
    std::function<void(const std::string&)> onSetClipboard;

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

private:
    Memory& mem_;
    M68kCPU& cpu_;
    QuickDraw& qd_;
    WebEngine web_;

    ResourceFork appResources_;
    std::string appName_;
    bool appRunning_ = false;
    bool appCrashed_ = false;
    bool crashDialogDrawn_ = false;
    bool appHasHiResHeader_ = false;
    bool savedDesktopHiRes_ = false;
    bool resolutionFallbackActive_ = false;
    int consecutiveNullEvents_ = 0;
    bool idleYieldFrame_ = false;
    bool beepPending_ = false;
    uint32_t ticks_ = 0;

    // QuickDraw globals & current GrafPort pointer in emulated RAM
    uint32_t qdGlobalsPtr_ = 0; // Address of thePort (A5-relative usually)
    uint32_t currentPort_  = 0;
    uint32_t screenPort_   = 0;
    uint32_t mainGDeviceHandle_ = 0;
    uint32_t mainPixMapHandle_  = 0;
    bool resLoadEnabled_   = true;

    // Window / Menu / Control / Dialog tables
    std::vector<HLEWindow> windows_;
    std::vector<HLEMenu> menus_;
    std::vector<HLEControl> controls_;
    std::vector<HLEDialog> dialogs_;
    std::string paramText_[4];
    int16_t hilitedMenuID_ = 0;
    int openMenuIdx_ = -1;

    // Segment loader table (segID -> loaded code address in RAM)
    std::unordered_map<int16_t, uint32_t> loadedSegments_;
    uint32_t jtAddr_ = 0;
    uint32_t jtSize_ = 0;

    // Scrap Manager (Macintosh Clipboard <-> Host Clipboard) state
    std::string scrapText_;
    int16_t scrapCount_ = 1;
    uint32_t scrapInfoPtr_ = 0;

    // Event queue & input state
    std::deque<MacEvent> events_;
    MacPoint mousePos_ = {171, 256};
    bool mouseBtnDown_ = false;
    uint16_t curModifiers_ = 0x0080;

    // Trap history for live debugger
    std::deque<TrapLogEntry> trapLog_;

    // Sync GrafPort structs between emulated RAM and QuickDraw engine
    void initGrafPortStruct(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect);
    void syncQuickDrawFromPort(uint32_t portPtr);
    void syncPortFromQuickDraw(uint32_t portPtr);

    HLEWindow* findWindowByPtr(uint32_t ptr);
    HLEWindow* frontWindow();
    HLEDialog* findDialogByPtr(uint32_t ptr);
    uint32_t createDialogInternal(uint32_t dStorage, const MacRect& bounds, const std::string& title,
                                  bool visible, int16_t procID, bool goAway, uint32_t refCon,
                                  uint32_t itemsHandle, const std::vector<uint8_t>* rawDitl);
    void parseDitlItems(HLEDialog& dlg, const uint8_t* data, size_t len);
    void drawDialog(uint32_t dlgPtr);
    void redrawDesktopAndWindows();
    uint32_t loadCodeSegment(int16_t segID);
    uint32_t loadResourceHandle(uint32_t type, int16_t id);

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
};

} // namespace mac
