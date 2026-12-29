#pragma once

#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "shader_pipeline.h"
#include "emulator_config.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;

namespace mac {

// Map SDL2 / USB HID scancode (SDL_SCANCODE_*) to authentic Classic Macintosh ADB virtual keycode
// (0x00..0x7E, matching Inside Macintosh / HIToolbox/Events.h kVK_* for GetKeys() KeyMap).
// Returns -1 if unmapped.
inline int sdlScancodeToMacKeyCode(int sc) {
    switch (sc) {
        // Letters A..Z (USB HID 4..29 -> Apple ADB)
        case 4:  return 0x00; // A
        case 5:  return 0x0B; // B
        case 6:  return 0x08; // C
        case 7:  return 0x02; // D
        case 8:  return 0x0E; // E
        case 9:  return 0x03; // F
        case 10: return 0x05; // G
        case 11: return 0x04; // H
        case 12: return 0x22; // I
        case 13: return 0x26; // J
        case 14: return 0x28; // K
        case 15: return 0x25; // L
        case 16: return 0x2E; // M
        case 17: return 0x2D; // N
        case 18: return 0x1F; // O
        case 19: return 0x23; // P
        case 20: return 0x0C; // Q
        case 21: return 0x0F; // R
        case 22: return 0x01; // S
        case 23: return 0x11; // T
        case 24: return 0x20; // U
        case 25: return 0x09; // V
        case 26: return 0x0D; // W
        case 27: return 0x07; // X
        case 28: return 0x10; // Y
        case 29: return 0x06; // Z

        // Top-row digits 1..9, 0 (USB HID 30..39)
        case 30: return 0x12; // 1
        case 31: return 0x13; // 2
        case 32: return 0x14; // 3
        case 33: return 0x15; // 4
        case 34: return 0x17; // 5
        case 35: return 0x16; // 6
        case 36: return 0x1A; // 7
        case 37: return 0x1C; // 8
        case 38: return 0x19; // 9
        case 39: return 0x1D; // 0

        // Control & punctuation (USB HID 40..57)
        case 40: return 0x24; // Return
        case 41: return 0x35; // Escape
        case 42: return 0x33; // Backspace (Mac Delete)
        case 43: return 0x30; // Tab
        case 44: return 0x31; // Space
        case 45: return 0x1B; // -
        case 46: return 0x18; // =
        case 47: return 0x21; // [
        case 48: return 0x1E; // ]
        case 49: return 0x2A; // Backslash
        case 51: return 0x29; // ;
        case 52: return 0x27; // '
        case 53: return 0x32; // `
        case 54: return 0x2B; // ,
        case 55: return 0x2F; // .
        case 56: return 0x2C; // /
        case 57: return 0x39; // Caps Lock

        // Function keys F1..F12 (USB HID 58..69)
        case 58: return 0x7A; // F1
        case 59: return 0x78; // F2
        case 60: return 0x63; // F3
        case 61: return 0x76; // F4
        case 62: return 0x60; // F5
        case 63: return 0x61; // F6
        case 64: return 0x62; // F7
        case 65: return 0x64; // F8
        case 66: return 0x65; // F9
        case 67: return 0x6D; // F10
        case 68: return 0x67; // F11
        case 69: return 0x6F; // F12

        // Navigation & arrow keys (USB HID 73..82)
        case 73: return 0x72; // Insert / Help
        case 74: return 0x73; // Home
        case 75: return 0x74; // Page Up
        case 76: return 0x75; // Forward Delete
        case 77: return 0x77; // End
        case 78: return 0x79; // Page Down
        case 79: return 0x7C; // Right Arrow
        case 80: return 0x7B; // Left Arrow
        case 81: return 0x7D; // Down Arrow
        case 82: return 0x7E; // Up Arrow

        // Numeric keypad (USB HID 83..103)
        case 83: return 0x47; // NumLock / Clear
        case 84: return 0x4B; // KP /
        case 85: return 0x43; // KP *
        case 86: return 0x4E; // KP -
        case 87: return 0x45; // KP +
        case 88: return 0x4C; // KP Enter
        case 89: return 0x53; // KP 1
        case 90: return 0x54; // KP 2
        case 91: return 0x55; // KP 3
        case 92: return 0x56; // KP 4
        case 93: return 0x57; // KP 5
        case 94: return 0x58; // KP 6
        case 95: return 0x59; // KP 7
        case 96: return 0x5B; // KP 8
        case 97: return 0x5C; // KP 9
        case 98: return 0x52; // KP 0
        case 99: return 0x41; // KP .
        case 103: return 0x51; // KP =

        // Modifiers (both left & right map to standard Classic Mac ADB Shift/Option/Control/Command)
        case 224: case 228: return 0x3B; // Control
        case 225: case 229: return 0x38; // Shift
        case 226: case 230: return 0x3A; // Option (Alt)
        case 227: case 231: return 0x37; // Command (GUI)
        default: return -1;
    }
}

// Fallback ASCII -> Apple ADB virtual keycode for text-input events (returns 0xFF if unmapped
// so KeyMap bit 0 ['A'] is never spuriously set!).
inline uint8_t asciiToMacKeyCode(uint8_t ch) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<uint8_t>(ch - 'A' + 'a');
    if (ch >= 'a' && ch <= 'z') {
        static constexpr uint8_t kLetterVk[26] = {
            0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
            0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06
        };
        return kLetterVk[ch - 'a'];
    }
    if (ch >= '0' && ch <= '9') {
        static constexpr uint8_t kDigitVk[10] = {
            0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19
        };
        return kDigitVk[ch - '0'];
    }
    switch (ch) {
        case ' ':  return 0x31;
        case '\r': case '\n': return 0x24;
        case '\t': return 0x30;
        case 8:    return 0x33;
        case 27:   return 0x35;
        case '-':  case '_': return 0x1B;
        case '=':  case '+': return 0x18;
        case '[':  case '{': return 0x21;
        case ']':  case '}': return 0x1E;
        case '\\': case '|': return 0x2A;
        case ';':  case ':': return 0x29;
        case '\'': case '"': return 0x27;
        case '`':  case '~': return 0x32;
        case ',':  case '<': return 0x2B;
        case '.':  case '>': return 0x2F;
        case '/':  case '?': return 0x2C;
        default:   return 0xFF;
    }
}

