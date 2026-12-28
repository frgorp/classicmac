// Genuine Real Classic Mac OS (PPC & 68k) entrypoint for standalone MoviePlayer 2.5
#ifdef MOVIEPLAYER_REAL_MACOS

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <ToolUtils.h>
#include "movieplayer_core.h"
#include <cstring>

QDGlobals qd;

static WindowPtr gWin = nullptr;
static movieplayer_app::MoviePlayerEngine gPlayer;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

static void drawMovieWindow(WindowPtr win) {
    if (!win) return;
    SetPort(win);
    EraseRect(&win->portRect);
    Str255 tmp;
    Rect vFrame = {12, 12, 180, 320};
    FrameRect(&vFrame);
    MoveTo(14, 198);
    DrawString(toPStr(movieplayer_app::clipTitle(gPlayer.clip()), tmp));
    MoveTo(14, 214);
    DrawString(toPStr(gPlayer.isPlaying() ? "Playing (QuickTime 2.5)" : "Paused", tmp));
    DrawGrowIcon(win);
}

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 tmp1, tmp2;
    MenuHandle fileM = NewMenu(128, toPStr("Movie", tmp1));
    AppendMenu(fileM, toPStr("Play/Pause;Loop;-;Quit/Q", tmp2));
    InsertMenu(fileM, 0);
    DrawMenuBar();

    gPlayer.populateDemoState();

    Rect bounds = {56, 60, 290, 400};
    gWin = NewCWindow(nullptr, &bounds, toPStr("MoviePlayer 2.5", tmp1), true, documentProc,
                      reinterpret_cast<WindowPtr>(-1), true, 0);
    if (gWin) drawMovieWindow(gWin);

    bool running = true;
    while (running) {
        EventRecord ev{};
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                drawMovieWindow(w);
                EndUpdate(w);
            } else if (ev.what == mouseDown) {
                WindowPtr w = nullptr;
                short part = FindWindow(ev.where, &w);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = static_cast<short>(choice & 0xFFFF);
                    if ((choice >> 16) == 128 && item == 4) running = false;
                    else if ((choice >> 16) == 128 && item == 1) { gPlayer.togglePlay(); drawMovieWindow(gWin); }
                    else if ((choice >> 16) == 128 && item == 2) { gPlayer.toggleLoop(); drawMovieWindow(gWin); }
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
                else if (ch == ' ') { gPlayer.togglePlay(); drawMovieWindow(gWin); }
                else if (ch == '1') { gPlayer.setClip(movieplayer_app::ClipKind::BoingGlobe); drawMovieWindow(gWin); }
                else if (ch == '2') { gPlayer.setClip(movieplayer_app::ClipKind::PlasmaWave); drawMovieWindow(gWin); }
                else if (ch == '3') { gPlayer.setClip(movieplayer_app::ClipKind::StarfieldWarp); drawMovieWindow(gWin); }
            }
        }
        gPlayer.advanceFrame();
    }
    if (gWin) DisposeWindow(gWin);
    return 0;
}

#endif // MOVIEPLAYER_REAL_MACOS
