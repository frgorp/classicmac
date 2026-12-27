#include "fltk_app.h"
#include <FL/Fl_File_Chooser.H>
#include <FL/fl_ask.H>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace mac {

bool saveFramebufferPPM(const Memory& mem, const QuickDraw& qd, const std::string& path,
                        int scale, PhosphorMode phosphor, bool scanlines,
                        const MacCursor* cursor, MacPoint cursorPos) {
    scale = std::clamp(scale, 1, 4);
    int outW = static_cast<int>(SCREEN_WIDTH) * scale;
    int outH = static_cast<int>(SCREEN_HEIGHT) * scale;
    std::vector<uint8_t> rgb(static_cast<size_t>(outW * outH * 3));

    uint8_t wr, wg, wb, br, bg, bb;
    getPhosphorColors(phosphor, wr, wg, wb, br, bg, bb);
    const uint8_t* fb = mem.framebuffer();
    const uint8_t* cfb = qd.colorFramebuffer();
    bool isColor = qd.colorMode();

    for (int y = 0; y < static_cast<int>(SCREEN_HEIGHT); ++y) {
        for (int x = 0; x < static_cast<int>(SCREEN_WIDTH); ++x) {
            uint8_t r, g, b;
            if (isColor) {
                size_t ci = static_cast<size_t>((y * static_cast<int>(SCREEN_WIDTH) + x) * 3);
                r = cfb[ci + 0]; g = cfb[ci + 1]; b = cfb[ci + 2];
            } else {
                bool black = (fb[y * SCREEN_ROW_BYTES + (x >> 3)] & (0x80u >> (x & 7))) != 0;
                r = black ? br : wr; g = black ? bg : wg; b = black ? bb : wb;
            }
            if (cursor) {
                int cx = x - (cursorPos.h - cursor->hotH);
                int cy = y - (cursorPos.v - cursor->hotV);
                if (cx >= 0 && cx < 16 && cy >= 0 && cy < 16) {
                    uint16_t bit = static_cast<uint16_t>(0x8000u >> cx);
                    if (cursor->mask[cy] & bit) {
                        bool cblk = (cursor->data[cy] & bit) != 0;
                        if (isColor) { r = g = b = cblk ? 0 : 255; }
                        else { r = cblk ? br : wr; g = cblk ? bg : wg; b = cblk ? bb : wb; }
                    }
                }
            }
            for (int sy = 0; sy < scale; ++sy) {
                bool dim = scanlines && scale >= 2 && (sy == scale - 1);
                uint8_t rr = dim ? static_cast<uint8_t>((r * 86) / 100) : r;
                uint8_t gg = dim ? static_cast<uint8_t>((g * 86) / 100) : g;
                uint8_t bb2 = dim ? static_cast<uint8_t>((b * 86) / 100) : b;
                int dy = y * scale + sy;
                for (int sx = 0; sx < scale; ++sx) {
                    size_t idx = static_cast<size_t>((dy * outW + (x * scale + sx)) * 3);
                    rgb[idx + 0] = rr;
                    rgb[idx + 1] = gg;
                    rgb[idx + 2] = bb2;
                }
            }
        }
    }

    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "P6\n" << outW << " " << outH << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    return out.good();
}

// =========================================================================
// GPU Shader Modifiers Control Window (auto-generated from ShaderPipeline!)
// =========================================================================

