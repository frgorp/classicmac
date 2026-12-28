#include <gtest/gtest.h>
#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "m68k_asm.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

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

TEST(ToolboxAppsTest, ClassicGrafPortSetPortBitsFromColorPortStaysBlackAndWhite) {
    // Regression test for Shufflepuck Café 1.0 royal-blue / hot-magenta tint:
    // A classic B&W GrafPort (_OpenPort) borrowing a CGrafPort window's portBits via _SetPortBits
    // must never misread bkPat/fillPat (+36..+46) as RGB(0,0,255) or old bkColor=30 (+80) as magenta!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);
    tb.setForce640x480(true);

    std::vector<uint8_t> code;
    auto emit16 = [&](uint16_t w) {
        code.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
        code.push_back(static_cast<uint8_t>(w & 0xFF));
    };
    // Create a visible CGrafPort window via _NewCWindow(nil, &bounds[A5-200], &title[A5-220], true, 2, -1, false, 0)
    // Bounds = (40, 40, 200, 200)
    emit16(0x45ED); emit16(0xFF38);                             // LEA -200(A5), A2
    emit16(0x357C); emit16(40); emit16(0);
    emit16(0x357C); emit16(40); emit16(2);
    emit16(0x357C); emit16(200); emit16(4);
    emit16(0x357C); emit16(200); emit16(6);
    emit16(0x426D); emit16(0xFF24);                             // CLR.W -220(A5) (empty pstring)
    emit16(0x594F);                                             // SUBQ.W #4, SP (WindowPtr result)
    emit16(0x42A7);                                             // wStorage = nil
    emit16(0x2F0A);                                             // boundsRect = A2
    emit16(0x486D); emit16(0xFF24);                             // title = -220(A5)
    emit16(0x3F3C); emit16(0x0100);                             // visible = true
    emit16(0x3F3C); emit16(0x0002);                             // procID = plainDBox
    emit16(0x2F3C); emit16(0xFFFF); emit16(0xFFFF);             // behind = -1
    emit16(0x4267);                                             // goAway = false
    emit16(0x42A7);                                             // refCon = 0
    emit16(0xAA45);                                             // _NewCWindow
    emit16(0x265F);                                             // MOVEA.L (SP)+, A3 (winPtr)

    // Open a classic B&W GrafPort at A5-400 and borrow winPtr->portBits via _SetPortBits
    emit16(0x49ED); emit16(0xFE70);                             // LEA -400(A5), A4
    emit16(0x2F0C);                                             // PEA (A4)
    emit16(0xA86F);                                             // _OpenPort(A4)
    emit16(0x486B); emit16(0x0002);                             // PEA 2(A3) (&win->portBits)
    emit16(0xA875);                                             // _SetPortBits
    // Paint a solid rect (10, 10, 50, 50) inside the classic port -> must be pure black (idx 255)!
    emit16(0x45ED); emit16(0xFF38);                             // LEA -200(A5), A2
    emit16(0x357C); emit16(10); emit16(0);
    emit16(0x357C); emit16(10); emit16(2);
    emit16(0x357C); emit16(50); emit16(4);
    emit16(0x357C); emit16(50); emit16(6);
    emit16(0x2F0A);
    emit16(0xA8A2);                                             // _PaintRect
    emit16(0xA9F4);                                             // _ExitToShell

    ResourceFork rf = makeMinimal68kApp(code);
    std::vector<uint8_t> code0 = {
        0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x04, 0x00,
        0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x20,
        0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
    };
    rf.addResource(fourCC("CODE"), 0, code0);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PortBitsTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    // Global pixel at (40+25, 40+25) = (65, 65) must be black (index 255), never blue (210) or magenta (30)!
    uint8_t px = mem.read8(COLOR_VRAM_BASE + 65u * 640u + 65u);
    EXPECT_EQ(px, 255u);
    EXPECT_EQ(qd.state().foreColor, (RGBColor{0, 0, 0}));
}

TEST(ToolboxAppsTest, SoundDriverAsyncWriteAndMaceSoundDispatch) {
    // Regression test for Shufflepuck Café .Sound (ioRefNum=-4) async Write/KillIO
    // and SoundDispatch MACE Exp1to3 (0x00080010) / Exp1to6 (0x000C0010)!
    MacAudio audio;
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    tb.setAudio(&audio);

    std::vector<uint8_t> code;
    auto emit16 = [&](uint16_t w) {
        code.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
        code.push_back(static_cast<uint8_t>(w & 0xFF));
    };
    // Build FFSynthRec at A5-1000: mode=0 (2B), count=0x00010000 (4B = 1.0x @ 22254.5Hz), 200 bytes alternating $E0/$20
    emit16(0x45ED); emit16(0xFC18);                             // LEA -1000(A5), A2
    emit16(0x4252);                                             // CLR.W (A2) (mode=0 = ffMode)
    emit16(0x257C); emit16(0x0001); emit16(0x0000); emit16(2);  // count = 1.0 (16.16 Fixed)
    emit16(0x43EA); emit16(0x0006);                             // LEA 6(A2), A1
    emit16(0x303C); emit16(199);                                // MOVE.W #199, D0
    // loop: 12 bytes
    emit16(0x0800); emit16(0x0003);                             // BTST #3, D0
    emit16(0x6706);                                             // BEQ.S +6
    emit16(0x12FC); emit16(0x00E0);                             // MOVE.B #$E0, (A1)+
    emit16(0x6004);                                             // BRA.S +4
    emit16(0x12FC); emit16(0x0020);                             // MOVE.B #$20, (A1)+
    emit16(0x51C8); emit16(0xFFEE);                             // DBRA D0, loop (-18)

    // ParamBlockRec at A5-1200: ioRefNum(+24)=-4, ioBuffer(+32)=A2, ioReqCount(+36)=206
    emit16(0x41ED); emit16(0xFB50);                             // LEA -1200(A5), A0
    emit16(0x317C); emit16(0xFFFC); emit16(24);                 // ioRefNum = -4 (.Sound)
    emit16(0x214A); emit16(32);                                 // ioBuffer = A2
    emit16(0x217C); emit16(0x0000); emit16(206); emit16(36);    // ioReqCount = 206
    emit16(0xA403);                                             // _Write,ASYNC
    emit16(0x3C28); emit16(16);                                 // MOVE.W 16(A0), D6 (ioResult should be 1 = inProgress!)

    // Also test MACE Exp1to3 via _SoundDispatch (D0 = 0x00080010): 2 packets -> 12 bytes at A5-500
    emit16(0x47ED); emit16(0xFE0C);                             // LEA -500(A5), A3 (inBuf: 4B)
    emit16(0x26BC); emit16(0x73A5); emit16(0x1C8E);             // non-zero MACE3 input packets
    emit16(0x49ED); emit16(0xFE20);                             // LEA -480(A5), A4 (outBuf: 12B)
    emit16(0x2F0B);                                             // inBuf
    emit16(0x2F0C);                                             // outBuf
    emit16(0x2F3C); emit16(0x0000); emit16(0x0002);             // cnt = 2 packets
    emit16(0x42A7);                                             // inState = nil
    emit16(0x42A7);                                             // outState = nil
    emit16(0x2F3C); emit16(0x0000); emit16(0x0001);             // numChannels = 1
    emit16(0x2F3C); emit16(0x0000); emit16(0x0001);             // whichChannel = 1
    emit16(0x203C); emit16(0x0008); emit16(0x0010);             // D0 = Exp1to3
    emit16(0xA800);                                             // _SoundDispatch
    // Idle via WaitNextEvent so _ExitToShell doesn't call audio->stopChannel(-1) before renderSamples()!
    emit16(0x554F);                                             // Boolean slot
    emit16(0x3F3C); emit16(0xFFFF);                             // eventMask
    emit16(0x486D); emit16(0xFFF0);                             // PEA -16(A5)
    emit16(0x2F3C); emit16(0x0000); emit16(0x0001);             // sleep = 1
    emit16(0x42A7);                                             // mouseRgn = nil
    emit16(0xA860);                                             // _WaitNextEvent
    emit16(0x544F);                                             // pop Boolean
    emit16(0x60E8);                                             // BRA.S back to WaitNextEvent (-24)

    ResourceFork rf = makeMinimal68kApp(code);
    std::vector<uint8_t> code0 = {
        0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x08, 0x00,
        0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x20,
        0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
    };
    rf.addResource(fourCC("CODE"), 0, code0);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SoundDrvTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];
    tb.tickFrame(20000);
    EXPECT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(cpu.d[6] & 0xFFFFu, 1u); // Async _Write set ioResult = 1 (inProgress)

    std::vector<float> pcm(1024, 0.0f);
    audio.renderSamples(pcm.data(), static_cast<int>(pcm.size()));
    float peak = 0.0f;
    for (float s : pcm) peak = std::max(peak, std::fabs(s));
    EXPECT_GT(peak, 0.1f);

    // MACE Exp1to3 expanded 2 packets -> 12 non-constant 8-bit PCM bytes at A5-480
    bool anyDiff = false;
    uint8_t first = mem.read8(a5 - 480);
    for (uint32_t i = 1; i < 12; ++i) {
        if (mem.read8(a5 - 480 + i) != first) anyDiff = true;
    }
    EXPECT_TRUE(anyDiff);
}