enum class PhosphorMode {
    ClassicCRT = 0, // Subtle cool P4 white phosphor
    PureBW,         // Pure #FFFFFF / #000000
    WarmPaper       // Vintage warm cream paper
};

struct LaunchOptions {
    bool fastBoot = false;
    bool colorMode = true;   // Default to Color Mac OS 7.5.5 (Color QuickDraw)
    bool hiResMode = true;   // Default to 1024x684 Daily-Driver Hi-Res Mode (auto-falls back to 512x342 for legacy 68k apps!)
    bool turboSpeed = true;  // Default to full-speed uncapped 68k CPU in interactive mode (--classic-speed for 16 MHz cap)
    bool force640x480 = false; // Force 640x480 256-color Mac II Color QuickDraw mode for 68k apps
    bool crtPreset = false;
    bool bezel = true;
    bool scanlines = false;
    bool muteAudio = false;
    int scale = 2;
    int displayWidth = 0;         // >0 from --res WxH
    int displayHeight = 0;        // >0 from --res WxH
    bool autoFitResolution = true; // --auto-res (default unlocked desktop resize)
    bool immersiveMode = false;     // --immersive
    bool singleAppMode = false;     // --single-app / --app
    std::string customShaderFile;
    std::string openFile;
    std::string sharedDir;
    std::string configFile = "classicmac.ini";
    std::string runDemo;
    std::string headlessScreenshot;
    int headlessFrames = 10;