ShaderWindow::ShaderWindow(ShaderPipeline& pipeline, MacGLScreenWidget& screen)
    : Fl_Double_Window(520, 128 + static_cast<int>(pipeline.modifiers().size()) * 32,
                       "GPU Shader Modifiers (OpenGL GLSL)"),
      pipeline_(pipeline), screen_(screen) {
    begin();

    gpuInfoBox_ = new Fl_Box(10, 8, 500, 22, "OpenGL GPU: initializing...");
    gpuInfoBox_->box(FL_DOWN_BOX);
    gpuInfoBox_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    gpuInfoBox_->labelsize(11);

    auto* btnPreset = new Fl_Button(10, 36, 126, 24, "Classic CRT Preset");
    btnPreset->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<ShaderWindow*>(d);
        self->pipeline_.applyClassicCRTPreset();
        self->syncControlsFromPipeline();
        self->screen_.redraw();
    }, this);

    auto* btnReset = new Fl_Button(142, 36, 98, 24, "Reset All Off");
    btnReset->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<ShaderWindow*>(d);
        self->pipeline_.resetAll();
        self->syncControlsFromPipeline();
        self->screen_.redraw();
    }, this);

    auto* btnLoad = new Fl_Button(246, 36, 146, 24, "Load Custom .frag...");
    btnLoad->callback([](Fl_Widget*, void* d) {
        static_cast<ShaderWindow*>(d)->loadCustomShaderDialog();
    }, this);

    auto* btnClear = new Fl_Button(398, 36, 112, 24, "Clear Custom");
    btnClear->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<ShaderWindow*>(d);
        self->pipeline_.clearCustomFragment();
        self->screen_.redraw();
        self->refresh();
    }, this);

    int y = 70;
    for (const auto& mod : pipeline_.modifiers()) {
        ModRow row;
        row.id = mod.id;

        row.check = new Fl_Check_Button(12, y, 178, 24);
        row.check->copy_label(mod.name.c_str());
        row.check->copy_tooltip(mod.description.c_str());
        row.check->value(mod.enabled ? 1 : 0);

        row.slider = new Fl_Value_Slider(196, y, 314, 24);
        row.slider->type(FL_HOR_NICE_SLIDER);
        row.slider->bounds(0.0, 1.0);
        row.slider->step(0.01);
        row.slider->value(mod.intensity);

        rows_.push_back(row);
        y += 32;
    }

    // Bind callbacks using stable indices
    for (size_t i = 0; i < rows_.size(); ++i) {
        struct Binding { ShaderWindow* win; size_t idx; };
        auto* b = new Binding{this, i};
        rows_[i].check->callback([](Fl_Widget* w, void* d) {
            auto* bnd = static_cast<Binding*>(d);
            auto* chk = static_cast<Fl_Check_Button*>(w);
            bnd->win->pipeline_.setEnabled(bnd->win->rows_[bnd->idx].id, chk->value() != 0);
            bnd->win->screen_.redraw();
        }, b);
        rows_[i].slider->callback([](Fl_Widget* w, void* d) {
            auto* bnd = static_cast<Binding*>(d);
            auto* sld = static_cast<Fl_Value_Slider*>(w);
            bnd->win->pipeline_.setIntensity(bnd->win->rows_[bnd->idx].id, static_cast<float>(sld->value()));
            bnd->win->screen_.redraw();
        }, b);
    }

    statusBox_ = new Fl_Box(10, y + 6, 500, 38,
        "Stack any modifiers live on GPU, or load a custom GLSL .frag file.");
    statusBox_->box(FL_DOWN_BOX);
    statusBox_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    statusBox_->labelsize(11);

    end();
}

void ShaderWindow::syncControlsFromPipeline() {
    for (auto& r : rows_) {
        if (const auto* m = pipeline_.findModifier(r.id)) {
            r.check->value(m->enabled ? 1 : 0);
            r.slider->value(m->intensity);
        }
    }
    refresh();
}

void ShaderWindow::loadCustomShaderDialog() {
    const char* file = fl_file_chooser("Load Custom GLSL Fragment Shader", "GLSL Shaders (*.{frag,glsl,fs})", nullptr);
    if (!file) return;
    std::string err;
    if (!pipeline_.loadCustomFragmentFile(file, err)) {
        fl_alert("%s", err.c_str());
        return;
    }
    screen_.redraw();
    refresh();
}

void ShaderWindow::refresh() {
    if (!shown()) return;
    std::string info = "GPU: " + screen_.gpuRendererInfo() +
                       (screen_.glslActive() ? "  [GLSL Active]" : "  [Fixed-Function Fallback]");
    gpuInfoBox_->copy_label(info.c_str());

    if (!screen_.lastShaderError().empty()) {
        std::string msg = "Shader Compile Error: " + screen_.lastShaderError();
        statusBox_->copy_label(msg.c_str());
    } else if (pipeline_.hasCustomFragment()) {
        std::string msg = "Custom Fragment Shader Active: " + pipeline_.customFragmentName();
        statusBox_->copy_label(msg.c_str());
    } else {
        statusBox_->copy_label("Stack built-in modifiers live on GPU, or add new modifiers in shader_pipeline.cpp / .frag.");
    }
}

// =========================================================================
// Separate 68000 CPU, Registers & A-Line Trap Debugger Window
// =========================================================================

