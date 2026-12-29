// Standalone freestanding C++ PowerPC GUI sample using the ClassicMac PPC SDK.
// Compile with:
//   powerpc-linux-gnu-g++ -O2 -mcpu=603e -ffreestanding -nostdlib -static
//     -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables
//     -Wall -Wextra -Werror -Iapps/ppc_sdk
//     -c apps/ppc_sdk/qd_demo_ppc.cpp -o /tmp/qd_demo_ppc.o
//
// Pass a populated CMToolboxTable (wired to InterfaceLib TVectors) into
// cmRunQDDemoPPC(tb, screenW, screenH). Demonstrates centered window creation,
// Color QuickDraw RGB/classic drawing, text output, event polling, and ExitToShell.

#include "classicmac_ppc_sdk.h"

extern "C" int cmRunQDDemoPPC(const CMToolboxTable* tb, int16_t screenW, int16_t screenH) {
    if (!tb || !tb->NewCWindow || !tb->SetPort || !tb->SetRect ||
        !tb->PaintRect || !tb->PaintOval || !tb->MoveTo || !tb->DrawString) {
        return cm_paramErr;
    }

    static const uint8_t kTitle[] = {
        18, 'C', 'l', 'a', 's', 's', 'i', 'c', 'M', 'a', 'c', ' ', 'P', 'P', 'C', ' ', 'G', 'U', 'I'
    };
    static const uint8_t kMsg[] = {
        22, 'H', 'e', 'l', 'l', 'o', ' ', 'f', 'r', 'o', 'm', ' ', 'P', 'o', 'w', 'e', 'r', 'P', 'C', ' ', 'S', 'D', 'K'
    };

    if (tb->InitCursor) tb->InitCursor();

    CMRect bounds = cmCenterRect(420, 260, screenW, screenH);
    void* win = tb->NewCWindow(nullptr, &bounds, kTitle, 1, 4 /* noGrowDocProc */,
                               reinterpret_cast<void*>(-1), 1, 0);
    if (!win) return cm_paramErr;
    tb->SetPort(win);

    CMRect r{};
    tb->SetRect(&r, 0, 0, 420, 260);
    if (tb->EraseRect) tb->EraseRect(&r);

    // Classic RGB banner + cobalt oval + crisp white title
    if (tb->RGBForeColor) {
        CMRGBColor indigo = {0x1800u, 0x3800u, 0x9000u};
        tb->RGBForeColor(&indigo);
    } else if (tb->ForeColor) {
        tb->ForeColor(cm_blueColor);
    }
    tb->SetRect(&r, 16, 16, 404, 88);
    tb->PaintRect(&r);

    if (tb->RGBForeColor) {
        CMRGBColor coral = {0xF000u, 0x5800u, 0x3800u};
        tb->RGBForeColor(&coral);
    } else if (tb->ForeColor) {
        tb->ForeColor(cm_redColor);
    }
    tb->SetRect(&r, 146, 108, 274, 236);
    tb->PaintOval(&r);

    if (tb->ForeColor) tb->ForeColor(cm_whiteColor);
    tb->MoveTo(118, 58);
    tb->DrawString(kMsg);

    // Poll one event frame, exiting cleanly on keyDown/mouseDown
    if (tb->WaitNextEvent) {
        CMEventRecord ev{};
        if (tb->WaitNextEvent(cm_everyEvent, &ev, 0u, nullptr) &&
            (ev.what == cm_keyDown || ev.what == cm_mouseDown)) {
            if (tb->ExitToShell) tb->ExitToShell();
        }
    }
    return cm_noErr;
}
