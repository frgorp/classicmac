// Genuine Real Classic Mac OS 7.5.5-9.2.2 (PPC & 68k) Entrypoint
// for Iron Crusade: Sector 40K (-DIRONCRUSADE_REAL_MACOS=1)
#ifdef IRONCRUSADE_REAL_MACOS

#include <Quickdraw.h>
#include <QDOffscreen.h>
#include <Windows.h>
#include <Events.h>
#include <Menus.h>
#include <Memory.h>
#include <ToolUtils.h>
#include <cstring>

#include "iron_crusade_core.h"
#include "iron_crusade_sfx.h"

#if defined(__has_include)
#if __has_include(<Sound.h>)
#include <Sound.h>
#define IRONCRUSADE_HAVE_MAC_SOUND 1
#endif
#endif

QDGlobals qd;

static ConstStr255Param toPStr(const char* s, Str255 buf) {
    size_t n = std::strlen(s);
    if (n > 255) n = 255;
    buf[0] = static_cast<unsigned char>(n);
    std::memcpy(buf + 1, s, n);
    return buf;
}

#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
static bool keyPressedBit(const KeyMap& km, unsigned char vk) {
    return (km[vk >> 5] & (1UL << (31u - (vk & 31u)))) != 0;
}
#endif

int main() {
    InitGraf(&qd.thePort);
    InitWindows();
    InitMenus();
    InitCursor();

    Str255 t1, t2;
    MenuHandle mFile = NewMenu(128, toPStr("File", t1));
    AppendMenu(mFile, toPStr("New Skirmish/N;Toggle Auto-Cmd/A;-;Quit/Q", t2));
    InsertMenu(mFile, 0);
    DrawMenuBar();

    auto* st = reinterpret_cast<iron_crusade::GameState*>(NewPtr(static_cast<long>(sizeof(iron_crusade::GameState))));
    if (!st) return 1;
    iron_crusade::initGame(st, 0x40C01998u, true, iron_crusade::kArmyAllied);

#ifdef IRONCRUSADE_HAVE_MAC_SOUND
    SndChannelPtr sndChans[4] = {nullptr, nullptr, nullptr, nullptr};
    for (int c = 0; c < 4; ++c) {
        SndNewChannel(&sndChans[c], sampledSynth, initMono, nullptr);
    }
    Handle sndHandles[iron_crusade::kSfxCount] = {};
    uint8_t sfxCd[iron_crusade::kSfxCount] = {};
    for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
        uint32_t pcmLen = iron_crusade::sfxClipLen(i);
        Handle h = NewHandle(static_cast<long>(42u + pcmLen));
        if (h) {
            HLock(h);
            iron_crusade::writeMacSndFormat1(i, reinterpret_cast<uint8_t*>(*h));
            HUnlock(h);
            sndHandles[i] = h;
        }
    }
    unsigned int nextSndChan = 0;
#endif

    Rect bounds = {24, 0, static_cast<short>(24 + iron_crusade::kScreenH), static_cast<short>(iron_crusade::kScreenW)};
    WindowPtr win = NewCWindow(nullptr, &bounds, toPStr("Iron Crusade: Sector 40K", t1), true,
                               noGrowDocProc, reinterpret_cast<WindowPtr>(-1L), true, 0);
    if (!win) {
        DisposePtr(reinterpret_cast<Ptr>(st));
        return 1;
    }
    SetPort(win);

    Rect fbRect = {0, 0, iron_crusade::kScreenH, iron_crusade::kScreenW};
    GWorldPtr gw = nullptr;
    NewGWorld(&gw, 32, &fbRect, nullptr, nullptr, 0);

    bool running = true;
    while (running) {
        iron_crusade::InputState in{};
        uint16_t lastMods = 0;
        EventRecord ev{};
        while (WaitNextEvent(everyEvent, &ev, 0, nullptr)) {
            lastMods = ev.modifiers;
            if (ev.what == mouseDown) {
                WindowPtr hit = nullptr;
                short part = FindWindow(ev.where, &hit);
                if (part == inMenuBar) {
                    long choice = MenuSelect(ev.where);
                    short item = LoWord(choice);
                    if (HiWord(choice) == 128) {
                        if (item == 1) iron_crusade::initGame(st, st->rng + 77u, true);
                        else if (item == 2) st->autoCmd = static_cast<uint8_t>(!st->autoCmd);
                        else if (item == 4) running = false;
                    }
                    HiliteMenu(0);
                } else if (part == inGoAway && TrackGoAway(hit, ev.where)) {
                    running = false;
                } else if (part == inDrag) {
                    Rect lim = qd.screenBits.bounds;
                    DragWindow(hit, ev.where, &lim);
                }
            } else if (ev.what == keyDown || ev.what == autoKey) {
                char ch = static_cast<char>(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) && (ch == 'q' || ch == 'Q')) running = false;
                else if (ch >= 'a' && ch <= 'z') in.keyPressed = static_cast<uint8_t>(ch - 'a' + 'A');
                else if (ch >= 'A' && ch <= 'Z') in.keyPressed = static_cast<uint8_t>(ch);
                else if (ch >= '1' && ch <= '3') in.keyPressed = static_cast<uint8_t>(ch);
            }
        }

        Point mp{};
        GetMouse(&mp);
        in.mouseX = mp.h;
        in.mouseY = mp.v;
        in.mouseDown = Button() ? 1 : 0;