DebuggerWindow::DebuggerWindow(M68kCPU& cpu, Toolbox& tb, MacDesktop& desktop, bool& cpuPaused,
                               std::function<void()> onOpenMemory, std::function<void()> onStateChanged)
    : Fl_Double_Window(780, 540, "68000 CPU State, Registers & Trap Monitor"),
      cpu_(cpu), tb_(tb), desktop_(desktop), cpuPaused_(cpuPaused),
      onOpenMemory_(std::move(onOpenMemory)), onStateChanged_(std::move(onStateChanged)) {
    begin();

    auto* btnPause = new Fl_Button(10, 10, 100, 26, "Pause/Resume");
    btnPause->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->cpuPaused_ = !self->cpuPaused_;
        self->refresh();
    }, this);

    auto* btnStep = new Fl_Button(116, 10, 68, 26, "Step 1");
    btnStep->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->cpuPaused_ = true;
        if (!self->cpu_.halted) self->cpu_.step();
        self->refresh();
        if (self->onStateChanged_) self->onStateChanged_();
    }, this);

    auto* btnStep10 = new Fl_Button(190, 10, 74, 26, "Step 10");
    btnStep10->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->cpuPaused_ = true;
        if (!self->cpu_.halted) self->cpu_.run(10);
        self->refresh();
        if (self->onStateChanged_) self->onStateChanged_();
    }, this);

    auto* btnStep100 = new Fl_Button(270, 10, 82, 26, "Step 100");
    btnStep100->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->cpuPaused_ = true;
        if (!self->cpu_.halted) self->cpu_.run(100);
        self->refresh();
        if (self->onStateChanged_) self->onStateChanged_();
    }, this);

    auto* btnQuitApp = new Fl_Button(360, 10, 114, 26, "Force Quit App");
    btnQuitApp->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->desktop_.forceQuitApp();
        self->refresh();
        if (self->onStateChanged_) self->onStateChanged_();
    }, this);

    auto* btnMem = new Fl_Button(482, 10, 134, 26, "Memory Viewer...");
    btnMem->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        if (self->onOpenMemory_) self->onOpenMemory_();
    }, this);

    auto* btnClear = new Fl_Button(624, 10, 90, 26, "Clear Log");
    btnClear->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<DebuggerWindow*>(d);
        self->tb_.clearTrapLog();
        self->refresh();
    }, this);

    regChoice_ = new Fl_Choice(70, 44, 72, 24, "Edit Reg:");
    const char* regNames[] = {
        "D0","D1","D2","D3","D4","D5","D6","D7",
        "A0","A1","A2","A3","A4","A5","A6","A7",
        "PC","SR"
    };
    for (const char* rn : regNames) regChoice_->add(rn);
    regChoice_->value(0);

    regValInput_ = new Fl_Input(204, 44, 120, 24, "Hex Val:");
    regValInput_->value("00000000");

    auto* btnSetReg = new Fl_Button(330, 44, 72, 24, "Set Reg");
    btnSetReg->callback([](Fl_Widget*, void* d) {
        static_cast<DebuggerWindow*>(d)->applyRegisterEdit();
    }, this);

    regStatus_ = new Fl_Box(410, 44, 360, 24, "");
    regStatus_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    regStatus_->labelsize(12);

    regBuf_  = new Fl_Text_Buffer();
    disBuf_  = new Fl_Text_Buffer();
    trapBuf_ = new Fl_Text_Buffer();

    auto* lbl1 = new Fl_Box(10, 74, 370, 18, "Motorola 68000 Registers & CPU State");
    lbl1->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    regDisp_ = new Fl_Text_Display(10, 94, 370, 210);
    regDisp_->buffer(regBuf_);
    regDisp_->textfont(FL_COURIER);
    regDisp_->textsize(12);

    auto* lbl2 = new Fl_Box(10, 310, 370, 18, "Live 68000 Disassembly (@ PC)");
    lbl2->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    disDisp_ = new Fl_Text_Display(10, 330, 370, 200);
    disDisp_->buffer(disBuf_);
    disDisp_->textfont(FL_COURIER);
    disDisp_->textsize(12);

    auto* lbl3 = new Fl_Box(390, 74, 380, 18, "A-Line Macintosh Toolbox Trap Log");
    lbl3->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    trapDisp_ = new Fl_Text_Display(390, 94, 380, 436);
    trapDisp_->buffer(trapBuf_);
    trapDisp_->textfont(FL_COURIER);
    trapDisp_->textsize(12);

    end();
    resizable(trapDisp_);
}

void DebuggerWindow::applyRegisterEdit() {
    const char* raw = regValInput_->value();
    if (!raw) return;
    std::string s = raw;
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i < s.size() && s[i] == '$') ++i;
    else if (i + 1 < s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) i += 2;
    uint32_t val = 0;
    bool ok = false;
    while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        int d = (c >= '0' && c <= '9') ? (c - '0')
              : (c >= 'a' && c <= 'f') ? (10 + c - 'a')
              : (c >= 'A' && c <= 'F') ? (10 + c - 'A') : -1;
        if (d < 0) { ok = false; break; }
        val = (val << 4) | static_cast<uint32_t>(d);
        ok = true;
        ++i;
    }
    if (!ok) {
        regStatus_->copy_label("Invalid hex value.");
        return;
    }
    int idx = regChoice_->value();
    if (idx >= 0 && idx < 8) cpu_.d[idx] = val;
    else if (idx >= 8 && idx < 16) cpu_.a[idx - 8] = val;
    else if (idx == 16) cpu_.pc = val & 0x00FFFFFFu;
    else if (idx == 17) cpu_.sr = static_cast<uint16_t>(val & 0xFFFFu);

    char msg[64];
    std::snprintf(msg, sizeof(msg), "Set %s = $%08X", regChoice_->text(), val);
    regStatus_->copy_label(msg);
    refresh();
    if (onStateChanged_) onStateChanged_();
}

