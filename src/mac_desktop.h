#pragma once

#include "memory.h"
#include "m68k.h"
#include "ppc.h"
#include "ppc_toolbox.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "disk_loader.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mac {

enum class DeskWinKind {
    FinderHD,
    FinderVolume,
    MacPaint,
    TeachText,   // SimpleText (Mac OS 7.5.5)
    Calculator,
    Puzzle,
    NotePad,
    Stickies,    // Mac OS 7.5.5 Stickies!
    WebBrowser,  // Mac OS 7.5.5 Embedded MacWeb (litehtml + QuickJS)!
    ControlPanel,
    AboutMac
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
    int scrollY = 0;      // Vertical scroll offset (px) for Finder, SimpleText, Stickies
    int scrollX = 0;      // Horizontal scroll offset (px) for resizable Finder/document windows
};

struct DesktopIcon {
    std::string label;
    int x = 0;
    int y = 0;
    int iconKind = 0; // 0=HD, 1=Trash, 2=Floppy/Mounted Volume
    int volumeIndex = -1;
    bool selected = false;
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

    void reset(bool fastBoot = false);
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

    // Step the active guest CPU (PowerPC if a PPC app is running, else 68000) for debugger F10/F11
    void stepDebugCPU(int n);

    // Cross-host <-> emulator clipboard actions (synced via Toolbox::onGetClipboard / onSetClipboard)
    bool copyToHostClipboard();
    bool cutToHostClipboard();
    bool pasteFromHostClipboard();

    // Mount an external disk image / StuffIt (.sit/.sea) / BinHex (.hqx) / MacBinary / rsrc onto the desktop
    bool mountExternalFile(const std::string& path, std::string& statusMsg);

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
    void setDesktopPattern(int idx) { deskPatternIdx_ = ((idx % 16) + 16) % 16; render(); }

    // Launch one of the built-in 68000 native apps by name ("bounce", "qd", "moire", "hello")
    bool launchBuiltin68kApp(const std::string& id);

    // Force-quit a running 68k app back to Finder
    void forceQuitApp();

    // State queries
    bool isBooting() const { return bootPhase_ < 2; }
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
    const DeskWindow* activeWindow() const { return windows_.empty() ? nullptr : &windows_.back(); }
    bool isResizingWindow() const { return resizeWinId_ >= 0; }
    bool windowHasGrowBox(const DeskWindow& w) const;
    MacRect windowGrowRect(const DeskWindow& w) const;
    bool windowHasVScrollBar(const DeskWindow& w) const;
    MacRect windowVScrollRect(const DeskWindow& w) const;
    bool windowHasHScrollBar(const DeskWindow& w) const;
    MacRect windowHScrollRect(const DeskWindow& w) const;
    void setColorMode(bool enabled) { qd_.setColorMode(enabled); render(); }
    bool colorMode() const { return qd_.colorMode(); }
    void setHiResMode(bool hiRes);
    bool hiResMode() const { return qd_.hiResMode(); }
    std::string statusText() const;
    MacPoint cursorPos() const { return mousePos_; }
    CursorType activeCursor() const;
    const MacCursor* activeCustomCursor() const {
        if (ppcTb_.isAppRunning()) return ppcTb_.activeCustomCursor();
        return tb_.isAppRunning() ? tb_.activeCustomCursor() : nullptr;
    }
    bool isCursorHidden() const {
        if (ppcTb_.isAppRunning()) return ppcTb_.isCursorHidden();
        return tb_.isAppRunning() && tb_.isCursorHidden();
    }
    void setTurboSpeed(bool enabled) { tb_.setTurboSpeed(enabled); }
    bool turboSpeed() const { return tb_.turboSpeed(); }
    void setForce640x480(bool enabled) { tb_.setForce640x480(enabled); }

