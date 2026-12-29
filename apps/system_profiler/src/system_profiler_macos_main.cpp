// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone System Profiler
#ifdef SYSTEMPROFILER_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#if defined(__has_include)
#if __has_include(<Gestalt.h>)
#include <Gestalt.h>
#define SYSTEMPROFILER_HAS_GESTALT 1
#endif
#endif
#include "system_profiler_core.h"
#include <cstdio>
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static system_profiler_app::SystemProfilerEngine gEngine;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void probeGestaltInfo() {
#ifdef SYSTEMPROFILER_HAS_GESTALT
    long val = 0;
    if (Gestalt(gestaltSystemVersion, &val) == noErr) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "MAC OS %X.%X.%X",
                      static_cast<unsigned>((val >> 8) & 0xFF),
                      static_cast<unsigned>((val >> 4) & 0x0F),
                      static_cast<unsigned>(val & 0x0F));
        gEngine.setOverviewRow("SYSTEM SOFTWARE", buf);
    }
    if (Gestalt(gestaltPhysicalRAMSize, &val) == noErr && val > 0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%ld MB", val / (1024L * 1024L));
        gEngine.setOverviewRow("BUILT-IN MEMORY", buf);
    }
#endif
}

static void drawProfilerWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    Str255 tmp;
    MoveTo(12, 20);
    DrawString(toPStr("Apple System Profiler (Native Mac OS)", tmp));
    const auto& rows = gEngine.overviewRows();
    for (size_t i = 0; i < rows.size() && i < 8; ++i) {
        std::string line = rows[i].label + ": " + rows[i].value;
        MoveTo(12, static_cast<short>(44 + i * 18));
        DrawString(toPStr(line.c_str(), tmp));
    }
    DrawGrowIcon(win);
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle fileM = NewMenu(128, toPStr("File", tmp1));
    AppendMenu(fileM, toPStr("Export Report/S;-;Quit/Q", tmp2));
    InsertMenu(fileM, 0);
    DrawMenuBar();

    gEngine.populateDemoState();
    probeGestaltInfo();

    Rect bounds = {56, 60, 310, 480};
    gWin = NewCWindow(nullptr, &bounds, toPStr("Apple System Profiler", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawProfilerWindow(gWin);

    bool running = true;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawProfilerWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 3) running = false;
                    else if ((choice >> 16) == 128 && item == 1) gEngine.exportTextReport("system_profile.txt");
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
            }
        }
    }
    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // SYSTEMPROFILER_REAL_MACOS
