#pragma once

#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mem_inspector.h"
#include "shader_pipeline.h"
#include "gl_screen.h"

#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Value_Slider.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Text_Display.H>
#include <FL/Fl_Text_Buffer.H>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mac {

struct LaunchOptions {
    bool fastBoot = false;
    bool colorMode = true; // Mac OS 7.5.5 Color QuickDraw by default (--mono for 1-bit B&W)
    bool crtPreset = false;
    int scale = 2;
    bool bezel = true;
    bool scanlines = false;
    std::string customShaderFile;
    std::string openFile;
    std::string runDemo;
    std::string headlessScreenshot;
    int headlessFrames = 10;
};

// Exports the 512x342 framebuffer (color or 1-bit monochrome, scaled) to a PPM file
bool saveFramebufferPPM(const Memory& mem, const QuickDraw& qd, const std::string& path,
                        int scale = 2, PhosphorMode phosphor = PhosphorMode::ClassicCRT,
                        bool scanlines = false, const MacCursor* cursor = nullptr,
                        MacPoint cursorPos = {171, 256});

class ShaderWindow : public Fl_Double_Window {
public:
    ShaderWindow(ShaderPipeline& pipeline, MacGLScreenWidget& screen);
    void refresh();

private:
    ShaderPipeline& pipeline_;
    MacGLScreenWidget& screen_;

    struct ModRow {
        std::string id;
        Fl_Check_Button* check = nullptr;
        Fl_Value_Slider* slider = nullptr;
    };
    std::vector<ModRow> rows_;
    Fl_Box* gpuInfoBox_ = nullptr;
    Fl_Box* statusBox_ = nullptr;

    void syncControlsFromPipeline();
    void loadCustomShaderDialog();
};

class DebuggerWindow : public Fl_Double_Window {
public:
    DebuggerWindow(M68kCPU& cpu, Toolbox& tb, MacDesktop& desktop, bool& cpuPaused,
                   std::function<void()> onOpenMemory, std::function<void()> onStateChanged);
    void refresh();

private:
    M68kCPU& cpu_;
    Toolbox& tb_;
    MacDesktop& desktop_;
    bool& cpuPaused_;
    std::function<void()> onOpenMemory_;
    std::function<void()> onStateChanged_;

    Fl_Choice* regChoice_ = nullptr;
    Fl_Input* regValInput_ = nullptr;
    Fl_Box* regStatus_ = nullptr;
    Fl_Text_Buffer* regBuf_ = nullptr;
    Fl_Text_Buffer* disBuf_ = nullptr;
    Fl_Text_Buffer* trapBuf_ = nullptr;
    Fl_Text_Display* regDisp_ = nullptr;
    Fl_Text_Display* disDisp_ = nullptr;
    Fl_Text_Display* trapDisp_ = nullptr;

    void applyRegisterEdit();
};

class MemoryWindow : public Fl_Double_Window {
public:
    MemoryWindow(Memory& mem, M68kCPU& cpu, std::function<void()> onMemoryModified);
    void refresh();
    void jumpTo(uint32_t addr);

private:
    Memory& mem_;
    M68kCPU& cpu_;
    std::function<void()> onMemoryModified_;

    uint32_t viewAddr_ = 0x000000;
    static constexpr int ROWS = 24;
    static constexpr int BYTES_PER_ROW = 16;

    Fl_Input* addrInput_ = nullptr;
    Fl_Input* writeAddrInput_ = nullptr;
    Fl_Choice* writeKindChoice_ = nullptr;
    Fl_Input* writeValInput_ = nullptr;
    Fl_Input* searchInput_ = nullptr;
    Fl_Box* statusBox_ = nullptr;
    Fl_Text_Buffer* dumpBuf_ = nullptr;
    Fl_Text_Display* dumpDisp_ = nullptr;

    void doJumpFromInput();
    void doWriteMemory();
    void doSearch(bool asHex);
    void setStatus(const std::string& msg);
};

class ClassicMacApp {
public:
    explicit ClassicMacApp(const LaunchOptions& opts);
    ~ClassicMacApp();

    int run();

private:
    LaunchOptions opts_;
    Memory mem_;
    M68kCPU cpu_;
    QuickDraw qd_;
    Toolbox tb_;
    MacDesktop desktop_;
    ShaderPipeline shaders_;

    bool cpuPaused_ = false;

    Fl_Double_Window* mainWin_ = nullptr;
    Fl_Menu_Bar* menuBar_ = nullptr;
    MacGLScreenWidget* screen_ = nullptr;
    Fl_Box* statusBar_ = nullptr;
    std::unique_ptr<ShaderWindow> shaderWin_;
    std::unique_ptr<DebuggerWindow> debugWin_;
    std::unique_ptr<MemoryWindow> memWin_;

    void buildUI();
    void snapWindowToScale(int s);
    void zoomWindowBy(double factor);
    void onTimer();
    void openFileDialog();
    void saveScreenshotDialog();
    void toggleShaderWindow();
    void toggleDebugger();
    void toggleMemoryWindow();

    static void timerCB(void* data);
};

} // namespace mac