    // Host notification callbacks
    std::function<void()> onBeep;
    std::function<void()> onRequestExtractArchive;
    std::function<void()> onRequestOpenFile;
    std::function<void()> onRequestMountHostFolder;

private:
    Memory& mem_;
    M68kCPU& cpu_;
    QuickDraw& qd_;
    Toolbox& tb_;
    PPCCPU ppcCpu_;
    PPCToolbox ppcTb_;
    ArchPref archPref_ = ArchPref::Auto;
    std::string vfsPersistDir_;

    int bootPhase_ = 0; // 0=HappyMac, 1=WelcomeToMac, 2=Desktop
    int bootTimer_ = 0;
    uint32_t frameCount_ = 0;

    int deskPatternIdx_ = 2; // Classic 50% gray
    bool listView_ = false;

    MacPoint mousePos_ = {171, 256};
    bool mouseDown_ = false;
    int openMenu_ = -1;     // -1=none, 0=Apple, 1=File, 2=Edit, 3=View, 4=Special
    int hoverMenuItem_ = -1;

    // Window, resize & scrollbar dragging state
    int dragWinId_ = -1;
    int dragOffX_ = 0;
    int dragOffY_ = 0;
    int resizeWinId_ = -1;
    int resizeOffX_ = 0;
    int resizeOffY_ = 0;
    int dragIconIdx_ = -1;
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
    struct HDItem {
        std::string name;
        int iconType; // 0=App, 1=Paint, 2=Doc, 3=68kApp, 4=DA
        std::string actionId;
    };
    std::vector<HDItem> hdItems_;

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
    int16_t textFont_ = FONT_GENEVA;

    // Calculator
    std::string calcDisplay_ = "0";
    double calcAcc_ = 0.0;
    char calcOp_ = 0;
    bool calcClearOnNext_ = true;

    // Puzzle (4x4: 1..15, 0=blank)
    std::array<int, 16> puzzleTiles_{};
    int puzzleMoves_ = 0;
    bool puzzleSolved_ = false;

    // Note Pad (8 pages)
    std::array<std::string, 8> notePages_;
    std::array<size_t, 8> noteCursors_{};
    int notePage_ = 0;

    // Mac OS 7.5.5 Stickies
    std::string stickyText_;
    size_t stickyCursor_ = 0;
    int stickyColor_ = 0; // 0=Yellow, 1=Blue, 2=Green, 3=Pink

    // Mac OS 7.5.5 Control Strip (bottom-left collapsible bar)
    bool controlStripExpanded_ = true;

    // Embedded MacWeb 7.5 URL bar state (backed by tb_.webEngine())
    std::string webUrlInput_ = "about:home";
    size_t webUrlCursor_ = 10;
    bool webUrlFocused_ = false;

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
    void renderBootScreen();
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
    void renderCursor();

    // Menu actions
    struct MenuDef {
        std::string title;
        int x;
        int w;
        std::vector<std::string> items;
    };
    std::vector<MenuDef> getMenus() const;
    void executeMenuAction(int menuIdx, int itemIdx);

    // App interactions
    void handleFinderClick(DeskWindow& w, int lx, int ly, bool dbl);
    void handleMacPaintDown(const DeskWindow& w, int lx, int ly);
    void handleMacPaintDrag(const DeskWindow& w, int lx, int ly);
    void handleMacPaintUp(const DeskWindow& w, int lx, int ly);
    void handleCalculatorClick(const DeskWindow& w, int lx, int ly);
    void handleCalculatorKey(char ch);
    void handlePuzzleClick(const DeskWindow& w, int lx, int ly);
    void handleNotePadClick(const DeskWindow& w, int lx, int ly);
    void handleStickiesClick(const DeskWindow& w, int lx, int ly);
    void handleWebBrowserClick(const DeskWindow& w, int lx, int ly);
    bool handleControlStripClick(int x, int y);
    void handleControlPanelClick(const DeskWindow& w, int lx, int ly);
    void handleAboutClick(const DeskWindow& w, int lx, int ly);
    void handleTeachTextClick(const DeskWindow& w, int lx, int ly);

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

} // namespace mac