void DebuggerWindow::refresh() {
    if (!shown()) return;

    char buf[1280];
    std::snprintf(buf, sizeof(buf),
        "State: %-12s App: %s\n"
        "PC:  $%06X   SR:  $%04X [%s]\n"
        "USP: $%06X   SSP: $%06X   IPL: %u\n"
        "Insns: %-10llu Cycles: %-10llu Ticks: %u\n"
        "----------------------------------------\n"
        "D0: %08X     A0: %08X\n"
        "D1: %08X     A1: %08X\n"
        "D2: %08X     A2: %08X\n"
        "D3: %08X     A3: %08X\n"
        "D4: %08X     A4: %08X\n"
        "D5: %08X     A5: %08X\n"
        "D6: %08X     A6: %08X\n"
        "D7: %08X     A7: %08X (SP)",
        cpuPaused_ ? "PAUSED" : (tb_.isAppRunning() ? "RUNNING 68K" : "FINDER HLE"),
        tb_.isAppRunning() ? tb_.currentAppName().c_str() : "(Finder)",
        cpu_.pc, cpu_.sr, cpu_.formatSR().c_str(),
        cpu_.usp, cpu_.ssp, (cpu_.sr >> 8) & 7,
        static_cast<unsigned long long>(cpu_.totalInstructions),
        static_cast<unsigned long long>(cpu_.totalCycles),
        tb_.ticks(),
        cpu_.d[0], cpu_.a[0], cpu_.d[1], cpu_.a[1],
        cpu_.d[2], cpu_.a[2], cpu_.d[3], cpu_.a[3],
        cpu_.d[4], cpu_.a[4], cpu_.d[5], cpu_.a[5],
        cpu_.d[6], cpu_.a[6], cpu_.d[7], cpu_.a[7]);
    regBuf_->text(buf);

    std::string dis;
    uint32_t addr = cpu_.pc;
    for (int i = 0; i < 12; ++i) {
        uint32_t next = addr + 2;
        char line[128];
        std::snprintf(line, sizeof(line), "%s $%06X: %s\n",
                      (i == 0) ? ">" : " ", addr, cpu_.disassemble(addr, &next).c_str());
        dis += line;
        addr = next;
    }
    disBuf_->text(dis.c_str());

    std::string traps;
    const auto& log = tb_.trapLog();
    int start = std::max(0, static_cast<int>(log.size()) - 30);
    for (int i = start; i < static_cast<int>(log.size()); ++i) {
        char line[128];
        std::snprintf(line, sizeof(line), "$%06X  $%04X  %s\n",
                      log[i].pc, log[i].trap, log[i].name.c_str());
        traps += line;
    }
    if (traps.empty()) traps = "(Launch a 68000 app to watch live A-line traps!)\n";
    trapBuf_->text(traps.c_str());
}

// =========================================================================
// Separate Main Memory Viewer & Live Editor Window
// =========================================================================