    // Track explicit CLI overrides so classicmac.ini defaults aren't clobbered when omitted
    bool cliSetFastBoot = false;
    bool cliSetColorMode = false;
    bool cliSetHiResMode = false;
    bool cliSetTurboSpeed = false;
    bool cliSetForce640x480 = false;
    bool cliSetCrtPreset = false;
    bool cliSetBezel = false;
    bool cliSetScanlines = false;
    bool cliSetMuteAudio = false;
    bool cliSetScale = false;
    bool cliSetDisplayRes = false;
    bool cliSetAutoFitRes = false;
    bool cliSetImmersive = false;
};

// Universal SDL_DROPFILE classification (pure C++ helper, testable without SDL2)
enum class DropAction {
    MountDirectory,
    LoadShader,
    SetWallpaper,
    LaunchMacFile
};

inline DropAction classifyDropAction(const std::string& path, bool isDirectory) {
    if (isDirectory) return DropAction::MountDirectory;
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return DropAction::LaunchMacFile;
    std::string ext = path.substr(dot);
    for (char& ch : ext) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (ext == ".frag" || ext == ".glsl" || ext == ".fs") return DropAction::LoadShader;
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp") return DropAction::SetWallpaper;
    return DropAction::LaunchMacFile;
}

// Debounces transient 1-2 frame HideCursor/ShowCursor blips (e.g. DinoPark Tycoon CopyBits blits)
// while honoring immediate hides during boot and sustained hides (Shufflepuck Cafe, Wolfenstein 3D).
struct CursorFlickerGuard {
    static constexpr int kHideDebounceFrames = 3;
    int consecutiveHiddenFrames = 0;
    bool cursorVisible = true;
    bool hasLastCursor = false;
    MacCursor lastCursor{};
    bool hasLastColorCursor = false;
    PPCColorCursor lastColorCursor{};

    void reset() {
        consecutiveHiddenFrames = 0;
        cursorVisible = true;
        hasLastCursor = false;
        hasLastColorCursor = false;
    }

    const MacCursor* filter(bool isBooting, bool isHidden,
                            const MacCursor* rawCursor,
                            const PPCColorCursor* rawColorCursor,
                            const PPCColorCursor** outColorCursor = nullptr) {
        if (outColorCursor) *outColorCursor = nullptr;
        if (isBooting) {
            consecutiveHiddenFrames = kHideDebounceFrames;
            cursorVisible = false;
            return nullptr;
        }
        if (isHidden) {
            if (consecutiveHiddenFrames < kHideDebounceFrames) {
                ++consecutiveHiddenFrames;
            }
            if (consecutiveHiddenFrames >= kHideDebounceFrames) {
                cursorVisible = false;
                return nullptr;
            }
            // Hold last visible cursor across 1-2 frame transient Hide/Show blit blips!
            if (hasLastColorCursor) {
                if (outColorCursor) *outColorCursor = &lastColorCursor;
                return hasLastCursor ? &lastCursor : &QuickDraw::standardCursor(CURSOR_ARROW);
            }
            return hasLastCursor ? &lastCursor : &QuickDraw::standardCursor(CURSOR_ARROW);
        }
        consecutiveHiddenFrames = 0;
        cursorVisible = true;
        if (rawColorCursor) {
            lastColorCursor = *rawColorCursor;
            hasLastColorCursor = true;
            if (outColorCursor) *outColorCursor = &lastColorCursor;
        } else {
            hasLastColorCursor = false;
        }
        if (rawCursor) {
            lastCursor = *rawCursor;
            hasLastCursor = true;
            return rawCursor;
        }
        return nullptr;
    }
};

// Save the 512x342 Mac screen (monochrome or Color QuickDraw) as a crisp PPM image
bool saveFramebufferPPM(const Memory& mem, const QuickDraw& qd, const std::string& path,
                        int scale = 2, PhosphorMode phosphor = PhosphorMode::ClassicCRT,
                        bool scanlines = false, const MacCursor* cursor = nullptr,
                        MacPoint cursorPos = {0, 0});