TEST(ToolboxAppsTest, MixedMode68kBridgePascalCAndRegisterConventions) {
    // Verifies Toolbox::prepareForMixedModeBridge + call68kMixedMode across Apple Mixed Mode
    // kPascalStackBased (0), kCStackBased (1), and kRegisterBased (2) calling conventions!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    ResourceFork rf;
    tb.prepareForMixedModeBridge(rf, nullptr);

    // 1. kPascalStackBased: function AddPascal(a: LongInt, b: Integer): LongInt -> a + b
    // Stack on entry: SP+0=retPC, SP+4=b(2B), SP+6=a(4B), SP+10=result(4B)
    uint32_t pProc = mem.newPtr(32, true);
    ASSERT_NE(pProc, 0u);
    {
        uint16_t insns[] = {
            0x202F, 0x0006, // MOVE.L 6(SP), D0
            0x322F, 0x0004, // MOVE.W 4(SP), D1
            0x48C1,         // EXT.L D1
            0xD081,         // ADD.L D1, D0
            0x2F40, 0x000A, // MOVE.L D0, 10(SP)
            0x205F,         // MOVEA.L (SP)+, A0
            0x5C8F,         // ADDQ.L #6, SP (clean 6 param bytes)
            0x4ED0          // JMP (A0)
        };
        for (size_t i = 0; i < sizeof(insns)/2; ++i) mem.write16(pProc + static_cast<uint32_t>(i * 2), insns[i]);
    }
    // ProcInfo: conv=0 (Pascal), res=3 (4B @4), arg1=3 (4B @6), arg2=2 (2B @8)
    uint32_t pInfo = 0u | (3u << 4) | (3u << 6) | (2u << 8);
    uint32_t pArgs[2] = {1000u, 234u};
    EXPECT_EQ(tb.call68kMixedMode(pProc, pInfo, pArgs, 2), 1234u);

    // 2. kCStackBased: long SubC(long a, long b) -> a - b in D0 (caller cleans stack!)
    uint32_t cProc = mem.newPtr(16, true);
    ASSERT_NE(cProc, 0u);
    {
        uint16_t insns[] = {
            0x202F, 0x0004, // MOVE.L 4(SP), D0 (a)
            0x90AF, 0x0008, // SUB.L 8(SP), D0 (a - b)
            0x4E75          // RTS
        };
        for (size_t i = 0; i < sizeof(insns)/2; ++i) mem.write16(cProc + static_cast<uint32_t>(i * 2), insns[i]);
    }
    uint32_t cInfo = 1u | (3u << 4) | (3u << 6) | (3u << 8);
    uint32_t cArgs[2] = {5000u, 777u};
    EXPECT_EQ(tb.call68kMixedMode(cProc, cInfo, cArgs, 2), 4223u);

    // 3. kRegisterBased: D0 = A0 + D1
    uint32_t rProc = mem.newPtr(16, true);
    ASSERT_NE(rProc, 0u);
    {
        uint16_t insns[] = {
            0x2008, // MOVE.L A0, D0
            0xD081, // ADD.L D1, D0
            0x4E75  // RTS
        };
        for (size_t i = 0; i < sizeof(insns)/2; ++i) mem.write16(rProc + static_cast<uint32_t>(i * 2), insns[i]);
    }
    // conv=2, resSize=3 (@4), resReg=D0(0 @6), arg1=A0(4)/4B(3) @11, arg2=D1(1)/4B(3) @16
    uint32_t rInfo = 2u | (3u << 4) | (0u << 6) | (((4u << 2) | 3u) << 11) | (((1u << 2) | 3u) << 16);
    uint32_t rArgs[2] = {0x12000u, 0x345u};
    EXPECT_EQ(tb.call68kMixedMode(rProc, rInfo, rArgs, 2), 0x12345u);
}

TEST(ToolboxAppsTest, KeyMapBitVfsPersistenceAndStandardFileRoundTrip) {
    // Verifies Wave 4 MacDesktop::setKeyMapBit (without spurious events), stepDebugCPU,
    // and Pack3 SFPutFile/SFGetFile round-trip persistence across a full emulator restart!
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_wave4_vfs_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);

    // Build a tiny 68k app: if D6 == 0, saves 4 bytes via SFPutFile + _Create + _Open + _Write + _Close;
    // on second run, loads via SFGetFile + _Open + _Read + _Close into D5!
    auto makeCode = [&](bool doSave) {
        std::vector<uint8_t> code;
        auto emit16 = [&](uint16_t w) {
            code.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
            code.push_back(static_cast<uint8_t>(w & 0xFF));
        };
        if (doSave) {
            // Prepare origName "ParkSave" at A5-300
            emit16(0x45ED); emit16(0xFED4);                             // LEA -300(A5), A2
            emit16(0x357C); emit16(0x0850); emit16(0);                  // len=8, 'P'
            emit16(0x357C); emit16(0x6172); emit16(2);                  // "ar"
            emit16(0x357C); emit16(0x6B53); emit16(4);                  // "kS"
            emit16(0x357C); emit16(0x6176); emit16(6);                  // "av"
            emit16(0x157C); emit16(0x0065); emit16(8);                  // 'e'
            // SFPutFile(where=0, prompt=0, origName=A2, dlgHook=0, reply=A5-200) -> Pack3 sel=1
            emit16(0x42A7);                                             // where
            emit16(0x42A7);                                             // prompt
            emit16(0x2F0A);                                             // origName = A2
            emit16(0x42A7);                                             // dlgHook
            emit16(0x486D); emit16(0xFF38);                             // PEA -200(A5) (reply)
            emit16(0x3F3C); emit16(0x0001);                             // sel = 1 (SFPutFile)
            emit16(0xA9EA);                                             // _Pack3
            // Build ParamBlock at A5-400 using reply.vRefNum(+6) and &reply.fName(+10)
            emit16(0x41ED); emit16(0xFE70);                             // LEA -400(A5), A0
            emit16(0x47ED); emit16(0xFF42);                             // LEA -190(A5), A3 (&reply.fName)
            emit16(0x214B); emit16(18);                                 // ioNamePtr = A3
            emit16(0x316D); emit16(0xFF3E); emit16(22);                 // ioVRefNum = reply.vRefNum (-194(A5))
            emit16(0xA008);                                             // _Create
            emit16(0x117C); emit16(0x0003); emit16(27);                 // ioPermssn = fsRdWrPerm
            emit16(0xA000);                                             // _Open
            // Write magic 0xCAFEBABE from A5-100
            emit16(0x2B7C); emit16(0xCAFE); emit16(0xBABE); emit16(0xFF9C);
            emit16(0x49ED); emit16(0xFF9C);                             // LEA -100(A5), A4
            emit16(0x214C); emit16(32);                                 // ioBuffer = A4
            emit16(0x217C); emit16(0x0000); emit16(0x0004); emit16(36); // ioReqCount = 4
            emit16(0xA003);                                             // _Write
            emit16(0xA001);                                             // _Close
            emit16(0xA9F4);                                             // _ExitToShell
        } else {
            // SFGetFile(where=0, prompt=0, filter=0, numTypes=-1, typeList=0, dlgHook=0, reply=A5-200) -> sel=2
            emit16(0x42A7);                                             // where
            emit16(0x42A7);                                             // prompt
            emit16(0x42A7);                                             // filter
            emit16(0x3F3C); emit16(0xFFFF);                             // numTypes = -1 (any file)
            emit16(0x42A7);                                             // typeList
            emit16(0x42A7);                                             // dlgHook
            emit16(0x486D); emit16(0xFF38);                             // PEA -200(A5) (reply)
            emit16(0x3F3C); emit16(0x0002);                             // sel = 2 (SFGetFile)
            emit16(0xA9EA);                                             // _Pack3
            emit16(0x41ED); emit16(0xFE70);                             // LEA -400(A5), A0
            emit16(0x47ED); emit16(0xFF42);                             // LEA -190(A5), A3 (&reply.fName)
            emit16(0x214B); emit16(18);                                 // ioNamePtr = A3
            emit16(0x316D); emit16(0xFF3E); emit16(22);                 // ioVRefNum = reply.vRefNum
            emit16(0x117C); emit16(0x0001); emit16(27);                 // ioPermssn = fsRdPerm
            emit16(0xA000);                                             // _Open
            emit16(0x49ED); emit16(0xFF9C);                             // LEA -100(A5), A4
            emit16(0x214C); emit16(32);                                 // ioBuffer = A4
            emit16(0x217C); emit16(0x0000); emit16(0x0004); emit16(36); // ioReqCount = 4
            emit16(0xA002);                                             // _Read
            emit16(0xA001);                                             // _Close
            emit16(0x2A2D); emit16(0xFF9C);                             // MOVE.L -100(A5), D5
            emit16(0xA9F4);                                             // _ExitToShell
        }
        ResourceFork rf = makeMinimal68kApp(code);
        std::vector<uint8_t> code0 = {
            0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x04, 0x00,
            0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x20,
            0x00, 0x00, 0x3F, 0x3C, 0x00, 0x01, 0xA9, 0xF0
        };
        rf.addResource(fourCC("CODE"), 0, code0);
        return rf;
    };

    // Session 1: Save file + verify setKeyMapBit + stepDebugCPU
    {
        Memory mem; M68kCPU cpu(mem); QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd); MacDesktop desktop(mem, cpu, qd, tb);
        desktop.setVfsPersistDir(tmpDir.string());
        desktop.reset(true);
        ResourceFork rf = makeCode(true);
        std::string err;
        ASSERT_TRUE(tb.launchApplication("SaveApp", rf, err)) << err;

        // Verify setKeyMapBit sets exact Apple ADB KeyMap bits without corrupting bit 0 ('A')
        desktop.setKeyMapBit(0x7E, true);  // Up arrow
        desktop.setKeyMapBit(0x31, true);  // Spacebar
        EXPECT_NE(mem.read8(lm::KeyMap + (0x7E >> 3)) & (1u << (0x7E & 7)), 0u);
        EXPECT_NE(mem.read8(lm::KeyMap + (0x31 >> 3)) & (1u << (0x31 & 7)), 0u);
        EXPECT_EQ(mem.read8(lm::KeyMap) & 1u, 0u); // 'A' (0x00) untouched!
        desktop.onKeyDown('z', 0xFF, false, false); // text-only sentinel must NOT set bit 0
        EXPECT_EQ(mem.read8(lm::KeyMap) & 1u, 0u);
        desktop.setKeyMapBit(0x7E, false);
        EXPECT_EQ(mem.read8(lm::KeyMap + (0x7E >> 3)) & (1u << (0x7E & 7)), 0u);

        // Step 2 instructions via MacDesktop::stepDebugCPU, then finish saving
        uint64_t beforeIns = cpu.totalInstructions;
        desktop.stepDebugCPU(2);
        EXPECT_GT(cpu.totalInstructions, beforeIns);
        for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(10000);
        EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    }

    // Session 2: Brand-new emulator instance pointing at same persistDir reloads 0xCAFEBABE via SFGetFile!
    {
        Memory mem; M68kCPU cpu(mem); QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd); MacDesktop desktop(mem, cpu, qd, tb);
        desktop.setVfsPersistDir(tmpDir.string());
        desktop.reset(true);
        ResourceFork rf = makeCode(false);
        std::string err;
        ASSERT_TRUE(tb.launchApplication("LoadApp", rf, err)) << err;
        for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(10000);
        EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
        EXPECT_EQ(cpu.d[5], 0xCAFEBABEu);
    }

    fs::remove_all(tmpDir, ec);
}