MemoryWindow::MemoryWindow(Memory& mem, M68kCPU& cpu, std::function<void()> onMemoryModified)
    : Fl_Double_Window(740, 560, "Main Memory Viewer & Live Editor (4 MB RAM + ROM)"),
      mem_(mem), cpu_(cpu), onMemoryModified_(std::move(onMemoryModified)) {
    begin();

    addrInput_ = new Fl_Input(72, 10, 96, 24, "Address:");
    addrInput_->value("000000");

    auto* btnGo = new Fl_Button(174, 10, 44, 24, "Go");
    btnGo->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->doJumpFromInput(); }, this);

    auto* btnPrev = new Fl_Button(224, 10, 82, 24, "< Prev Pg");
    btnPrev->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<MemoryWindow*>(d);
        uint32_t step = ROWS * BYTES_PER_ROW;
        self->jumpTo(self->viewAddr_ >= step ? self->viewAddr_ - step : 0);
    }, this);

    auto* btnNext = new Fl_Button(312, 10, 82, 24, "Next Pg >");
    btnNext->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<MemoryWindow*>(d);
        self->jumpTo((self->viewAddr_ + ROWS * BYTES_PER_ROW) & 0x00FFFFFFu);
    }, this);

    auto* btnRef = new Fl_Button(400, 10, 72, 24, "Refresh");
    btnRef->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->refresh(); }, this);

    searchInput_ = new Fl_Input(520, 10, 104, 24, "Find:");
    auto* btnFindAsc = new Fl_Button(628, 10, 50, 24, "ASCII");
    btnFindAsc->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->doSearch(false); }, this);
    auto* btnFindHex = new Fl_Button(682, 10, 48, 24, "Hex");
    btnFindHex->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->doSearch(true); }, this);

    auto* q1 = new Fl_Button(10, 40, 100, 22, "LowMem $0000");
    q1->labelsize(11);
    q1->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->jumpTo(0x000000); }, this);

    auto* q2 = new Fl_Button(114, 40, 96, 22, "Heap $020000");
    q2->labelsize(11);
    q2->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->jumpTo(HEAP_BASE); }, this);

    auto* q3 = new Fl_Button(214, 40, 76, 22, "Jump PC");
    q3->labelsize(11);
    q3->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<MemoryWindow*>(d);
        self->jumpTo(self->cpu_.pc & ~0xFu);
    }, this);

    auto* q4 = new Fl_Button(294, 40, 82, 22, "Stack (A7)");
    q4->labelsize(11);
    q4->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<MemoryWindow*>(d);
        self->jumpTo(self->cpu_.a[7] & ~0xFu);
    }, this);

    auto* q5 = new Fl_Button(380, 40, 82, 22, "A5 World");
    q5->labelsize(11);
    q5->callback([](Fl_Widget*, void* d) {
        auto* self = static_cast<MemoryWindow*>(d);
        self->jumpTo((self->cpu_.a[5] - 0x40) & ~0xFu);
    }, this);

    auto* q6 = new Fl_Button(466, 40, 122, 22, "Screen $3FA700");
    q6->labelsize(11);
    q6->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->jumpTo(SCREEN_BASE); }, this);

    auto* q7 = new Fl_Button(592, 40, 138, 22, "Clean ROM $400000");
    q7->labelsize(11);
    q7->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->jumpTo(ROM_BASE); }, this);

    dumpBuf_ = new Fl_Text_Buffer();
    dumpDisp_ = new Fl_Text_Display(10, 68, 720, 406);
    dumpDisp_->buffer(dumpBuf_);
    dumpDisp_->textfont(FL_COURIER);
    dumpDisp_->textsize(12);

    writeAddrInput_ = new Fl_Input(82, 482, 88, 24, "Write Addr:");
    writeAddrInput_->value("3FA700");

    writeKindChoice_ = new Fl_Choice(214, 482, 134, 24, "Type:");
    writeKindChoice_->add("Hex Bytes");
    writeKindChoice_->add("Byte (8-bit)");
    writeKindChoice_->add("Word (16-bit BE)");
    writeKindChoice_->add("Long (32-bit BE)");
    writeKindChoice_->add("ASCII Text");
    writeKindChoice_->value(0);

    writeValInput_ = new Fl_Input(398, 482, 220, 24, "Value:");
    writeValInput_->value("FF 00 FF 00 FF 00 FF 00");

    auto* btnWrite = new Fl_Button(624, 482, 106, 24, "Write Memory");
    btnWrite->callback([](Fl_Widget*, void* d) { static_cast<MemoryWindow*>(d)->doWriteMemory(); }, this);

    statusBox_ = new Fl_Box(10, 514, 720, 36,
        "Tip: Write to $3FA700 (ScrnBase) to poke pixels live, or $000910 (CurApName) / $020000 (Heap).");
    statusBox_->box(FL_DOWN_BOX);
    statusBox_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    statusBox_->labelsize(11);

    end();
    resizable(dumpDisp_);
}

void MemoryWindow::setStatus(const std::string& msg) {
    statusBox_->copy_label(msg.c_str());
}

void MemoryWindow::jumpTo(uint32_t addr) {
    viewAddr_ = addr & 0x00FFFFFFu;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%06X", viewAddr_);
    addrInput_->value(buf);
    writeAddrInput_->value(buf);
    refresh();
}

void MemoryWindow::doJumpFromInput() {
    uint32_t addr = 0;
    if (!MemInspector::parseHexAddress(addrInput_->value(), addr)) {
        setStatus("Invalid hex address (e.g. 000910 or $3FA700).");
        return;
    }
    jumpTo(addr);
    char msg[64];
    std::snprintf(msg, sizeof(msg), "Viewing memory at $%06X.", viewAddr_);
    setStatus(msg);
}

void MemoryWindow::doWriteMemory() {
    uint32_t addr = 0;
    if (!MemInspector::parseHexAddress(writeAddrInput_->value(), addr)) {
        setStatus("Invalid write address.");
        return;
    }
    auto kind = static_cast<MemWriteKind>(std::clamp(writeKindChoice_->value(), 0, 4));
    std::string msg;
    size_t written = MemInspector::writeMemory(mem_, addr, kind, writeValInput_->value(), msg);
    setStatus(msg);
    if (written > 0) {
        if (addr < viewAddr_ || addr >= viewAddr_ + ROWS * BYTES_PER_ROW) {
            viewAddr_ = addr & ~0xFu;
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%06X", viewAddr_);
            addrInput_->value(buf);
        }
        refresh();
        if (onMemoryModified_) onMemoryModified_();
    }
}