// Complete SDL2 + OpenGL 2.0 + Dear ImGui ClassicMac Emulator Application
class ClassicMacApp {
public:
    explicit ClassicMacApp(const LaunchOptions& opts);
    ~ClassicMacApp();

    int run();

private:
    LaunchOptions opts_;
    MacAudio audio_; // Declared before tb_/desktop_ so audio_ outlives them during teardown!
    Memory mem_;
    M68kCPU cpu_;
    QuickDraw qd_;
    Toolbox tb_;
    MacDesktop desktop_;
    ShaderPipeline shaders_;

    SDL_Window* window_ = nullptr;
    void* glContext_ = nullptr;
    bool running_ = false;
    bool cpuPaused_ = false;
    bool hostCursorHidden_ = false;
    int lastHostCursorShape_ = -1;
    std::array<void*, 9> hostCursors_{}; // Cached SDL_Cursor* per ImGuiMouseCursor shape
    CursorFlickerGuard cursorGuard_{};
    bool macMouseCaptured_ = false;
    std::array<bool, 128> heldMacKeys_{};
    int lastKeyDownMacVk_ = -1;
    // Mouse & Keyboard control panel key-repeat pacing (Delay Until Repeat / Key Repeat Rate)
    uint32_t keyFirstDownMs_ = 0;
    uint32_t keyLastRepeatMs_ = 0;
    bool dropTextRepeat_ = false;
    std::string lastWindowTitle_;

    // Display / OpenGL state
    int scale_ = 2;
    bool dynamicScale_ = true;
    bool sharpScale_ = true;  // Sharp-Bilinear pixel-art filter on fractional scales + 1:1 snap
    bool smoothFilter_ = false;
    bool bezel_ = true;
    bool autoFitResolution_ = true;
    bool immersiveMode_ = false;
    bool singleAppMode_ = false;
    bool showHostChrome_ = true;
    bool hasPreImmState_ = false;
    int preImmWinX_ = 0;
    int preImmWinY_ = 0;
    int preImmWinW_ = 1024;
    int preImmWinH_ = 740;
    int preImmMacW_ = 1024;
    int preImmMacH_ = 684;
    bool preImmAutoFit_ = false;
    int lastAutoFitW_ = 0;
    int lastAutoFitH_ = 0;
    PhosphorMode phosphor_ = PhosphorMode::ClassicCRT;
    std::vector<uint32_t> srcRGBA_;
    uint32_t texId_ = 0;
    int texW_ = 0;
    int texH_ = 0;
    int lastTexFilter_ = 0;
    bool texDirty_ = true;
    bool lastUploadedColor_ = false;
    bool lastUploadedIndexed_ = false;
    PhosphorMode lastUploadedPhosphor_ = PhosphorMode::ClassicCRT;
    const MacCursor* lastUploadedCursor_ = nullptr;
    MacCursor lastUploadedCursorData_{};
    const PPCColorCursor* lastUploadedColorCursor_ = nullptr;
    PPCColorCursor lastUploadedColorCursorData_{};
    MacPoint lastUploadedCursorPos_ = {-1, -1};
    uint64_t lastUploadedCpuInsns_ = 0;

    uint32_t shaderProg_ = 0;
    uint64_t compiledShaderVersion_ = 0;
    bool glslReady_ = false;
    int locTex_   = -1;
    int locMac_   = -1;
    int locRes_   = -1;
    int locSrc_   = -1;
    int locOut_   = -1;
    int locTim_   = -1;
    int locSharp_ = -1;
    int locEn_    = -1;
    int locInt_   = -1;
    std::string glRendererInfo_;
    std::string lastShaderError_;
    double startTimeSec_ = 0.0;

    // Last rendered Mac display rect in window coordinates (for exact mouse mapping)
    int dispX_ = 0, dispY_ = 0, dispW_ = 512, dispH_ = 342;
    int menuBarH_ = 22;
    int statusBarH_ = 22;

