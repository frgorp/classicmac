// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone MacPaint 2.0
#ifdef MACPAINT_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#include "macpaint_core.h"
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static macpaint_app::MacPaintEngine gEngine(320, 220);

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void drawPaintWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    MoveTo(10, 18);
    Str255 msg;
    DrawString(toPStr("Classic MacPaint 2.0 (Native Mac OS)", msg));
    Rect frame = {28, 10, 248, 330};
    FrameRect(&frame);
    DrawGrowIcon(win);
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle fileM = NewMenu(128, toPStr("File", tmp1));
    AppendMenu(fileM, toPStr("New/N;Clear;-;Quit/Q", tmp2));
    InsertMenu(fileM, 0);
    DrawMenuBar();

    gEngine.populateDemoArtwork();

    Rect bounds = {48, 40, 316, 400};
    gWin = NewCWindow(nullptr, &bounds, toPStr("MacPaint 2.0", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawPaintWindow(gWin);

    bool running = true;
    bool drawing = false;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawPaintWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 4) running = false;
                    else if ((choice >> 16) == 128 && (item == 1 || item == 2)) {
                        gEngine.clear(0);
                        drawPaintWindow(gWin);
                    }
                    HiliteMenu(0);
                } else if (part == inGoAway && TrackGoAway(w, ev.where)) {
                    running = false;
                } else if (part == inDrag) {
                    Rect limit = {20, 0, 480, 640};
                    DragWindow(w, ev.where, &limit);
                } else if (part == inGrow) {
                    Rect growLim = {160, 220, 440, 600};
                    long ns = GrowWindow(w, ev.where, &growLim);
                    if (ns != 0) {
                        SizeWindow(w, static_cast<short>(ns & 0xFFFF), static_cast<short>(ns >> 16), true);
                        drawPaintWindow(w);
                    }
                } else if (part == inContent && w == gWin) {
                    Point local = ev.where;
                    SetPort(w);
                    GlobalToLocal(&local);
                    gEngine.beginStroke(local.h - 10, local.v - 28);
                    drawing = true;
                    while (StillDown()) {
                        Point cur{};
                        GetMouse(&cur);
                        gEngine.moveStroke(cur.h - 10, cur.v - 28);
                    }
                    if (drawing) {
                        gEngine.endStroke(local.h - 10, local.v - 28);
                        drawing = false;
                        drawPaintWindow(w);
                    }
                }
            } else if (ev.what == keyDown || ev.what == autoKey) {
                char ch = static_cast<char>(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) && (ch == 'q' || ch == 'Q')) {
                    running = false;
                }
            }
        }
    }

    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // MACPAINT_REAL_MACOS