void MemoryWindow::doSearch(bool asHex) {
    std::string q = searchInput_->value() ? searchInput_->value() : "";
    std::vector<uint8_t> pat;
    if (asHex) {
        if (!MemInspector::parseHexBytes(q, pat)) {
            setStatus("Invalid hex search pattern (e.g. '4E 75' or 'A86E').");
            return;
        }
    } else {
        if (q.empty()) {
            setStatus("Enter ASCII text to search for (e.g. 'Finder').");
            return;
        }
        pat.assign(q.begin(), q.end());
    }

    uint32_t found = 0;
    uint32_t start = (viewAddr_ + 1) < RAM_SIZE ? (viewAddr_ + 1) : 0;
    bool hit = MemInspector::findBytes(mem_, start, pat, found);
    if (!hit && start > 0) hit = MemInspector::findBytes(mem_, 0, pat, found);
    if (hit) {
        jumpTo(found);
        char msg[96];
        std::snprintf(msg, sizeof(msg), "Match found at $%06X (%zu bytes).", found, pat.size());
        setStatus(msg);
    } else {
        setStatus("Pattern not found in 4 MB RAM.");
    }
}

void MemoryWindow::refresh() {
    if (!shown()) return;
    std::string dump = MemInspector::formatHexDump(mem_, viewAddr_, ROWS, BYTES_PER_ROW);
    dumpBuf_->text(dump.c_str());
}

// =========================================================================
// Main FLTK Emulator Application
// =========================================================================

ClassicMacApp::ClassicMacApp(const LaunchOptions& opts)
    : opts_(opts), cpu_(mem_), qd_(mem_), tb_(mem_, cpu_, qd_),
      desktop_(mem_, cpu_, qd_, tb_) {
    desktop_.onBeep = []() { fl_beep(FL_BEEP_DEFAULT); };
    qd_.setColorMode(opts_.colorMode);
    if (opts_.crtPreset) shaders_.applyClassicCRTPreset();
    if (opts_.scanlines) shaders_.setEnabled("scanlines", true);
    if (!opts_.customShaderFile.empty()) {
        std::string err;
        shaders_.loadCustomFragmentFile(opts_.customShaderFile, err);
    }
    desktop_.reset(opts_.fastBoot);

    if (!opts_.openFile.empty()) {
        std::string msg;
        desktop_.mountExternalFile(opts_.openFile, msg);
    }
    if (!opts_.runDemo.empty()) {
        desktop_.launchBuiltin68kApp(opts_.runDemo);
    }
}

ClassicMacApp::~ClassicMacApp() {
    Fl::remove_timeout(timerCB, this);
    delete mainWin_;
}

void ClassicMacApp::snapWindowToScale(int s) {
    s = std::clamp(s, 1, 3);
    screen_->setScale(s);
    int pad = screen_->bezel() ? 32 : 0;
    int w = static_cast<int>(SCREEN_WIDTH) * s + pad;
    int h = static_cast<int>(SCREEN_HEIGHT) * s + pad + 26 + 22;
    mainWin_->size(w, h);
    mainWin_->redraw();
}

void ClassicMacApp::zoomWindowBy(double factor) {
    int pad = screen_->bezel() ? 32 : 0;
    int curContentW = std::max(256, mainWin_->w() - pad);
    int newContentW = std::clamp(static_cast<int>(std::round(curContentW * factor)), 512, 2048);
    int newContentH = static_cast<int>(std::round(newContentW * (static_cast<double>(SCREEN_HEIGHT) / SCREEN_WIDTH)));
    mainWin_->size(newContentW + pad, newContentH + pad + 26 + 22);
    mainWin_->redraw();
}