    // Separate ImGui tool window visibility & focus requests
    bool showShaderWin_ = false;
    bool showDebugWin_ = false;
    bool showMemWin_ = false;
    bool showDevToolsWin_ = false;
    bool focusShaderWin_ = false;
    bool focusDebugWin_ = false;
    bool focusMemWin_ = false;
    bool focusDevToolsWin_ = false;

    // Browser DevTools window state
    char devConsoleFilter_[128] = "";
    char devConsoleInput_[512] = "";
    bool devShowLog_ = true;
    bool devShowWarn_ = true;
    bool devShowErr_ = true;
    bool devAutoScroll_ = true;
    bool devRefocusRepl_ = false;
    bool devShowRawHtml_ = false;
    size_t devLastConsoleCount_ = 0;
    std::vector<std::string> devReplHistory_;
    int devReplHistIdx_ = -1;
    std::string devCachedDomUrl_;
    size_t devCachedDomHtmlLen_ = 0;
    std::string devCachedDomSummary_;

    // Debugger window state (68000 + PowerPC G3/604)
    int editRegIdx_ = 0;
    char editRegHex_[32] = "00000000";
    std::string regEditStatus_;
    int debugArchTab_ = 0; // 0 = 68000, 1 = PowerPC (G3/604)
    bool debugRequestTabSwitch_ = false;
    bool lastSawPPCActive_ = false;
    int ppcEditGprIdx_ = 0;
    char ppcEditGprHex_[32] = "00000000";
    int ppcEditFprIdx_ = 0;
    int ppcFprViewMode_ = 0; // 0 = Double, 1 = Float (single), 2 = Raw Hex
    char ppcEditFprVal_[64] = "0.0";
    char ppcBpAddrHex_[32] = "";
    char ppcWpAddrHex_[32] = "";
    char ppcImportFilter_[64] = "";
    std::string ppcDbgStatus_;
    uint64_t ppcMipsLastInsns_ = 0;
    double ppcMipsLastSec_ = 0.0;
    double ppcLiveMips_ = 0.0;
    uint64_t ppcPrevFrameInsns_ = 0;
    uint64_t ppcFrameInsnsDelta_ = 0;
    uint64_t m68kMipsLastInsns_ = 0;
    double m68kMipsLastSec_ = 0.0;
    double m68kLiveMips_ = 0.0;
    uint64_t m68kPrevFrameInsns_ = 0;
    uint64_t m68kFrameInsnsDelta_ = 0;
    bool ppcUserTraceOverride_ = false;
    bool ppcAutoTraceActive_ = false;

    // 68000 Debugger breakpoints, watchpoints & previous-step register snapshot for amber diff highlighting
    char m68kBpAddrHex_[32] = "";
    char m68kWpAddrHex_[32] = "";
    bool m68kDisasmPin_ = false;
    uint32_t m68kDisasmAddr_ = 0;
    bool ppcDisasmPin_ = false;
    uint32_t ppcDisasmAddr_ = 0;
    bool ppcFocusDisasmTab_ = false;
    bool showPerfHud_ = false;
    bool showShortcutsWin_ = false;
    std::array<float, 60> perfFrameMs_{};
    int perfFramePos_ = 0;
    uint64_t perfLastSampleMs_ = 0;
    uint64_t perfLastInsns_ = 0;
    double perfLiveMips_ = 0.0;
    double perfSmoothFps_ = 60.0;
    std::string screenshotNotice_;
    int lastAlertVolume_ = -1;
    uint64_t screenshotNoticeUntilMs_ = 0;
    bool m68kPrevValid_ = false;
    std::array<uint32_t, 8> m68kPrevD_{};
    std::array<uint32_t, 8> m68kPrevA_{};
    uint32_t m68kPrevPc_  = 0;
    uint16_t m68kPrevSr_  = 0;
    uint32_t m68kPrevUsp_ = 0;
    uint32_t m68kPrevSsp_ = 0;
    void snapshot68kDbgRegs();