#if defined(TARGET_OS_MAC) || defined(__RETRO68__) || defined(macintosh)
        KeyMap km{};
        GetKeys(km);
        in.rightDown = keyPressedBit(km, 58) ? 1 : 0; // Option key = right-click order
        in.keyLeft   = keyPressedBit(km, 123) ? 1 : 0;
        in.keyRight  = keyPressedBit(km, 124) ? 1 : 0;
        in.keyDown   = keyPressedBit(km, 125) ? 1 : 0;
        in.keyUp     = keyPressedBit(km, 126) ? 1 : 0;
#else
        in.rightDown = (lastMods & optionKey) ? 1 : 0;
#endif

        iron_crusade::stepGame(st, in);
#ifdef IRONCRUSADE_HAVE_MAC_SOUND
        for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
            if (sfxCd[i] > 0u) --sfxCd[i];
            if ((st->sfxFlags & (1u << i)) != 0u && sfxCd[i] == 0u && sndHandles[i]) {
                SndChannelPtr ch = sndChans[nextSndChan & 3u];
                ++nextSndChan;
                if (ch) SndPlay(ch, reinterpret_cast<SndListHandle>(sndHandles[i]), true);
                sfxCd[i] = iron_crusade::sfxCooldownTicks(i);
            }
        }
#endif
        iron_crusade::renderGame(st);

        if (gw) {
            PixMapHandle pm = GetGWorldPixMap(gw);
            if (LockPixels(pm)) {
                int rowBytes = (*pm)->rowBytes & 0x3FFF;
                uint8_t* dst = reinterpret_cast<uint8_t*>(GetPixBaseAddr(pm));
                for (int y = 0; y < iron_crusade::kScreenH; ++y) {
                    uint8_t* row = dst + y * rowBytes;
                    const uint32_t* src = st->framebuffer + y * iron_crusade::kScreenW;
                    for (int x = 0; x < iron_crusade::kScreenW; ++x) {
                        uint32_t c = src[x];
                        row[x * 4 + 0] = 0x00u;
                        row[x * 4 + 1] = static_cast<uint8_t>((c >> 16) & 0xFFu);
                        row[x * 4 + 2] = static_cast<uint8_t>((c >> 8) & 0xFFu);
                        row[x * 4 + 3] = static_cast<uint8_t>(c & 0xFFu);
                    }
                }
                CopyBits(reinterpret_cast<BitMap*>(*pm), &win->portBits, &fbRect, &fbRect, srcCopy, nullptr);
                UnlockPixels(pm);
            }
        }
    }

    if (gw) DisposeGWorld(gw);
#ifdef IRONCRUSADE_HAVE_MAC_SOUND
    for (int c = 0; c < 4; ++c) {
        if (sndChans[c]) SndDisposeChannel(sndChans[c], true);
    }
    for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
        if (sndHandles[i]) DisposeHandle(sndHandles[i]);
    }
#endif
    DisposeWindow(win);
    DisposePtr(reinterpret_cast<Ptr>(st));
    return 0;
}

#endif // IRONCRUSADE_REAL_MACOS