TEST(ToolboxAppsTest, FindWindowGrowBoxHitTesting) {
    // Verifies _FindWindow (0xA92C) returns inGrow (5) on the bottom-right 16x16 grow box
    // for procID=0 (documentProc) & procID=8 (zoomDocProc), and inContent (3) outside the
    // grow box or for non-growable procIDs (4=noGrowDocProc, 1=dBoxProc, 2=plainDBox).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    auto runCase = [&](int16_t procID, int16_t clickH, int16_t clickV, uint32_t& outHitWin) -> int16_t {
        tb.reset();
        mem.reset();
        M68kAsm a;
        // Bounds: top=40, left=40, bottom=200, right=240 (200x160)
        a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
        a.trap(0xA912);               // _InitWindows
        a.pea_a5(-256);
        a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40);
        a.moveW_imm_to_sp(240); a.moveW_imm_to_sp(200);
        a.trap(0xA8A7); // _SetRect
        a.clrL_to_sp();
        a.clrL_to_sp();               // wStorage = nil
        a.pea_a5(-256);               // boundsRect
        a.pea_pc("str_w");            // title
        a.moveW_imm_to_sp(0x0100);    // visible = true
        a.moveW_imm_to_sp(procID);    // procID
        a.moveL_imm_to_sp(0xFFFFFFFFu);
        a.moveW_imm_to_sp(0x0100);    // goAway = true
        a.clrL_to_sp();               // refCon
        a.trap(0xA913);               // _NewWindow
        a.moveL_from_sp(6);           // D6 = winPtr

        a.clrW_to_sp();
        uint32_t pt = (static_cast<uint32_t>(static_cast<uint16_t>(clickV)) << 16) |
                      static_cast<uint16_t>(clickH);
        a.moveL_imm_to_sp(pt);
        a.pea_a5(-264);
        a.trap(0xA92C);               // _FindWindow
        a.moveW_from_sp(5);           // D5 = partCode
        a.moveL_a5_d(-264, 4);        // D4 = hitWin
        a.trap(0xA9F4);               // _ExitToShell
        a.label("str_w"); a.emitPString("Test");

        ResourceFork rf = a.buildMacApp();
        std::string err;
        EXPECT_TRUE(tb.launchApplication("FindWinGrow", rf, err)) << err;
        for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
        EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
        outHitWin = cpu.d[4];
        EXPECT_EQ(cpu.d[4], cpu.d[6]);
        return static_cast<int16_t>(cpu.d[5] & 0xFFFFu);
    };

    uint32_t hit = 0;
    // Growable documentProc (0): inside grow box [224..240] x [184..200]
    EXPECT_EQ(runCase(0, 232, 192, hit), inGrow);
    EXPECT_EQ(runCase(0, 224, 184, hit), inGrow);
    EXPECT_EQ(runCase(0, 240, 200, hit), inGrow);
    // Just outside grow box -> inContent
    EXPECT_EQ(runCase(0, 223, 192, hit), inContent);
    EXPECT_EQ(runCase(0, 232, 183, hit), inContent);
    // Growable zoomDocProc (8) -> inGrow
    EXPECT_EQ(runCase(8, 235, 195, hit), inGrow);
    // Non-growable windows -> inContent even inside bottom-right 16x16 corner
    EXPECT_EQ(runCase(4, 232, 192, hit), inContent); // noGrowDocProc
    EXPECT_EQ(runCase(1, 232, 192, hit), inContent); // dBoxProc
    EXPECT_EQ(runCase(2, 232, 192, hit), inContent); // plainDBox
    EXPECT_EQ(runCase(12, 232, 192, hit), inContent); // zoomNoGrow
}

