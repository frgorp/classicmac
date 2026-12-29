// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone Disk First Aid
#ifdef DISKFIRSTAID_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#include "disk_first_aid_core.h"
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static disk_first_aid_app::DiskFirstAidEngine gEngine;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void drawFirstAidWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    Str255 tmp;
    MoveTo(12, 20);
    DrawString(toPStr("ClassicDiskCheck (HFS/MFS MDB + B-Tree)", tmp));
    MoveTo(12, 42);
    DrawString(toPStr(gEngine.statusLine().c_str(), tmp));
    const auto& log = gEngine.auditLog();
    for (size_t i = 0; i < log.size() && i < 6; ++i) {
        MoveTo(12, static_cast<short>(64 + i * 18));
        DrawString(toPStr(log[i].c_str(), tmp));
    }
    DrawGrowIcon(win);
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle dfaM = NewMenu(128, toPStr("Disk", tmp1));
    AppendMenu(dfaM, toPStr("Verify/V;Repair/R;-;Quit/Q", tmp2));
    InsertMenu(dfaM, 0);
    DrawMenuBar();

    gEngine.populateDemoState();

    Rect bounds = {56, 60, 300, 460};
    gWin = NewCWindow(nullptr, &bounds, toPStr("ClassicDiskCheck", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawFirstAidWindow(gWin);

    bool running = true;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawFirstAidWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 4) running = false;
                    else if ((choice >> 16) == 128 && item == 1) { gEngine.verifySelected(); drawFirstAidWindow(gWin); }
                    else if ((choice >> 16) == 128 && item == 2) { gEngine.repairSelected(); drawFirstAidWindow(gWin); }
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
                else if ((ev.modifiers & cmdKey) && (ch == 'r' || ch == 'R')) { gEngine.repairSelected(); drawFirstAidWindow(gWin); }
            }
        }
    }
    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // DISKFIRSTAID_REAL_MACOS