void ClassicMacApp::buildUI() {
    int s = std::clamp(opts_.scale, 1, 3);
    int pad = opts_.bezel ? 32 : 0;
    int w = static_cast<int>(SCREEN_WIDTH) * s + pad;
    int h = static_cast<int>(SCREEN_HEIGHT) * s + pad + 26 + 22;

    mainWin_ = new Fl_Double_Window(w, h, "ClassicMac - Mac OS 7.5.5 (ROM-Free 68000 OpenGL Emulator)");
    mainWin_->begin();

    menuBar_ = new Fl_Menu_Bar(0, 0, w, 26);
    menuBar_->add("&Emulator/&Open Mac App or Disk Image...", FL_CTRL + 'o',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->openFileDialog(); }, this);
    menuBar_->add("&Emulator/Launch 68k Demo/MacWeb Browser (68000)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.launchBuiltin68kApp("browser"); }, this);
    menuBar_->add("&Emulator/Launch 68k Demo/Bounce (68000)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.launchBuiltin68kApp("bounce"); }, this);
    menuBar_->add("&Emulator/Launch 68k Demo/QuickDraw Showcase (68000)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.launchBuiltin68kApp("qd"); }, this);
    menuBar_->add("&Emulator/Launch 68k Demo/Moire Art (68000)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.launchBuiltin68kApp("moire"); }, this);
    menuBar_->add("&Emulator/Launch 68k Demo/Hello Macintosh (68000)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.launchBuiltin68kApp("hello"); }, this);
    menuBar_->add("&Emulator/Force Quit 68k App", FL_CTRL + 'k',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.forceQuitApp(); }, this);
    menuBar_->add("&Emulator/&Reset Macintosh", FL_CTRL + 'r',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->desktop_.reset(false); }, this, FL_MENU_DIVIDER);
    menuBar_->add("&Emulator/Save Screenshot (PPM)...", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->saveScreenshotDialog(); }, this, FL_MENU_DIVIDER);
    menuBar_->add("&Emulator/&Quit", FL_CTRL + 'q',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->mainWin_->hide(); }, this);

    menuBar_->add("&View/Color Mac OS 7.5.5 (Color QuickDraw)", FL_CTRL + 'm',
                  [](Fl_Widget*, void* d) {
                      auto* a = static_cast<ClassicMacApp*>(d);
                      a->desktop_.setColorMode(!a->desktop_.colorMode());
                      if (a->desktop_.isRunning68kApp()) a->tb_.drawAppChrome();
                      a->screen_->redraw();
                  }, this,
                  FL_MENU_TOGGLE | (opts_.colorMode ? FL_MENU_VALUE : 0) | FL_MENU_DIVIDER);
    menuBar_->add("&View/GPU Shader Modifiers...", FL_CTRL + 'g',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->toggleShaderWindow(); }, this);
    menuBar_->add("&View/Classic CRT Shader Preset", 0,
                  [](Fl_Widget*, void* d) {
                      auto* a = static_cast<ClassicMacApp*>(d);
                      a->shaders_.applyClassicCRTPreset();
                      if (a->shaderWin_) a->shaderWin_->refresh();
                      a->screen_->redraw();
                  }, this, FL_MENU_DIVIDER);
    menuBar_->add("&View/Dynamic Scale (Fit Window)", 0,
                  [](Fl_Widget*, void* d) {
                      auto* a = static_cast<ClassicMacApp*>(d);
                      a->screen_->setDynamicScale(!a->screen_->dynamicScale());
                  }, this, FL_MENU_TOGGLE | FL_MENU_VALUE);
    menuBar_->add("&View/GPU Linear Filtering (Smooth)", 0,
                  [](Fl_Widget*, void* d) {
                      auto* a = static_cast<ClassicMacApp*>(d);
                      a->screen_->setSmoothFilter(!a->screen_->smoothFilter());
                  }, this, FL_MENU_TOGGLE | FL_MENU_DIVIDER);
    menuBar_->add("&View/Zoom In (+25%)", FL_CTRL + '=',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->zoomWindowBy(1.25); }, this);
    menuBar_->add("&View/Zoom Out (-20%)", FL_CTRL + '-',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->zoomWindowBy(0.8); }, this, FL_MENU_DIVIDER);
    menuBar_->add("&View/Snap to 1x (512x342)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->snapWindowToScale(1); }, this);
    menuBar_->add("&View/Snap to 2x (1024x684)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->snapWindowToScale(2); }, this);
    menuBar_->add("&View/Snap to 3x (1536x1026)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->snapWindowToScale(3); }, this, FL_MENU_DIVIDER);
    menuBar_->add("&View/Classic Platinum Bezel", 0,
                  [](Fl_Widget*, void* d) { auto* a = static_cast<ClassicMacApp*>(d); a->screen_->setBezel(!a->screen_->bezel()); a->screen_->redraw(); }, this,
                  FL_MENU_TOGGLE | (opts_.bezel ? FL_MENU_VALUE : 0) | FL_MENU_DIVIDER);
    menuBar_->add("&View/Phosphor/Classic P4 CRT (Cool White)", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->screen_->setPhosphor(PhosphorMode::ClassicCRT); }, this);
    menuBar_->add("&View/Phosphor/Pure Black & White", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->screen_->setPhosphor(PhosphorMode::PureBW); }, this);
    menuBar_->add("&View/Phosphor/Warm Vintage Paper", 0,
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->screen_->setPhosphor(PhosphorMode::WarmPaper); }, this);

    menuBar_->add("&Debug/68000 CPU && Registers...", FL_CTRL + 'd',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->toggleDebugger(); }, this);
    menuBar_->add("&Debug/Main Memory Viewer && Editor...", FL_CTRL + 'e',
                  [](Fl_Widget*, void* d) { static_cast<ClassicMacApp*>(d)->toggleMemoryWindow(); }, this, FL_MENU_DIVIDER);
    menuBar_->add("&Debug/Pause or Resume 68k CPU", FL_F + 5,
                  [](Fl_Widget*, void* d) { auto* a = static_cast<ClassicMacApp*>(d); a->cpuPaused_ = !a->cpuPaused_; }, this);

    screen_ = new MacGLScreenWidget(0, 26, w, h - 48, mem_, qd_, desktop_, shaders_);
    screen_->setScale(s);
    screen_->setDynamicScale(true);
    screen_->setBezel(opts_.bezel);

    statusBar_ = new Fl_Box(0, h - 22, w, 22);
    statusBar_->box(FL_FLAT_BOX);
    statusBar_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    statusBar_->labelsize(12);
    statusBar_->copy_label(desktop_.statusText().c_str());

    mainWin_->end();
    mainWin_->resizable(screen_);
    mainWin_->size_range(512, 390);
    mainWin_->show();
    screen_->take_focus();
}

