#include <gtest/gtest.h>
#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "m68k_asm.h"
#include <cmath>
#include <vector>

namespace mac {
namespace {

static ResourceFork makeMinimal68kApp(const std::vector<uint8_t>& code1Body) {
    ResourceFork rf;
    std::vector<uint8_t> code0 = {
        0x00, 0x00, 0x00, 0x40, // aboveA5
        0x00, 0x00, 0x01, 0x00, // belowA5
        0x00, 0x00, 0x00, 0x08, // jtSize
        0x00, 0x00, 0x00, 0x20, // jtOffset
        0x00, 0x00,             // entry offset 0
        0x3F, 0x3C, 0x00, 0x01, // MOVE.W #1, -(SP)
        0xA9, 0xF0              // _LoadSeg
    };
    std::vector<uint8_t> code1 = {0x00, 0x00, 0x00, 0x01};
    code1.insert(code1.end(), code1Body.begin(), code1Body.end());
    rf.addResource(fourCC("CODE"), 0, code0);
    rf.addResource(fourCC("CODE"), 1, code1);
    return rf;
}

TEST(ToolboxAppsTest, PPostEventMutatedEvQElPreservedAcrossWaitNextEvent) {
    // Regression test for DinoPark Tycoon New Game Resource Error -192:
    // App calls _PPostEvent(app1Evt=12, msg=500), mutates EvQEl->evtQWhere (+16) via _SetPt
    // and evtQModifiers (+20), then reads it back with _WaitNextEvent!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    std::vector<uint8_t> code;
    auto emit16 = [&](uint16_t w) {
        code.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
        code.push_back(static_cast<uint8_t>(w & 0xFF));
    };
    // MOVE.W #12, A0 ; MOVE.L #500, D0 ; _PPostEvent (0xA12F)
    emit16(0x307C); emit16(0x000C);
    emit16(0x203C); emit16(0x0000); emit16(0x01F4);
    emit16(0xA12F);
    // Mutate EvQEl->evtQWhere (+16) to (v=7, h=165) and evtQModifiers (+20) to 0x0055
    emit16(0x317C); emit16(0x0007); emit16(0x0010); // MOVE.W #7, 16(A0) (v)
    emit16(0x317C); emit16(0x00A5); emit16(0x0012); // MOVE.W #165, 18(A0) (h)
    emit16(0x317C); emit16(0x0055); emit16(0x0014); // MOVE.W #0x55, 20(A0) (modifiers)
    // Call _WaitNextEvent(0xFFFF, &evRec[at -16(A5)], 0, 0)
    emit16(0x554F);                                 // SUBQ.W #2, SP (Boolean result)
    emit16(0x3F3C); emit16(0xFFFF);                 // eventMask
    emit16(0x486D); emit16(0xFFF0);                 // PEA -16(A5)
    emit16(0x42A7);                                 // CLR.L -(SP) sleep
    emit16(0x42A7);                                 // CLR.L -(SP) mouseRgn
    emit16(0xA860);                                 // _WaitNextEvent
    emit16(0x3E1F);                                 // MOVE.W (SP)+, D7 (gotEvent)
    emit16(0xA9F4);                                 // _ExitToShell

    ResourceFork rf = makeMinimal68kApp(code);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PPostTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(10000);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(cpu.d[7] & 0xFF00u, 0x0100u);
    EXPECT_EQ(mem.read16(a5 - 16 + 0), 12u);        // what = app1Evt
    EXPECT_EQ(mem.read32(a5 - 16 + 2), 500u);       // message = 500
    EXPECT_EQ(mem.read16(a5 - 16 + 10), 7u);        // where.v = 7 (mutated!)
    EXPECT_EQ(mem.read16(a5 - 16 + 12), 165u);      // where.h = 165 (mutated!)
    EXPECT_EQ(mem.read16(a5 - 16 + 14), 0x0055u);   // modifiers = 0x55 (mutated!)
}

TEST(ToolboxAppsTest, SndPlayDoubleBufferPumps68kCallbackToMacAudio) {
    // Regression test for DinoPark Tycoon MDRV #11 live double-buffer music streaming:
    // Verifies SndPlayDoubleBuffer invokes 68k Pascal dbhDoubleBack(chan, dbPtr),
    // SdVolume ($0260) is non-zero, and MacAudio::renderSamples produces real non-zero PCM!
    MacAudio audio;
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    tb.setAudio(&audio);

    // Build a tiny 68k app with a real Pascal DoubleBack callback that writes a 440Hz square wave
    // into dbSoundData (dbPtr + 16), sets dbNumFrames = 370, sets dbFlags = 1 (dbBufferReady),
    // and returns cleaning 8 bytes of Pascal arguments!
    std::vector<uint8_t> code;
    auto emit16 = [&](uint16_t w) {
        code.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
        code.push_back(static_cast<uint8_t>(w & 0xFF));
    };
    auto patchRel16 = [&](size_t dispPos, size_t targetPos) {
        int16_t d = static_cast<int16_t>(static_cast<int>(targetPos) - static_cast<int>(dispPos));
        code[dispPos]     = static_cast<uint8_t>((d >> 8) & 0xFF);
        code[dispPos + 1] = static_cast<uint8_t>(d & 0xFF);
    };

    // Entry at +0: BRA.W main
    emit16(0x6000);
    size_t mainBranchDisp = code.size();
    emit16(0x0000);

    // Pascal DoubleBack callback:
    // Stack: SP+0=retPC, SP+4=dbPtr, SP+8=chan
    size_t cbPos = code.size();
    emit16(0x206F); emit16(0x0004);                             // MOVEA.L 4(SP), A0
    emit16(0x217C); emit16(0x0000); emit16(0x0172); emit16(0);  // MOVE.L #370, 0(A0)
    emit16(0x217C); emit16(0x0000); emit16(0x0001); emit16(4);  // MOVE.L #1, 4(A0)
    emit16(0x43E8); emit16(0x0010);                             // LEA 16(A0), A1
    emit16(0x303C); emit16(0x0171);                             // MOVE.W #369, D0
    size_t loopPos = code.size();
    emit16(0x0800); emit16(0x0004);                             // BTST #4, D0
    emit16(0x6706);                                             // BEQ.S +6 (skip MOVE.B + BRA.S)
    emit16(0x12FC); emit16(0x00C0);                             // MOVE.B #$C0, (A1)+
    emit16(0x6004);                                             // BRA.S +4
    emit16(0x12FC); emit16(0x0040);                             // MOVE.B #$40, (A1)+
    emit16(0x51C8);                                             // DBRA D0, loopPos
    size_t dbraDisp = code.size();
    emit16(0x0000);
    patchRel16(dbraDisp, loopPos);
    // Pascal cleanup 8 bytes: MOVEA.L (SP)+, A0 ; ADDQ.L #8, SP ; JMP (A0)
    emit16(0x205F); emit16(0x508F); emit16(0x4ED0);

    // Main entry:
    size_t mainPos = code.size();
    patchRel16(mainBranchDisp, mainPos);
    // Params at A5-1200, buf0 at A5-1000, buf1 at A5-500
    emit16(0x45ED); emit16(0xFB50);                             // LEA -1200(A5), A2
    emit16(0x47ED); emit16(0xFC18);                             // LEA -1000(A5), A3
    emit16(0x49ED); emit16(0xFE0C);                             // LEA -500(A5), A4
    emit16(0x357C); emit16(0x0001); emit16(0x0000);             // numCh = 1
    emit16(0x357C); emit16(0x0008); emit16(0x0002);             // sampleSize = 8
    emit16(0x257C); emit16(0x56EE); emit16(0x8BA3); emit16(8);  // rate = 22254.5 Hz
    emit16(0x254B); emit16(0x000C);                             // buf[0] = A3
    emit16(0x254C); emit16(0x0010);                             // buf[1] = A4
    emit16(0x41FA);                                             // LEA cbPos(PC), A0
    size_t leaCbDisp = code.size();
    emit16(0x0000);
    patchRel16(leaCbDisp, cbPos);
    emit16(0x2548); emit16(0x0014);                             // dbhDoubleBack = A0
    // Call SndPlayDoubleBuffer(chan=0x1000, params=A2) -> _SoundDispatch D0=0x00200008
    emit16(0x554F);                                             // OSErr slot
    emit16(0x2F3C); emit16(0x0000); emit16(0x1000);             // chan
    emit16(0x2F0A);                                             // params
    emit16(0x203C); emit16(0x0020); emit16(0x0008);             // D0 = 0x00200008
    emit16(0xA800);                                             // _SoundDispatch
    emit16(0x544F);                                             // ADDQ.W #2, SP
    // Idle WaitNextEvent loop
    size_t wnePos = code.size();
    emit16(0x554F);                                             // Boolean slot
    emit16(0x3F3C); emit16(0xFFFF);                             // eventMask
    emit16(0x486D); emit16(0xFFF0);                             // PEA -16(A5)
    emit16(0x2F3C); emit16(0x0000); emit16(0x0001);             // sleep = 1
    emit16(0x42A7);                                             // mouseRgn = nil
    emit16(0xA860);                                             // _WaitNextEvent
    emit16(0x544F);                                             // ADDQ.W #2, SP
    emit16(0x6000);                                             // BRA.W wnePos
    size_t wneDisp = code.size();
    emit16(0x0000);
    patchRel16(wneDisp, wnePos);

    ResourceFork rf = makeMinimal68kApp(code);
    // Use belowA5 = 2048 so A5-1200 is inside app globals
    std::vector<uint8_t> code0 = {
        0x00, 0x00, 0x00, 0x40,
        0x00, 0x00, 0x08, 0x00,
        0x00, 0x00, 0x00, 0x08,
        0x00, 0x00, 0x00, 0x20,
        0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
    };
    rf.addResource(fourCC("CODE"), 0, code0);

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MusicTest", rf, err)) << err;
    EXPECT_EQ(mem.read8(0x0260), 7u); // SdVolume = 7!

    std::vector<float> pcm(735);
    double sumSq = 0.0;
    float peak = 0.0f;
    for (int f = 0; f < 10 && !cpu.halted; ++f) {
        tb.tickFrame(20000);
        audio.renderSamples(pcm.data(), static_cast<int>(pcm.size()));
        for (float s : pcm) {
            sumSq += static_cast<double>(s) * static_cast<double>(s);
            peak = std::max(peak, std::fabs(s));
        }
    }
    double rms = std::sqrt(sumSq / static_cast<double>(10 * pcm.size()));
    EXPECT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_GT(peak, 0.1f);
    EXPECT_GT(rms, 0.05);
}

TEST(ToolboxAppsTest, MacDesktopScrollbarThumbDragAndHoldRepeat) {
    // Regression test for scrollbar hold-and-drag across MacDesktop windows (#53)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    desktop.reset(true);

    // Open embedded MacWeb browser via Control Strip (slot 3 = WebBrowser, at bottom-left)
    int sh = qd.screenHeight();
    desktop.onMouseDown(4 + 3 * 48 + 16, sh - 15, false, false, false);
    desktop.onMouseUp(4 + 3 * 48 + 16, sh - 15);
    desktop.tick();

    // Load a tall page so the scrollbar has ample scroll range
    std::string html = "<html><body>";
    for (int i = 0; i < 80; ++i) html += "<p>ClassicMac Scrollbar Hold &amp; Drag Test Line " + std::to_string(i) + "</p>";
    html += "</body></html>";
    tb.webEngine().loadHtml("about:scrolltest", html, false);
    desktop.render();
    ASSERT_GT(tb.webEngine().contentHeight(), 400);
    EXPECT_EQ(tb.webEngine().scrollY(), 0);

    // Exact default WebBrowser window rect from MacDesktop::defaultRectForKind:
    // HiRes: {44, 24, 646, 946}, Classic: {42, 18, 316, 486}
    int wTop   = qd.hiResMode() ? 44  : 42;
    int wBot   = qd.hiResMode() ? 646 : 316;
    int wRight = qd.hiResMode() ? 946 : 486;
    int sbX    = wRight - 8;
    int downY  = wBot - 15 - 8;
    int beforeScroll = tb.webEngine().scrollY();
    desktop.onMouseDown(sbX, downY, false, false, false);
    int afterClick = tb.webEngine().scrollY();
    EXPECT_GT(afterClick, beforeScroll);
    // Hold down for 30 frames -> hold-to-repeat must scroll significantly further!
    for (int f = 0; f < 30; ++f) desktop.tick();
    int afterHold = tb.webEngine().scrollY();
    EXPECT_GT(afterHold, afterClick + 32);
    desktop.onMouseUp(sbX, downY);

    // Now test smooth thumb hold-and-drag down to bottom and back up!
    int trackTop = wTop + 16;
    int trackBot = wBot - 15 - 16;
    // Scroll back to 0 so thumb is cleanly at trackTop
    tb.webEngine().scrollTo(0);
    desktop.render();
    desktop.onMouseDown(sbX, trackTop + 4, false, false, false);
    desktop.onMouseMove(sbX, (trackTop + trackBot) / 2, true);
    int midScroll = tb.webEngine().scrollY();
    EXPECT_GT(midScroll, 50);
    desktop.onMouseMove(sbX, trackBot - 4, true);
    int botScroll = tb.webEngine().scrollY();
    desktop.onMouseUp(sbX, trackBot - 4);
    EXPECT_GT(botScroll, midScroll);
}

} // namespace
} // namespace mac