TEST(ToolboxAppsTest, GrowWindowLiveDragClampingAndSizeWindowRegions) {
    // Exercises live multi-frame _GrowWindow (0xA92B) drag tracking, XOR preview outline & clean restore,
    // bBox min/max clamping, unchanged-click returning 0, _SizeWindow (0xA91D) CGrafPort/PixMap + region
    // updates (+114/+118/+122) + fUpdate updateEvt semantics, and _DrawGrowIcon (0xA904).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    // Build a 68k app that creates a Color window at (40,40)-(240,200) (200x160),
    // runs 4 interactive _GrowWindow drags in sequence storing results into D1..D4,
    // then exercises _SizeWindow(fUpdate=true) -> _GetNextEvent(updateEvt),
    // _SizeWindow(fUpdate=false) -> _EventAvail(updateEvt), and _DrawGrowIcon!
    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.pea_a5(-256);
    a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(240); a.moveW_imm_to_sp(200);
    a.trap(0xA8A7); // _SetRect
    a.clrL_to_sp();
    a.clrL_to_sp();               // wStorage
    a.pea_a5(-256);               // boundsRect
    a.pea_pc("str_w");            // title
    a.moveW_imm_to_sp(0x0100);    // visible
    a.moveW_imm_to_sp(0);         // procID = documentProc
    a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100);    // goAway
    a.clrL_to_sp();
    a.trap(0xAA45);               // _NewCWindow
    a.moveL_from_sp(7);           // D7 = winPtr
    a.moveL_d_a5(7, -220);
    a.moveL_d_to_sp(7);
    a.trap(0xA873);               // _SetPort(win)

    // Consume initial updateEvt so update state starts clean
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << updateEvt));
    a.pea_a5(-240);
    a.trap(0xA970); // _GetNextEvent
    a.tstW_from_sp();

    // Prepare bBox at -300(A5): minW(left)=100, minH(top)=80, maxW(right)=340, maxH(bottom)=250
    a.pea_a5(-300);
    a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(80);
    a.moveW_imm_to_sp(340); a.moveW_imm_to_sp(250);
    a.trap(0xA8A7); // _SetRect

    auto emitWaitAndGrow = [&](const char* lbl, int dstReg) {
        a.label(lbl);
        a.clrW_to_sp();
        a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
        a.pea_a5(-240);
        a.trap(0xA970); // _GetNextEvent
        a.tstW_from_sp();
        a.beq(lbl);
        a.clrL_to_sp();
        a.moveL_a5_to_sp(-220); // win
        a.moveL_a5_to_sp(-230); // event.where
        a.pea_a5(-300);         // &bBox
        a.trap(0xA92B);         // _GrowWindow
        a.moveL_from_sp(dstReg);
    };

    emitWaitAndGrow("wait_g1", 1); // D1 = normal drag (+60, +40) -> 260x200
    emitWaitAndGrow("wait_g2", 2); // D2 = clamp max -> 340x250
    emitWaitAndGrow("wait_g3", 3); // D3 = clamp min -> 100x80
    emitWaitAndGrow("wait_g4", 4); // D4 = no-move click -> 0

    // Apply _SizeWindow(win, 260, 200, fUpdate=true)
    a.moveL_a5_to_sp(-220);
    a.moveW_imm_to_sp(260);
    a.moveW_imm_to_sp(200);
    a.moveW_imm_to_sp(0x0100);
    a.trap(0xA91D); // _SizeWindow
    // Check that updateEvt is queued!
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << updateEvt));
    a.pea_a5(-240);
    a.trap(0xA970); // _GetNextEvent -> -240(A5) gets updateEvt
    a.moveW_from_sp(5); // D5 = gotUpdateAfterTrue (0x0100)
    a.moveL_a5_d(-238, 6); // D6 = updateEvt.message (should == winPtr)

    // Store snapshot of updateRgn & contRgn after fUpdate=true, then wait for a mouseDown
    // trigger before calling _SizeWindow(fUpdate=false) so host test can inspect RAM cleanly!
    a.label("wait_sz2");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("wait_sz2");

    // Apply _SizeWindow(win, 220, 170, fUpdate=false)
    a.moveL_a5_to_sp(-220);
    a.moveW_imm_to_sp(220);
    a.moveW_imm_to_sp(170);
    a.moveW_imm_to_sp(0x0000);
    a.trap(0xA91D); // _SizeWindow
    // Check _EventAvail(updateMask): must be false (0x0000)!
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << updateEvt));
    a.pea_a5(-240);
    a.trap(0xA971); // _EventAvail
    a.moveW_from_sp(0); // D0 = gotUpdateAfterFalse (0x0000)

    // Exercise _DrawGrowIcon(win)
    a.moveL_a5_to_sp(-220);
    a.trap(0xA904); // _DrawGrowIcon
    a.trap(0xA9F4); // _ExitToShell
    a.label("str_w"); a.emitPString("GrowTest");

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("GrowWindowTest", rf, err)) << err;
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);

    // Drag 1: Live multi-frame resize from (232,192) -> (292,232) (+60, +40) => 260x200
    std::vector<uint8_t> fbBefore(mem.framebuffer(), mem.framebuffer() + mem.screenRowBytes() * mem.screenHeight());
    tb.postMouseDown(232, 192, 0);
    tb.tickFrame(20000); // enters _GrowWindow & draws initial XOR outline
    tb.postMouseMove(292, 232, true);
    tb.tickFrame(20000); // updates XOR outline at 260x200
    // Verify XOR preview modified screen pixels during drag
    bool outlineVisible = false;
    for (size_t i = 0; i < fbBefore.size(); ++i) {
        if (mem.framebuffer()[i] != fbBefore[i]) { outlineVisible = true; break; }
    }
    EXPECT_TRUE(outlineVisible);
    tb.postMouseUp(292, 232, 0);
    tb.tickFrame(20000); // finishes drag & erases XOR outline cleanly!
    EXPECT_EQ(std::memcmp(mem.framebuffer(), fbBefore.data(), fbBefore.size()), 0);
    EXPECT_EQ(cpu.d[1], (200u << 16) | 260u);

    // Drag 2: Exceed max bBox (drag to 500, 340) -> clamped to maxW=340, maxH=250
    tb.postMouseDown(232, 192, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(500, 340, true);
    tb.tickFrame(20000);
    tb.postMouseUp(500, 340, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[2], (250u << 16) | 340u);

    // Drag 3: Below min bBox (drag to 50, 50) -> clamped to minW=100, minH=80
    tb.postMouseDown(232, 192, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(50, 50, true);
    tb.tickFrame(20000);
    tb.postMouseUp(50, 50, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[3], (80u << 16) | 100u);

    // Drag 4: Click and release without moving -> returns 0
    tb.postMouseDown(232, 192, 0);
    tb.tickFrame(20000);
    tb.postMouseUp(232, 192, 0);
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[4], 0u);

    // Verify _SizeWindow(win, 260, 200, true) updated CGrafPort, PixMap bounds, regions, and queued updateEvt!
    uint32_t winPtr = cpu.d[7] & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    EXPECT_EQ(cpu.d[5] & 0xFF00u, 0x0100u);
    EXPECT_EQ(cpu.d[6] & 0x00FFFFFFu, winPtr);

    MacRect portR = mem.readRect(winPtr + 16);
    EXPECT_EQ(portR.top, 0); EXPECT_EQ(portR.left, 0);
    EXPECT_EQ(portR.bottom, 200); EXPECT_EQ(portR.right, 260);

    uint32_t visRgn = mem.read32(winPtr + 24);
    MacRect vr = mem.readRect(mem.derefHandle(visRgn) + 2);
    EXPECT_EQ(vr.bottom, 200); EXPECT_EQ(vr.right, 260);

    // CGrafPort portPixMap->bounds updated
    ASSERT_EQ(mem.read16(winPtr + 6) & 0xC000u, 0xC000u);
    uint32_t pm = mem.derefHandle(mem.read32(winPtr + 2));
    ASSERT_NE(pm, 0u);
    MacRect pmBounds = mem.readRect(pm + 6);
    EXPECT_EQ(pmBounds.top, -40);
    EXPECT_EQ(pmBounds.left, -40);
    EXPECT_EQ(pmBounds.bottom, static_cast<int16_t>(mem.screenHeight() - 40));
    EXPECT_EQ(pmBounds.right, static_cast<int16_t>(mem.screenWidth() - 40));

    // WindowRecord strucRgn (+114), contRgn (+118), updateRgn (+122)
    MacRect strucR = mem.readRect(mem.derefHandle(mem.read32(winPtr + 114)) + 2);
    EXPECT_EQ(strucR.top, 21); EXPECT_EQ(strucR.left, 39);
    EXPECT_EQ(strucR.bottom, 241); EXPECT_EQ(strucR.right, 301);

    MacRect contR = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    EXPECT_EQ(contR.top, 40); EXPECT_EQ(contR.left, 40);
    EXPECT_EQ(contR.bottom, 240); EXPECT_EQ(contR.right, 300);

    MacRect updR = mem.readRect(mem.derefHandle(mem.read32(winPtr + 122)) + 2);
    EXPECT_EQ(updR.top, 40); EXPECT_EQ(updR.left, 40);
    EXPECT_EQ(updR.bottom, 240); EXPECT_EQ(updR.right, 300);

    // Trigger second _SizeWindow(220, 170, fUpdate=false) + _DrawGrowIcon
    tb.postMouseDown(100, 100, 0);
    tb.postMouseUp(100, 100, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(cpu.d[0] & 0xFF00u, 0x0000u); // fUpdate=false did NOT queue updateEvt!

    MacRect portR2 = mem.readRect(winPtr + 16);
    EXPECT_EQ(portR2.right, 220);
    EXPECT_EQ(portR2.bottom, 170);
    MacRect contR2 = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    EXPECT_EQ(contR2.right, 260);
    EXPECT_EQ(contR2.bottom, 210);

    // Verify _DrawGrowIcon rendered pixels in the bottom-right 16x16 grow box (244..260, 194..210)
    int growDarkPixels = 0;
    for (int y = 194; y < 210; ++y) {
        for (int x = 244; x < 260; ++x) {
            if (qd.getPixelGlobal(x, y)) ++growDarkPixels;
        }
    }
    EXPECT_GT(growDarkPixels, 30);
}

TEST(ToolboxAppsTest, MacWeb68kGrowBoxInteractiveResize) {
    // End-to-end test of 68k MacWeb (--run-demo browser) bottom-right grow-box resizing:
    // Verifies FindWindow -> inGrow -> GrowWindow live drag -> SizeWindow -> dynamic layout & redraw!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    for (int f = 0; f < 6; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    uint32_t winPtr = mem.read32(lm::WindowList) & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    MacRect initPort = mem.readRect(winPtr + 16);
    MacRect initCont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    ASSERT_GT(initPort.width(), 400);
    ASSERT_GT(initPort.height(), 250);

    // Click MacWeb's bottom-right grow box and drag inward (-120, -80)
    int startX = initCont.right - 6;
    int startY = initCont.bottom - 6;
    int dragX  = startX - 120;
    int dragY  = startY - 80;
    desktop.onMouseDown(startX, startY, false, false, false);
    desktop.tick();
    desktop.onMouseMove(dragX, dragY, true);
    desktop.tick();
    desktop.onMouseUp(dragX, dragY);
    for (int f = 0; f < 6; ++f) desktop.tick();
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    MacRect shrunkPort = mem.readRect(winPtr + 16);
    MacRect shrunkCont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    EXPECT_EQ(shrunkPort.width(), initPort.width() - 120);
    EXPECT_EQ(shrunkPort.height(), initPort.height() - 80);
    EXPECT_EQ(shrunkCont.right, initCont.right - 120);
    EXPECT_EQ(shrunkCont.bottom, initCont.bottom - 80);

    // Now drag outward (+70, +50) from the new bottom-right grow box!
    int start2X = shrunkCont.right - 6;
    int start2Y = shrunkCont.bottom - 6;
    int drag2X  = start2X + 70;
    int drag2Y  = start2Y + 50;
    desktop.onMouseDown(start2X, start2Y, false, false, false);
    desktop.tick();
    desktop.onMouseMove(drag2X, drag2Y, true);
    desktop.tick();
    desktop.onMouseUp(drag2X, drag2Y);
    for (int f = 0; f < 6; ++f) desktop.tick();
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    MacRect grownPort = mem.readRect(winPtr + 16);
    EXPECT_EQ(grownPort.width(), shrunkPort.width() + 70);
    EXPECT_EQ(grownPort.height(), shrunkPort.height() + 50);

    // Exit cleanly via 'q'
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, TrackControlThumbDragActionProcAndButtonHilite) {
    // Exercises live multi-frame _TrackControl (0xA968):
    // 1. Vertical scrollbar thumb drag (inThumb 129) smoothly updates ctlValue from 0 -> mid -> 100.
    // 2. Scrollbar down-arrow hold (inDownButton 21) invokes 68k Pascal actionProc(ctl, part)
    //    immediately and repeats while mouse stays held!
    // 3. PushButton (inButton 10) inverts on press, returns 0 if dragged outside, and returns 10 inside!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.bra("main");

    // Pascal actionProc(theControl: ControlHandle; partCode: Integer):
    // Stack: SP+0=retPC, SP+4=partCode(2B), SP+6=theControl(4B)
    // Increments call counter at -320(A5), records last partCode at -322(A5),
    // and bumps ctlValue += 5 via _GetCtlValue / _SetCtlValue!
    a.label("my_action");
    a.addqW_a5(1, -320);                       // callCount++
    a.emit16(0x302F); a.emit16(0x0004);        // MOVE.W 4(SP), D0 (partCode)
    a.moveW_d_a5(0, -322);                     // lastPart = D0
    a.emit16(0x222F); a.emit16(0x0006);        // MOVE.L 6(SP), D1 (theControl)
    a.clrW_to_sp();
    a.moveL_d_to_sp(1);
    a.trap(0xA960);                            // _GetCtlValue -> (SP)
    a.moveW_from_sp(2);                        // D2 = curVal
    a.addW_imm_d(5, 2);                        // D2 += 5
    a.moveL_d_to_sp(1);
    a.moveW_d_to_sp(2);
    a.trap(0xA963);                            // _SetCtlValue
    // Pascal cleanup 6 bytes: MOVEA.L (SP)+, A0 ; ADDQ.L #6, SP ; JMP (A0)
    a.emit16(0x205F); a.emit16(0x5C8F); a.emit16(0x4ED0);

    a.label("main");
    a.pea_a5(-4); a.trap(0xA86E);              // _InitGraf
    a.trap(0xA912);                            // _InitWindows
    a.moveW_imm_a5(0, -320);                   // callCount = 0
    a.moveW_imm_a5(0, -322);                   // lastPart = 0

    // Window at (40,40)-(280,240) (240x200)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(280); a.moveW_imm_to_sp(240);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913);                            // _NewWindow
    a.moveL_from_sp(0); a.moveL_d_a5(0, -220);
    a.moveL_d_to_sp(0); a.trap(0xA873);        // _SetPort

    // Vertical scrollbar (procID=16) at local (200, 20)-(216, 180), val=0, min=0, max=100
    a.pea_a5(-256);
    a.moveW_imm_to_sp(200); a.moveW_imm_to_sp(20);
    a.moveW_imm_to_sp(216); a.moveW_imm_to_sp(180);
    a.trap(0xA8A7);
    a.clrL_to_sp();
    a.moveL_a5_to_sp(-220); a.pea_a5(-256); a.pea_pc("str_empty");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(100);
    a.moveW_imm_to_sp(16); a.clrL_to_sp();
    a.trap(0xA954);                            // _NewControl (scrollbar)
    a.moveL_from_sp(0); a.moveL_d_a5(0, -280);

    // PushButton (procID=0) at local (20, 40)-(120, 64)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(120); a.moveW_imm_to_sp(64);
    a.trap(0xA8A7);
    a.clrL_to_sp();
    a.moveL_a5_to_sp(-220); a.pea_a5(-256); a.pea_pc("str_ok");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(1);
    a.moveW_imm_to_sp(0); a.clrL_to_sp();
    a.trap(0xA954);                            // _NewControl (pushButton)
    a.moveL_from_sp(0); a.moveL_d_a5(0, -284);

    // Helper macro: wait for mouseDown, GlobalToLocal, FindControl -> TrackControl!
    auto emitTrackStep = [&](const char* lbl, bool passAction, int partDstReg) {
        a.label(lbl);
        a.clrW_to_sp();
        a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
        a.pea_a5(-240);
        a.trap(0xA970);
        a.tstW_from_sp();
        a.beq(lbl);
        a.pea_a5(-230);
        a.trap(0xA871);                        // _GlobalToLocal
        a.clrW_to_sp();
        a.moveL_a5_to_sp(-230);
        a.moveL_a5_to_sp(-220);
        a.pea_a5(-290);                        // &hitCtl
        a.trap(0xA96C);                        // _FindControl
        a.tstW_from_sp();
        a.clrW_to_sp();
        a.moveL_a5_to_sp(-290);                // hitCtl
        a.moveL_a5_to_sp(-230);                // startPt (local)
        if (passAction) a.pea_pc("my_action");
        else            a.clrL_to_sp();
        a.trap(0xA968);                        // _TrackControl
        a.moveW_from_sp(partDstReg);
    };

    // Step 1: Drag thumb (inThumb 129) -> D1=part, D2=ctlValue after drag
    emitTrackStep("step1", false, 1);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-280); a.trap(0xA960); a.moveW_from_sp(2);

    // Reset scrollbar to 10 before arrow hold test
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(10); a.trap(0xA963);

    // Step 2: Hold down-arrow (inDownButton 21) with actionProc -> D3=part, D4=ctlValue
    emitTrackStep("step2", true, 3);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-280); a.trap(0xA960); a.moveW_from_sp(4);

    // Step 3: PushButton press + drag outside -> D5=0 (cancelled!)
    emitTrackStep("step3", false, 5);
    // Step 4: PushButton press + release inside -> D6=10 (inButton!)
    emitTrackStep("step4", false, 6);

    a.moveW_a5_d(-320, 7);                     // D7 = actionProc callCount
    a.trap(0xA9F4);                            // _ExitToShell

    a.label("str_win");   a.emitPString("Controls");
    a.label("str_empty"); a.emitPString("");
    a.label("str_ok");    a.emitPString("Apply");

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TrackCtlTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);

    // 1. Live thumb drag: scrollbar global X=240..256, track top=40+36=76, track bot=40+164=204
    tb.postMouseDown(248, 82, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(248, 140, true);
    tb.tickFrame(20000);
    // Check live mid-drag value directly in ControlRecord RAM (+18 = contrlValue)!
    uint32_t sbHandle = mem.read32(a5 - 280);
    int16_t midVal = static_cast<int16_t>(mem.read16(mem.derefHandle(sbHandle) + 18));
    EXPECT_GT(midVal, 30);
    EXPECT_LT(midVal, 90);
    tb.postMouseMove(248, 200, true);
    tb.tickFrame(20000);
    tb.postMouseUp(248, 200, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[1] & 0xFFFFu, 129u);       // inThumb
    EXPECT_EQ(cpu.d[2] & 0xFFFFu, 100u);       // dragged to bottom = maxVal (100)

    // 2. Down-arrow hold-repeat with 68k actionProc: downBtn global Y = 40+164..40+180 = 204..220
    tb.postMouseDown(248, 212, 0);
    for (int f = 0; f < 20; ++f) tb.tickFrame(20000); // triggers initial press + >=3 repeats!
    tb.postMouseUp(248, 212, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[3] & 0xFFFFu, 21u);        // inDownButton
    int16_t calls = static_cast<int16_t>(mem.read16(a5 - 320));
    int16_t lastPart = static_cast<int16_t>(mem.read16(a5 - 322));
    EXPECT_GE(calls, 3);
    EXPECT_EQ(lastPart, 21);
    EXPECT_EQ(static_cast<int16_t>(cpu.d[4] & 0xFFFFu), 10 + calls * 5);

    // 3. PushButton global rect = (60, 80)-(160, 104): press inside -> verify hilite -> drag outside -> 0
    tb.postMouseDown(100, 92, 0);
    tb.tickFrame(20000);
    uint32_t btnHandle = mem.read32(a5 - 284);
    EXPECT_EQ(mem.read8(mem.derefHandle(btnHandle) + 17), 10u); // contrlHilite == inButton while held!
    tb.postMouseMove(10, 10, true);
    tb.tickFrame(20000);
    EXPECT_EQ(mem.read8(mem.derefHandle(btnHandle) + 17), 0u);  // unhighlighted when dragged out!
    tb.postMouseUp(10, 10, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[5] & 0xFFFFu, 0u);

    // 4. PushButton press + release inside -> returns 10 (inButton)
    tb.postMouseDown(100, 92, 0);
    tb.tickFrame(20000);
    tb.postMouseUp(100, 92, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(cpu.d[6] & 0xFFFFu, 10u);
    EXPECT_GE(cpu.d[7] & 0xFFFFu, 3u);
}

TEST(ToolboxAppsTest, MenuManagerSubmenusMarksDisabledMenuKeyAndPopUpSelect) {
    // Verifies Menu Manager Sprint 2 upgrades:
    // - Hierarchical submenus (hMenuCmd = 0x1B, markChar = subMenuID) in _MenuSelect & _MenuKey
    // - CheckItem / SetItemMark / GetItemMark / SetItemCmd / GetItemCmd
    // - DisableItem / EnableItem (disabled items skipped by MenuKey & MenuSelect)
    // - _MenuKey menu-bar flash (hilitedMenuID_)
    // - Interactive _PopUpMenuSelect (0xA80B)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA930);               // _InitMenus

    // Create File menu (ID=129): "Open/O;Export;Disabled/D;Quit/Q"
    a.clrL_to_sp(); a.moveW_imm_to_sp(129); a.pea_pc("str_file"); a.trap(0xA931);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -280);
    a.moveL_d_to_sp(0); a.pea_pc("str_file_items"); a.trap(0xA933); // _AppendMenu
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(0); a.trap(0xA935);   // _InsertMenu(file, 0)

    // Create hierarchical submenu (ID=200): "PNG/P;PICT/Z" inserted with beforeID = -1
    a.clrL_to_sp(); a.moveW_imm_to_sp(200); a.pea_pc("str_sub"); a.trap(0xA931);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -284);
    a.moveL_d_to_sp(0); a.pea_pc("str_sub_items"); a.trap(0xA933);
    a.moveL_a5_to_sp(-284); a.moveW_imm_to_sp(-1); a.trap(0xA935);  // _InsertMenu(sub, -1)

    // Attach submenu 200 to File item 2 ("Export") via _SetItemCmd(0x1B) + _SetItemMark(200)
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(0x001B); a.trap(0xA84F); // _SetItemCmd
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(200);    a.trap(0xA944); // _SetItemMark

    // CheckItem item 1 ("Open") and verify GetItemMark == 0x12 & GetItemCmd == 'O'
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(0x0100); a.trap(0xA945); // _CheckItem
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(1); a.pea_a5(-300);            a.trap(0xA943); // _GetItemMark
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(1); a.pea_a5(-302);            a.trap(0xA84E); // _GetItemCmd

    // Disable item 3 ("Disabled/D")
    a.moveL_a5_to_sp(-280); a.moveW_imm_to_sp(3); a.trap(0xA93A); // _DisableItem
    a.trap(0xA937); // _DrawMenuBar

    // Test _MenuKey('d') -> disabled, must return 0!
    a.clrL_to_sp(); a.moveW_imm_to_sp('d'); a.trap(0xA93E); a.moveL_from_sp(1); // D1 = 0
    // Test _MenuKey('z') -> finds submenu 200 item 2 AND flashes top-level menu 129!
    a.clrL_to_sp(); a.moveW_imm_to_sp('z'); a.trap(0xA93E); a.moveL_from_sp(2); // D2 = (200<<16)|2

    // Wait for mouseDown -> _MenuSelect (interactive hierarchical submenu selection!)
    a.label("wait_ms");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown)); a.pea_a5(-240); a.trap(0xA970);
    a.tstW_from_sp(); a.beq("wait_ms");
    a.clrL_to_sp(); a.moveL_a5_to_sp(-230); a.trap(0xA93D); a.moveL_from_sp(3); // D3 = submenu pick

    // Wait for mouseDown -> _PopUpMenuSelect(subMenu200, top=100, left=120, popUpItem=1) -> D4
    a.label("wait_pop");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown)); a.pea_a5(-240); a.trap(0xA970);
    a.tstW_from_sp(); a.beq("wait_pop");
    a.clrL_to_sp();
    a.moveL_a5_to_sp(-284);    // menu = subMenu (ID=200)
    a.moveW_imm_to_sp(100);    // top = 100
    a.moveW_imm_to_sp(120);    // left = 120
    a.moveW_imm_to_sp(1);      // popUpItem = 1
    a.trap(0xA80B);            // _PopUpMenuSelect
    a.moveL_from_sp(4);        // D4 = (200<<16)|2
    a.trap(0xA9F4);            // _ExitToShell

    a.label("str_file");       a.emitPString("File");
    a.label("str_file_items"); a.emitPString("Open/O;Export;Disabled/D;Quit/Q");
    a.label("str_sub");        a.emitPString("Export");
    a.label("str_sub_items");  a.emitPString("PNG/P;PICT/Z");

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("MenuTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);

    // Verify GetItemMark, GetItemCmd, MenuKey disabled skip, MenuKey submenu hit + menu-bar flash!
    EXPECT_EQ(mem.read16(a5 - 300), 0x0012u); // checkmark 0x12
    EXPECT_EQ(mem.read16(a5 - 302), static_cast<uint16_t>('O'));
    EXPECT_EQ(cpu.d[1], 0u);
    EXPECT_EQ(cpu.d[2], (200u << 16) | 2u);
    EXPECT_EQ(tb.hilitedMenuID(), 129); // MenuKey flashed owning File menu!

    // Drive _MenuSelect: click "File" in menu bar (x=16, y=10) -> hover item 2 ("Export" at y=20+1+16+8=45)
    // -> submenu opens to the right of File menu (~left=110..210) -> move to submenu item 2 (y=37+1+16+8=62) -> release!
    tb.postMouseDown(16, 10, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(30, 45, true); // hovers item 2 ("Export") -> opens submenu 200!
    tb.tickFrame(20000);
    tb.postMouseMove(140, 60, true); // inside submenu 200, item 2 ("PICT/Z")!
    tb.tickFrame(20000);
    tb.postMouseUp(140, 60, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[3], (200u << 16) | 2u);

    // Drive _PopUpMenuSelect at (left=120, top=100, popUpItem=1): item 1 at y=101..117, item 2 at y=117..133
    tb.postMouseDown(140, 108, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(140, 124, true); // hover item 2 ("PICT")
    tb.tickFrame(20000);
    tb.postMouseUp(140, 124, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(cpu.d[4], (200u << 16) | 2u);
}

TEST(ToolboxAppsTest, TimeManagerInsTimePrimeTimeCallbackAndRmvTime) {
    // Verifies real Time Manager (_InsTime 0xA058, _InsXTime 0xA458, _PrimeTime 0xA05A, _RmvTime 0xA059):
    // 1. One-shot InsTime task fires 68k tmAddr with A1 == tmTaskPtr and clears qType bit 15.
    // 2. Periodic InsXTime task re-primes itself inside tmAddr (in microseconds!) and fires multiple times.
    // 3. RmvTime cancels a pending task early and writes remaining positive tmCount to tmTask+10.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.bra("main");

    // One-shot tmAddr callback: verifies A1 == &task1, increments counter at -320(A5), stores A1 at -328(A5)
    a.label("cb_oneshot");
    a.addqW_a5(1, -320);
    a.moveL_a_a5(1, -328); // save A1 passed by Time Manager!
    a.rts();

    // Periodic InsXTime callback: increments counter at -322(A5); if < 4, re-primes itself for -20000 us (20 ms)
    a.label("cb_periodic");
    a.addqW_a5(1, -322);
    a.cmpW_imm_a5(4, -322);
    a.bge("cb_per_done");
    a.emit16(0x2049);                      // MOVEA.L A1, A0 (tmTaskPtr)
    a.moveL_imm_d(static_cast<uint32_t>(-20000), 0); // D0 = -20000 us (20ms)
    a.trap(0xA05A);                        // _PrimeTime
    a.label("cb_per_done");
    a.rts();

    a.label("main");
    a.moveW_imm_a5(0, -320);
    a.moveW_imm_a5(0, -322);
    a.moveL_imm_d(0, 0);
    a.moveL_d_a5(0, -328);

    // Task 1 (classic InsTime) at -400(A5): 30 ms one-shot
    a.lea_a5(-400, 0);
    a.lea_pc("cb_oneshot", 1);
    a.emit16(0x2149); a.emit16(0x0006);    // MOVE.L A1, 6(A0) (tmAddr)
    a.trap(0xA058);                        // _InsTime
    a.moveL_imm_d(30, 0);                  // 30 ms
    a.trap(0xA05A);                        // _PrimeTime

    // Task 2 (extended InsXTime) at -440(A5): -20000 us (20 ms) periodic (fires 4x)
    a.lea_a5(-440, 0);
    a.lea_pc("cb_periodic", 1);
    a.emit16(0x2149); a.emit16(0x0006);    // tmAddr
    a.trap(0xA458);                        // _InsXTime
    a.moveL_imm_d(static_cast<uint32_t>(-20000), 0);
    a.trap(0xA05A);                        // _PrimeTime

    // Task 3 at -480(A5): 500 ms timer that will be cancelled early by _RmvTime
    a.lea_a5(-480, 0);
    a.lea_pc("cb_oneshot", 1);
    a.emit16(0x2149); a.emit16(0x0006);
    a.trap(0xA058);                        // _InsTime
    a.moveL_imm_d(500, 0);                 // 500 ms
    a.trap(0xA05A);                        // _PrimeTime

    // Idle WaitNextEvent loop until host sends keyDown to trigger _RmvTime(task3) & exit
    a.label("idle");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown));
    a.pea_a5(-240);
    a.moveL_imm_to_sp(1);
    a.clrL_to_sp();
    a.trap(0xA860);                        // _WaitNextEvent
    a.tstW_from_sp();
    a.beq("idle");

    // Cancel task 3 early and read remaining tmCount into D5!
    a.lea_a5(-480, 0);
    a.trap(0xA059);                        // _RmvTime
    a.emit16(0x2A28); a.emit16(0x000A);    // MOVE.L 10(A0), D5 (remaining ms!)
    a.trap(0xA9F4);                        // _ExitToShell

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TimeMgrTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];

    // Run 12 frames (~200 ms): task1 fires once (~30ms), task2 fires 4x (~80-120ms), task3 still pending (~300ms left)
    for (int f = 0; f < 12 && !cpu.halted; ++f) tb.tickFrame(20000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(mem.read16(a5 - 320), 1u);                        // one-shot fired exactly once
    EXPECT_EQ(mem.read32(a5 - 328), (a5 - 400) & 0x00FFFFFFu);  // A1 == &task1!
    EXPECT_EQ(mem.read16(a5 - 400 + 4) & 0x8000u, 0u);          // task1 active bit cleared!
    EXPECT_EQ(mem.read16(a5 - 322), 4u);                        // periodic InsXTime fired 4x!
    EXPECT_NE(mem.read16(a5 - 480 + 4) & 0x8000u, 0u);          // task3 still active before RmvTime!

    // Trigger _RmvTime on task 3 and exit
    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(mem.read16(a5 - 480 + 4) & 0x8000u, 0u);          // task3 active bit cleared by RmvTime!
    EXPECT_GT(static_cast<int32_t>(cpu.d[5]), 150);             // remaining ms > 150
    EXPECT_LT(static_cast<int32_t>(cpu.d[5]), 450);             // remaining ms < 450
}

TEST(ToolboxAppsTest, AlertsRenderSystemIconsAndInteractiveStdFileDialog) {
    // Verifies:
    // 1. _StopAlert (0xA986), _NoteAlert (0xA987), _CautionAlert (0xA988) load ICON 0/1/2 from
    //    Built-in System Resource File (refNum=1) and render distinct authentic icons!
    // 2. Interactive Standard File (_Pack3, StdFileMode::Interactive):
    //    - StandardPutFile (sel=5): backspace + type custom filename "MyNotes" + Return -> sfGood=1!
    //    - StandardGetFile (sel=6): navigate Up -> open Preferences -> select "MyNotes" + Return -> sfGood=1!
    //    - SFPutFile (sel=1): Esc (Cancel) -> good=0!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    tb.setStdFileMode(Toolbox::StdFileMode::Interactive);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.clrL_to_sp(); a.trap(0xA97B); // _InitDialogs(nil)

    // 1. StopAlert (ICON 0) -> dismiss via Return -> D1 = hitItem (1)
    a.pea_pc("str_p0"); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.trap(0xA98B); // _ParamText
    a.clrW_to_sp(); a.moveW_imm_to_sp(128); a.clrL_to_sp(); a.trap(0xA986); // _StopAlert
    a.moveW_from_sp(1);

    // 2. CautionAlert (ICON 2) -> dismiss via Return -> D2 = hitItem (1)
    a.clrW_to_sp(); a.moveW_imm_to_sp(129); a.clrL_to_sp(); a.trap(0xA988); // _CautionAlert
    a.moveW_from_sp(2);

    // 3. StandardPutFile (sel=5) with defaultName "Old" -> reply at -360(A5)
    a.pea_pc("str_prompt");
    a.pea_pc("str_def");
    a.pea_a5(-360);
    a.moveW_imm_to_sp(5);
    a.trap(0xA9EA); // _Pack3 StandardPutFile

    // Create the chosen file in VFS using reply.sfFile (parID at -352(A5), name at -348(A5))
    a.lea_a5(-500, 0);
    a.lea_a5(-348, 1);
    a.emit16(0x2149); a.emit16(18); // ioNamePtr = &reply.sfFile.name
    a.emit16(0x316D); a.emit16(static_cast<uint16_t>(-354)); a.emit16(22); // ioVRefNum
    a.emit16(0x216D); a.emit16(static_cast<uint16_t>(-352)); a.emit16(48); // ioDirID
    a.trap(0xA208); // _HCreate

    // 4. StandardGetFile (sel=6) -> reply at -460(A5)
    a.clrL_to_sp();               // fileFilter
    a.moveW_imm_to_sp(-1);        // numTypes = -1 (all files)
    a.clrL_to_sp();               // typeList
    a.pea_a5(-460);               // reply
    a.moveW_imm_to_sp(6);
    a.trap(0xA9EA); // _Pack3 StandardGetFile

    // 5. SFPutFile (sel=1) cancelled via Esc -> reply at -580(A5)
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_pc("str_def"); a.clrL_to_sp();
    a.pea_a5(-580);
    a.moveW_imm_to_sp(1);
    a.trap(0xA9EA); // _Pack3 SFPutFile
    a.trap(0xA9F4); // _ExitToShell

    a.label("str_p0");     a.emitPString("Disk check");
    a.label("str_prompt"); a.emitPString("Save As:");
    a.label("str_def");    a.emitPString("Old");

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("AlertStdFileTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5];

    // Enter StopAlert and inspect rendered 32x32 ICON 0 pixels at alert box top-left (+16,+16)!
    tb.tickFrame(20000);
    auto sampleIconRegion = [&]() {
        int sw = static_cast<int>(mem.screenWidth());
        int sh = static_cast<int>(mem.screenHeight());
        int al = std::max<int>(16, (sw - 320) / 2);
        int at = std::max<int>(36, (sh - 116) / 3);
        std::vector<uint8_t> bits;
        for (int y = at + 16; y < at + 48; ++y) {
            for (int x = al + 16; x < al + 48; ++x) {
                bits.push_back(qd.getPixelGlobal(x, y) ? 1u : 0u);
            }
        }
        return bits;
    };
    auto stopBits = sampleIconRegion();
    int stopBlack = 0;
    for (uint8_t b : stopBits) stopBlack += b;
    EXPECT_GT(stopBlack, 100);
    // Dismiss StopAlert via Return
    tb.postKeyDown('\r', 0x24, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[1] & 0xFFFFu, 1u);

    // CautionAlert renders ICON 2 — must be non-empty and visually distinct from StopAlert ICON 0!
    auto cautionBits = sampleIconRegion();
    int cautionBlack = 0;
    for (uint8_t b : cautionBits) cautionBlack += b;
    EXPECT_GT(cautionBlack, 80);
    EXPECT_NE(stopBits, cautionBits);
    tb.postKeyDown('\r', 0x24, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(cpu.d[2] & 0xFFFFu, 1u);

    // Interactive StandardPutFile: erase "Old" (3 backspaces), type "MyNotes", press Return!
    for (int i = 0; i < 3; ++i) tb.postKeyDown(0x08, 0x33, 0);
    for (char ch : std::string("MyNotes")) tb.postKeyDown(static_cast<uint8_t>(ch), 0, 0);
    tb.postKeyDown('\r', 0x24, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(mem.read8(a5 - 360 + 0), 1u);                        // sfGood == true
    EXPECT_EQ(mem.readPString(a5 - 360 + 12), "MyNotes");

    // Interactive StandardGetFile: starts in Preferences showing "MyNotes" -> press Return to open!
    tb.tickFrame(20000);
    tb.postKeyDown('\r', 0x24, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(mem.read8(a5 - 460 + 0), 1u);                        // sfGood == true
    EXPECT_EQ(mem.readPString(a5 - 460 + 12), "MyNotes");

    // Interactive SFPutFile: press Esc to Cancel -> good == 0!
    tb.tickFrame(20000);
    tb.postKeyDown(0x1B, 0x35, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(mem.read8(a5 - 580 + 0), 0u);                        // cancelled => good == false!
}

TEST(ToolboxAppsTest, DragWindowLiveDottedXorOutlineAndBoundsClamp) {
    // Verifies _DragWindow (0xA925) renders an authentic Mac OS 7.5.5 dotted gray XOR drop outline
    // live on every drag frame, erases it bit-for-bit cleanly on release, moves the window
    // (updating contRgn/strucRgn/portBits), and clamps above the menu bar!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    // Window at (60, 60)-(260, 200) (200x140, title bar at y=41..60)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(60); a.moveW_imm_to_sp(60);
    a.moveW_imm_to_sp(260); a.moveW_imm_to_sp(200);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_w");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); // _NewWindow
    a.moveL_from_sp(7); // D7 = winPtr
    a.moveL_d_a5(7, -220);

    // Drag bounds rect at -300(A5): full screen below menu bar (left=0, top=20, right=512, bottom=342)
    a.pea_a5(-300);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(20);
    a.moveW_imm_to_sp(512); a.moveW_imm_to_sp(342);
    a.trap(0xA8A7);

    auto emitDrag = [&](const char* lbl) {
        a.label(lbl);
        a.clrW_to_sp();
        a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
        a.pea_a5(-240);
        a.trap(0xA970);
        a.tstW_from_sp();
        a.beq(lbl);
        a.moveL_a5_to_sp(-220); // win
        a.moveL_a5_to_sp(-230); // event.where (startPt)
        a.pea_a5(-300);         // &boundsRect
        a.trap(0xA925);         // _DragWindow
    };

    emitDrag("drag1"); // Drag out then back to start -> XOR outline drawn & cleanly erased!
    emitDrag("drag2"); // Drag (+90, +60) -> moves window to (150, 120)-(350, 260)!
    emitDrag("drag3"); // Drag up into menu bar -> clamped to minTop = 20 + 19 = 39!
    a.trap(0xA9F4);    // _ExitToShell
    a.label("str_w"); a.emitPString("DragTest");

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("DragWindowTest", rf, err)) << err;
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);
    uint32_t winPtr = cpu.d[7] & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);

    // Drag 1: verify live XOR dotted outline appears during drag and restores bit-for-bit on no-op drop!
    std::vector<uint8_t> fbBefore(mem.framebuffer(), mem.framebuffer() + mem.screenRowBytes() * mem.screenHeight());
    tb.postMouseDown(120, 50, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(200, 100, true);
    tb.tickFrame(20000);
    std::vector<uint8_t> fbAt200(mem.framebuffer(), mem.framebuffer() + mem.screenRowBytes() * mem.screenHeight());
    EXPECT_NE(std::memcmp(fbBefore.data(), fbAt200.data(), fbBefore.size()), 0); // XOR outline drawn!
    tb.postMouseMove(240, 130, true);
    tb.tickFrame(20000);
    EXPECT_NE(std::memcmp(fbAt200.data(), mem.framebuffer(), fbBefore.size()), 0); // XOR outline moved!
    tb.postMouseMove(120, 50, true);
    tb.tickFrame(20000);
    tb.postMouseUp(120, 50, 0);
    tb.tickFrame(20000);
    EXPECT_EQ(std::memcmp(fbBefore.data(), mem.framebuffer(), fbBefore.size()), 0); // XOR outline cleanly erased!

    // Drag 2: move by (+90, +60) from (120, 50) -> (210, 110)
    tb.postMouseDown(120, 50, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(210, 110, true);
    tb.tickFrame(20000);
    tb.postMouseUp(210, 110, 0);
    tb.tickFrame(20000);
    MacRect cont2 = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    EXPECT_EQ(cont2.left, 150);
    EXPECT_EQ(cont2.top, 120);
    EXPECT_EQ(cont2.right, 350);
    EXPECT_EQ(cont2.bottom, 260);

    // Drag 3: attempt to drag above menu bar (y=5) -> content top clamped at 20 + 19 = 39!
    tb.postMouseDown(210, 110, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(210, 5, true);
    tb.tickFrame(20000);
    tb.postMouseUp(210, 5, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    MacRect cont3 = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    EXPECT_EQ(cont3.top, 39);
}

TEST(ToolboxAppsTest, MacWeb68kAutoRefreshAndTextSelectionCopy) {
    // Verifies:
    // 1. MacWeb (68k) auto-refreshes automatically when WebEngine finishes an async HTTP fetch
    //    (via WebEngine::poll() -> Toolbox::tickFrame() -> updateEvt / _WebPoll) or updates page state,
    //    WITHOUT requiring any user click or keystroke!
    // 2. Click-and-drag text selection, Cmd+A Select All, and Cmd+C Copy to host clipboard & 68k scrap!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    std::string hostClip;
    tb.onSetClipboard = [&](const std::string& s) { hostClip = s; };
    tb.onGetClipboard = [&]() { return hostClip; };
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    for (int f = 0; f < 4; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    auto captureScreen = [&]() -> std::vector<uint8_t> {
        if (qd.colorMode()) {
            const uint8_t* cfb = qd.colorFramebuffer();
            size_t sz = static_cast<size_t>(mem.screenWidth()) * static_cast<size_t>(mem.screenHeight()) * 3u;
            return std::vector<uint8_t>(cfb, cfb + sz);
        }
        size_t sz = static_cast<size_t>(mem.screenRowBytes()) * static_cast<size_t>(mem.screenHeight());
        return std::vector<uint8_t>(mem.framebuffer(), mem.framebuffer() + sz);
    };

    // 1A. Direct page load auto-refresh (no user click/keystroke!)
    std::vector<uint8_t> fbBeforeLoad = captureScreen();
    tb.webEngine().loadHtml(
        "about:autorefresh",
        "<html><body style='margin:0;background:#000;color:#fff;font-size:18px'>"
        "<div style='padding:24px;background:#000;color:#fff'>AUTO_REFRESH_DIRECT_LOAD_OK</div>"
        "</body></html>",
        false);
    bool repaintedDirect = false;
    for (int f = 0; f < 4; ++f) {
        desktop.tick();
        if (captureScreen() != fbBeforeLoad) {
            repaintedDirect = true;
            break;
        }
    }
    EXPECT_TRUE(repaintedDirect);
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:autorefresh");

#if !defined(_WIN32)
    // 1B. Real async background HTTP fetch -> WebEngine::poll() == true -> automatic 68k MacWeb repaint!
    int srvFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (srvFd >= 0) {
        int reuse = 1;
        ::setsockopt(srvFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        socklen_t addrLen = sizeof(addr);
        if (::bind(srvFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 &&
            ::listen(srvFd, 2) == 0 &&
            ::getsockname(srvFd, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0) {
            uint16_t port = ntohs(addr.sin_port);
            std::thread srvThread([srvFd]() {
                timeval tv{};
                tv.tv_sec = 2;
                ::setsockopt(srvFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                int cli = ::accept(srvFd, nullptr, nullptr);
                if (cli >= 0) {
                    char reqBuf[512];
                    (void)::recv(cli, reqBuf, sizeof(reqBuf), 0);
                    // Brief delay so MacWeb (68k) renders the "Connecting..." loading state first!
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                    static const char kResp[] =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: text/html; charset=utf-8\r\n"
                        "Connection: close\r\n\r\n"
                        "<html><body style='margin:0;background:#fff;color:#000'>"
                        "<div style='height:120px;background:#000;color:#fff;font-size:20px'>"
                        "ASYNC_HTTP_AUTO_REFRESH_LIVE_OK</div></body></html>";
                    (void)::send(cli, kResp, std::strlen(kResp), 0);
                    ::close(cli);
                }
                ::close(srvFd);
            });

            std::string localUrl = "http://127.0.0.1:" + std::to_string(port) + "/live";
            tb.webEngine().navigate(localUrl);
            desktop.tick(); // Renders loading state
            std::vector<uint8_t> fbWhileLoading = captureScreen();

            bool repaintedAsync = false;
            for (int f = 0; f < 40; ++f) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                desktop.tick(); // NO user clicks or keystrokes!
                if (!tb.webEngine().isLoading() &&
                    tb.webEngine().pageHtml().find("ASYNC_HTTP_AUTO_REFRESH_LIVE_OK") != std::string::npos) {
                    // Give one extra frame if needed for updateEvt -> redraw
                    desktop.tick();
                    if (captureScreen() != fbWhileLoading) {
                        repaintedAsync = true;
                        break;
                    }
                }
            }
            srvThread.join();
            EXPECT_NE(tb.webEngine().pageHtml().find("ASYNC_HTTP_AUTO_REFRESH_LIVE_OK"), std::string::npos);
            EXPECT_TRUE(repaintedAsync);
        } else {
            ::close(srvFd);
        }
    }
#endif

    // 2. Test click-and-drag text selection + Cmd+A + Cmd+C copy to host clipboard!
    tb.webEngine().loadHtml(
        "about:seltest",
        "<html><body style='margin:10px;font-size:16px;color:#000;background:#fff'>"
        "<p>Hello Classic Macintosh World</p>"
        "</body></html>",
        false);
    // Auto-refresh renders the new page with zero fake clicks/moves
    for (int f = 0; f < 3; ++f) desktop.tick();

    uint32_t winPtr = mem.read32(lm::WindowList) & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);

    // Drag across the first paragraph line inside viewport (viewport starts at cont.left+2, cont.top+43)
    int sx = cont.left + 12;
    int sy = cont.top + 43 + 18;
    int ex = cont.left + 220;
    desktop.onMouseDown(sx, sy, false, false, false);
    desktop.tick();
    desktop.onMouseMove(ex, sy, true);
    desktop.tick();
    desktop.onMouseUp(ex, sy);
    desktop.tick();
    EXPECT_TRUE(tb.webEngine().hasTextSelection());
    EXPECT_FALSE(tb.webEngine().selectedText().empty());

    // Cmd+A selects all page text, Cmd+C copies it to host clipboard + 68k scrap!
    desktop.onKeyDown('a', 0, false, true);
    desktop.tick();
    EXPECT_NE(tb.webEngine().selectedText().find("Hello Classic Macintosh World"), std::string::npos);
    desktop.onKeyDown('c', 8, false, true);
    desktop.tick();
    EXPECT_NE(hostClip.find("Hello Classic Macintosh World"), std::string::npos);

    // Exit cleanly
    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, TextEditClickDragSelectionDoubleClickAndClipboard) {
    // Verifies live 68k TextEdit (_TENew, _TESetText, _TEActivate, _TEClick live drag & double-click
    // word select, _TESetSelect, _TECopy, _TECut, _TEPaste, _TEKey, _TEUpdate) with soft-blue color highlight!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);
    std::string hostClip;
    tb.onSetClipboard = [&](const std::string& s) { hostClip = s; };
    tb.onGetClipboard = [&]() { return hostClip; };

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA9CC);               // _TEInit

    // Window at (40, 40)-(360, 200)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(360); a.moveW_imm_to_sp(200);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -220);
    a.moveL_d_to_sp(0); a.trap(0xA873); // _SetPort

    // TENew(destRect=(10,10,300,140), viewRect=(10,10,300,140))
    a.pea_a5(-256);
    a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(10);
    a.moveW_imm_to_sp(300); a.moveW_imm_to_sp(140);
    a.trap(0xA8A7);
    a.clrL_to_sp();
    a.pea_a5(-256);
    a.pea_a5(-256);
    a.trap(0xA9D2); // _TENew
    a.moveL_from_sp(7); // D7 = hTE
    a.moveL_d_a5(7, -280);

    // TESetText("Hello Classic Mac", 17, hTE)
    a.pea_pc("txt_initial");
    a.moveL_imm_to_sp(17);
    a.moveL_a5_to_sp(-280);
    a.trap(0xA9CF); // _TESetText
    a.moveL_a5_to_sp(-280);
    a.trap(0xA9D8); // _TEActivate

    // Wait for click 1 -> _TEClick (drag-select "Hello") -> _TECopy!
    auto emitTEClick = [&](const char* lbl) {
        a.label(lbl);
        a.clrW_to_sp();
        a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
        a.pea_a5(-240);
        a.trap(0xA970);
        a.tstW_from_sp();
        a.beq(lbl);
        a.pea_a5(-230);
        a.trap(0xA871); // _GlobalToLocal
        a.moveL_a5_to_sp(-230); // pt (local)
        a.moveW_imm_to_sp(0x0000); // fExtend = false
        a.moveL_a5_to_sp(-280); // hTE
        a.trap(0xA9D4); // _TEClick
    };

    emitTEClick("click1"); // drag across "Hello"
    a.moveL_a5_to_sp(-280); a.trap(0xA9D5); // _TECopy

    // Wait for double-click (click2 + click3) on "Classic" -> _TECut!
    emitTEClick("click2");
    emitTEClick("click3");
    a.moveL_a5_to_sp(-280); a.trap(0xA9D6); // _TECut

    // SetSelect(0, 0) + TEPaste + TEKey(' ') + TEKey('!') -> puts "Classic !" at start!
    a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(0); a.moveL_a5_to_sp(-280); a.trap(0xA9D1); // _TESetSelect
    a.moveL_a5_to_sp(-280); a.trap(0xA9DB); // _TEPaste
    a.moveW_imm_to_sp(' '); a.moveL_a5_to_sp(-280); a.trap(0xA9DC); // _TEKey(' ')
    a.trap(0xA9F4); // _ExitToShell

    a.label("str_win"); a.emitPString("TextEdit");
    a.label("txt_initial"); a.emitBytes("Hello Classic Mac", 17); a.align2();

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TETest", rf, err)) << err;
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);
    uint32_t hTE = cpu.d[7] & 0x00FFFFFFu;
    ASSERT_NE(hTE, 0u);

    // 1. Drag-select "Hello" (window origin (40,40), destRect.left=10 -> global x=50..50+w("Hello"), y=56)
    int wHello = BitmapFonts::stringWidth(FONT_CHICAGO, "Hello");
    tb.postMouseDown(50, 56, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(50 + wHello, 56, true);
    tb.tickFrame(20000);
    tb.postMouseUp(50 + wHello, 56, 0);
    tb.tickFrame(20000);
    uint32_t te = mem.derefHandle(hTE);
    EXPECT_EQ(mem.read16(te + 32), 0u);
    EXPECT_EQ(mem.read16(te + 34), 5u);
    EXPECT_EQ(hostClip, "Hello");

    // Verify soft blue Mac OS 7.5.5 selection highlight color {176, 210, 255} was rendered in colorFB!
    const uint8_t* cfb = qd.colorFramebuffer();
    int blueHighlightPx = 0;
    int sw = qd.screenWidth();
    for (int y = 50; y < 64; ++y) {
        for (int x = 50; x < 50 + wHello; ++x) {
            size_t idx = static_cast<size_t>((y * sw + x) * 3);
            if (cfb[idx] == 176 && cfb[idx + 1] == 210 && cfb[idx + 2] == 255) ++blueHighlightPx;
        }
    }
    EXPECT_GT(blueHighlightPx, 40);

    // 2. Double-click on "Classic" (starts after "Hello ") -> selects "Classic", _TECut puts it in hostClip!
    int xClassic = 50 + BitmapFonts::stringWidth(FONT_CHICAGO, "Hello Cla");
    tb.postMouseDown(xClassic, 56, 0);
    tb.tickFrame(20000);
    tb.postMouseUp(xClassic, 56, 0);
    tb.tickFrame(20000);
    tb.postMouseDown(xClassic, 56, 0);
    tb.tickFrame(20000);
    tb.postMouseUp(xClassic, 56, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(hostClip, "Classic");

    // Verify final text in hText (+62) == "Classic Hello  Mac"!
    te = mem.derefHandle(hTE);
    uint16_t finalLen = mem.read16(te + 60);
    uint32_t txtH = mem.read32(te + 62);
    ASSERT_NE(txtH, 0u);
    std::string finalStr(finalLen, '\0');
    mem.readBytes(mem.derefHandle(txtH), finalStr.data(), finalLen);
    EXPECT_EQ(finalStr, "Classic Hello  Mac");
}

} // namespace
} // namespace mac