void ClassicMacApp::openFileDialog() {
    const char* file = fl_file_chooser(
        "Open Classic Mac App (.bin, .rsrc) or Disk Image (.dsk, .img, .hfv, .image)",
        "Classic Mac Files (*.{bin,dsk,img,hfv,image,rsrc})", nullptr);
    if (!file) return;
    std::string msg;
    if (!desktop_.mountExternalFile(file, msg)) {
        fl_alert("%s", msg.c_str());
    }
    screen_->redraw();
}

void ClassicMacApp::saveScreenshotDialog() {
    const char* file = fl_file_chooser("Save Screenshot (PPM)", "*.ppm", "classicmac.ppm");
    if (!file) return;
    const MacCursor& cur = QuickDraw::standardCursor(desktop_.activeCursor());
    const auto* scanMod = shaders_.findModifier("scanlines");
    bool scanOn = scanMod && scanMod->enabled;
    if (!saveFramebufferPPM(mem_, qd_, file, screen_->scale(), screen_->phosphor(),
                            scanOn, &cur, desktop_.cursorPos())) {
        fl_alert("Failed to save screenshot to %s", file);
    }
}

void ClassicMacApp::toggleShaderWindow() {
    if (!shaderWin_) {
        shaderWin_ = std::make_unique<ShaderWindow>(shaders_, *screen_);
    }
    if (shaderWin_->shown()) shaderWin_->hide();
    else { shaderWin_->show(); shaderWin_->refresh(); }
}

void ClassicMacApp::toggleDebugger() {
    if (!debugWin_) {
        debugWin_ = std::make_unique<DebuggerWindow>(
            cpu_, tb_, desktop_, cpuPaused_,
            [this]() { toggleMemoryWindow(); },
            [this]() { screen_->redraw(); if (memWin_ && memWin_->shown()) memWin_->refresh(); }
        );
    }
    if (debugWin_->shown()) debugWin_->hide();
    else { debugWin_->show(); debugWin_->refresh(); }
}

void ClassicMacApp::toggleMemoryWindow() {
    if (!memWin_) {
        memWin_ = std::make_unique<MemoryWindow>(
            mem_, cpu_,
            [this]() { screen_->redraw(); if (debugWin_ && debugWin_->shown()) debugWin_->refresh(); }
        );
    }
    if (memWin_->shown()) memWin_->hide();
    else { memWin_->show(); memWin_->refresh(); }
}

void ClassicMacApp::onTimer() {
    if (!cpuPaused_ || !desktop_.isRunning68kApp()) {
        desktop_.tick();
    }
    screen_->redraw();
    statusBar_->copy_label(desktop_.statusText().c_str());
    if (debugWin_ && debugWin_->shown()) debugWin_->refresh();
    if (memWin_ && memWin_->shown()) memWin_->refresh();
    if (shaderWin_ && shaderWin_->shown()) shaderWin_->refresh();
    Fl::repeat_timeout(1.0 / 60.0, timerCB, this);
}

void ClassicMacApp::timerCB(void* data) {
    static_cast<ClassicMacApp*>(data)->onTimer();
}

int ClassicMacApp::run() {
    if (!opts_.headlessScreenshot.empty()) {
        for (int i = 0; i < opts_.headlessFrames; ++i) {
            desktop_.tick();
        }
        const MacCursor& cur = QuickDraw::standardCursor(desktop_.activeCursor());
        const MacCursor* curPtr = desktop_.isBooting() ? nullptr : &cur;
        bool ok = saveFramebufferPPM(mem_, qd_, opts_.headlessScreenshot, opts_.scale,
                                     PhosphorMode::ClassicCRT, opts_.scanlines,
                                     curPtr, desktop_.cursorPos());
        return ok ? 0 : 1;
    }

    Fl::scheme("gtk+");
    buildUI();
    Fl::add_timeout(1.0 / 60.0, timerCB, this);
    return Fl::run();
}

} // namespace mac
