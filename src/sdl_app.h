#pragma once

#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "shader_pipeline.h"
#include "emulator_config.h"
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;

namespace mac {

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
    bool macMouseCaptured_ = false;

    // Display / OpenGL state
    int scale_ = 2;
    bool dynamicScale_ = true;
    bool sharpScale_ = true;  // Sharp-Bilinear pixel-art filter on fractional scales + 1:1 snap
    bool smoothFilter_ = false;
    bool bezel_ = true;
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
    bool focusShaderWin_ = false;
    bool focusDebugWin_ = false;
    bool focusMemWin_ = false;

    // Debugger window state
    int editRegIdx_ = 0;
    char editRegHex_[32] = "00000000";
    std::string regEditStatus_;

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
    void triggerOpenMacFile();
    void triggerExtractArchive();
    void triggerMountHostFolder();
    void triggerLoadShaderFile();
    void triggerSaveScreenshot();
    void executeFileAction(int mode, const std::string& path);
    void saveConfigNow(bool showNotice = false);

    // ImGui UI panels
    void renderImGui(int winW, int winH);
    void renderMainMenuBar();
    void renderStatusBar(int winW, int winH);
    void renderShaderWindow();
    void renderDebuggerWindow();
    void renderMemoryWindow();
    void renderFileModal();
    void renderAlertModal();
};

} // namespace mac
