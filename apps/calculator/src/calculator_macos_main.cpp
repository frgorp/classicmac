// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone Calculator
#ifdef CALCULATOR_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#include "calculator_core.h"
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static calculator_app::CalculatorEngine gCalc;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void drawCalcWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    Str255 tmp;
    Rect lcd = {12, 12, 42, 236};
    FrameRect(&lcd);
    MoveTo(20, 32);
    DrawString(toPStr(gCalc.formattedDisplay().c_str(), tmp));
    MoveTo(14, 62);
    DrawString(toPStr("Classic Calculator (Native Mac OS)", tmp));
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle fileM = NewMenu(128, toPStr("File", tmp1));
    AppendMenu(fileM, toPStr("Clear/C;Scientific;-;Quit/Q", tmp2));
    InsertMenu(fileM, 0);
    DrawMenuBar();

    gCalc.populateDemoSession();

    Rect bounds = {60, 80, 300, 328};
    gWin = NewCWindow(nullptr, &bounds, toPStr("Calculator", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawCalcWindow(gWin);

    bool running = true;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawCalcWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 4) running = false;
                    else if ((choice >> 16) == 128 && item == 1) { gCalc.resetAll(); drawCalcWindow(gWin); }
                    else if ((choice >> 16) == 128 && item == 2) {
                        gCalc.setMode(gCalc.mode() == calculator_app::CalcMode::Standard
                                      ? calculator_app::CalcMode::Scientific
                                      : calculator_app::CalcMode::Standard);
                        drawCalcWindow(gWin);
                    }
                    HiliteMenu(0);
                } else if (part == inGoAway && TrackGoAway(w, ev.where)) {
                    running = false;
                } else if (part == inDrag) {
                    Rect limit = {20, 0, 480, 640};
                    DragWindow(w, ev.where, &limit);
                }
            } else if (ev.what == keyDown || ev.what == autoKey) {
                char ch = static_cast<char>(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) && (ch == 'q' || ch == 'Q')) running = false;
                else if (ch >= '0' && ch <= '9') { gCalc.inputDigit(ch); drawCalcWindow(gWin); }
                else if (ch == '.') { gCalc.inputDecimal(); drawCalcWindow(gWin); }
                else if (ch == '+' || ch == '-' || ch == '*' || ch == '/') { gCalc.inputOp(ch); drawCalcWindow(gWin); }
                else if (ch == '=' || ch == '\r') { gCalc.equals(); drawCalcWindow(gWin); }
            }
        }
    }
    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // CALCULATOR_REAL_MACOS