    // PowerPC Debugger previous-step register snapshot for changed-register amber highlighting
    bool ppcPrevValid_ = false;
    std::array<uint32_t, 32> ppcPrevGpr_{};
    std::array<uint64_t, 32> ppcPrevFprBits_{};
    uint32_t ppcPrevPc_  = 0;
    uint32_t ppcPrevLr_  = 0;
    uint32_t ppcPrevCtr_ = 0;
    uint32_t ppcPrevCr_  = 0;
    uint32_t ppcPrevXer_ = 0;
    void snapshotPPCDbgRegs();
    // Debugger "Export Trace..." (registers + disassembly @ PC + recent instruction trace + Trap/CFM log)
    std::string build68kTraceReport();
    std::string buildPPCTraceReport();
    bool exportTraceReport(const char* archTag, const std::string& text, std::string& outPath) const;

    // Memory viewer/editor state
    uint32_t memViewAddr_ = 0x000000;
    char memJumpHex_[32] = "000000";
    char memWriteAddr_[32] = "000800";
    char memWriteVal_[256] = "4E 71";
    int memWriteKind_ = 0;
    char memSearchBuf_[256] = "";
    std::string memStatus_ = "Viewing 8 MB Classic Mac RAM, Synthetic ROM & 1 MB Color VRAM.";

    // Fallback in-app File Picker modal (used if native dialog unavailable on minimal Linux)
    bool showFileModal_ = false;
    int fileModalMode_ = 0; // 0=OpenMacFile, 1=LoadShader, 2=SavePPM
    char fileModalPath_[1024] = "";
    std::string fileModalDir_ = ".";
    std::string fileModalError_;
    std::string alertMsg_;

    // Persistent configuration (classicmac.ini) & bound host folder
    std::string configPath_ = "classicmac.ini";
    std::string hostVolumeDir_;
    std::string hostVolumeName_ = "Shared HD";
    std::string customShaderPath_;

    // OpenGL helpers
    bool initGL();
    void shutdownGL();
    void ensureShaderProgram();
    void uploadFramebufferTexture(bool useLinear);
    void computeDisplayRect(int winW, int winH, int fbW, int fbH);
    void renderMacDisplayGL(int winW, int winH, int fbW, int fbH);

    // Input mapping
    bool windowToMacCoords(int wx, int wy, int& mx, int& my) const;
    void handleSDLEvent(const void* sdlEventPtr);

    // Actions
    void snapWindowToScale(int s);
    void zoomWindowBy(double factor);
    void applyDisplayResolution(int width, int height, bool resizeWindow = true, bool persist = true);
    void setImmersiveMode(bool active);
    void syncAutoFitResolution(int winW, int winH, bool force = false);
    bool currentAppNeedsAspectLock() const;
    void triggerOpenMacFile();
    void triggerExtractArchive();
    void triggerMountHostFolder();
    void triggerLoadShaderFile();
    void triggerSaveScreenshot();
    bool saveQuickScreenshotPNG();
    void executeFileAction(int mode, const std::string& path);
    void saveConfigNow(bool showNotice = false);
    bool launchBuiltinPPCDemo(const std::string& name);
    void jumpMemoryTo(uint32_t addr);
    void initHostCursors();
    void freeHostCursors();
    void updateHostMouseCursor(bool hideHostCursor, int imguiCursor);

    // ImGui UI panels
    void renderImGui(int winW, int winH);
    void renderMainMenuBar();
    void renderStatusBar(int winW, int winH);
    void renderShaderWindow();
    void renderDebuggerWindow();
    void renderMemoryWindow();
    void renderDevToolsWindow();
    void renderPerfHudOverlay(int winW);
    void renderShortcutsModal();
    void renderFileModal();
    void renderAlertModal();
};

} // namespace mac
