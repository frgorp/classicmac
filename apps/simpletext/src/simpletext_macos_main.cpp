// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone SimpleText 1.3
#ifdef SIMPLETEXT_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#include "simpletext_core.h"
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static simpletext_app::SimpleTextDocument gDoc;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void drawDocWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    MoveTo(10, 20);
    Str255 msg;
    DrawString(toPStr("SimpleText 1.3 (Native Mac OS)", msg));
    MoveTo(10, 38);
    DrawString(toPStr("Clean-room rich text editor with styles & Smart Quotes.", msg));
    DrawGrowIcon(win);
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle fileM = NewMenu(128, toPStr("File", tmp1));
    AppendMenu(fileM, toPStr("New/N;Smart Quotes;-;Quit/Q", tmp2));
    InsertMenu(fileM, 0);
    DrawMenuBar();

    gDoc.populateDemoDocument();

    Rect bounds = {48, 48, 300, 440};
    gWin = NewCWindow(nullptr, &bounds, toPStr("Untitled", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawDocWindow(gWin);

    bool running = true;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawDocWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 4) running = false;
                    else if ((choice >> 16) == 128 && item == 1) { gDoc.clear(); drawDocWindow(gWin); }
                    else if ((choice >> 16) == 128 && item == 2) { gDoc.applySmartQuotes(); drawDocWindow(gWin); }
                    HiliteMenu(0);
                } else if (part == inGoAway && TrackGoAway(w, ev.where)) {
                    running = false;
                } else if (part == inDrag) {
                    Rect limit = {20, 0, 480, 640};
                    DragWindow(w, ev.where, &limit);
                } else if (part == inGrow) {
                    Rect growLim = {140, 200, 440, 600};
                    long ns = GrowWindow(w, ev.where, &growLim);
                    if (ns != 0) {
                        SizeWindow(w, static_cast<short>(ns & 0xFFFF), static_cast<short>(ns >> 16), true);
                        drawDocWindow(w);
                    }
                }
            } else if (ev.what == keyDown || ev.what == autoKey) {
                char ch = static_cast<char>(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) && (ch == 'q' || ch == 'Q')) {
                    running = false;
                } else if (ch == '\b') {
                    gDoc.deleteSelectionOrBackspace();
                    drawDocWindow(gWin);
                } else if (ch == '\r') {
                    gDoc.insertText("\n");
                    drawDocWindow(gWin);
                } else if (ch >= 32) {
                    std::string s(1, ch);
                    gDoc.insertText(s);
                    drawDocWindow(gWin);
                }
            }
        }
    }

    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // SIMPLETEXT_REAL_MACOS
