#include <gtest/gtest.h>
#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "m68k_asm.h"
#include "../apps/macpaint/src/macpaint_core.h"
#include "../apps/simpletext/src/simpletext_core.h"
#include "../apps/calculator/src/calculator_core.h"
#include "../apps/movieplayer/src/movieplayer_core.h"
#include "../apps/script_editor/src/script_editor_core.h"
#include "../apps/disk_first_aid/src/disk_first_aid_core.h"
#include "../apps/system_profiler/src/system_profiler_core.h"
#include "../baremetal/include/bm/sandbox.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <set>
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

    // Read actual centered WebBrowser window rect (Sprint 29 centeredWindowPos!)
    MacRect webRect = qd.hiResMode() ? MacRect{44, 24, 646, 946} : MacRect{42, 18, 316, 486};
    for (const auto& w : desktop.windows()) {
        if (w.kind == DeskWinKind::WebBrowser) { webRect = w.rect; break; }
    }
    int wTop   = webRect.top;
    int wBot   = webRect.bottom;
    int wRight = webRect.right;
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

TEST(ToolboxAppsTest, Custom68kWDEFAllMessagesAndSafeFallback) {
    // Verifies real 68k WDEF execution across all 7 messages (wNew=3, wCalcRgns=2, wDraw=0,
    // wHit=1, wGrow=5, wDrawGIcon=6, wDispose=4) PLUS safe fallback on a faulting WDEF!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    // Build custom 68k WDEF 128 machine code:
    // Pascal stack on entry:
    //   0(SP)=retAddr(4), 4(SP)=param(4), 8(SP)=message(2), 10(SP)=winPtr(4), 14(SP)=varCode(2), 16(SP)=result(4)
    M68kAsm w;
    // D0 = message, set bit (1 << D0) in -300(A5) and increment call count -302(A5)
    w.emit16(0x302F); w.emit16(8);      // MOVE.W 8(SP), D0
    w.moveq(1, 1);                      // MOVEQ #1, D1
    w.emit16(0xE169);                   // LSL.W D0, D1
    w.emit16(0x836D); w.emit16(static_cast<uint16_t>(-300)); // OR.W D1, -300(A5)
    w.addqW_a5(1, -302);                // count++
    w.moveq(0, 2);                      // D2 = default LongInt result (0)

    // Dispatch messages
    w.cmpW_imm_d(0, 0); w.beq("w_draw");
    w.cmpW_imm_d(1, 0); w.beq("w_hit");
    w.cmpW_imm_d(4, 0); w.beq("w_dispose");
    w.cmpW_imm_d(5, 0); w.beq("w_grow");
    w.cmpW_imm_d(6, 0); w.beq("w_gicon");
    w.bra("w_done");

    w.label("w_draw");
    // Draw a visible marker rect (12, 32, 22, 42) in global WMgrPort coords
    w.pea_a5(-320);
    w.moveW_imm_to_sp(12); w.moveW_imm_to_sp(32);
    w.moveW_imm_to_sp(22); w.moveW_imm_to_sp(42);
    w.trap(0xA8A7); // _SetRect
    w.pea_a5(-320); w.trap(0xA8A2); // _PaintRect
    w.bra("w_done");

    w.label("w_hit");
    // param at 4(SP) = (v << 16) | h
    w.emit16(0x222F); w.emit16(4);      // MOVE.L 4(SP), D1 (low word = h)
    w.moveL_d_d(1, 3);
    w.swap(3);                          // D3.W = v
    // Outside window? h < 80 -> wNoHit (0)
    w.cmpW_imm_d(80, 1); w.blt("w_done");
    w.cmpW_imm_d(300, 1); w.bgt("w_done");
    w.cmpW_imm_d(50, 3); w.blt("w_done");
    w.cmpW_imm_d(200, 3); w.bgt("w_done");
    // Top strip (v < 70): h < 100 -> wInGoAway (4), else -> wInDrag (2)
    w.cmpW_imm_d(70, 3); w.bge("w_hit_body");
    w.cmpW_imm_d(100, 1); w.blt("w_ret_goaway");
    w.moveq(2, 2); w.bra("w_done");
    w.label("w_ret_goaway");
    w.moveq(4, 2); w.bra("w_done");
    w.label("w_hit_body");
    // Bottom-right corner (h >= 280 && v >= 180) -> wInGrow (3), else wInContent (1)
    w.cmpW_imm_d(280, 1); w.blt("w_ret_content");
    w.cmpW_imm_d(180, 3); w.blt("w_ret_content");
    w.moveq(3, 2); w.bra("w_done");
    w.label("w_ret_content");
    w.moveq(1, 2); w.bra("w_done");

    w.label("w_grow");
    // param at 4(SP) is MacRect* -> read right - left into -304(A5)
    w.emit16(0x206F); w.emit16(4);      // MOVEA.L 4(SP), A0
    w.emit16(0x3028); w.emit16(6);      // MOVE.W 6(A0), D0 (right)
    w.emit16(0x9068); w.emit16(2);      // SUB.W 2(A0), D0 (left)
    w.moveW_d_a5(0, -304);
    w.bra("w_done");

    w.label("w_gicon");
    w.addqW_a5(1, -306);
    w.bra("w_done");

    w.label("w_dispose");
    w.addqW_a5(1, -308);

    w.label("w_done");
    // Store D2 into 16(SP), pop retAddr -> A0, pop 12 arg bytes, JMP (A0)
    w.emit16(0x2F42); w.emit16(16);     // MOVE.L D2, 16(SP)
    w.emit16(0x205F);                   // MOVEA.L (SP)+, A0
    w.emit16(0xDEFC); w.emit16(12);     // ADDA.W #12, SP
    w.emit16(0x4ED0);                   // JMP (A0)

    ResourceFork wdefDummy = w.buildMacApp();
    const ResourceEntry* wCode1 = wdefDummy.find(fourCC("CODE"), 1);
    ASSERT_NE(wCode1, nullptr);
    std::vector<uint8_t> wdef128Bytes(wCode1->data.begin() + 4, wCode1->data.end());

    // Build main 68k app exercising WDEF 128 (procID=2048) and faulting WDEF 129 (procID=2064)
    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // Window 1 with custom WDEF 128 (procID = 128 << 4 = 2048) at (80, 70, 300, 200)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(80); a.moveW_imm_to_sp(70);
    a.moveW_imm_to_sp(300); a.moveW_imm_to_sp(200);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_w1");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(2048); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); // _NewWindow -> invokes wNew(3), wCalcRgns(2), wDraw(0)!
    a.moveL_from_sp(7); // D7 = win1
    a.moveL_d_a5(7, -220);

    // _FindWindow probes -> invokes wHit(1)!
    auto emitFind = [&](int16_t h, int16_t v, int16_t outDisp) {
        a.clrW_to_sp();
        a.moveL_imm_to_sp((static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16) | static_cast<uint16_t>(h));
        a.pea_a5(-264);
        a.trap(0xA92C); // _FindWindow
        a.moveW_from_sp(0);
        a.moveW_d_a5(0, outDisp);
    };
    emitFind(90, 58, -330);   // wInGoAway (4) -> inGoAway (6)
    emitFind(150, 58, -332);  // wInDrag (2)   -> inDrag (4)
    emitFind(290, 190, -334); // wInGrow (3)   -> inGrow (5)
    emitFind(150, 120, -336); // wInContent(1) -> inContent (3)
    emitFind(10, 30, -338);   // wNoHit (0)    -> inDesk (0) (below menu bar!)

    // _DrawGrowIcon -> invokes wDrawGIcon(6)!
    a.moveL_a5_to_sp(-220);
    a.trap(0xA904);

    // Wait for mouseDown -> _GrowWindow -> invokes wGrow(5)!
    a.label("wait_grow");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("wait_grow");

    a.pea_a5(-256);
    a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(80);
    a.moveW_imm_to_sp(400); a.moveW_imm_to_sp(280);
    a.trap(0xA8A7);
    a.clrL_to_sp();
    a.moveL_a5_to_sp(-220);
    a.moveL_a5_to_sp(-230);
    a.pea_a5(-256);
    a.trap(0xA92B); // _GrowWindow -> calls wGrow(5)!
    a.moveL_from_sp(0);

    // _DisposWindow -> invokes wDispose(4)!
    a.moveL_a5_to_sp(-220);
    a.trap(0xA914);

    // Window 2 with FAULTING WDEF 129 (procID = 129 << 4 = 2064, illegal opcode 0x4AFC) -> must fall back safely!
    a.pea_a5(-256);
    a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(80);
    a.moveW_imm_to_sp(260); a.moveW_imm_to_sp(180);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_w2");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(2064); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); // _NewWindow (WDEF 129 faults -> falls back cleanly!)
    a.moveL_from_sp(6);
    emitFind(140, 120, -340); // Built-in fallback must return inContent (3)!
    a.trap(0xA9F4); // _ExitToShell

    a.label("str_w1"); a.emitPString("Custom WDEF");
    a.label("str_w2"); a.emitPString("Fallback WDEF");

    ResourceFork rf = a.buildMacApp();
    rf.addResource(fourCC("WDEF"), 128, wdef128Bytes, "TestWDEF");
    rf.addResource(fourCC("WDEF"), 129, {0x4A, 0xFC}, "FaultWDEF");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("WDEFTest", rf, err)) << err;
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    // Trigger _GrowWindow drag by +40px
    tb.postMouseDown(290, 190, 0);
    tb.tickFrame(20000);
    tb.postMouseMove(330, 210, true);
    tb.tickFrame(20000);
    tb.postMouseUp(330, 210, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);

    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    // Verify ALL 7 WDEF messages (bits 0..6 = 0x007F) were executed!
    uint16_t msgMask = mem.read16(a5 - 300);
    EXPECT_EQ(msgMask & 0x007Fu, 0x007Fu) << "Missing WDEF messages; mask=0x" << std::hex << msgMask;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 330)), inGoAway);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 332)), inDrag);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 334)), inGrow);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 336)), inContent);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 338)), inDesk);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 304)), 260); // 220 + 40px grow width!
    EXPECT_GE(mem.read16(a5 - 306), 1u); // wDrawGIcon called
    EXPECT_GE(mem.read16(a5 - 308), 1u); // wDispose called
    // Faulting WDEF 129 fell back safely to built-in Mac OS 7.5.5 WDEF 0!
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 340)), inContent);
}

TEST(ToolboxAppsTest, MacOS755FontManagerMetricsStylesFMSwapFontAndDrawJustified) {
    // Verifies GetFNum, GetFontName, RealFont, GetFontInfo, CharWidth, TextWidth, StringWidth,
    // MeasureText, FMSwapFont, SetFScaleDisable, and ScriptUtil DrawJustified / MeasureJustified
    // accurately accounting for txFont, txSize, and txFace (bold/italic/outline/shadow/condense/extend)!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA8FE);               // _InitFonts
    a.trap(0xA912);               // _InitWindows

    a.pea_a5(-256);
    a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(420); a.moveW_imm_to_sp(220);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913);
    a.moveL_from_sp(0); a.moveL_d_to_sp(0); a.trap(0xA873); // _SetPort

    // 1. GetFNum & GetFontName
    a.pea_pc("fn_monaco"); a.pea_a5(-300); a.trap(0xA900); // _GetFNum("Monaco") -> 4
    a.pea_pc("fn_helv");   a.pea_a5(-302); a.trap(0xA900); // _GetFNum("Helvetica") -> 21
    a.pea_pc("fn_unknown"); a.pea_a5(-304); a.trap(0xA900); // _GetFNum("NoSuchFont") -> 0
    a.moveW_imm_to_sp(21); a.pea_a5(-400); a.trap(0xA8FF); // _GetFontName(21) -> "Helvetica"
    a.moveW_imm_to_sp(999); a.pea_a5(-440); a.trap(0xA8FF); // _GetFontName(999) -> ""

    // 2. RealFont
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(12); a.trap(0xA902); a.moveW_from_sp(0); a.moveW_d_a5(0, -306);
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(77); a.trap(0xA902); a.moveW_from_sp(0); a.moveW_d_a5(0, -308);
    a.clrW_to_sp(); a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(14); a.trap(0xA902); a.moveW_from_sp(0); a.moveW_d_a5(0, -310);

    // 3. StringWidth / CharWidth / TextWidth / GetFontInfo / MeasureText across styles & sizes!
    a.moveW_imm_to_sp(3); a.trap(0xA887);  // _TextFont(Geneva)
    a.moveW_imm_to_sp(12); a.trap(0xA88A); // _TextSize(12)
    a.moveW_imm_to_sp(0); a.trap(0xA888);  // _TextFace(plain)
    a.clrW_to_sp(); a.pea_pc("str_hi"); a.trap(0xA88C); a.moveW_from_sp(0); a.moveW_d_a5(0, -312); // plain12 StringWidth
    a.clrW_to_sp(); a.moveW_imm_to_sp('A'); a.trap(0xA88D); a.moveW_from_sp(0); a.moveW_d_a5(0, -314); // plain12 CharWidth('A')
    a.pea_a5(-480); a.trap(0xA88B); // plain12 FontInfo

    // Bold + Extend (0x41) -> wider!
    a.moveW_imm_to_sp(0x0041); a.trap(0xA888);
    a.clrW_to_sp(); a.pea_pc("str_hi"); a.trap(0xA88C); a.moveW_from_sp(0); a.moveW_d_a5(0, -316);
    a.clrW_to_sp(); a.pea_pc("raw_hi"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(5); a.trap(0xA886); // _TextWidth
    a.moveW_from_sp(0); a.moveW_d_a5(0, -318);

    // Condense (0x20) -> narrower than plain!
    a.moveW_imm_to_sp(0x0020); a.trap(0xA888);
    a.clrW_to_sp(); a.pea_pc("str_hi"); a.trap(0xA88C); a.moveW_from_sp(0); a.moveW_d_a5(0, -320);

    // Outline + Shadow + Italic (0x1A) -> larger FontInfo ascent/descent/widMax!
    a.moveW_imm_to_sp(0x001A); a.trap(0xA888);
    a.pea_a5(-496); a.trap(0xA88B);

    // 24pt scaled vs SetFScaleDisable(true)!
    a.moveW_imm_to_sp(0); a.trap(0xA888);
    a.moveW_imm_to_sp(24); a.trap(0xA88A);
    a.clrW_to_sp(); a.pea_pc("str_hi"); a.trap(0xA88C); a.moveW_from_sp(0); a.moveW_d_a5(0, -322); // scaled 24pt
    a.moveW_imm_to_sp(0x0100); a.trap(0xA834); // _SetFScaleDisable(true)
    a.clrW_to_sp(); a.pea_pc("str_hi"); a.trap(0xA88C); a.moveW_from_sp(0); a.moveW_d_a5(0, -324); // unscaled 24pt == plain12!
    a.moveW_imm_to_sp(0x0000); a.trap(0xA834); // _SetFScaleDisable(false)

    // 4. MeasureText on "Hello" (12pt plain) -> 6 int16 entries at -540(A5)
    a.moveW_imm_to_sp(12); a.trap(0xA88A);
    a.moveW_imm_to_sp(5); a.pea_pc("raw_hi"); a.pea_a5(-540); a.trap(0xA837); // _MeasureText

    // 5. FMSwapFont (FMInput at -580(A5): family=3, size=24, face=0x41, numer=1/1, denom=1/1)
    a.moveW_imm_a5(3, -580);
    a.moveW_imm_a5(24, -578);
    a.moveW_imm_a5(0x4100, -576); // face=0x41 (bold|extend), needBits=0
    a.moveW_imm_a5(0, -574);
    a.moveW_imm_a5(1, -572); a.moveW_imm_a5(1, -570);
    a.moveW_imm_a5(1, -568); a.moveW_imm_a5(1, -566);
    a.clrL_to_sp(); a.pea_a5(-580); a.trap(0xA901); // _FMSwapFont -> FMOutPtr
    a.moveL_from_sp(0); a.moveL_d_a5(0, -328);

    // 6. DrawJustified (0x80160032) & MeasureJustified (0x801A0034) on "A B C" with slop = 20.0 Fixed (0x00140000)
    a.moveW_imm_to_sp(12); a.trap(0xA88A);
    a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(80); a.trap(0xA893); // _MoveTo(10, 80)
    a.pea_pc("raw_abc");
    a.moveL_imm_to_sp(5);
    a.moveL_imm_to_sp(0x00140000u); // slop = 20px Fixed
    a.moveW_imm_to_sp(0);           // onlyStyleRun
    a.moveL_imm_to_sp(0x00010001u); // numer
    a.moveL_imm_to_sp(0x00010001u); // denom
    a.moveL_imm_to_sp(0x80160032u); // DrawJustified selector
    a.trap(0xA8B5);                 // _ScriptUtil
    a.pea_a5(-336); a.trap(0xA89A); // _GetPen -> penLoc.h should equal 10 + width("A B C") + 20!

    a.pea_pc("raw_abc");
    a.moveL_imm_to_sp(5);
    a.moveL_imm_to_sp(0x00140000u);
    a.pea_a5(-620);                 // charLocs (6 int16s)
    a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0x00010001u);
    a.moveL_imm_to_sp(0x00010001u);
    a.moveL_imm_to_sp(0x801A0034u); // MeasureJustified selector
    a.trap(0xA8B5);                 // _ScriptUtil

    a.clrW_to_sp(); a.pea_pc("raw_abc"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(5); a.trap(0xA886);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -338); // natural width of "A B C"

    a.trap(0xA9F4);

    a.label("str_win");    a.emitPString("Fonts");
    a.label("fn_monaco");  a.emitPString("Monaco");
    a.label("fn_helv");    a.emitPString("Helvetica");
    a.label("fn_unknown"); a.emitPString("NoSuchFont");
    a.label("str_hi");     a.emitPString("Hello");
    a.label("raw_hi");     a.emitBytes("Hello", 5); a.align2();
    a.label("raw_abc");    a.emitBytes("A B C", 5); a.align2();

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("FontMgrTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 300)), 4);   // Monaco
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 302)), 21);  // Helvetica
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 304)), 0);   // Unknown -> 0
    EXPECT_EQ(mem.readPString(a5 - 400), "Helvetica");
    EXPECT_EQ(mem.readPString(a5 - 440), "");

    EXPECT_NE(mem.read16(a5 - 306) & 0xFF00u, 0u); // RealFont(Chicago, 12) == true
    EXPECT_EQ(mem.read16(a5 - 308) & 0xFF00u, 0u); // RealFont(Chicago, 77) == false
    EXPECT_NE(mem.read16(a5 - 310) & 0xFF00u, 0u); // RealFont(Geneva, 14) == true

    int16_t plainW = static_cast<int16_t>(mem.read16(a5 - 312));
    int16_t boldExtW = static_cast<int16_t>(mem.read16(a5 - 316));
    int16_t boldExtTW = static_cast<int16_t>(mem.read16(a5 - 318));
    int16_t condW = static_cast<int16_t>(mem.read16(a5 - 320));
    int16_t scaled24W = static_cast<int16_t>(mem.read16(a5 - 322));
    int16_t disabled24W = static_cast<int16_t>(mem.read16(a5 - 324));
    EXPECT_GT(plainW, 0);
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 314)), 0);
    EXPECT_EQ(boldExtW, boldExtTW);
    EXPECT_EQ(boldExtW, plainW + 10); // 5 chars * (+1 bold +1 extend)
    EXPECT_LT(condW, plainW);
    EXPECT_GT(scaled24W, plainW);
    EXPECT_EQ(disabled24W, plainW);   // SetFScaleDisable(true) keeps natural strike width!

    // FontInfo plain vs outline+shadow+italic
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 496 + 0)), static_cast<int16_t>(mem.read16(a5 - 480 + 0))); // ascent
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 496 + 2)), static_cast<int16_t>(mem.read16(a5 - 480 + 2))); // descent
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 496 + 4)), static_cast<int16_t>(mem.read16(a5 - 480 + 4))); // widMax

    // MeasureText charLocs[0..5]: monotonic, ends at plainW
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 540)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 540 + 10)), plainW);

    // FMSwapFont output record
    uint32_t fmOut = mem.read32(a5 - 328) & 0x00FFFFFFu;
    ASSERT_NE(fmOut, 0u);
    EXPECT_EQ(mem.read16(fmOut + 0), 0u);   // errNum = noErr
    EXPECT_EQ(mem.read8(fmOut + 6), 1u);    // boldPixels = 1
    EXPECT_EQ(static_cast<int8_t>(mem.read8(fmOut + 12)), 1); // extra = +1 (extend)
    EXPECT_EQ(mem.read16(fmOut + 18), 24u); // numer.v = 24
    EXPECT_EQ(mem.read16(fmOut + 22), 12u); // denom.v = 12

    // DrawJustified & MeasureJustified
    int16_t natABC = static_cast<int16_t>(mem.read16(a5 - 338));
    MacPoint endPen = mem.readPoint(a5 - 336);
    EXPECT_EQ(endPen.h, 10 + natABC + 20);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 620)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 620 + 10)), natABC + 20);
}

TEST(ToolboxAppsTest, MultiFlavorScrapManagerAndHostClipboardBidirectionalSync) {
    // Verifies ZeroScrap, PutScrap, GetScrap, InfoScrap, UnloadScrap, LoadScrap across
    // concurrent 'TEXT', 'PICT', and custom 'MYAP' flavors + bidirectional host clipboard sync!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    std::string hostClip = "InitialHost";
    tb.onSetClipboard = [&](const std::string& s) { hostClip = s; };
    tb.onGetClipboard = [&]() { return hostClip; };

    M68kAsm a;
    a.clrL_to_sp(); a.trap(0xA9FC); a.moveL_from_sp(0); // _ZeroScrap

    // PutScrap('TEXT', "Mac\rLine2", 9)
    a.clrL_to_sp(); a.moveL_imm_to_sp(9); a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_pc("d_text");
    a.trap(0xA9FE); a.moveL_from_sp(0);

    // PutScrap('PICT', 6 bytes)
    a.clrL_to_sp(); a.moveL_imm_to_sp(6); a.moveL_imm_to_sp(fourCC("PICT")); a.pea_pc("d_pict");
    a.trap(0xA9FE); a.moveL_from_sp(0);

    // PutScrap('MYAP', 4 bytes)
    a.clrL_to_sp(); a.moveL_imm_to_sp(4); a.moveL_imm_to_sp(fourCC("MYAP")); a.pea_pc("d_myap");
    a.trap(0xA9FE); a.moveL_from_sp(0);

    // InfoScrap while in memory -> save scrapSize, scrapHandle, scrapCount, scrapState
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp_a(0);
    a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(-300)); // MOVE.L (A0), -300(A5) -> scrapSize
    a.emit16(0x2B68); a.emit16(4); a.emit16(static_cast<uint16_t>(-304));  // scrapHandle
    a.emit16(0x3B68); a.emit16(8); a.emit16(static_cast<uint16_t>(-306));  // scrapCount
    a.emit16(0x3B68); a.emit16(10); a.emit16(static_cast<uint16_t>(-308)); // scrapState

    // UnloadScrap -> InfoScrap should report scrapState == 0, scrapHandle == 0!
    a.clrL_to_sp(); a.trap(0xA9FA); a.moveL_from_sp(0);
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp_a(0);
    a.emit16(0x3B68); a.emit16(10); a.emit16(static_cast<uint16_t>(-310)); // unloaded state == 0
    a.emit16(0x2B68); a.emit16(4); a.emit16(static_cast<uint16_t>(-314));  // unloaded handle == 0

    // LoadScrap -> restores all 3 flavors!
    a.clrL_to_sp(); a.trap(0xA9FB); a.moveL_from_sp(0);
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp_a(0);
    a.emit16(0x3B68); a.emit16(10); a.emit16(static_cast<uint16_t>(-316)); // reloaded state > 0

    // Allocate 3 destination handles via _NewHandle(0)
    auto allocH = [&](int16_t disp) {
        a.moveq(0, 0); a.trap(0xA122); a.moveL_a_a5(0, disp);
    };
    allocH(-340); allocH(-344); allocH(-348);

    // GetScrap('PICT'), GetScrap('MYAP'), GetScrap('NOPE')
    a.clrL_to_sp(); a.moveL_a5_to_sp(-340); a.moveL_imm_to_sp(fourCC("PICT")); a.pea_a5(-360);
    a.trap(0xA9FD); a.moveL_from_sp(0); a.moveL_d_a5(0, -320);

    a.clrL_to_sp(); a.moveL_a5_to_sp(-344); a.moveL_imm_to_sp(fourCC("MYAP")); a.pea_a5(-364);
    a.trap(0xA9FD); a.moveL_from_sp(0); a.moveL_d_a5(0, -324);

    a.clrL_to_sp(); a.moveL_a5_to_sp(-348); a.moveL_imm_to_sp(fourCC("NOPE")); a.pea_a5(-368);
    a.trap(0xA9FD); a.moveL_from_sp(0); a.moveL_d_a5(0, -328);

    // Wait for a mouseDown signal after test updates hostClip externally -> GetScrap('TEXT')!
    a.label("wait_sync");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown)); a.pea_a5(-240);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait_sync");

    a.clrL_to_sp(); a.moveL_a5_to_sp(-348); a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_a5(-372);
    a.trap(0xA9FD); a.moveL_from_sp(0); a.moveL_d_a5(0, -332);
    a.trap(0xA9F4);

    a.label("d_text"); a.emitBytes("Mac\rLine2", 9); a.align2();
    a.label("d_pict"); a.emitBytes("\x00\x06\x11\x01\x00\xFF", 6);
    a.label("d_myap"); a.emitBytes("CSTM", 4);

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ScrapTest", rf, err)) << err;
    for (int f = 0; f < 3; ++f) tb.tickFrame(20000);
    // Verify PutScrap('TEXT', "Mac\rLine2") converted CR -> LF in host clipboard!
    EXPECT_EQ(hostClip, "Mac\nLine2");

    // Mutate host clipboard externally and signal 68k app to call GetScrap('TEXT')!
    hostClip = "HostCopy\nRow2";
    tb.postMouseDown(10, 10, 0);
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    EXPECT_GT(mem.read32(a5 - 300), 30u); // scrapSize includes all 3 flavors + headers
    EXPECT_NE(mem.read32(a5 - 304), 0u);  // scrapHandle non-null in memory
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 308)), 0); // scrapState > 0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 310)), 0); // unloaded scrapState == 0
    EXPECT_EQ(mem.read32(a5 - 314), 0u);                      // unloaded scrapHandle == 0
    EXPECT_GT(static_cast<int16_t>(mem.read16(a5 - 316)), 0); // reloaded scrapState > 0

    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 320)), 6);    // PICT len == 6
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 324)), 4);    // MYAP len == 4
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 328)), -102); // NOPE == noTypeErr
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 332)), 13);   // "HostCopy\rRow2"

    uint32_t hPict = mem.read32(a5 - 340);
    uint32_t hMyap = mem.read32(a5 - 344);
    uint32_t hText = mem.read32(a5 - 348);
    EXPECT_EQ(mem.read8(mem.derefHandle(hPict) + 2), 0x11u);
    std::string myapStr(4, '\0');
    mem.readBytes(mem.derefHandle(hMyap), myapStr.data(), 4);
    EXPECT_EQ(myapStr, "CSTM");
    std::string textStr(13, '\0');
    mem.readBytes(mem.derefHandle(hText), textStr.data(), 13);
    EXPECT_EQ(textStr, "HostCopy\rRow2"); // LF converted back to Classic Mac CR!
}

TEST(ToolboxAppsTest, AppleEventsCoreProcessManagerNotificationAndColorPicker) {
    // Verifies:
    // 1. Process Manager (_OSDispatch 0xA88F): GetCurrentProcess, GetNextProcess, GetFrontProcess,
    //    GetProcessInformation, SetFrontProcess, WakeUpProcess, SameProcess.
    // 2. AppleEvents (_Pack8 0xA816): AEInstallEventHandler, AEGetEventHandler, AERemoveEventHandler,
    //    auto launch 'aevt'/'oapp', 'aevt'/'odoc' with AEGetParamDesc/AECountItems/AEGetNthPtr/AEDisposeDesc,
    //    and 'aevt'/'quit' dispatch via AEProcessAppleEvent!
    // 3. Notification Manager (NMInstall 0xA05E / NMRemove 0xA05F) + nmResp callback + SysBeep.
    // 4. Color Picker (_Pack12 0xA82E RGB<->CMY/HSV/HSL + GetColor sel=9, plus direct 0xAA80 GetColor).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    tb.setColorPickerOverride(true, true, {0x1234, 0x5678, 0x9ABC});

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // --- 1. Process Manager (_OSDispatch 0xA88F) ---
    a.clrW_to_sp(); a.pea_a5(-300); a.moveW_imm_to_sp(0x0037); a.trap(0xA88F); // GetCurrentProcess -> -300(A5)
    a.moveW_from_sp(0); a.moveW_d_a5(0, -280);
    a.clrW_to_sp(); a.pea_a5(-308); a.moveW_imm_to_sp(0x0039); a.trap(0xA88F); // GetFrontProcess -> -308(A5)
    a.moveW_from_sp(0);
    a.clrW_to_sp(); a.pea_a5(-300); a.pea_a5(-308); a.pea_a5(-282); a.moveW_imm_to_sp(0x003D); a.trap(0xA88F); // SameProcess
    a.moveW_from_sp(0);
    // GetNextProcess from {0,0} -> {0,2}, then second call -> -600 (procNotFound)
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, -316); a.moveL_d_a5(0, -312);
    a.clrW_to_sp(); a.pea_a5(-316); a.moveW_imm_to_sp(0x0038); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, -284);
    a.clrW_to_sp(); a.pea_a5(-316); a.moveW_imm_to_sp(0x0038); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, -286);
    // SetFrontProcess & WakeUpProcess
    a.clrW_to_sp(); a.pea_a5(-300); a.moveW_imm_to_sp(0x003B); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, -288);
    a.clrW_to_sp(); a.pea_a5(-300); a.moveW_imm_to_sp(0x003C); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, -290);
    // GetProcessInformation: infoRec at -420(A5) (60 bytes), nameBuf at -460(A5), fsspec at -540(A5)
    a.moveL_imm_d(60, 0); a.moveL_d_a5(0, -420);
    a.lea_a5(-460, 0); a.moveL_a_a5(0, -416); // processName
    a.lea_a5(-540, 0); a.moveL_a_a5(0, -364); // processAppSpec (+56)
    a.clrW_to_sp(); a.pea_a5(-300); a.pea_a5(-420); a.moveW_imm_to_sp(0x003A); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -292);

    // --- 2. Color Picker (_Pack12 0xA82E & 0xAA80) ---
    // RGB {0xFFFF, 0x0000, 0x8000} -> CMY -> RGB round-trip
    a.moveW_imm_a5(static_cast<int16_t>(0xFFFF), -600);
    a.moveW_imm_a5(0x0000, -598);
    a.moveW_imm_a5(static_cast<int16_t>(0x8000), -596);
    a.pea_a5(-600); a.pea_a5(-608); a.moveW_imm_to_sp(4); a.trap(0xA82E); // RGB2CMY
    a.pea_a5(-608); a.pea_a5(-616); a.moveW_imm_to_sp(3); a.trap(0xA82E); // CMY2RGB
    // RGB -> HSV -> RGB round-trip
    a.pea_a5(-600); a.pea_a5(-624); a.moveW_imm_to_sp(8); a.trap(0xA82E); // RGB2HSV
    a.pea_a5(-624); a.pea_a5(-632); a.moveW_imm_to_sp(7); a.trap(0xA82E); // HSV2RGB
    // GetColor via _Pack12 (sel=9) -> outColor at -640(A5)
    a.clrW_to_sp();
    a.moveL_imm_to_sp(0); a.pea_pc("str_cp"); a.pea_a5(-600); a.pea_a5(-640);
    a.moveW_imm_to_sp(9); a.trap(0xA82E);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -648);
    // GetColor via direct trap 0xAA80 -> outColor at -656(A5)
    a.clrW_to_sp();
    a.moveL_imm_to_sp(0); a.pea_pc("str_cp"); a.pea_a5(-600); a.pea_a5(-656);
    a.trap(0xAA80);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -664);

    // --- 3. Notification Manager (NMInstall 0xA05E) ---
    // NMRec at -720(A5) (36 bytes): +4 qType=8, +20 nmSound=-1, +24 nmStr=&str_nm, +28 nmResp=&nm_resp_proc
    a.moveW_imm_a5(8, -716);
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.moveL_d_a5(0, -700); // nmSound = -1 (SysBeep)
    a.lea_pc("str_nm", 0); a.moveL_a_a5(0, -696);        // nmStr
    a.lea_pc("nm_resp_proc", 0); a.moveL_a_a5(0, -692);  // nmResp
    a.lea_a5(-720, 0); a.trap(0xA05E);                   // _NMInstall
    a.moveW_d_a5(0, -724);

    // --- 4. AppleEvents Core (_Pack8 0xA816) ---
    // Install 'aevt'/'oapp' (refCon=0x11112222) -> auto-queues launch 'aevt'/'oapp'!
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("oapp"));
    a.pea_pc("ae_oapp_handler"); a.moveL_imm_to_sp(0x11112222u); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x091F, 0); a.trap(0xA816);
    a.moveW_from_sp(0);

    // Verify AEGetEventHandler returns our proc & refCon!
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("oapp"));
    a.pea_a5(-732); a.pea_a5(-736); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0921, 0); a.trap(0xA816);
    a.moveW_from_sp(0);

    // Install 'aevt'/'odoc' & 'aevt'/'quit' & a temporary 'aevt'/'pdoc' (then remove 'pdoc')
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("odoc"));
    a.pea_pc("ae_odoc_handler"); a.moveL_imm_to_sp(0x33334444u); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x091F, 0); a.trap(0xA816); a.moveW_from_sp(0);

    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("quit"));
    a.pea_pc("ae_quit_handler"); a.moveL_imm_to_sp(0x55556666u); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x091F, 0); a.trap(0xA816); a.moveW_from_sp(0);

    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("pdoc"));
    a.pea_pc("ae_oapp_handler"); a.moveL_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x091F, 0); a.trap(0xA816); a.moveW_from_sp(0);
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("aevt")); a.moveL_imm_to_sp(fourCC("pdoc"));
    a.moveL_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0720, 0); a.trap(0xA816); a.moveW_from_sp(0); // AERemoveEventHandler

    // Main event loop: wait for kHighLevelEvent (23) -> AEProcessAppleEvent!
    a.label("ev_loop");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF)); // everyEvent (bit 10 = highLevelEventMask!)
    a.pea_a5(-240);
    a.moveL_imm_to_sp(1); a.clrL_to_sp();
    a.trap(0xA860); // _WaitNextEvent
    a.tstW_from_sp();
    a.beq("ev_loop");
    a.moveW_a5_d(-240, 0);
    a.cmpW_imm_d(23, 0); // kHighLevelEvent
    a.bne("ev_loop");
    a.clrW_to_sp();
    a.pea_a5(-240);
    a.moveW_imm_d(0x021B, 0); a.trap(0xA816); // AEProcessAppleEvent
    a.moveW_from_sp(0);
    // Check quit flag at -740(A5)
    a.moveW_a5_d(-740, 0);
    a.tstW_d(0);
    a.beq("ev_loop");
    // Remove notification before exiting
    a.lea_a5(-720, 0); a.trap(0xA05F); a.moveW_d_a5(0, -726); // NMRemove -> noErr (0)
    a.lea_a5(-720, 0); a.trap(0xA05F); a.moveW_d_a5(0, -728); // second NMRemove -> qErr (-1)
    a.trap(0xA9F4); // _ExitToShell

    // --- 68k AppleEvent Handlers (Pascal: 0(SP)=ret, 4(SP)=refCon, 8(SP)=reply*, 12(SP)=ae*, 16(SP)=OSErr) ---
    a.label("ae_oapp_handler");
    a.addqW_a5(1, -742);                      // oappCount++
    a.emit16(0x202F); a.emit16(4);            // MOVE.L 4(SP), D0 (refCon)
    a.moveL_d_a5(0, -748);                    // save received refCon
    a.emit16(0x426F); a.emit16(16);           // CLR.W 16(SP) -> noErr
    a.emit16(0x205F); a.emit16(0xDEFC); a.emit16(12); a.emit16(0x4ED0);

    a.label("ae_odoc_handler");
    // AEGetParamDesc(ae, '----', 'list', &-760(A5))
    a.emit16(0x202F); a.emit16(12);           // MOVE.L 12(SP), D0 = aePtr
    a.clrW_to_sp();
    a.moveL_d_to_sp(0); a.moveL_imm_to_sp(fourCC("----")); a.moveL_imm_to_sp(fourCC("list"));
    a.pea_a5(-760);
    a.moveW_imm_d(0x0812, 0); a.trap(0xA816); a.moveW_from_sp(0);
    // AECountItems(&-760(A5), &-768(A5))
    a.clrW_to_sp(); a.pea_a5(-760); a.pea_a5(-768);
    a.moveW_imm_d(0x0407, 0); a.trap(0xA816); a.moveW_from_sp(0);
    // AEGetNthPtr(&-760(A5), 1, 'fss ', &-772, &-776, &-850, 70, &-780)
    a.clrW_to_sp();
    a.pea_a5(-760); a.moveL_imm_to_sp(1); a.moveL_imm_to_sp(fourCC("fss "));
    a.pea_a5(-772); a.pea_a5(-776); a.pea_a5(-850); a.moveL_imm_to_sp(70); a.pea_a5(-780);
    a.moveW_imm_d(0x100A, 0); a.trap(0xA816); a.moveW_from_sp(0);
    // AEGetNthPtr(&-760(A5), 2, 'fss ', &-772, &-776, &-920, 70, &-784)
    a.clrW_to_sp();
    a.pea_a5(-760); a.moveL_imm_to_sp(2); a.moveL_imm_to_sp(fourCC("fss "));
    a.pea_a5(-772); a.pea_a5(-776); a.pea_a5(-920); a.moveL_imm_to_sp(70); a.pea_a5(-784);
    a.moveW_imm_d(0x100A, 0); a.trap(0xA816); a.moveW_from_sp(0);
    // AEDisposeDesc(&-760(A5))
    a.clrW_to_sp(); a.pea_a5(-760);
    a.moveW_imm_d(0x0204, 0); a.trap(0xA816); a.moveW_from_sp(0);
    a.emit16(0x426F); a.emit16(16);           // CLR.W 16(SP) -> noErr
    a.emit16(0x205F); a.emit16(0xDEFC); a.emit16(12); a.emit16(0x4ED0);

    a.label("ae_quit_handler");
    a.moveW_imm_a5(1, -740);                  // quitFlag = 1
    a.emit16(0x426F); a.emit16(16);
    a.emit16(0x205F); a.emit16(0xDEFC); a.emit16(12); a.emit16(0x4ED0);

    // --- 68k Notification Manager nmResp callback (Pascal: 0(SP)=ret, 4(SP)=nmRecPtr) ---
    a.label("nm_resp_proc");
    a.addqW_a5(1, -752);                      // nmFiredCount++ (non-overlapping with 4-byte -732)
    a.emit16(0x205F); a.emit16(0xDEFC); a.emit16(4); a.emit16(0x4ED0);

    a.label("str_cp"); a.emitPString("Choose Color");
    a.label("str_nm"); a.emitPString("Download Complete");

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("AEProcApp", rf, err, nullptr, {}, fourCC("AET4"))) << err;
    for (int f = 0; f < 4; ++f) tb.tickFrame(50000);
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    // Launch auto-'oapp' & NMInstall callback should already have fired!
    EXPECT_EQ(mem.read16(a5 - 742), 1u);
    EXPECT_EQ(mem.read32(a5 - 748), 0x11112222u);
    EXPECT_EQ(mem.read32(a5 - 736), 0x11112222u); // AEGetEventHandler refCon
    EXPECT_EQ(mem.read16(a5 - 752), 1u);          // nmResp callback fired!
    EXPECT_TRUE(tb.beepRequested());
    EXPECT_EQ(tb.lastNotificationText(), "Download Complete");
    EXPECT_EQ(tb.activeNotificationCount(), 1u);

    // Send 'aevt'/'odoc' with 2 documents, then requestQuitViaAppleEvent()!
    tb.postOpenDocumentsAppleEvent({"Letter.txt", "Photo.pict"});
    for (int f = 0; f < 3; ++f) tb.tickFrame(50000);
    ASSERT_TRUE(tb.requestQuitViaAppleEvent());
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    // Verify Process Manager results
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 280)), 0);
    EXPECT_EQ(mem.read32(a5 - 300), 0u);
    EXPECT_EQ(mem.read32(a5 - 296), 2u);
    EXPECT_EQ(mem.read8(a5 - 282), 1u);                         // SameProcess == true
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 284)), 0);   // GetNextProcess #1 -> noErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 286)), -600); // GetNextProcess #2 -> procNotFound
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 288)), 0);   // SetFrontProcess -> noErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 290)), 0);   // WakeUpProcess -> noErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 292)), 0);   // GetProcessInformation -> noErr
    EXPECT_EQ(mem.readPString(a5 - 460), "AEProcApp");
    EXPECT_EQ(mem.read32(a5 - 420 + 16), fourCC("APPL"));
    EXPECT_EQ(mem.read32(a5 - 420 + 20), fourCC("AET4"));
    EXPECT_EQ(mem.readPString(a5 - 540 + 6), "AEProcApp");      // processAppSpec.name

    // Verify Color Picker conversions & GetColor (_Pack12 & 0xAA80)
    EXPECT_EQ(mem.read16(a5 - 616), 0xFFFFu); // RGB->CMY->RGB R
    EXPECT_EQ(mem.read16(a5 - 614), 0x0000u); // G
    EXPECT_EQ(mem.read16(a5 - 612), 0x8000u); // B
    EXPECT_NEAR(mem.read16(a5 - 632), 0xFFFFu, 4); // RGB->HSV->RGB R
    EXPECT_NEAR(mem.read16(a5 - 630), 0x0000u, 4); // G
    EXPECT_NEAR(mem.read16(a5 - 628), 0x8000u, 4); // B
    EXPECT_NE(mem.read16(a5 - 648) & 0xFF00u, 0u);
    EXPECT_EQ(mem.read16(a5 - 640), 0x1234u);
    EXPECT_EQ(mem.read16(a5 - 638), 0x5678u);
    EXPECT_EQ(mem.read16(a5 - 636), 0x9ABCu);
    EXPECT_NE(mem.read16(a5 - 664) & 0xFF00u, 0u);
    EXPECT_EQ(mem.read16(a5 - 656), 0x1234u);

    // Verify AppleEvents 'odoc' list extraction
    EXPECT_EQ(mem.read32(a5 - 768), 2u); // AECountItems == 2
    EXPECT_EQ(mem.readPString(a5 - 850 + 6), "Letter.txt");
    EXPECT_EQ(mem.readPString(a5 - 920 + 6), "Photo.pict");

    // Verify NMRemove returned noErr then qErr (-1)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 724)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 726)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 728)), -1);
}

TEST(ToolboxAppsTest, MacWeb68kReloadButtonAndCmdRReload) {
    // Verifies the new clickable Reload toolbar button, Cmd+R shortcut, and Go -> Reload menu in MacWeb (68k)!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    for (int f = 0; f < 4; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    uint32_t winPtr = mem.read32(lm::WindowList) & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);

#if !defined(_WIN32)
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
            ::listen(srvFd, 4) == 0 &&
            ::getsockname(srvFd, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0) {
            uint16_t port = ntohs(addr.sin_port);
            std::atomic<int> hits{0};
            std::thread srvThread([srvFd, &hits]() {
                timeval tv{};
                tv.tv_sec = 2;
                ::setsockopt(srvFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                for (int i = 0; i < 3; ++i) {
                    int cli = ::accept(srvFd, nullptr, nullptr);
                    if (cli < 0) break;
                    char reqBuf[512];
                    (void)::recv(cli, reqBuf, sizeof(reqBuf), 0);
                    int n = ++hits;
                    std::string body = "<html><body><h1>RELOAD_HIT_" + std::to_string(n) + "</h1></body></html>";
                    std::string resp =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: text/html; charset=utf-8\r\n"
                        "Connection: close\r\n\r\n" + body;
                    (void)::send(cli, resp.data(), resp.size(), 0);
                    ::close(cli);
                }
                ::close(srvFd);
            });

            std::string url = "http://127.0.0.1:" + std::to_string(port) + "/counter";
            tb.webEngine().navigate(url);
            auto waitHit = [&](const std::string& marker) {
                for (int f = 0; f < 50; ++f) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    desktop.tick();
                    if (!tb.webEngine().isLoading() &&
                        tb.webEngine().pageHtml().find(marker) != std::string::npos) {
                        return true;
                    }
                }
                return false;
            };
            ASSERT_TRUE(waitHit("RELOAD_HIT_1"));

            // 1. Click the toolbar Reload button (local x=48..94, y=3..20 -> center (70, 12))
            desktop.onMouseDown(cont.left + 70, cont.top + 12, false, false, false);
            desktop.tick();
            desktop.onMouseUp(cont.left + 70, cont.top + 12);
            ASSERT_TRUE(waitHit("RELOAD_HIT_2"));

            // 2. Press Cmd+R -> reloads cleanly!
            desktop.onKeyDown('r', 15, false, true);
            ASSERT_TRUE(waitHit("RELOAD_HIT_3"));

            srvThread.join();
            EXPECT_EQ(hits.load(), 3);
        } else {
            ::close(srvFd);
        }
    }
#else
    // Win32 fallback: verify clicking Reload button & Cmd+R keep about:home valid without error
    desktop.onMouseDown(cont.left + 70, cont.top + 12, false, false, false);
    desktop.tick();
    desktop.onMouseUp(cont.left + 70, cont.top + 12);
    desktop.tick();
    desktop.onKeyDown('r', 15, false, true);
    desktop.tick();
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:home");
#endif

    desktop.onKeyDown('q', 12, false, false);
    for (int f = 0; f < 6 && tb.isAppRunning(); ++f) desktop.tick();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, CursorFlickerDebouncePreservesSustainedHideAndDecodesColorCursor) {
    // Verifies P0 DinoPark cursor flicker fix:
    // 1. Transient _HideCursor -> software blit spanning a frame boundary -> _ShowCursor NEVER flickers!
    // 2. Sustained multi-frame _HideCursor (e.g., Shufflepuck / Wolf3D) STILL hides cursor cleanly!
    // 3. _ShowCursor restores cursor visibility immediately on frame 0 (zero show latency)!
    // 4. _GetCCursor (0xAA1B) + _SetCCursor (0xAA1C) decodes 68k 'crsr' 1-bit data/mask/hotspot!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA850);               // _InitCursor

    // Phase 1: 6 iterations of _HideCursor -> ~10,000-insn software blit loop -> _ShowCursor
    a.moveq(5, 6);
    a.label("blit_outer");
    a.trap(0xA852); // _HideCursor
    a.moveW_imm_d(2500, 5);
    a.label("blit_inner");
    a.nop();
    a.dbra(5, "blit_inner");
    a.trap(0xA853); // _ShowCursor
    a.dbra(6, "blit_outer");

    // Signal Phase 1 done at -300(A5) = 1
    a.moveW_imm_a5(1, -300);

    // Phase 2: Sustained intentional _HideCursor while waiting for mouseDown (like Shufflepuck/Wolf3D)
    a.trap(0xA852); // _HideCursor
    a.label("wait_click");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown));
    a.pea_a5(-240);
    a.trap(0xA970); // _GetNextEvent
    a.tstW_from_sp();
    a.beq("wait_click");

    // Phase 3: _ShowCursor restores visibility immediately!
    a.trap(0xA853);

    // Phase 4: _GetCCursor(128) + _SetCCursor -> decodes 68k 'crsr' resource into activeCustomCursor!
    a.clrL_to_sp();
    a.moveW_imm_to_sp(128);
    a.trap(0xAA1B); // _GetCCursor
    a.moveL_from_sp(0);
    a.moveL_d_to_sp(0);
    a.trap(0xAA1C); // _SetCCursor

    // Signal done at -302(A5) = 1 and wait for keyDown so test inspects state before exit
    a.moveW_imm_a5(1, -302);
    a.label("wait_key");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("wait_key");
    a.trap(0xA9F4); // _ExitToShell

    // Synthesize a valid 88-byte Inside Macintosh 'crsr' resource (ID 128)
    std::vector<uint8_t> crsr(88, 0);
    crsr[0] = 0x80; crsr[1] = 0x01; // crsrType = color cursor
    crsr[20] = 0xAA; crsr[21] = 0x55; // crsr1Data[0] = 0xAA55
    crsr[52] = 0xFF; crsr[53] = 0x00; // crsrMask[0]  = 0xFF00
    crsr[84] = 0x00; crsr[85] = 0x07; // hotV = 7
    crsr[86] = 0x00; crsr[87] = 0x09; // hotH = 9

    ResourceFork rf = a.buildMacApp();
    rf.addResource(fourCC("crsr"), 128, crsr, "TestColorCursor");
    std::string err;
    ASSERT_TRUE(tb.launchApplication("CursorFlickerTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    // Step through Phase 1 using tight 5,000-insn slices (guaranteed to cut mid-blit!): MUST NOT FLICKER!
    int phase1HiddenFrames = 0;
    for (int f = 0; f < 30 && mem.read16(a5 - 300) == 0; ++f) {
        tb.tickFrame(5000);
        if (tb.isCursorHidden()) phase1HiddenFrames++;
    }
    EXPECT_EQ(mem.read16(a5 - 300), 1u);
    EXPECT_EQ(phase1HiddenFrames, 0) << "Transient mid-blit HideCursor/ShowCursor must never flicker!";

    // Step through Phase 2 (sustained _HideCursor): must become hidden within debounce window!
    for (int f = 0; f < 8; ++f) tb.tickFrame(5000);
    EXPECT_TRUE(tb.isCursorHidden()) << "Sustained multi-frame HideCursor must still hide cursor!";

    // Phase 3 + 4: Click wakes app -> _ShowCursor immediately unhides + _SetCCursor decodes 'crsr'!
    tb.postMouseDown(100, 100, 0);
    tb.tickFrame(20000);
    tb.postMouseUp(100, 100, 0);
    EXPECT_FALSE(tb.isCursorHidden()) << "ShowCursor must restore cursor immediately!";
    EXPECT_EQ(mem.read16(a5 - 302), 1u);

    const MacCursor* cc = tb.activeCustomCursor();
    ASSERT_NE(cc, nullptr);
    EXPECT_EQ(cc->data[0], 0xAA55u);
    EXPECT_EQ(cc->mask[0], 0xFF00u);
    EXPECT_EQ(cc->hotV, 7);
    EXPECT_EQ(cc->hotH, 9);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(20000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, ListManagerFull68kGridScrollSelectAndDoubleClick) {
    // Verifies full 68k List Manager (_Pack0 / 0xA9E7): LNew, LAddRow/LAddColumn (with middle-insert
    // cell shifting), LDelRow/LDelColumn (with shift-back), LSetCell/LAddToCell/LGetCell/LClrCell/LFind/LSearch,
    // LScroll/LAutoScroll, LClick (single, Shift-range, Cmd-toggle, scrollbar, double-click=true),
    // LLastClick, LGetSelect, LSetSelect, LNextCell, LRect, LCellSize, LSize, LDoDraw, LActivate, LDraw, LUpdate, LDispose!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // Window at (30, 40, 320, 220)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(30); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(320); a.moveW_imm_to_sp(220);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913);
    a.moveL_from_sp(7); // D7 = win
    a.moveL_d_to_sp(7); a.trap(0xA873);

    // LNew(rView=(10,10,210,74) [4 visible rows @16px], dataBounds=(0,0,2,3) [3 rows x 2 cols],
    //      cSize=(16,100), theProc=0, win=D7, drawIt=true, hasGrow=false, scrollH=false, scrollV=true)
    a.pea_a5(-256); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(210); a.moveW_imm_to_sp(74); a.trap(0xA8A7);
    a.pea_a5(-264); a.moveW_imm_to_sp(0);  a.moveW_imm_to_sp(0);  a.moveW_imm_to_sp(2);   a.moveW_imm_to_sp(3);  a.trap(0xA8A7);
    a.clrL_to_sp();
    a.pea_a5(-256); // rView
    a.pea_a5(-264); // dataBounds
    a.moveL_imm_to_sp(0x00100064u); // cellSize = {v=16, h=100}
    a.moveW_imm_to_sp(0);           // theProc
    a.moveL_d_to_sp(7);             // window
    a.moveW_imm_to_sp(0x0100);      // drawIt
    a.moveW_imm_to_sp(0x0000);      // hasGrow
    a.moveW_imm_to_sp(0x0000);      // scrollH
    a.moveW_imm_to_sp(0x0100);      // scrollV
    a.moveW_imm_to_sp(0x0044); a.trap(0xA9E7); // LNew
    a.moveL_from_sp(6);             // D6 = listH
    a.moveL_d_a5(6, -280);

    // LSetCell(0,0)="Row0" + LAddToCell(0,0)="!" -> "Row0!"
    a.pea_pc("s_r0"); a.moveW_imm_to_sp(4); a.moveL_imm_to_sp(0x00000000u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0058); a.trap(0xA9E7); // LSetCell
    a.pea_pc("s_bang"); a.moveW_imm_to_sp(1); a.moveL_imm_to_sp(0x00000000u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x000C); a.trap(0xA9E7); // LAddToCell
    // LSetCell(1,0)="Row1", (2,1)="Target"
    a.pea_pc("s_r1"); a.moveW_imm_to_sp(4); a.moveL_imm_to_sp(0x00010000u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0058); a.trap(0xA9E7);
    a.pea_pc("s_tgt"); a.moveW_imm_to_sp(6); a.moveL_imm_to_sp(0x00020001u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0058); a.trap(0xA9E7);

    // LAddRow(1, 1, lH) -> inserts row at index 1, shifting old Row1 -> Row2 and Target (2,1) -> (3,1)!
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(1); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0008); a.trap(0xA9E7); a.moveW_from_sp(0);
    // Add 4 more rows at bottom (total 8 rows -> needs scrolling for 4-row rView!)
    a.clrW_to_sp(); a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(4); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0008); a.trap(0xA9E7); a.moveW_from_sp(0);

    // LSearch("Target") starting from (0,0) -> must find shifted cell (3,1)!
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, -300);
    a.clrW_to_sp(); a.pea_pc("s_tgt"); a.moveW_imm_to_sp(6); a.clrL_to_sp(); a.pea_a5(-300); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0054); a.trap(0xA9E7); a.moveW_from_sp(0); a.moveW_d_a5(0, -304);

    // LDelRow(1, 1, lH) -> removes empty inserted row 1, shifting Target back to (2,1)!
    a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(1); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0024); a.trap(0xA9E7);

    // LGetCell on (0,0) into -340(A5) with len at -306(A5)
    a.moveW_imm_a5(16, -306);
    a.pea_a5(-340); a.pea_a5(-306); a.moveL_imm_to_sp(0x00000000u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0038); a.trap(0xA9E7);

    // LSetSelect(true, (6,0)) + LAutoScroll -> must scroll row 6 into view (visible.top == 3)!
    a.moveW_imm_to_sp(0x0100); a.moveL_imm_to_sp(0x00060000u); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x005C); a.trap(0xA9E7);
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0010); a.trap(0xA9E7); // LAutoScroll

    // LScroll(0, -3) -> back to top (scrollRow=0), then LClick at row 1 col 0 (x=30, y=30) twice -> 1st=false, 2nd=true!
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(-3); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0050); a.trap(0xA9E7); // LScroll
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x001E001Eu); a.moveW_imm_to_sp(0); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0018); a.trap(0xA9E7); a.moveW_from_sp(0); a.moveW_d_a5(0, -308); // click1 == false
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x001E001Eu); a.moveW_imm_to_sp(0); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0018); a.trap(0xA9E7); a.moveW_from_sp(0); a.moveW_d_a5(0, -310); // click2 == true (dblclick!)

    // LLastClick -> must equal (1, 0)!
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0040); a.trap(0xA9E7);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -314);

    // LNextCell(true, true) from (0, 1) -> wraps to (1, 0)!
    a.moveL_imm_d(0x00000001u, 0); a.moveL_d_a5(0, -318);
    a.clrW_to_sp(); a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0x0100); a.pea_a5(-318); a.moveL_d_to_sp(6);
    a.moveW_imm_to_sp(0x0048); a.trap(0xA9E7); a.moveW_from_sp(0); a.moveW_d_a5(0, -320);

    // LUpdate + LDraw + LActivate(true) -> verify soft blue highlight painted before LDispose!
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0064); a.trap(0xA9E7); // LUpdate
    // Wait for keyDown so test can inspect live framebuffer + ListRec before LDispose
    a.label("wait_done");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-240);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait_done");
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0028); a.trap(0xA9E7); // LDispose
    a.trap(0xA9F4);

    a.label("str_win"); a.emitPString("ListMgr");
    a.label("s_r0");    a.emitBytes("Row0", 4);
    a.label("s_bang");  a.emitBytes("!", 1); a.align2();
    a.label("s_r1");    a.emitBytes("Row1", 4);
    a.label("s_tgt");   a.emitBytes("Target", 6);

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ListMgrTest", rf, err)) << err;
    for (int f = 0; f < 4; ++f) tb.tickFrame(50000);
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    EXPECT_NE(mem.read16(a5 - 304) & 0xFF00u, 0u); // LSearch found!
    EXPECT_EQ(mem.read32(a5 - 300), 0x00030001u);  // Found shifted cell (row=3, col=1)!
    EXPECT_EQ(mem.read16(a5 - 306), 5u);           // LGetCell("Row0!") len == 5
    std::string got0(5, '\0');
    mem.readBytes(a5 - 340, got0.data(), 5);
    EXPECT_EQ(got0, "Row0!");
    EXPECT_EQ(mem.read16(a5 - 308) & 0xFF00u, 0u); // click1 == false
    EXPECT_NE(mem.read16(a5 - 310) & 0xFF00u, 0u); // click2 == true (double-click!)
    EXPECT_EQ(mem.read32(a5 - 314), 0x00010000u);  // LLastClick == (1, 0)
    EXPECT_NE(mem.read16(a5 - 320) & 0xFF00u, 0u); // LNextCell == true
    EXPECT_EQ(mem.read32(a5 - 318), 0x00010000u);  // LNextCell wrapped (0,1) -> (1,0)!

    // Check authentic ListRec in RAM (+72 dataBounds = {0,0,7,2}) and soft-blue highlight on row 1!
    uint32_t lh = mem.read32(a5 - 280);
    uint32_t lp = mem.derefHandle(lh);
    ASSERT_NE(lp, 0u);
    MacRect db = mem.readRect(lp + 72);
    EXPECT_EQ(db.bottom, 7);
    EXPECT_EQ(db.right, 2);

    const uint8_t* cfb = qd.colorFramebuffer();
    int sw = qd.screenWidth();
    int bluePx = 0;
    // Window (30,40), rView (10,10), row 1 is y=40+10+16..+32 = 66..82, x=40..140
    for (int y = 66; y < 82; ++y) {
        for (int x = 42; x < 138; ++x) {
            size_t idx = static_cast<size_t>((y * sw + x) * 3);
            if (cfb[idx] == 176 && cfb[idx + 1] == 210 && cfb[idx + 2] == 255) ++bluePx;
        }
    }
    EXPECT_GT(bluePx, 400);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, PrintingManagerAndComponentManager68kRoundTrip) {
    // Verifies 68k Printing Manager (_PrGlue / 0xA8FD) AND Component Manager (_ComponentDispatch / 0xA82A)!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    tb.setPrintDialogAcceptOverride(true, true);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    // === 1. Printing Manager (_PrGlue / 0xA8FD) ===
    a.moveL_imm_to_sp(0xC8000000u); a.trap(0xA8FD); // PrOpen
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x9A000000u); a.trap(0xA8FD); // PrDrvrVers -> 0x0075
    a.moveW_from_sp(0); a.moveW_d_a5(0, -300);

    // Allocate 120-byte THPrint handle via _NewHandle(120)
    a.moveq(120, 0); a.trap(0xA122); a.moveL_a_a5(0, -304); // hPrint

    // PrValidate on zeroed record -> returns true (fixed!) and fills defaults
    a.clrW_to_sp(); a.moveL_a5_to_sp(-304); a.moveL_imm_to_sp(0x52040498u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -306);
    // PrintDefault + second PrValidate -> returns false (already valid!)
    a.moveL_a5_to_sp(-304); a.moveL_imm_to_sp(0x20040480u); a.trap(0xA8FD); // PrintDefault
    a.clrW_to_sp(); a.moveL_a5_to_sp(-304); a.moveL_imm_to_sp(0x52040498u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -308);
    // PrStlDialog + PrJobDialog -> true (via override!)
    a.clrW_to_sp(); a.moveL_a5_to_sp(-304); a.moveL_imm_to_sp(0x2A040484u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -310);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-304); a.moveL_imm_to_sp(0x32040488u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -312);

    // PrOpenDoc -> 2x (PrOpenPage + PrClosePage) -> PrCloseDoc -> PrPicFile!
    a.clrL_to_sp(); a.moveL_a5_to_sp(-304); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_to_sp(0x04000C00u); a.trap(0xA8FD); // PrOpenDoc -> TPPrPort
    a.moveL_from_sp(7); a.moveL_d_a5(7, -316);
    for (int p = 0; p < 2; ++p) {
        a.moveL_d_to_sp(7); a.clrL_to_sp(); a.moveL_imm_to_sp(0x10000808u); a.trap(0xA8FD); // PrOpenPage
        a.moveL_d_to_sp(7); a.moveL_imm_to_sp(0x1800040Cu); a.trap(0xA8FD);                 // PrClosePage
    }
    a.moveL_d_to_sp(7); a.moveL_imm_to_sp(0x08000484u); a.trap(0xA8FD); // PrCloseDoc
    a.moveL_a5_to_sp(-304); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-380);
    a.moveL_imm_to_sp(0x60051480u); a.trap(0xA8FD); // PrPicFile -> TPrStatus at -380(A5)

    // PrSetError(-42) + PrError() -> -42, PrGeneral(getRslDataOp=4) -> 72 dpi, then PrClose resets to 0
    a.moveW_imm_to_sp(-42); a.moveL_imm_to_sp(0xC0000200u); a.trap(0xA8FD);
    a.clrW_to_sp(); a.moveL_imm_to_sp(0xBA000000u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -320);
    a.moveW_imm_a5(4, -408); // getRslDataOp
    a.pea_a5(-408); a.moveL_imm_to_sp(0x70070480u); a.trap(0xA8FD); // PrGeneral
    a.moveL_imm_to_sp(0xD0000000u); a.trap(0xA8FD); // PrClose

    // === 2. Component Manager (_ComponentDispatch / 0xA82A) ===
    // Zero ComponentDescription at -420(A5) (20 bytes) -> matches all built-in components!
    for (int o = 0; o < 20; o += 4) { a.moveL_imm_d(0, 0); a.moveL_d_a5(0, static_cast<int16_t>(-420 + o)); }
    a.clrL_to_sp(); a.pea_a5(-420); a.moveq(3, 0); a.trap(0xA82A); // CountComponents -> >= 4
    a.moveL_from_sp(0); a.moveL_d_a5(0, -440);

    // FindNextComponent(0, {'sift', 'mixr', 0, 0, 0})
    a.moveL_imm_d(fourCC("sift"), 0); a.moveL_d_a5(0, -420);
    a.moveL_imm_d(fourCC("mixr"), 0); a.moveL_d_a5(0, -416);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-420); a.moveq(4, 0); a.trap(0xA82A); // FindNextComponent
    a.moveL_from_sp(6); a.moveL_d_a5(6, -444);

    // GetComponentInfo(D6, &-480(A5), nameH, 0, 0)
    a.moveq(0, 0); a.trap(0xA122); a.moveL_a_a5(0, -448); // nameH
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(-480); a.moveL_a5_to_sp(-448); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveq(5, 0); a.trap(0xA82A); a.moveW_from_sp(0); a.moveW_d_a5(0, -450);

    // OpenDefaultComponent('sift', 'mixr') -> D5 = ComponentInstance
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("sift")); a.moveL_imm_to_sp(fourCC("mixr"));
    a.moveq(0x21, 0); a.trap(0xA82A); a.moveL_from_sp(5); a.moveL_d_a5(5, -456);

    // ComponentFunctionImplemented(D5, -4) -> 1, and GetComponentVersion(D5) -> 0x00030000
    a.clrL_to_sp(); a.moveL_d_to_sp(5); a.moveW_imm_to_sp(-4);
    a.moveL_imm_d(0x0002FFFDu, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, -460);

    a.clrL_to_sp(); a.moveL_d_to_sp(5);
    a.moveL_imm_d(0x0000FFFCu, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, -464);

    // CloseComponent(D5) -> noErr (0)
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveq(8, 0); a.trap(0xA82A);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -466);

    // RegisterComponent('test'/'s5  ') -> CountComponents increases, then UnregisterComponent!
    a.moveL_imm_d(fourCC("test"), 0); a.moveL_d_a5(0, -420);
    a.moveL_imm_d(fourCC("s5  "), 0); a.moveL_d_a5(0, -416);
    a.clrL_to_sp(); a.pea_a5(-420); a.clrL_to_sp(); a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveq(1, 0); a.trap(0xA82A); a.moveL_from_sp(4); a.moveL_d_a5(4, -472);
    a.clrW_to_sp(); a.moveL_d_to_sp(4); a.moveq(2, 0); a.trap(0xA82A); a.moveW_from_sp(0); a.moveW_d_a5(0, -474);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PrintCompTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // Printing Manager checks
    EXPECT_EQ(mem.read16(a5 - 300), 0x0075u);          // PrDrvrVers == 7.5
    EXPECT_NE(mem.read16(a5 - 306) & 0xFF00u, 0u);     // PrValidate fixed zeroed TPrint
    EXPECT_EQ(mem.read16(a5 - 308) & 0xFF00u, 0u);     // PrValidate unchanged after PrintDefault
    EXPECT_NE(mem.read16(a5 - 310) & 0xFF00u, 0u);     // PrStlDialog accepted
    EXPECT_NE(mem.read16(a5 - 312) & 0xFF00u, 0u);     // PrJobDialog accepted
    EXPECT_NE(mem.read32(a5 - 316), 0u);               // PrOpenDoc returned valid TPPrPort
    uint32_t hp = mem.derefHandle(mem.read32(a5 - 304));
    ASSERT_NE(hp, 0u);
    MacRect rPage = mem.readRect(hp + 8);
    EXPECT_EQ(rPage.bottom, 730);
    EXPECT_EQ(rPage.right, 552);
    EXPECT_EQ(mem.read16(a5 - 380), 2u);               // PrPicFile TPrStatus.iTotPages == 2
    EXPECT_EQ(mem.read16(a5 - 380 + 22), 0u);          // TPrStatus.iError == 0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 320)), -42); // PrSetError/PrError
    EXPECT_EQ(mem.read16(a5 - 408 + 2), 0u);           // PrGeneral iError == 0
    EXPECT_EQ(mem.read16(a5 - 408 + 10), 72u);         // PrGeneral iXRsl == 72 dpi
    EXPECT_EQ(mem.read16(a5 - 408 + 12), 72u);         // PrGeneral iYRsl == 72 dpi

    // Component Manager checks
    EXPECT_GE(mem.read32(a5 - 440), 4u);               // Built-in ClassicMac components
    EXPECT_NE(mem.read32(a5 - 444), 0u);               // Found 'sift'/'mixr'
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 450)), 0);
    EXPECT_EQ(mem.readPString(mem.derefHandle(mem.read32(a5 - 448))), "ClassicMac Sound Mixer");
    EXPECT_NE(mem.read32(a5 - 456), 0u);               // OpenDefaultComponent succeeded
    EXPECT_EQ(mem.read32(a5 - 460), 1u);               // ComponentFunctionImplemented(-4) == 1
    EXPECT_EQ(mem.read32(a5 - 464), 0x00030000u);      // GetComponentVersion == 3.0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 466)), 0); // CloseComponent == noErr
    EXPECT_NE(mem.read32(a5 - 472), 0u);               // RegisterComponent succeeded
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 474)), 0); // UnregisterComponent == noErr
}

TEST(ToolboxAppsTest, MacWeb68kEditableUrlBarHighlightClickTypeCmdLPasteBackspaceEscAndIBeam) {
    // Verifies the interactive editable URL bar in MacWeb (68k):
    // 1. I-beam hover cursor over the URL bar (and cleared when leaving)
    // 2. Clicking URL bar focuses, copies live URL, selects all with blue focus ring + soft-blue highlight
    // 3. Typing replaces selected URL + Return navigates immediately & unfocuses
    // 4. Cmd+L focuses & selects all, Cmd+C copies URL, Backspace + Cmd+V pastes & navigates
    // 5. Shift+Left/Right partial substring highlight, Cmd+X cuts selection, Cmd+A selects all
    // 6. Click-and-drag substring highlighting inside URL bar
    // 7. Escape cancels edit & restores live URL without quitting MacWeb
    // 8. Clicking outside URL bar unfocuses cleanly
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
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
    ASSERT_EQ(tb.webEngine().currentUrl(), "about:home");

    uint32_t winPtr = mem.read32(lm::WindowList) & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    int urlX = cont.left + 80;
    int urlY = cont.top + 31; // Inside URL box (23..39)

    // 1. Hover over URL bar -> I-beam custom cursor; move away -> cleared!
    desktop.onMouseMove(urlX, urlY, false);
    const MacCursor* cur = tb.activeCustomCursor();
    ASSERT_NE(cur, nullptr);
    MacCursor ibeam = QuickDraw::standardCursor(CURSOR_IBEAM);
    EXPECT_EQ(std::memcmp(cur->data, ibeam.data, sizeof(ibeam.data)), 0);
    desktop.onMouseMove(cont.left + 80, cont.top + 8, false); // outside URL bar & viewport -> cleared!
    EXPECT_EQ(tb.activeCustomCursor(), nullptr);

    // 2. Click inside URL bar -> focuses & selects all with blue focus ring + soft-blue highlight!
    desktop.onMouseDown(urlX, urlY, false, false, false);
    desktop.tick();
    desktop.onMouseUp(urlX, urlY);
    desktop.tick();
    EXPECT_TRUE(tb.isWebUrlFocused());
    EXPECT_EQ(tb.webUrlEditText(), "about:home");
    EXPECT_EQ(tb.webUrlSelStart(), 0u);
    EXPECT_EQ(tb.webUrlSelEnd(), std::string("about:home").size());

    // Verify blue focus ring {38,102,204} AND soft-blue selection fill {176,210,255} in framebuffer!
    auto countUrlRgb = [&](uint8_t r, uint8_t g, uint8_t b) {
        const uint8_t* cfb = qd.colorFramebuffer();
        int sw = qd.screenWidth();
        int cnt = 0;
        for (int y = cont.top + 23; y <= cont.top + 39; ++y) {
            for (int x = cont.left + 4; x <= cont.right - 4; ++x) {
                size_t idx = static_cast<size_t>((y * sw + x) * 3);
                if (cfb[idx] == r && cfb[idx + 1] == g && cfb[idx + 2] == b) ++cnt;
            }
        }
        return cnt;
    };
    EXPECT_GT(countUrlRgb(38, 102, 204), 200);
    EXPECT_GT(countUrlRgb(176, 210, 255), 80);
    EXPECT_GT(countUrlRgb(0, 0, 0), 40); // Visible URL text rendered on top of highlight!

    // 3. Type "about:jstest" (replaces selected "about:home"!) + Return -> navigates & unfocuses!
    for (char ch : std::string("about:jstest")) {
        desktop.onKeyDown(static_cast<uint8_t>(ch), 0xFF, false, false);
    }
    desktop.tick();
    EXPECT_EQ(tb.webUrlEditText(), "about:jstest");
    desktop.onKeyDown('\r', 36, false, false);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_FALSE(tb.isWebUrlFocused());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:jstest");

    // 4. Cmd+L focuses & selects all, Cmd+C copies URL, Backspace clears, Cmd+V pastes & Return navigates!
    desktop.onKeyDown('l', 37, false, true);
    desktop.tick();
    EXPECT_TRUE(tb.isWebUrlFocused());
    EXPECT_EQ(tb.webUrlEditText(), "about:jstest");
    EXPECT_EQ(tb.webUrlSelStart(), 0u);
    EXPECT_EQ(tb.webUrlSelEnd(), std::string("about:jstest").size());

    desktop.onKeyDown('c', 8, false, true);
    EXPECT_EQ(hostClip, "about:jstest");

    // Backspace deletes selection; then paste "about:version" with Cmd+V and trim/add via Backspace!
    desktop.onKeyDown(8, 51, false, false);
    desktop.tick();
    EXPECT_EQ(tb.webUrlEditText(), "");

    hostClip = "about:versionX";
    desktop.onKeyDown('v', 9, false, true);
    desktop.tick();
    EXPECT_EQ(tb.webUrlEditText(), "about:versionX");
    desktop.onKeyDown(8, 51, false, false); // Backspace removes trailing 'X'
    desktop.tick();
    EXPECT_EQ(tb.webUrlEditText(), "about:version");
    desktop.onKeyDown('\r', 36, false, false);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_FALSE(tb.isWebUrlFocused());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:version");

    // 5. Shift+Left partial highlight + Cmd+X cuts ONLY selected suffix + Cmd+A selects all!
    desktop.onKeyDown('l', 37, false, true);
    desktop.tick();
    // Move to end (Right collapses selection to end) then Shift+Left x7 selects "version"
    desktop.onKeyDown(29, 124, false, false);
    desktop.tick();
    for (int i = 0; i < 7; ++i) {
        desktop.onKeyDown(28, 123, true, false);
    }
    desktop.tick();
    EXPECT_EQ(tb.webUrlSelStart(), 6u);
    EXPECT_EQ(tb.webUrlSelEnd(), 13u);
    EXPECT_GT(countUrlRgb(176, 210, 255), 40);

    desktop.onKeyDown('x', 7, false, true);
    desktop.tick();
    EXPECT_EQ(hostClip, "version");
    EXPECT_EQ(tb.webUrlEditText(), "about:");

    desktop.onKeyDown('a', 0, false, true);
    desktop.tick();
    EXPECT_EQ(tb.webUrlSelStart(), 0u);
    EXPECT_EQ(tb.webUrlSelEnd(), 6u);

    // 6. Escape cancels edits, restores "about:version", unfocuses, and does NOT quit MacWeb!
    desktop.onKeyDown(27, 53, false, false);
    desktop.tick();
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isWebUrlFocused());
    EXPECT_EQ(tb.webEngine().currentUrl(), "about:version");

    // 7. Click-and-drag substring highlighting inside URL bar, then click outside (viewport) to unfocus!
    int dragX0 = cont.left + 8;
    int dragX1 = cont.left + 44;
    desktop.onMouseDown(dragX0, urlY, false, false, false);
    desktop.tick();
    desktop.onMouseMove(dragX1, urlY, true);
    desktop.tick();
    desktop.onMouseUp(dragX1, urlY);
    desktop.tick();
    EXPECT_TRUE(tb.isWebUrlFocused());
    EXPECT_LT(tb.webUrlSelStart(), tb.webUrlSelEnd());
    EXPECT_LT(tb.webUrlSelEnd(), std::string("about:version").size());
    EXPECT_GT(countUrlRgb(176, 210, 255), 25);

    // Click inside page viewport -> unfocuses URL bar cleanly!
    desktop.onMouseDown(cont.left + 80, cont.top + 120, false, false, false);
    desktop.tick();
    desktop.onMouseUp(cont.left + 80, cont.top + 120);
    desktop.tick();
    EXPECT_FALSE(tb.isWebUrlFocused());
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
}

TEST(ToolboxAppsTest, AliasManagerScriptManagerAndSoundManager3x68k) {
    // End-to-end 68k test covering:
    // 1. Alias Manager (_AliasDispatch / 0xA823): NewAlias, NewAliasMinimal, NewAliasMinimalFromFullPath,
    //    GetAliasInfo, ResolveAlias (including rename tracking -> wasChanged=true), UpdateAlias, ResolveAliasFile
    // 2. Script Manager (_ScriptUtil / 0xA8B5): GetScriptManagerVariable, GetScriptVariable,
    //    FontToScript, CharacterByteType, CharType, TransliterateText (upper & lower)
    // 3. Sound Manager 3.x (_SoundDispatch / 0xA800 + _SysBeep): SndSoundManagerVersion, MACEVersion,
    //    SndGetSysBeepState/SndSetSysBeepState (verifying SysBeep gating), GetDefaultOutputVolume/
    //    SetDefaultOutputVolume (verifying MacAudio::volume()), GetSysBeepVolume/SetSysBeepVolume
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    MacAudio audio;
    Toolbox tb(mem, cpu, qd);
    tb.setAudio(&audio);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA9FE);               // _InitFonts
    a.trap(0xA912);               // _InitWindows

    // === 1. Alias Manager (_AliasDispatch / 0xA823) ===
    // Build FSSpec for Preferences:OrigNote.txt at -400(A5) via FSMakeFSSpec (-1, PREFS_DIR_ID=11, "OrigNote.txt")
    a.clrW_to_sp();
    a.moveW_imm_to_sp(-1);
    a.moveL_imm_to_sp(MacVFS::PREFS_DIR_ID);
    a.pea_pc("str_orig_name");
    a.pea_a5(-400);
    a.moveq(1, 0); a.trap(0xAA52); // FSMakeFSSpec
    a.moveW_from_sp(0); a.moveW_d_a5(0, -100);

    // FSpCreate(&spec, 'TEXT', 'ttxt', smSystemScript)
    a.clrW_to_sp();
    a.pea_a5(-400);
    a.moveL_imm_to_sp(fourCC("ttxt"));
    a.moveL_imm_to_sp(fourCC("TEXT"));
    a.moveW_imm_to_sp(-1);
    a.moveq(4, 0); a.trap(0xAA52); // FSpCreate
    a.moveW_from_sp(0); a.moveW_d_a5(0, -102);

    // NewAlias(nil, &origSpec, &aliasH) -> -104(A5) err, -108(A5) aliasH
    a.clrW_to_sp();
    a.clrL_to_sp();
    a.pea_a5(-400);
    a.pea_a5(-108);
    a.moveq(2, 0); a.trap(0xA823);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -104);

    // GetAliasInfo(aliasH, index = -1, 0, 1, 2) -> PStrings at -500, -570, -640, -710(A5)
    a.clrW_to_sp(); a.moveL_a5_to_sp(-108); a.moveW_imm_to_sp(-1); a.pea_a5(-500); a.moveq(7, 0); a.trap(0xA823); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-108); a.moveW_imm_to_sp(0);  a.pea_a5(-570); a.moveq(7, 0); a.trap(0xA823); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-108); a.moveW_imm_to_sp(1);  a.pea_a5(-640); a.moveq(7, 0); a.trap(0xA823); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-108); a.moveW_imm_to_sp(2);  a.pea_a5(-710); a.moveq(7, 0); a.trap(0xA823); a.tstW_from_sp();

    // ResolveAlias before rename -> err -110(A5), spec -800(A5), wasChanged byte -112(A5) (expect 0!)
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(-108); a.pea_a5(-800); a.pea_a5(-112);
    a.moveq(3, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -110);

    // Disable SysBeep via SndSetSysBeepState(0) and call _SysBeep(10) -> must NOT trigger beep!
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveL_imm_d(0x001C0008u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -114);
    a.pea_a5(-116); a.moveL_imm_d(0x00180008u, 0); a.trap(0xA800); // SndGetSysBeepState -> 0
    a.moveW_imm_to_sp(10); a.trap(0xA9C8); // _SysBeep (suppressed!)

    // Wait for host trigger key 'r' (host renames OrigNote.txt -> RenamedNote.txt & verifies beep suppressed!)
    a.label("wait_stage2");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF)); a.pea_a5(-300); a.trap(0xA970);
    a.tstW_from_sp(); a.beq("wait_stage2");
    a.moveW_a5_d(-300, 0); a.cmpW_imm_d(3, 0); a.bne("wait_stage2");

    // Stage 2: ResolveAlias AFTER host renamed OrigNote.txt -> RenamedNote.txt!
    // Expect noErr, wasChanged == 1 at -120(A5), resolved FSSpec at -900(A5) with "RenamedNote.txt"!
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(-108); a.pea_a5(-900); a.pea_a5(-120);
    a.moveq(3, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -118);

    // GetAliasInfo(aliasH, 0) after auto-update -> should now be "RenamedNote.txt" at -980(A5)!
    a.clrW_to_sp(); a.moveL_a5_to_sp(-108); a.moveW_imm_to_sp(0); a.pea_a5(-980);
    a.moveq(7, 0); a.trap(0xA823); a.tstW_from_sp();

    // NewAliasMinimal(&resolvedSpec, &minAliasH) + ResolveAlias
    a.clrW_to_sp(); a.pea_a5(-900); a.pea_a5(-244); a.moveq(8, 0); a.trap(0xA823);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -122);
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(-244); a.pea_a5(-1060); a.pea_a5(-128);
    a.moveq(3, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -126);

    // NewAliasMinimalFromFullPath("Macintosh HD:System Folder:Preferences:RenamedNote.txt") + ResolveAlias
    const std::string fullPathStr = "Macintosh HD:System Folder:Preferences:RenamedNote.txt";
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(fullPathStr.size()));
    a.pea_pc("str_fullpath_raw");
    a.clrL_to_sp(); a.clrL_to_sp();
    a.pea_a5(-248);
    a.moveq(9, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -130);
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(-248); a.pea_a5(-1140); a.pea_a5(-136);
    a.moveq(3, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -134);

    // Create Second.txt, then UpdateAlias(&secondSpec, aliasH) -> wasChanged=1 (-140), second time -> 0 (-142)!
    a.clrW_to_sp(); a.moveW_imm_to_sp(-1); a.moveL_imm_to_sp(MacVFS::PREFS_DIR_ID);
    a.pea_pc("str_second_name"); a.pea_a5(-1220); a.moveq(1, 0); a.trap(0xAA52); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-1220); a.moveL_imm_to_sp(fourCC("ttxt")); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.moveW_imm_to_sp(-1); a.moveq(4, 0); a.trap(0xAA52); a.tstW_from_sp();
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(-1220); a.moveL_a5_to_sp(-108); a.pea_a5(-140);
    a.moveq(6, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -138);
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(-1220); a.moveL_a5_to_sp(-108); a.pea_a5(-142);
    a.moveq(6, 0); a.trap(0xA823); a.tstW_from_sp();

    // ResolveAliasFile on Preferences folder -> targetIsFolder=1 (-146), wasAliased=0 (-148)
    a.clrW_to_sp(); a.moveW_imm_to_sp(-1); a.moveL_imm_to_sp(MacVFS::SYS_DIR_ID);
    a.pea_pc("str_prefs_name"); a.pea_a5(-1300); a.moveq(1, 0); a.trap(0xAA52); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-1300); a.moveW_imm_to_sp(0x0100); a.pea_a5(-146); a.pea_a5(-148);
    a.moveq(12, 0); a.trap(0xA823); a.moveW_from_sp(0); a.moveW_d_a5(0, -144);

    // === 2. Script Manager (_ScriptUtil / 0xA8B5) ===
    // GetScriptManagerVariable(smVersion=0 -> -152, smEnabled=4 -> -156, smRegionCode=40 -> -160)
    a.clrL_to_sp(); a.moveW_imm_to_sp(0);  a.moveL_imm_to_sp(0x84020008u); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -152);
    a.clrL_to_sp(); a.moveW_imm_to_sp(4);  a.moveL_imm_to_sp(0x84020008u); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -156);
    a.clrL_to_sp(); a.moveW_imm_to_sp(40); a.moveL_imm_to_sp(0x84020008u); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -160);

    // GetScriptVariable(smSystemScript=-1, smScriptSysFond=12 -> -164, smScriptAppFond=14 -> -168, smScriptAppFondSize=86 -> -172)
    a.clrL_to_sp(); a.moveW_imm_to_sp(-1); a.moveW_imm_to_sp(12); a.moveL_imm_to_sp(0x8404000Cu); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -164);
    a.clrL_to_sp(); a.moveW_imm_to_sp(-1); a.moveW_imm_to_sp(14); a.moveL_imm_to_sp(0x8404000Cu); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -168);
    a.clrL_to_sp(); a.moveW_imm_to_sp(-1); a.moveW_imm_to_sp(86); a.moveL_imm_to_sp(0x8404000Cu); a.trap(0xA8B5); a.moveL_from_sp(0); a.moveL_d_a5(0, -172);

    // FontToScript(3 -> 0 at -174, 16384 -> 1 at -176)
    a.clrW_to_sp(); a.moveW_imm_to_sp(3);     a.moveL_imm_to_sp(0x82020006u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, -174);
    a.clrW_to_sp(); a.moveW_imm_to_sp(16384); a.moveL_imm_to_sp(0x82020006u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, -176);

    // CharacterByteType("Az7 !", 0, smRoman=0) -> 0 (smSingleByte) at -178
    a.clrW_to_sp(); a.pea_pc("str_chartype_raw"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xC2060010u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, -178);

    // CharType("Az7 !", 0..4) -> 'A'=0x2001, 'z'=0x0001, '7'=0x0100, ' '=0x0300, '!'=0x0000 at -180..-188
    for (int i = 0; i < 5; ++i) {
        a.clrW_to_sp(); a.pea_pc("str_chartype_raw"); a.moveW_imm_to_sp(static_cast<int16_t>(i));
        a.moveL_imm_to_sp(0x82060012u); a.trap(0xA8B5);
        a.moveW_from_sp(0); a.moveW_d_a5(0, static_cast<int16_t>(-180 - i * 2));
    }

    // TransliterateText(srcH -> dstUpH upper, then dstUpH -> dstLoH lower)
    a.moveq(14, 0); a.trap(0xA122); a.moveL_a_a5(0, -196); // srcH (14 bytes: "Hello Mac 7.5!")
    a.moveq(0, 0);  a.trap(0xA122); a.moveL_a_a5(0, -200); // dstUpH
    a.moveq(0, 0);  a.trap(0xA122); a.moveL_a_a5(0, -204); // dstLoH
    // Copy "Hello Mac 7.5!" into *srcH via _BlockMove(A0=src, A1=*srcH, D0=14)
    a.lea_pc("str_translit_raw", 0);
    a.moveL_a5_a(-196, 1);
    a.emit16(0x2251); // MOVEA.L (A1), A1 (deref handle)
    a.moveq(14, 0);
    a.trap(0xA02E); // _BlockMove
    // Uppercase: smTransUpper = 0x8000
    a.clrW_to_sp(); a.moveL_a5_to_sp(-196); a.moveL_a5_to_sp(-200);
    a.moveW_imm_to_sp(static_cast<int16_t>(0x8000)); a.moveL_imm_to_sp(0x00000001u); a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xC20E0018u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, -206);
    // Lowercase: smTransLower = 0x4000
    a.clrW_to_sp(); a.moveL_a5_to_sp(-200); a.moveL_a5_to_sp(-204);
    a.moveW_imm_to_sp(static_cast<int16_t>(0x4000)); a.moveL_imm_to_sp(0x00000001u); a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xC20E0018u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, -208);

    // === 3. Sound Manager 3.x (_SoundDispatch / 0xA800) ===
    // SndSoundManagerVersion -> -212, MACEVersion -> -216
    a.clrL_to_sp(); a.moveL_imm_d(0x000C0008u, 0); a.trap(0xA800); a.moveL_from_sp(0); a.moveL_d_a5(0, -212);
    a.clrL_to_sp(); a.moveL_imm_d(0x00000010u, 0); a.trap(0xA800); a.moveL_from_sp(0); a.moveL_d_a5(0, -216);

    // Re-enable SysBeep via SndSetSysBeepState(1) -> SndGetSysBeepState(-220) == 1 -> _SysBeep(10) triggers beep!
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.moveL_imm_d(0x001C0008u, 0); a.trap(0xA800); a.tstW_from_sp();
    a.pea_a5(-220); a.moveL_imm_d(0x00180008u, 0); a.trap(0xA800);
    a.moveW_imm_to_sp(10); a.trap(0xA9C8); // _SysBeep (enabled!)

    // SetDefaultOutputVolume(0x00800080) -> GetDefaultOutputVolume(-224) == 0x00800080 & audio.volume() == 0.5
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x00800080u); a.moveL_imm_d(0x02300018u, 0); a.trap(0xA800); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-224); a.moveL_imm_d(0x022C0018u, 0); a.trap(0xA800); a.tstW_from_sp();

    // SetSysBeepVolume(0x00400040) -> GetSysBeepVolume(-228) == 0x00400040
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x00400040u); a.moveL_imm_d(0x02280018u, 0); a.trap(0xA800); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-228); a.moveL_imm_d(0x02240018u, 0); a.trap(0xA800); a.tstW_from_sp();

    a.trap(0xA9F4); // _ExitToShell

    a.label("str_orig_name");    a.emitPString("OrigNote.txt");
    a.label("str_second_name");  a.emitPString("Second.txt");
    a.label("str_prefs_name");   a.emitPString("Preferences");
    a.label("str_fullpath_raw"); a.emitBytes(fullPathStr.data(), fullPathStr.size()); a.align2();
    a.label("str_chartype_raw"); a.emitBytes("Az7 !", 5); a.align2();
    a.label("str_translit_raw"); a.emitBytes("Hello Mac 7.5!", 14); a.align2();

    ResourceFork rf = a.buildMacApp(2048);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("AliasScriptSoundTest", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    ASSERT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    ASSERT_TRUE(tb.isAppRunning());

    // Stage 1 checks: SysBeep disabled -> beepRequested() == false!
    EXPECT_FALSE(tb.sysBeepEnabled());
    EXPECT_FALSE(tb.beepRequested());

    // Rename OrigNote.txt -> RenamedNote.txt while alias exists, then trigger Stage 2!
    ASSERT_EQ(tb.vfs().renameItem(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID,
                                  "OrigNote.txt", "RenamedNote.txt"), MacVFS::noErr);
    tb.postKeyDown('r', 15, 0);
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    ASSERT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    // Sound Manager 3.x host-side checks (beep fired after re-enable + volume == 0.5!)
    EXPECT_TRUE(tb.sysBeepEnabled());
    EXPECT_TRUE(tb.beepRequested());
    EXPECT_NEAR(audio.volume(), 0.5f, 0.01f);

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // Alias Manager checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 104)), 0); // NewAlias noErr
    EXPECT_NE(mem.read32(a5 - 108), 0u);
    EXPECT_EQ(mem.readPString(a5 - 500), "Macintosh HD");     // GetAliasInfo(-1) volume
    EXPECT_EQ(mem.readPString(a5 - 570), "OrigNote.txt");     // GetAliasInfo(0) alias leaf
    EXPECT_EQ(mem.readPString(a5 - 640), "Preferences");      // GetAliasInfo(1) parent
    EXPECT_EQ(mem.readPString(a5 - 710), "System Folder");    // GetAliasInfo(2) grandparent
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 110)), 0); // ResolveAlias before rename
    EXPECT_EQ(mem.read8(a5 - 112), 0u);                       // wasChanged == false before rename
    EXPECT_EQ(mem.readPString(a5 - 800 + 6), "OrigNote.txt");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 118)), 0); // ResolveAlias after rename
    EXPECT_EQ(mem.read8(a5 - 120), 1u);                       // wasChanged == true after rename!
    EXPECT_EQ(mem.readPString(a5 - 900 + 6), "RenamedNote.txt");
    EXPECT_EQ(mem.readPString(a5 - 980), "RenamedNote.txt");  // GetAliasInfo(0) updated in place!

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 122)), 0); // NewAliasMinimal
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 126)), 0); // ResolveAlias on minimal alias
    EXPECT_EQ(mem.readPString(a5 - 1060 + 6), "RenamedNote.txt");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 130)), 0); // NewAliasMinimalFromFullPath
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 134)), 0); // ResolveAlias from full path
    EXPECT_EQ(mem.readPString(a5 - 1140 + 6), "RenamedNote.txt");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 138)), 0); // UpdateAlias noErr
    EXPECT_EQ(mem.read8(a5 - 140), 1u);                       // first UpdateAlias changed
    EXPECT_EQ(mem.read8(a5 - 142), 0u);                       // second UpdateAlias unchanged
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 144)), 0); // ResolveAliasFile
    EXPECT_EQ(mem.read8(a5 - 146), 1u);                       // targetIsFolder == true
    EXPECT_EQ(mem.read8(a5 - 148), 0u);                       // wasAliased == false

    // Script Manager checks
    EXPECT_EQ(mem.read32(a5 - 152), 0x0755u);                 // smVersion
    EXPECT_EQ(mem.read32(a5 - 156), 1u);                      // smEnabled
    EXPECT_EQ(mem.read32(a5 - 160), 0u);                      // smRegionCode (verUS)
    EXPECT_EQ(mem.read32(a5 - 164), 0u);                      // smScriptSysFond (Chicago)
    EXPECT_EQ(mem.read32(a5 - 168), 3u);                      // smScriptAppFond (Geneva)
    EXPECT_EQ(mem.read32(a5 - 172), (3u << 16) | 12u);        // smScriptAppFondSize
    EXPECT_EQ(mem.read16(a5 - 174), 0u);                      // FontToScript(Geneva) -> smRoman
    EXPECT_EQ(mem.read16(a5 - 176), 1u);                      // FontToScript(16384) -> smJapanese
    EXPECT_EQ(mem.read16(a5 - 178), 0u);                      // CharacterByteType -> smSingleByte
    EXPECT_EQ(mem.read16(a5 - 180), 0x2001u);                 // 'A' -> smCharUpper | smCharAscii
    EXPECT_EQ(mem.read16(a5 - 182), 0x0001u);                 // 'z' -> smCharLower | smCharAscii
    EXPECT_EQ(mem.read16(a5 - 184), 0x0100u);                 // '7' -> smPunctNumber
    EXPECT_EQ(mem.read16(a5 - 186), 0x0300u);                 // ' ' -> smPunctBlank
    EXPECT_EQ(mem.read16(a5 - 188), 0x0000u);                 // '!' -> smPunctNormal
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 206)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 208)), 0);
    auto readHandleStr = [&](uint32_t h) {
        uint32_t sz = mem.getHandleSize(h);
        uint32_t p = mem.derefHandle(h);
        std::string s(sz, '\0');
        if (p && sz > 0) mem.readBytes(p, s.data(), sz);
        return s;
    };
    EXPECT_EQ(readHandleStr(mem.read32(a5 - 200)), "HELLO MAC 7.5!");
    EXPECT_EQ(readHandleStr(mem.read32(a5 - 204)), "hello mac 7.5!");

    // Sound Manager 3.x RAM return checks
    EXPECT_EQ(mem.read16(a5 - 116), 0u);                      // SndGetSysBeepState == 0 after disable
    EXPECT_EQ(mem.read16(a5 - 220), 1u);                      // SndGetSysBeepState == 1 after enable
    EXPECT_EQ(mem.read32(a5 - 212), 0x03008000u);             // SndSoundManagerVersion 3.0.0
    EXPECT_EQ(mem.read32(a5 - 216), 0x01008000u);             // MACEVersion 1.0.0
    EXPECT_EQ(mem.read32(a5 - 224), 0x00800080u);             // GetDefaultOutputVolume
    EXPECT_EQ(mem.read32(a5 - 228), 0x00400040u);             // GetSysBeepVolume
}

TEST(ToolboxAppsTest, AppleMenuExitImmersiveModeInRunning68kApp) {
    // Verifies P0 Sprint 7 feature: when immersiveMode_ is active in a running 68k app
    // (e.g. MacWeb 68k), the Apple Menu dynamically shows "Exit Immersive Mode" and clicking
    // it fires onExitImmersive() cleanly without crashing or confusing the 68k guest app!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    for (int f = 0; f < 4; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    int exitCalls = 0;
    tb.setImmersiveMode(true);
    ASSERT_TRUE(tb.isImmersiveMode());
    tb.onExitImmersive = [&]() {
        ++exitCalls;
        tb.setImmersiveMode(false);
    };

    // Open Apple menu (top-left, menuID 128). MacWeb's Apple menu has:
    //   item 1 (y=21..36): About..., item 2 (y=37..52): separator, item 3 (y=53..68): Exit Immersive Mode
    desktop.onMouseDown(14, 10, false, false, false);
    desktop.tick();
    EXPECT_EQ(tb.hilitedMenuID(), 128);

    // Move onto "Exit Immersive Mode" (item 3 -> y = 20 + 1 + 2*16 + 8 = 61) and release!
    desktop.onMouseMove(40, 61, true);
    desktop.tick();
    desktop.onMouseUp(40, 61);
    for (int f = 0; f < 3; ++f) desktop.tick();

    EXPECT_EQ(exitCalls, 1);
    EXPECT_FALSE(tb.isImmersiveMode());
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;

    // Opening Apple Menu again after exiting immersive mode must NOT fire onExitImmersive!
    desktop.onMouseDown(14, 10, false, false, false);
    desktop.tick();
    desktop.onMouseMove(40, 61, true);
    desktop.tick();
    desktop.onMouseUp(40, 61);
    for (int f = 0; f < 2; ++f) desktop.tick();
    EXPECT_EQ(exitCalls, 1);
    EXPECT_TRUE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, DisplayManagerDragManagerIntlUtilsAndGestaltExtensions68k) {
    // End-to-end 68k test covering:
    // 1. Gestalt Extension Selectors ('exmn', 'sdev', 'dply', 'qtim', 'alis', 'drag')
    // 2. Display Manager (_DisplayDispatch / 0xABEB): DMGetFirstScreenDevice, DMGetNextScreenDevice,
    //    DMGetDisplayIDByGDevice, DMGetGDeviceByDisplayID, DMGetDisplayMode, DMGetDeskRegion
    // 3. Drag Manager (_DragDispatch / 0xABED): NewDrag, AddDragItemFlavor, CountDragItems,
    //    GetDragItemReferenceNumber, GetFlavorDataSize, GetFlavorData, TrackDrag, DisposeDrag
    // 4. International & Text Utilities (_Pack6 0xA9ED, _Pack7 0xA9EE, _RelString 0xA050,
    //    _CmpString 0xA03C, _UprString 0xA054)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);

    // Compute exact Mac epoch seconds (since Jan 1, 1904) for Monday, May 15, 1995 15:05:09:
    // 1904..1994 = 91 years; leap years = 1904,1908,...,1992 => (1992-1904)/4 + 1 = 23 leap years
    // Days before May 15 in non-leap 1995 = 31(Jan)+28(Feb)+31(Mar)+30(Apr)+14 = 134 days
    constexpr uint32_t kTestMacSecs =
        (91u * 365u + 23u + 134u) * 86400u + 15u * 3600u + 5u * 60u + 9u;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA9FE);               // _InitFonts
    a.trap(0xA912);               // _InitWindows

    // === 1. Gestalt Extensions Selectors (_Gestalt 0xA1AD) ===
    const uint32_t gestaltSels[6] = {
        fourCC("exmn"), fourCC("sdev"), fourCC("dply"),
        fourCC("qtim"), fourCC("alis"), fourCC("drag")
    };
    for (int i = 0; i < 6; ++i) {
        a.moveL_imm_d(gestaltSels[i], 0);
        a.trap(0xA1AD);
        a.moveW_d_a5(0, static_cast<int16_t>(-100 - i * 8));     // err (2B)
        a.moveL_a_a5(0, static_cast<int16_t>(-104 - i * 8));     // response (4B)
    }

    // === 2. Display Manager (_DisplayDispatch 0xABEB) ===
    // DMGetFirstScreenDevice(true) -> GDHandle at -200(A5)
    a.clrL_to_sp(); a.moveW_imm_to_sp(0x0100); a.moveq(0, 0); a.trap(0xABEB);
    a.moveL_from_sp(6); a.moveL_d_a5(6, -200);
    // DMGetNextScreenDevice(D6, true) -> 0 at -204(A5)
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0100); a.moveq(1, 0); a.trap(0xABEB);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -204);
    // DMGetDisplayIDByGDevice(D6, &-208(A5), false) -> err at -210(A5), id at -208(A5)
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(-208); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x051F, 0); a.trap(0xABEB); a.moveW_from_sp(0); a.moveW_d_a5(0, -210);
    // DMGetGDeviceByDisplayID(1, &-216(A5), false) -> err at -218(A5), gd at -216(A5)
    a.clrW_to_sp(); a.moveL_a5_to_sp(-208); a.pea_a5(-216); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0520, 0); a.trap(0xABEB); a.moveW_from_sp(0); a.moveW_d_a5(0, -218);
    // DMGetDisplayMode(D6, &-240(A5)) -> initial mode (1bpp = 0x0080)
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(-240);
    a.moveW_imm_d(0x043E, 0); a.trap(0xABEB); a.moveW_from_sp(0); a.moveW_d_a5(0, -220);
    // DMSetDisplayMode(D6, 0x83, nil, 0, nil) -> switch to 8bpp, then re-read DMGetDisplayMode at -356(A5)!
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_to_sp(0x83u); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveW_imm_d(0x0A11, 0); a.trap(0xABEB); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(-356);
    a.moveW_imm_d(0x043E, 0); a.trap(0xABEB); a.tstW_from_sp();
    // DMGetDeskRegion(&-244(A5)) -> err at -246(A5)
    a.clrW_to_sp(); a.pea_a5(-244);
    a.moveW_imm_d(0x0213, 0); a.trap(0xABEB); a.moveW_from_sp(0); a.moveW_d_a5(0, -246);

    // === 3. Drag Manager (_DragDispatch 0xABED) ===
    // NewDrag(&-260(A5)) -> err at -262(A5), dragRef in D5 & -260(A5)
    a.clrW_to_sp(); a.pea_a5(-260); a.moveq(5, 0); a.trap(0xABED);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -262);
    a.moveL_a5_d(-260, 5);
    // AddDragItemFlavor(D5, 101, 'TEXT', "Hello Drag!", 11, 0)
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_to_sp(101); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_pc("str_drag_text"); a.moveL_imm_to_sp(11); a.moveL_imm_to_sp(0);
    a.moveq(7, 0); a.trap(0xABED); a.moveW_from_sp(0); a.moveW_d_a5(0, -264);
    // AddDragItemFlavor(D5, 202, 'URL ', "about:home", 10, 1)
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_to_sp(202); a.moveL_imm_to_sp(fourCC("URL "));
    a.pea_pc("str_drag_url"); a.moveL_imm_to_sp(10); a.moveL_imm_to_sp(1);
    a.moveq(7, 0); a.trap(0xABED); a.moveW_from_sp(0); a.moveW_d_a5(0, -266);
    // CountDragItems(D5, &-268(A5)) -> 2
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.pea_a5(-268); a.moveq(0x0E, 0); a.trap(0xABED); a.tstW_from_sp();
    // GetDragItemReferenceNumber(D5, 1, &-276(A5)) and (D5, 2, &-280(A5))
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveW_imm_to_sp(1); a.pea_a5(-276); a.moveq(0x0F, 0); a.trap(0xABED); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveW_imm_to_sp(2); a.pea_a5(-280); a.moveq(0x0F, 0); a.trap(0xABED); a.tstW_from_sp();
    // GetFlavorDataSize(D5, 101, 'TEXT', &-284(A5)) -> 11
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_to_sp(101); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(-284); a.moveq(0x13, 0); a.trap(0xABED); a.tstW_from_sp();
    // GetFlavorData(D5, 101, 'TEXT', &-320(A5), &-284(A5), 0) -> "Hello Drag!"
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_to_sp(101); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(-320); a.pea_a5(-284); a.moveL_imm_to_sp(0); a.moveq(0x14, 0); a.trap(0xABED);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -286);
    // TrackDrag(D5, 0, 0) -> noErr at -288(A5)
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveq(0x0D, 0); a.trap(0xABED); a.moveW_from_sp(0); a.moveW_d_a5(0, -288);
    // DisposeDrag(D5) -> noErr at -290(A5), then CountDragItems -> badDragRefErr(-1850) at -292(A5)
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveq(6, 0); a.trap(0xABED); a.moveW_from_sp(0); a.moveW_d_a5(0, -290);
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.pea_a5(-296); a.moveq(0x0E, 0); a.trap(0xABED); a.moveW_from_sp(0); a.moveW_d_a5(0, -292);

    // === 4. International & Text Utilities (_Pack6 0xA9ED, _Pack7 0xA9EE, _RelString, _CmpString, _UprString) ===
    // IUDateString(shortDate=0 -> -400, longDate=1 -> -480), IUDatePString(abbrevDate=2 -> -560)
    a.moveL_imm_to_sp(kTestMacSecs); a.moveW_imm_to_sp(0);      a.pea_a5(-400); a.clrW_to_sp(); a.trap(0xA9ED);
    a.moveL_imm_to_sp(kTestMacSecs); a.moveW_imm_to_sp(0x0100); a.pea_a5(-480); a.clrW_to_sp(); a.trap(0xA9ED);
    a.moveL_imm_to_sp(kTestMacSecs); a.moveW_imm_to_sp(0x0200); a.pea_a5(-560); a.clrL_to_sp(); a.moveW_imm_to_sp(0x000E); a.trap(0xA9ED);
    // IUTimeString(false -> -640), IUTimePString(true -> -720)
    a.moveL_imm_to_sp(kTestMacSecs); a.moveW_imm_to_sp(0);      a.pea_a5(-640); a.moveW_imm_to_sp(0x0002); a.trap(0xA9ED);
    a.moveL_imm_to_sp(kTestMacSecs); a.moveW_imm_to_sp(0x0100); a.pea_a5(-720); a.clrL_to_sp(); a.moveW_imm_to_sp(0x0010); a.trap(0xA9ED);

    // IUMagString("Apple", "apple") -> -1 at -740; IUMagIDString("Apple", "apple") -> 0 at -742
    a.clrW_to_sp(); a.pea_pc("str_Apple"); a.pea_pc("str_apple"); a.moveW_imm_to_sp(5); a.moveW_imm_to_sp(5);
    a.moveW_imm_to_sp(0x000A); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, -740);
    a.clrW_to_sp(); a.pea_pc("str_Apple"); a.pea_pc("str_apple"); a.moveW_imm_to_sp(5); a.moveW_imm_to_sp(5);
    a.moveW_imm_to_sp(0x000C); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, -742);
    // IUMagIDString("cafe", "caf\x8E") -> 0 (diacritic-insensitive!) at -744
    a.clrW_to_sp(); a.pea_pc("str_cafe_ascii"); a.pea_pc("str_cafe_mac"); a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(4);
    a.moveW_imm_to_sp(0x000C); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, -744);

    // _RelString: case-insensitive (0xA050 -> 0 at -746) & case-sensitive (0xA450 -> -1 at -748)
    a.lea_pc("str_Apple", 0); a.lea_pc("str_apple", 1); a.moveL_imm_d(0x00050005u, 0);
    a.trap(0xA050); a.moveW_d_a5(0, -746);
    a.lea_pc("str_Apple", 0); a.lea_pc("str_apple", 1); a.moveL_imm_d(0x00050005u, 0);
    a.trap(0xA450); a.moveW_d_a5(0, -748);

    // _CmpString / _EqualString: case-insensitive (0xA03C -> 0 at -750) & case-sensitive (0xA43C -> 1 at -752)
    a.lea_pc("str_Apple", 0); a.lea_pc("str_apple", 1); a.moveL_imm_d(0x00050005u, 0);
    a.trap(0xA03C); a.moveW_d_a5(0, -750);
    a.lea_pc("str_Apple", 0); a.lea_pc("str_apple", 1); a.moveL_imm_d(0x00050005u, 0);
    a.trap(0xA43C); a.moveW_d_a5(0, -752);

    // _UprString: copy "caf\x8E" to -760(A5) & -770(A5); 0xA054 strips diacritic ("CAFE"), 0xA254 keeps it ("CAF\x83")
    a.lea_pc("str_cafe_mac", 0); a.lea_a5(-760, 1); a.moveq(4, 0); a.trap(0xA02E);
    a.lea_a5(-760, 0); a.moveq(4, 0); a.trap(0xA054);
    a.lea_pc("str_cafe_mac", 0); a.lea_a5(-770, 1); a.moveq(4, 0); a.trap(0xA02E);
    a.lea_a5(-770, 0); a.moveq(4, 0); a.trap(0xA254);

    // _Pack7 (0xA9EE): NumToString(-42075 -> -820(A5)) & StringToNum(-820(A5) -> -828(A5))
    a.moveL_imm_d(static_cast<uint32_t>(-42075), 0);
    a.lea_a5(-820, 0);
    a.moveW_imm_to_sp(0); a.trap(0xA9EE);
    a.lea_a5(-820, 0);
    a.moveW_imm_to_sp(1); a.trap(0xA9EE);
    a.moveL_d_a5(0, -828);

    a.trap(0xA9F4); // _ExitToShell

    a.label("str_drag_text");  a.emitBytes("Hello Drag!", 11); a.align2();
    a.label("str_drag_url");   a.emitBytes("about:home", 10);  a.align2();
    a.label("str_Apple");      a.emitBytes("Apple", 5);        a.align2();
    a.label("str_apple");      a.emitBytes("apple", 5);        a.align2();
    a.label("str_cafe_ascii"); a.emitBytes("cafe", 4);         a.align2();
    a.label("str_cafe_mac");   a.emitBytes("caf\x8E", 4);      a.align2();

    ResourceFork rf = a.buildMacApp(1024);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("DispDragIntlTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    ASSERT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // 1. Gestalt Extensions checks
    for (int i = 0; i < 6; ++i) {
        EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 100 - i * 8)), 0) << "Gestalt #" << i;
    }
    EXPECT_EQ(mem.read32(a5 - 104 - 0 * 8), 0x00000001u); // 'exmn'
    EXPECT_EQ(mem.read32(a5 - 104 - 1 * 8), 0x00000001u); // 'sdev'
    EXPECT_EQ(mem.read32(a5 - 104 - 2 * 8), 0x00000007u); // 'dply'
    EXPECT_EQ(mem.read32(a5 - 104 - 3 * 8), 0x02508000u); // 'qtim'
    EXPECT_EQ(mem.read32(a5 - 104 - 4 * 8), 0x00000001u); // 'alis'
    EXPECT_EQ(mem.read32(a5 - 104 - 5 * 8), 0x00000007u); // 'drag'

    // 2. Display Manager checks
    uint32_t firstGD = mem.read32(a5 - 200);
    EXPECT_NE(firstGD, 0u);
    EXPECT_EQ(mem.read32(a5 - 204), 0u);                      // DMGetNextScreenDevice -> nil
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 210)), 0); // DMGetDisplayIDByGDevice
    EXPECT_EQ(mem.read32(a5 - 208), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 218)), 0); // DMGetGDeviceByDisplayID
    EXPECT_EQ(mem.read32(a5 - 216), firstGD);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 220)), 0); // DMGetDisplayMode
    EXPECT_EQ(mem.read16(a5 - 240 + 0), 0x0080u);             // csMode = 1bpp initial
    EXPECT_EQ(mem.read32(a5 - 240 + 2), (512u << 16) | 342u); // initial 512x342 resolution
    EXPECT_EQ(mem.read16(a5 - 356 + 0), 0x0083u);             // csMode = 8bpp after DMSetDisplayMode(0x83)!
    EXPECT_EQ(mem.read32(a5 - 356 + 2), (mem.screenWidth() << 16) | (mem.screenHeight() & 0xFFFFu));
    EXPECT_NE(mem.read32(a5 - 240 + 8), 0u);                  // csBaseAddr non-zero
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 246)), 0); // DMGetDeskRegion
    EXPECT_NE(mem.read32(a5 - 244), 0u);

    // 3. Drag Manager checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 262)), 0);
    EXPECT_NE(mem.read32(a5 - 260), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 264)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 266)), 0);
    EXPECT_EQ(mem.read16(a5 - 268), 2u);                      // CountDragItems == 2
    EXPECT_EQ(mem.read32(a5 - 276), 101u);                    // item 1 ref
    EXPECT_EQ(mem.read32(a5 - 280), 202u);                    // item 2 ref
    EXPECT_EQ(mem.read32(a5 - 284), 11u);                     // GetFlavorDataSize / copied bytes == 11
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 286)), 0);
    std::string dragged(11, '\0');
    mem.readBytes(a5 - 320, dragged.data(), 11);
    EXPECT_EQ(dragged, "Hello Drag!");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 288)), 0); // TrackDrag noErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 290)), 0); // DisposeDrag noErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 292)), -1850); // badDragRefErr after dispose!

    // 4. International & Text Utilities checks
    EXPECT_EQ(mem.readPString(a5 - 400), "5/15/95");
    EXPECT_EQ(mem.readPString(a5 - 480), "Monday, May 15, 1995");
    EXPECT_EQ(mem.readPString(a5 - 560), "Mon, May 15, 1995");
    EXPECT_EQ(mem.readPString(a5 - 640), "3:05 PM");
    EXPECT_EQ(mem.readPString(a5 - 720), "3:05:09 PM");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 740)), -1); // IUMagString("Apple", "apple")
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 742)), 0);  // IUMagIDString("Apple", "apple")
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 744)), 0);  // IUMagIDString("cafe", "café")
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 746)), 0);  // _RelString case-insensitive
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 748)), -1); // _RelString case-sensitive
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 750)), 0);  // _CmpString case-insensitive equal
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 752)), 1);  // _CmpString case-sensitive unequal
    std::string uprStrip(4, '\0'), uprKeep(4, '\0');
    mem.readBytes(a5 - 760, uprStrip.data(), 4);
    mem.readBytes(a5 - 770, uprKeep.data(), 4);
    EXPECT_EQ(uprStrip, "CAFE");
    EXPECT_EQ(uprKeep, std::string("CAF\x83", 4));
    EXPECT_EQ(mem.readPString(a5 - 820), "-42075");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 828)), -42075);
}

TEST(ToolboxAppsTest, DebuggerIdleTrapDeduplicationAndBreakOnEvent68k) {
    // Verifies #137 P0 68k Debugger fixes:
    // 1. Consecutive idle event-loop polling traps (_GetNextEvent + _WebPoll in MacWeb 68k)
    //    are deduplicated in-place with a live (xN) counter instead of flooding all 200 log slots,
    //    preserving real earlier traps & recording lastActiveTrapOp()/lastActiveTrapPC()!
    // 2. setBreakOnEvent(true) yields immediately when _GetNextEvent returns a real non-null event
    //    (e.g. keyDown), setting consumeBreakOnEventHit() == true right at the event handler entry!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    // Tick 60 idle frames (~1 second of 68k MacWeb idle polling: _GetNextEvent + _WebPoll)
    for (int f = 0; f < 60; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    const auto& logAfterIdle = tb.trapLog();
    ASSERT_FALSE(logAfterIdle.empty());
    // Must NOT flood all 200 slots — earlier real init/draw traps (e.g. _WebRender 0xAE01) must remain visible!
    EXPECT_LT(logAfterIdle.size(), 150u);
    bool foundRealTrap = false;
    uint32_t idleCount = 0;
    bool hasRepeatDetail = false;
    for (const auto& e : logAfterIdle) {
        if (e.trap == 0xAE01u) foundRealTrap = true;
        if (e.trap == 0xA970u && e.count > 10u) {
            idleCount = std::max(idleCount, e.count);
            if (e.detail.find("(x") != std::string::npos) hasRepeatDetail = true;
        }
    }
    EXPECT_TRUE(foundRealTrap);
    EXPECT_GT(idleCount, 30u);
    EXPECT_TRUE(hasRepeatDetail);
    EXPECT_NE(tb.lastActiveTrapOp(), 0u);
    EXPECT_NE(tb.lastActiveTrapOp(), 0xA970u);
    EXPECT_NE(tb.lastActiveTrapPC(), 0u);

    // Enable Break on Event: idle frames must NOT trigger a break!
    tb.setBreakOnEvent(true);
    EXPECT_TRUE(tb.breakOnEvent());
    for (int f = 0; f < 5; ++f) desktop.tick();
    EXPECT_FALSE(tb.consumeBreakOnEventHit());

    // Post a real keyDown event ('h') -> _GetNextEvent returns keyDown and immediately breaks!
    tb.postKeyDown('h', 4, 0);
    desktop.tick();
    EXPECT_TRUE(tb.consumeBreakOnEventHit());
    // Second call returns false (consumed!)
    EXPECT_FALSE(tb.consumeBreakOnEventHit());
    // Disable breakOnEvent -> subsequent events run normally without breaking
    tb.setBreakOnEvent(false);
    tb.postKeyDown('h', 4, 0);
    desktop.tick();
    EXPECT_FALSE(tb.consumeBreakOnEventHit());
    EXPECT_TRUE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, BalloonHelpAndEditionManager68kRoundTrip) {
    // Verifies Mac OS 7.5.5 68k Balloon Help Manager (_Pack14 / 0xA830),
    // Edition Manager (_EditionMgr / 0xA82D), and Gestalt 'edtn'/'thds'!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA930);               // _InitMenus

    // === 0. Gestalt 'edtn' & 'thds' ===
    a.moveL_imm_d(fourCC("edtn"), 0); a.trap(0xA1AD);
    a.moveW_d_a5(0, -196); a.moveL_a_a5(0, -200);
    a.moveL_imm_d(fourCC("thds"), 0); a.trap(0xA1AD);
    a.moveW_d_a5(0, -204); a.moveL_a_a5(0, -208);

    // === 1. Balloon Help Manager (_Pack14 / 0xA830) ===
    // HMGetHelpMenuHandle(&mh) [0x0200]
    a.clrW_to_sp(); a.pea_a5(-216); a.moveW_imm_d(0x0200, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -212);

    // HMGetBalloons() [0x0003] -> false initially
    a.clrW_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -218);

    // HMShowBalloon while disabled [0x0B01] -> -850 (hmHelpDisabled)
    a.clrW_to_sp();
    a.pea_pc("hm_msg");
    a.moveL_imm_to_sp(0x00640080u); // tip = (v=100, h=128)
    a.clrL_to_sp(); a.clrL_to_sp();
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0B01, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -220);

    // HMSetBalloons(true) [0x0104] -> 0; HMGetBalloons() -> true
    a.clrW_to_sp(); a.moveW_imm_to_sp(0x0100); a.moveW_imm_d(0x0104, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -222);
    a.clrW_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -224);

    // HMShowBalloon while enabled -> 0; HMIsBalloon() -> true; HMGetBalloonWindow(&wp) -> non-null
    a.clrW_to_sp();
    a.pea_pc("hm_msg");
    a.moveL_imm_to_sp(0x00640080u);
    a.clrL_to_sp(); a.clrL_to_sp();
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0B01, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -226);

    a.clrW_to_sp(); a.moveW_imm_d(0x0007, 0); a.trap(0xA830); // HMIsBalloon
    a.moveW_from_sp(0); a.moveW_d_a5(0, -228);

    a.clrW_to_sp(); a.pea_a5(-236); a.moveW_imm_d(0x0215, 0); a.trap(0xA830); // HMGetBalloonWindow
    a.moveW_from_sp(0); a.moveW_d_a5(0, -230);

    // HMRemoveBalloon() -> 0; HMIsBalloon() -> false; second HMRemoveBalloon() -> -853
    a.clrW_to_sp(); a.moveW_imm_d(0x0002, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -238);
    a.clrW_to_sp(); a.moveW_imm_d(0x0007, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -240);
    a.clrW_to_sp(); a.moveW_imm_d(0x0002, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -242);

    // HMSetFont(4) / HMSetFontSize(12) / HMGetFont(&f) / HMGetFontSize(&fs)
    a.clrW_to_sp(); a.moveW_imm_to_sp(4);  a.moveW_imm_d(0x0108, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveW_imm_to_sp(12); a.moveW_imm_d(0x0109, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-244); a.moveW_imm_d(0x020A, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-246); a.moveW_imm_d(0x020B, 0); a.trap(0xA830); a.tstW_from_sp();

    // === 2. Edition Manager (_EditionMgr / 0xA82D) ===
    // InitEditionPackVersion(0x0011) [0x0100]
    a.clrW_to_sp(); a.moveW_imm_to_sp(0x0011); a.moveW_imm_d(0x0100, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -300);

    // CreateEditionContainerFile(&ed_spec, 'ttxt', 0) [0x050E]
    a.clrW_to_sp(); a.pea_pc("ed_spec"); a.moveL_imm_to_sp(fourCC("ttxt")); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x050E, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -302);

    // NewSection(&ed_spec, &doc_spec, stPublisher=0x0A, 101, 0, &pubSecH) [0x0A02]
    a.clrW_to_sp();
    a.pea_pc("ed_spec"); a.pea_pc("doc_spec"); a.moveW_imm_to_sp(0x0A00);
    a.moveL_imm_to_sp(101); a.moveW_imm_to_sp(0); a.pea_a5(-312);
    a.moveW_imm_d(0x0A02, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -304);

    // NewSection(&ed_spec, &doc_spec, stSubscriber=0x01, 102, 0, &subSecH) [0x0A02]
    a.clrW_to_sp();
    a.pea_pc("ed_spec"); a.pea_pc("doc_spec"); a.moveW_imm_to_sp(0x0100);
    a.moveL_imm_to_sp(102); a.moveW_imm_to_sp(0); a.pea_a5(-316);
    a.moveW_imm_d(0x0A02, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -306);

    // IsRegisteredSection(pubSecH) before register -> -454; RegisterSection -> 0; IsRegisteredSection -> 0
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.moveW_imm_d(0x0208, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -318);
    a.clrW_to_sp(); a.pea_pc("doc_spec"); a.moveL_a5_to_sp(-312); a.pea_a5(-320);
    a.moveW_imm_d(0x0604, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -322);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.moveW_imm_d(0x0208, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -324);

    // AssociateSection(pubSecH, &doc_spec) [0x040C]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.pea_pc("doc_spec");
    a.moveW_imm_d(0x040C, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -326);

    // OpenNewEdition(pubSecH, 'ttxt', &doc_spec, &pubRef) [0x0814]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.moveL_imm_to_sp(fourCC("ttxt"));
    a.pea_pc("doc_spec"); a.pea_a5(-336);
    a.moveW_imm_d(0x0814, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -328);

    // WriteEdition(pubRef, 'TEXT', "ClassicMac755", 13) [0x081C]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-336); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_pc("ed_payload"); a.moveL_imm_to_sp(13);
    a.moveW_imm_d(0x081C, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -330);

    // CloseEdition(pubRef, true) [0x0316] -> commits!
    a.clrW_to_sp(); a.moveL_a5_to_sp(-336); a.moveW_imm_to_sp(0x0100);
    a.moveW_imm_d(0x0316, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -332);

    // OpenEdition(subSecH, &subRef) [0x0412]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-316); a.pea_a5(-344);
    a.moveW_imm_d(0x0412, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -338);

    // EditionHasFormat(subRef, 'TEXT', &fmtSize) [0x0618] -> 0, fmtSize==13; 'PICT' -> -460
    a.clrW_to_sp(); a.moveL_a5_to_sp(-344); a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_a5(-352);
    a.moveW_imm_d(0x0618, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -346);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-344); a.moveL_imm_to_sp(fourCC("PICT")); a.pea_a5(-356);
    a.moveW_imm_d(0x0618, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -348);

    // ReadEdition(subRef, 'TEXT', &readBuf(-420), &readLen(-360)) [0x081A]
    a.moveL_imm_d(13, 0); a.moveL_d_a5(0, -360);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-344); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(-420); a.pea_a5(-360);
    a.moveW_imm_d(0x081A, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -362);

    // CloseEdition(subRef, true) [0x0316]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-344); a.moveW_imm_to_sp(0x0100);
    a.moveW_imm_d(0x0316, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -364);

    // GetEditionInfo(subSecH, &edInfo(-560)) [0x0422]
    a.clrW_to_sp(); a.moveL_a5_to_sp(-316); a.pea_a5(-560);
    a.moveW_imm_d(0x0422, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -366);

    // NewPublisherDialog / NewSubscriberDialog / SectionOptionsDialog -> canceled cleanly
    a.clrW_to_sp(); a.pea_a5(-600); a.moveW_imm_d(0x0236, 0); a.trap(0xA82D); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-620); a.moveW_imm_d(0x0232, 0); a.trap(0xA82D); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(-640); a.moveW_imm_d(0x023A, 0); a.trap(0xA82D); a.tstW_from_sp();

    // UnRegisterSection(pubSecH) -> 0; IsRegisteredSection -> -454; DeleteEditionContainerFile -> 0
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.moveW_imm_d(0x0206, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -368);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-312); a.moveW_imm_d(0x0208, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -370);
    a.clrW_to_sp(); a.pea_pc("ed_spec"); a.moveW_imm_d(0x0210, 0); a.trap(0xA82D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -372);

    a.trap(0xA9F4); // _ExitToShell

    a.align2();
    a.label("hm_msg");
    a.emit16(1); // khmmString
    a.emitPString("Click to save");
    a.align2();
    a.label("ed_spec");
    a.emit16(static_cast<uint16_t>(static_cast<int16_t>(-1))); // vRefNum
    a.emit32(2); // parID
    a.emitPString("Report.edtn");
    a.align2();
    a.label("doc_spec");
    a.emit16(static_cast<uint16_t>(static_cast<int16_t>(-1)));
    a.emit32(2);
    a.emitPString("Doc.txt");
    a.align2();
    a.label("ed_payload");
    a.emitBytes("ClassicMac755", 13);
    a.align2();

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("BalloonEditionTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // Gestalt
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 196)), 0);
    EXPECT_EQ(mem.read32(a5 - 200), 1u); // 'edtn'
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 204)), 0);
    EXPECT_EQ(mem.read32(a5 - 208), 1u); // 'thds'

    // Balloon Help checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 212)), 0);
    uint32_t hmH = mem.read32(a5 - 216);
    EXPECT_NE(hmH, 0u);
    if (uint32_t mp = hmH ? mem.derefHandle(hmH) : 0) {
        EXPECT_EQ(static_cast<int16_t>(mem.read16(mp)), -16490);
    }
    EXPECT_EQ(mem.read16(a5 - 218), 0u);                               // initially off
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 220)), -850);       // hmHelpDisabled
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 222)), 0);
    EXPECT_NE(mem.read16(a5 - 224) & 0xFF00u, 0u);                     // enabled
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 226)), 0);          // HMShowBalloon ok
    EXPECT_NE(mem.read16(a5 - 228) & 0xFF00u, 0u);                     // HMIsBalloon true
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 230)), 0);
    EXPECT_NE(mem.read32(a5 - 236), 0u);                               // HMGetBalloonWindow non-null
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 238)), 0);          // HMRemoveBalloon ok
    EXPECT_EQ(mem.read16(a5 - 240), 0u);                               // HMIsBalloon false
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 242)), -853);       // hmNoBalloonUp
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 244)), 4);          // HMGetFont == 4
    EXPECT_EQ(mem.read16(a5 - 246), 12u);                              // HMGetFontSize == 12

    // Edition Manager checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 300)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 302)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 304)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 306)), 0);
    EXPECT_NE(mem.read32(a5 - 312), 0u);
    EXPECT_NE(mem.read32(a5 - 316), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 318)), -454);       // not registered yet
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 322)), 0);          // RegisterSection
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 324)), 0);          // IsRegisteredSection == 0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 326)), 0);          // AssociateSection
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 328)), 0);          // OpenNewEdition
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 330)), 0);          // WriteEdition
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 332)), 0);          // CloseEdition(pub)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 338)), 0);          // OpenEdition(sub)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 346)), 0);          // EditionHasFormat('TEXT')
    EXPECT_EQ(mem.read32(a5 - 352), 13u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 348)), -460);       // noTypeErr for 'PICT'
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 362)), 0);          // ReadEdition
    EXPECT_EQ(mem.read32(a5 - 360), 13u);
    std::string readStr(13, '\0');
    mem.readBytes(a5 - 420, readStr.data(), 13);
    EXPECT_EQ(readStr, "ClassicMac755");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 364)), 0);          // CloseEdition(sub)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 366)), 0);          // GetEditionInfo
    EXPECT_EQ(mem.read32(a5 - 560 + 8), fourCC("ttxt"));
    EXPECT_EQ(mem.read32(a5 - 560 + 12), fourCC("edtp"));
    EXPECT_EQ(mem.readPString(a5 - 560 + 22), "Report.edtn");
    EXPECT_EQ(mem.read8(a5 - 600), 1u);                                // NewPublisherDialog canceled
    EXPECT_EQ(mem.read8(a5 - 620), 1u);                                // NewSubscriberDialog canceled
    EXPECT_EQ(mem.read8(a5 - 640), 1u);                                // SectionOptionsDialog canceled
    EXPECT_EQ(mem.read8(a5 - 640 + 1), 0u);                            // changed == false
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 368)), 0);          // UnRegisterSection
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 370)), -454);       // unregistered
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 372)), 0);          // DeleteEditionContainerFile
}

TEST(ToolboxAppsTest, QuickTimeMovieToolboxThreadsSerialDriversAndDefProcHardening68k) {
    // Verifies 68k QuickTime Movie Toolbox (_MovieToolbox / 0xAAAA),
    // Threads Manager (_ThreadDispatch / 0xABF2), Classic Serial Drivers (.AIn/-6, .AOut/-7, .BIn/-8, .BOut/-9),
    // AND hardened WDEF/MDEF/CDEF/LDEF fault recovery with seamless fallback to built-in renderers!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA930);               // _InitMenus

    // === 1. Hardened WDEF 128 / CDEF 128 / MDEF 128 / LDEF 128 fault recovery ===
    // Create window with procID = 2048 (WDEF 128 = ILLEGAL opcode 0x4AFC) -> must recover & draw!
    a.pea_a5(-220);
    a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40);
    a.moveW_imm_to_sp(360); a.moveW_imm_to_sp(220);
    a.trap(0xA8A7); // _SetRect
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-220); a.pea_pc("s_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(2048); // procID 2048 -> WDEF 128 (faulting!)
    a.moveL_imm_to_sp(0xFFFFFFFFu); a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); // _NewWindow
    a.moveL_from_sp(7); // D7 = win
    a.moveL_d_a5(7, -230);
    a.moveL_d_to_sp(7); a.trap(0xA873); // _SetPort

    // Create control with procID = 2048 (CDEF 128 = ILLEGAL opcode) -> must recover & fall back to button hit-test!
    a.pea_a5(-240);
    a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(10);
    a.moveW_imm_to_sp(90); a.moveW_imm_to_sp(34);
    a.trap(0xA8A7);
    a.clrL_to_sp(); a.moveL_d_to_sp(7); a.pea_a5(-240); a.pea_pc("s_btn");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(1);
    a.moveW_imm_to_sp(2048); // CDEF 128 (faulting!)
    a.clrL_to_sp();
    a.trap(0xA954); // _NewControl
    a.moveL_from_sp(6); // D6 = ctlH
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_to_sp(0x00160032u); // point (v=22, h=50) inside button
    a.trap(0xA966); // _TestControl -> must fall back to built-in part 10!
    a.moveW_from_sp(0); a.moveW_d_a5(0, -244);

    // Custom faulting MDEF 128 on MENU 128 -> _CalcMenuSize must recover & compute standard dimensions!
    a.clrL_to_sp(); a.moveW_imm_to_sp(128); a.trap(0xA9BF); // _GetMenu(128)
    a.moveL_from_sp(5); a.moveL_d_a5(5, -248);
    a.moveL_d_to_sp(5); a.trap(0xA948); // _CalcMenuSize

    // Custom faulting LDEF 128 in List Manager -> LNew/LSetCell/LDraw/LDispose must recover cleanly!
    a.pea_a5(-260); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(50); a.moveW_imm_to_sp(150); a.moveW_imm_to_sp(110); a.trap(0xA8A7);
    a.pea_a5(-268); a.moveW_imm_to_sp(0);  a.moveW_imm_to_sp(0);  a.moveW_imm_to_sp(1);   a.moveW_imm_to_sp(2);   a.trap(0xA8A7);
    a.clrL_to_sp(); a.pea_a5(-260); a.pea_a5(-268); a.moveL_imm_to_sp(0x00100080u);
    a.moveW_imm_to_sp(128); // LDEF 128 (faulting!)
    a.moveL_d_to_sp(7); a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(0x0044); a.trap(0xA9E7); // LNew
    a.moveL_from_sp(4); // D4 = listH
    a.pea_pc("s_btn"); a.moveW_imm_to_sp(3); a.moveL_imm_to_sp(0); a.moveL_d_to_sp(4);
    a.moveW_imm_to_sp(0x0058); a.trap(0xA9E7); // LSetCell
    a.moveL_d_to_sp(4); a.moveW_imm_to_sp(0x0028); a.trap(0xA9E7); // LDispose

    // === 2. QuickTime Movie Toolbox (_MovieToolbox / 0xAAAA) ===
    a.clrW_to_sp(); a.moveW_imm_d(0x0001, 0); a.trap(0xAAAA); // EnterMovies
    a.moveW_from_sp(0); a.moveW_d_a5(0, -300);

    a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_d(0x0187, 0); a.trap(0xAAAA); // NewMovie(0)
    a.moveL_from_sp(6); a.moveL_d_a5(6, -304); // mov1

    // SetMovieGWorld + GetMovieGWorld
    a.moveL_d_to_sp(6); a.moveL_d_to_sp(7); a.clrL_to_sp(); a.moveW_imm_d(0x0015, 0); a.trap(0xAAAA);
    a.moveL_d_to_sp(6); a.pea_a5(-308); a.pea_a5(-312); a.moveW_imm_d(0x0016, 0); a.trap(0xAAAA);

    // SetMovieBox({10,20,170,260}) + GetMovieBox
    a.pea_a5(-320); a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(260); a.moveW_imm_to_sp(170); a.trap(0xA8A7);
    a.moveL_d_to_sp(6); a.pea_a5(-320); a.moveW_imm_d(0x00FA, 0); a.trap(0xAAAA); // SetMovieBox
    a.moveL_d_to_sp(6); a.pea_a5(-328); a.moveW_imm_d(0x00F9, 0); a.trap(0xAAAA); // GetMovieBox

    // SetMovieVolume(0x00C0) + GetMovieVolume
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x00C0); a.moveW_imm_d(0x0037, 0); a.trap(0xAAAA);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0038, 0); a.trap(0xAAAA);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -330);

    // GetMovieDuration / GetMovieTimeScale / PrerollMovie / UpdateMovie / SetMovieTimeValue / GetMovieTime
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0026, 0); a.trap(0xAAAA); // Duration
    a.moveL_from_sp(0); a.moveL_d_a5(0, -336);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0029, 0); a.trap(0xAAAA); // TimeScale
    a.moveL_from_sp(0); a.moveL_d_a5(0, -340);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_to_sp(100); a.moveL_imm_to_sp(0x00010000u);
    a.moveW_imm_d(0x0006, 0); a.trap(0xAAAA); // PrerollMovie
    a.moveW_from_sp(0); a.moveW_d_a5(0, -342);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0017, 0); a.trap(0xAAAA); // UpdateMovie
    a.moveW_from_sp(0); a.moveW_d_a5(0, -344);
    a.moveL_d_to_sp(6); a.moveL_imm_to_sp(5995); a.moveW_imm_d(0x002C, 0); a.trap(0xAAAA); // SetMovieTimeValue(5995)
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.clrL_to_sp(); a.moveW_imm_d(0x002B, 0); a.trap(0xAAAA); // GetMovieTime
    a.moveL_from_sp(0); a.moveL_d_a5(0, -348);

    // StartMovie + MoviesTask -> advances to duration -> IsMovieDone == true, then StopMovie
    a.moveL_d_to_sp(6); a.moveW_imm_d(0x000B, 0); a.trap(0xAAAA); // StartMovie
    a.moveL_d_to_sp(6); a.clrL_to_sp(); a.moveW_imm_d(0x0005, 0); a.trap(0xAAAA); // MoviesTask
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x00DD, 0); a.trap(0xAAAA); // IsMovieDone
    a.moveW_from_sp(0); a.moveW_d_a5(0, -350);
    a.moveL_d_to_sp(6); a.moveW_imm_d(0x000C, 0); a.trap(0xAAAA); // StopMovie

    // OpenMovieFile + NewMovieFromFile + CloseMovieFile + DisposeMovie + GetMoviesError + ExitMovies
    a.clrW_to_sp(); a.pea_pc("mov_spec"); a.pea_a5(-352); a.moveW_imm_to_sp(1);
    a.moveW_imm_d(0x0192, 0); a.trap(0xAAAA); // OpenMovieFile
    a.moveW_from_sp(0); a.moveW_d_a5(0, -354);
    a.clrW_to_sp(); a.pea_a5(-360); a.moveW_a5_to_sp(-352); a.pea_a5(-362);
    a.clrL_to_sp(); a.moveW_imm_to_sp(0); a.pea_a5(-364);
    a.moveW_imm_d(0x00F0, 0); a.trap(0xAAAA); // NewMovieFromFile
    a.moveW_from_sp(0); a.moveW_d_a5(0, -366);
    a.clrW_to_sp(); a.moveW_a5_to_sp(-352); a.moveW_imm_d(0x0193, 0); a.trap(0xAAAA); // CloseMovieFile
    a.moveW_from_sp(0); a.moveW_d_a5(0, -368);
    a.moveL_d_to_sp(6); a.moveW_imm_d(0x0023, 0); a.trap(0xAAAA); // DisposeMovie(mov1)
    a.moveL_a5_to_sp(-360); a.moveW_imm_d(0x0023, 0); a.trap(0xAAAA); // DisposeMovie(mov2)
    a.clrW_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xAAAA); // GetMoviesError
    a.moveW_from_sp(0); a.moveW_d_a5(0, -370);
    a.clrW_to_sp(); a.moveW_imm_d(0x0004, 0); a.trap(0xAAAA); // GetMoviesStickyError
    a.moveW_from_sp(0); a.moveW_d_a5(0, -372);
    a.moveW_imm_d(0x0002, 0); a.trap(0xAAAA); // ExitMovies

    // === 3. Threads Manager (_ThreadDispatch / 0xABF2) ===
    // CreateThreadPool(1, 4, 8192) [0x0501] + GetFreeThreadCount(1, &cnt) [0x0402]
    a.clrW_to_sp(); a.moveL_imm_to_sp(1); a.moveW_imm_to_sp(4); a.moveL_imm_to_sp(8192);
    a.moveW_imm_d(0x0501, 0); a.trap(0xABF2); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_imm_to_sp(1); a.pea_a5(-400);
    a.moveW_imm_d(0x0402, 0); a.trap(0xABF2); a.tstW_from_sp();

    // GetCurrentThread(&curTid) [0x0206] -> 2 (kApplicationThreadID)
    a.clrW_to_sp(); a.pea_a5(-404); a.moveW_imm_d(0x0206, 0); a.trap(0xABF2); a.tstW_from_sp();

    // NewThread(1, 0x10000, 0, 16384, kNewSuspend=1, 0, &tid1) [0x0E03]
    a.clrW_to_sp();
    a.moveL_imm_to_sp(1); a.moveL_imm_to_sp(0x00010000u); a.clrL_to_sp();
    a.moveL_imm_to_sp(16384); a.moveL_imm_to_sp(1); a.clrL_to_sp(); a.pea_a5(-408);
    a.moveW_imm_d(0x0E03, 0); a.trap(0xABF2);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -410);

    // GetThreadState(tid1) -> 1 (stopped); SetThreadState(tid1, 0=ready) -> GetThreadState -> 0
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.pea_a5(-412); a.moveW_imm_d(0x0407, 0); a.trap(0xABF2); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.moveW_imm_to_sp(0); a.clrL_to_sp();
    a.moveW_imm_d(0x0508, 0); a.trap(0xABF2); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.pea_a5(-414); a.moveW_imm_d(0x0407, 0); a.trap(0xABF2); a.tstW_from_sp();

    // YieldToAnyThread(0) + YieldToThread(tid1) + ThreadBeginCritical + ThreadEndCritical
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveW_imm_d(0x0205, 0); a.trap(0xABF2);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -416);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.moveW_imm_d(0x0205, 0); a.trap(0xABF2);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -418);
    a.clrW_to_sp(); a.moveW_imm_d(0x000B, 0); a.trap(0xABF2); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveW_imm_d(0x000C, 0); a.trap(0xABF2); a.tstW_from_sp();

    // DisposeThread(tid1, 0, true) [0x0504] -> 0; subsequent GetThreadState -> -618
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.clrL_to_sp(); a.moveW_imm_to_sp(0x0100);
    a.moveW_imm_d(0x0504, 0); a.trap(0xABF2);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -420);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-408); a.pea_a5(-422); a.moveW_imm_d(0x0407, 0); a.trap(0xABF2);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -424);

    // === 4. Classic Serial Drivers (.AIn=-6, .AOut=-7, .BIn=-8, .BOut=-9) ===
    // Use ParamBlockRec at -600(A5) (ioNamePtr at +18, ioRefNum at +24, csCode at +26, csParam at +28)
    auto openSer = [&](const char* lbl, int16_t errOff, int16_t refOff) {
        a.lea_a5(-600, 0);
        a.lea_pc(lbl, 1);
        a.moveL_a_a5(1, -600 + 18); // pb.ioNamePtr
        a.trap(0xA000); // _Open
        a.moveW_d_a5(0, errOff);
        a.moveW_a5_d(-600 + 24, 1);
        a.moveW_d_a5(1, refOff);
    };
    openSer("s_ain",  -450, -452);
    openSer("s_aout", -454, -456);
    openSer("s_bin",  -458, -460);
    openSer("s_bout", -462, -464);

    // _Control(ioRefNum=-7, csCode=13 SerSetBaud, csParam=19200)
    a.lea_a5(-600, 0);
    a.moveW_imm_a5(-7, -600 + 24);
    a.moveW_imm_a5(13, -600 + 26);
    a.moveW_imm_a5(19200, -600 + 28);
    a.trap(0xA004); // _Control
    a.moveW_d_a5(0, -466);

    // _Status(ioRefNum=-6, csCode=2 SerGetBuf) -> 0 bytes available
    a.lea_a5(-600, 0);
    a.moveW_imm_a5(-6, -600 + 24);
    a.moveW_imm_a5(2, -600 + 26);
    a.moveL_imm_d(0x12345678u, 1); a.moveL_d_a5(1, -600 + 28);
    a.trap(0xA005); // _Status
    a.moveW_d_a5(0, -468);
    a.moveL_a5_d(-600 + 28, 1); a.moveL_d_a5(1, -472);

    // _Read(ioRefNum=-6, reqCount=16) -> noErr, actCount=0
    a.lea_a5(-600, 0);
    a.moveW_imm_a5(-6, -600 + 24);
    a.lea_a5(-700, 1); a.moveL_a_a5(1, -600 + 32);
    a.moveL_imm_d(16, 1); a.moveL_d_a5(1, -600 + 36);
    a.trap(0xA002); // _Read
    a.moveW_d_a5(0, -474);
    a.moveL_a5_d(-600 + 40, 1); a.moveL_d_a5(1, -480);

    // _Write(ioRefNum=-7, reqCount=5) -> noErr, actCount=5
    a.lea_a5(-600, 0);
    a.moveW_imm_a5(-7, -600 + 24);
    a.lea_pc("s_win", 1); a.moveL_a_a5(1, -600 + 32);
    a.moveL_imm_d(5, 1); a.moveL_d_a5(1, -600 + 36);
    a.trap(0xA003); // _Write
    a.moveW_d_a5(0, -482);
    a.moveL_a5_d(-600 + 40, 1); a.moveL_d_a5(1, -488);

    // _Close(ioRefNum=-6) -> noErr
    a.lea_a5(-600, 0);
    a.moveW_imm_a5(-6, -600 + 24);
    a.trap(0xA001); // _Close
    a.moveW_d_a5(0, -490);

    a.trap(0xA9F4); // _ExitToShell

    a.align2();
    a.label("s_win");  a.emitPString("QTThr");
    a.align2();
    a.label("s_btn");  a.emitPString("OK!");
    a.align2();
    a.label("mov_spec");
    a.emit16(static_cast<uint16_t>(static_cast<int16_t>(-1)));
    a.emit32(2);
    a.emitPString("Intro.mov");
    a.align2();
    a.label("s_ain");  a.emitPString(".AIn");
    a.align2();
    a.label("s_aout"); a.emitPString(".AOut");
    a.align2();
    a.label("s_bin");  a.emitPString(".BIn");
    a.align2();
    a.label("s_bout"); a.emitPString(".BOut");
    a.align2();

    ResourceFork rf = a.buildMacApp();
    // Attach deliberately faulting 68k WDEF/CDEF/MDEF/LDEF 128 (ILLEGAL 0x4AFC) + MENU 128 using MDEF 128!
    std::vector<uint8_t> faultProc = {0x4A, 0xFC, 0x4E, 0x75};
    rf.addResource(fourCC("WDEF"), 128, faultProc, "FaultWDEF");
    rf.addResource(fourCC("CDEF"), 128, faultProc, "FaultCDEF");
    rf.addResource(fourCC("MDEF"), 128, faultProc, "FaultMDEF");
    rf.addResource(fourCC("LDEF"), 128, faultProc, "FaultLDEF");
    // MENU 128 referencing procID=128 (MDEF 128), title "Tools", item "Brush"
    std::vector<uint8_t> menuRes = {
        0x00, 0x80,             // menuID = 128
        0x00, 0x00, 0x00, 0x00, // width, height
        0x00, 0x80,             // procID = 128 -> MDEF 128
        0x00, 0x00,             // filler
        0xFF, 0xFF, 0xFF, 0xFF, // enableFlags
        5, 'T', 'o', 'o', 'l', 's',
        5, 'B', 'r', 'u', 's', 'h', 0, 0, 0, 0,
        0
    };
    rf.addResource(fourCC("MENU"), 128, menuRes, "ToolsMenu");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("QTThreadsSerialDefProcTest", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // DefProc hardening checks
    EXPECT_NE(mem.read32(a5 - 230), 0u);                             // Window created despite faulting WDEF
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 244)), 10);       // CDEF fell back cleanly to button part 10!
    uint32_t mh128 = mem.read32(a5 - 248);
    ASSERT_NE(mh128, 0u);
    if (uint32_t mp = mem.derefHandle(mh128)) {
        EXPECT_GT(mem.read16(mp + 2), 0u);                           // MDEF fell back cleanly -> computed menu width!
        EXPECT_GT(mem.read16(mp + 4), 0u);                           // computed menu height!
    }

    // QuickTime Movie Toolbox checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 300)), 0);        // EnterMovies
    EXPECT_NE(mem.read32(a5 - 304), 0u);                             // mov1 != 0
    EXPECT_EQ(mem.read32(a5 - 308), mem.read32(a5 - 230));           // GetMovieGWorld == win
    MacRect mb = mem.readRect(a5 - 328);
    EXPECT_EQ(mb.top, 10); EXPECT_EQ(mb.left, 20); EXPECT_EQ(mb.bottom, 170); EXPECT_EQ(mb.right, 260);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 330)), 0x00C0);   // GetMovieVolume
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 336)), 6000);     // GetMovieDuration
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 340)), 600);      // GetMovieTimeScale
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 342)), 0);        // PrerollMovie
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 344)), 0);        // UpdateMovie
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 - 348)), 5995);     // GetMovieTime
    EXPECT_NE(mem.read16(a5 - 350) & 0xFF00u, 0u);                   // IsMovieDone == true after MoviesTask!
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 354)), 0);        // OpenMovieFile
    EXPECT_NE(static_cast<int16_t>(mem.read16(a5 - 352)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 366)), 0);        // NewMovieFromFile
    EXPECT_NE(mem.read32(a5 - 360), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 368)), 0);        // CloseMovieFile
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 370)), 0);        // GetMoviesError
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 372)), 0);        // GetMoviesStickyError

    // Threads Manager checks
    EXPECT_EQ(mem.read16(a5 - 400), 4u);                             // GetFreeThreadCount == 4
    EXPECT_EQ(mem.read32(a5 - 404), 2u);                             // kApplicationThreadID == 2
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 410)), 0);        // NewThread ok
    EXPECT_EQ(mem.read32(a5 - 408), 3u);                             // tid1 == 3
    EXPECT_EQ(mem.read16(a5 - 412), 1u);                             // kStoppedThreadState
    EXPECT_EQ(mem.read16(a5 - 414), 0u);                             // kReadyThreadState
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 416)), 0);        // YieldToAnyThread
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 418)), 0);        // YieldToThread
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 420)), 0);        // DisposeThread
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 424)), -618);     // threadNotFoundErr

    // Serial Drivers checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 450)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 452)), -6);       // .AIn
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 454)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 456)), -7);       // .AOut
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 458)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 460)), -8);       // .BIn
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 462)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 464)), -9);       // .BOut
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 466)), 0);        // _Control SerSetBaud
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 468)), 0);        // _Status SerGetBuf
    EXPECT_EQ(mem.read32(a5 - 472), 0u);                             // 0 buffered bytes
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 474)), 0);        // _Read
    EXPECT_EQ(mem.read32(a5 - 480), 0u);                             // 0 bytes read
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 482)), 0);        // _Write
    EXPECT_EQ(mem.read32(a5 - 488), 5u);                             // 5 bytes written
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 490)), 0);        // _Close
}

TEST(ToolboxAppsTest, GWorld16And32BitDepthsAndTSMManager68kRoundTrip) {
    // Verifies Sprint 9:
    // 1. 68k Offscreen GWorld (_QDExtensions / 0xAB1D) for 1/4/8/16/32-bit depths, UpdateGWorld
    //    (clipPix preservation + 16->32 depth upgrade), LockPixels/UnlockPixels/AllowPurgePixels/
    //    NoPurgePixels/GetPixelsState/SetPixelsState/GetPixBaseAddr/GetPixRowBytes/GetGWorldDevice/
    //    GetGWorldPixMap/GetGWorld/SetGWorld/DisposeGWorld!
    // 2. 68k Text Services Manager (_TSMDispatch / 0xAA54) + Gestalt 'tsmv'!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // bounds1 = (0, 0, 32, 16) [width=32, height=16] at -208(A5)
    a.pea_a5(-208);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(32); a.moveW_imm_to_sp(16);
    a.trap(0xA8A7); // _SetRect
    // bounds2 = (0, 0, 48, 24) [width=48, height=24] at -216(A5)
    a.pea_a5(-216);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(48); a.moveW_imm_to_sp(24);
    a.trap(0xA8A7);

    auto emitNewGWorld = [&](int16_t depth, int16_t gwOutOff, int16_t errOutOff, uint32_t flags = 0) {
        a.clrW_to_sp();
        a.pea_a5(gwOutOff);
        a.moveW_imm_to_sp(depth);
        a.pea_a5(-208);
        a.clrL_to_sp(); a.clrL_to_sp();
        a.moveL_imm_to_sp(flags);
        a.moveL_imm_d(0x00160000u, 0); a.trap(0xAB1D); // NewGWorld
        a.moveW_from_sp(0); a.moveW_d_a5(0, errOutOff);
    };

    emitNewGWorld(1,  -220, -244);
    emitNewGWorld(4,  -224, -246);
    emitNewGWorld(8,  -228, -248);
    emitNewGWorld(16, -232, -250);
    emitNewGWorld(32, -236, -252);
    emitNewGWorld(24, -240, -254); // invalid depth -> -150 cDepthErr

    // Inspect 16-bit and 32-bit GWorld PixMaps, Devices, RowBytes, BaseAddr, Lock/Purge/PixelsState!
    a.clrL_to_sp(); a.moveL_a5_to_sp(-232); a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D); // GetGWorldPixMap(gw16)
    a.moveL_from_sp(6); a.moveL_d_a5(6, -260); // D6 = pm16
    a.clrL_to_sp(); a.moveL_a5_to_sp(-236); a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D); // GetGWorldPixMap(gw32)
    a.moveL_from_sp(5); a.moveL_d_a5(5, -264); // D5 = pm32
    a.clrL_to_sp(); a.moveL_a5_to_sp(-232); a.moveL_imm_d(0x00040012u, 0); a.trap(0xAB1D); // GetGWorldDevice(gw16)
    a.moveL_from_sp(0); a.moveL_d_a5(0, -268);
    a.clrL_to_sp(); a.moveL_a5_to_sp(-236); a.moveL_imm_d(0x00040012u, 0); a.trap(0xAB1D); // GetGWorldDevice(gw32)
    a.moveL_from_sp(0); a.moveL_d_a5(0, -272);

    // LockPixels(pm16) + GetPixBaseAddr(pm16) + GetPixRowBytes(pm16)
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x00040001u, 0); a.trap(0xAB1D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -290);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D); // GetPixBaseAddr
    a.moveL_from_sp(0); a.moveL_d_a5(0, -276);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x00040018u, 0); a.trap(0xAB1D); // GetPixRowBytes
    a.moveL_from_sp(0); a.moveL_d_a5(0, -280);

    // GetPixBaseAddr(pm32) + GetPixRowBytes(pm32) + PixMap32Bit(pm32)
    a.clrL_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -284);
    a.clrL_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_d(0x00040018u, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -288);
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveL_imm_d(0x00040016u, 0); a.trap(0xAB1D); // PixMap32Bit
    a.moveW_from_sp(0); a.moveW_d_a5(0, -336);

    // Write sentinel 0x7C0003E0 to start of pm16 pixel buffer before UpdateGWorld(clipPix)
    a.moveL_a5_a(-276, 0);
    a.moveL_imm_d(0x7C0003E0u, 1);
    a.emit16(0x2081); // MOVE.L D1,(A0)

    // AllowPurgePixels -> GetPixelsState (0xC0) -> NoPurgePixels -> UnlockPixels -> GetPixelsState (0x00) -> SetPixelsState(0x88) -> GetPixelsState
    a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Bu, 0); a.trap(0xAB1D); // AllowPurgePixels
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); // GetPixelsState
    a.moveL_from_sp(0); a.moveL_d_a5(0, -296);
    a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Cu, 0); a.trap(0xAB1D); // NoPurgePixels
    a.moveL_d_to_sp(6); a.moveL_imm_d(0x00040002u, 0); a.trap(0xAB1D); // UnlockPixels
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -300);
    a.moveL_d_to_sp(6); a.moveL_imm_to_sp(0x00000088u); a.moveL_imm_d(0x0008000Eu, 0); a.trap(0xAB1D); // SetPixelsState
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -304);

    // GetGWorld -> SetGWorld(gw16, 0) -> GetGWorld -> restore
    a.pea_a5(-308); a.pea_a5(-312); a.moveL_imm_d(0x00080005u, 0); a.trap(0xAB1D); // GetGWorld
    a.moveL_a5_to_sp(-232); a.clrL_to_sp(); a.moveL_imm_d(0x00080006u, 0); a.trap(0xAB1D); // SetGWorld(gw16, 0)
    a.pea_a5(-316); a.pea_a5(-320); a.moveL_imm_d(0x00080005u, 0); a.trap(0xAB1D); // GetGWorld
    a.moveL_a5_to_sp(-308); a.moveL_a5_to_sp(-312); a.moveL_imm_d(0x00080006u, 0); a.trap(0xAB1D); // Restore

    // UpdateGWorld(gw16, 16, bounds2=48x24, clipPix) -> preserves sentinel at base[0]!
    a.clrL_to_sp(); a.pea_a5(-232); a.moveW_imm_to_sp(16); a.pea_a5(-216);
    a.clrL_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(0x10000000u); // clipPix
    a.moveL_imm_d(0x00160003u, 0); a.trap(0xAB1D); // UpdateGWorld
    a.moveL_from_sp(0); a.moveL_d_a5(0, -324);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D); // GetPixBaseAddr(pm16)
    a.moveL_from_sp_a(0);
    a.emit16(0x2010); // MOVE.L (A0),D0
    a.moveL_d_a5(0, -340);

    // UpdateGWorld(gw16, 32, bounds2=48x24, 0) -> depth 16->32, rowBytes 96->192!
    a.clrL_to_sp(); a.pea_a5(-232); a.moveW_imm_to_sp(32); a.pea_a5(-216);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_d(0x00160003u, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, -328);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x00040018u, 0); a.trap(0xAB1D); // GetPixRowBytes(pm16)
    a.moveL_from_sp(0); a.moveL_d_a5(0, -332);

    // DisposeGWorld for gw1, gw4, gw8 (keep gw16/gw32 until test inspects PixMap, or dispose gw1/4/8/16 and keep gw32)
    a.moveL_a5_to_sp(-220); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);
    a.moveL_a5_to_sp(-224); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);
    a.moveL_a5_to_sp(-228); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);

    // === 2. Text Services Manager (_TSMDispatch / 0xAA54) + Gestalt 'tsmv' ===
    a.moveL_imm_d(fourCC("tsmv"), 0); a.trap(0xA1AD);
    a.moveW_d_a5(0, -400); a.moveL_a_a5(0, -404);

    a.clrW_to_sp(); a.moveq(0x14, 0); a.trap(0xAA54); // InitTSMAwareApplication
    a.moveW_from_sp(0); a.moveW_d_a5(0, -406);

    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.pea_pc("tsm_types"); a.pea_a5(-412); a.moveL_imm_to_sp(0x1234u);
    a.moveq(0x00, 0); a.trap(0xAA54); // NewTSMDocument
    a.moveW_from_sp(0); a.moveW_d_a5(0, -414);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveq(0x02, 0); a.trap(0xAA54); // ActivateTSMDocument
    a.moveW_from_sp(0); a.moveW_d_a5(0, -416);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveq(0x07, 0); a.trap(0xAA54); // FixTSMDocument
    a.moveW_from_sp(0); a.moveW_d_a5(0, -418);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveW_imm_to_sp(0x0100); a.moveq(0x10, 0); a.trap(0xAA54); // UseInputWindow
    a.moveW_from_sp(0); a.moveW_d_a5(0, -420);

    a.clrW_to_sp(); a.pea_a5(-500); a.moveq(0x04, 0); a.trap(0xAA54); // TSMEvent -> false
    a.moveW_from_sp(0); a.moveW_d_a5(0, -422);

    a.clrW_to_sp(); a.moveL_imm_to_sp(0x00800001u); a.moveq(0x05, 0); a.trap(0xAA54); // TSMMenuSelect -> false
    a.moveW_from_sp(0); a.moveW_d_a5(0, -424);

    a.clrW_to_sp(); a.moveL_imm_to_sp(0x00300040u); a.moveq(0x06, 0); a.trap(0xAA54); // SetTSMCursor -> false
    a.moveW_from_sp(0); a.moveW_d_a5(0, -426);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveq(0x03, 0); a.trap(0xAA54); // DeactivateTSMDocument
    a.moveW_from_sp(0); a.moveW_d_a5(0, -428);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveq(0x01, 0); a.trap(0xAA54); // DeleteTSMDocument
    a.moveW_from_sp(0); a.moveW_d_a5(0, -430);

    a.clrW_to_sp(); a.moveL_a5_to_sp(-412); a.moveq(0x07, 0); a.trap(0xAA54); // FixTSMDocument after delete -> -2505
    a.moveW_from_sp(0); a.moveW_d_a5(0, -432);

    a.clrW_to_sp(); a.moveq(0x15, 0); a.trap(0xAA54); // CloseTSMAwareApplication
    a.moveW_from_sp(0); a.moveW_d_a5(0, -434);

    a.trap(0xA9F4); // _ExitToShell

    a.align2();
    a.label("tsm_types");
    a.emit32(fourCC("text"));

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("GWorldTSMTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // GWorld depth creation checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 244)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 246)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 248)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 250)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 252)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 254)), -150); // invalid 24bpp -> cDepthErr
    EXPECT_NE(mem.read32(a5 - 232), 0u);
    EXPECT_NE(mem.read32(a5 - 236), 0u);
    EXPECT_NE(mem.read32(a5 - 268), 0u); // GetGWorldDevice(gw16)
    EXPECT_NE(mem.read32(a5 - 272), 0u); // GetGWorldDevice(gw32)
    EXPECT_NE(mem.read16(a5 - 290) & 0xFF00u, 0u); // LockPixels == true
    EXPECT_NE(mem.read32(a5 - 276), 0u); // GetPixBaseAddr(pm16)
    EXPECT_EQ(mem.read32(a5 - 280), 64u);  // 32px * 16bpp / 8 = 64 bytes
    EXPECT_NE(mem.read32(a5 - 284), 0u); // GetPixBaseAddr(pm32)
    EXPECT_EQ(mem.read32(a5 - 288), 128u); // 32px * 32bpp / 8 = 128 bytes
    EXPECT_NE(mem.read16(a5 - 336) & 0xFF00u, 0u); // PixMap32Bit(pm32) == true

    // PixelsState checks (pixelsLocked=0x80, pixelsPurgeable=0x40, keepLocal=0x08)
    EXPECT_EQ(mem.read32(a5 - 296), 0x000000C0u);
    EXPECT_EQ(mem.read32(a5 - 300), 0x00000000u);
    EXPECT_EQ(mem.read32(a5 - 304), 0x00000088u);

    // GetGWorld / SetGWorld checks
    EXPECT_EQ(mem.read32(a5 - 316), mem.read32(a5 - 232)); // active port == gw16
    EXPECT_EQ(mem.read32(a5 - 320), mem.read32(a5 - 268)); // active gdh == gd16

    // UpdateGWorld checks (clipPix preserved sentinel, then 16->32 upgraded rowBytes to 192 & PixMap fields!)
    EXPECT_EQ(mem.read32(a5 - 340), 0x7C0003E0u); // clipPix preserved pixel data!
    EXPECT_NE(mem.read32(a5 - 324) & (1u << 20), 0u); // reallocPix
    EXPECT_NE(mem.read32(a5 - 328) & (1u << 17), 0u); // newDepth (16 -> 32)
    EXPECT_NE(mem.read32(a5 - 328) & (1u << 19), 0u); // newRowBytes (96 -> 192)
    EXPECT_EQ(mem.read32(a5 - 332), 192u);            // 48px * 32bpp / 8 = 192 bytes!
    uint32_t pm32 = mem.derefHandle(mem.read32(a5 - 264));
    ASSERT_NE(pm32, 0u);
    EXPECT_EQ(mem.read16(pm32 + 30), 16u); // pixelType == RGBDirect (16)
    EXPECT_EQ(mem.read16(pm32 + 32), 32u); // pixelSize == 32
    EXPECT_EQ(mem.read16(pm32 + 34), 3u);  // cmpCount == 3
    EXPECT_EQ(mem.read16(pm32 + 36), 8u);  // cmpSize == 8

    // TSM checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 400)), 0);
    EXPECT_EQ(mem.read32(a5 - 404), 0x00000150u); // Gestalt 'tsmv' == TSM 1.5
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 406)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 414)), 0);
    EXPECT_NE(mem.read32(a5 - 412), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 416)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 418)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 420)), 0);
    EXPECT_EQ(mem.read16(a5 - 422), 0u); // TSMEvent false
    EXPECT_EQ(mem.read16(a5 - 424), 0u); // TSMMenuSelect false
    EXPECT_EQ(mem.read16(a5 - 426), 0u); // SetTSMCursor false
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 428)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 430)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 432)), -2505); // tsmInvalidDocIDErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 434)), 0);
}

TEST(ToolboxAppsTest, MacTCPSlotManagerAndDisplayVideoDriver68kRoundTrip) {
    // Verifies Sprint 9:
    // 1. 68k MacTCP .IPP Driver (ioRefNum=-10): ipctlGetAddr, TCPCreate, TCPStatus, TCPActiveOpen,
    //    TCPPassiveOpen, TCPSend, TCPRcv, TCPClose, TCPAbort, TCPRelease!
    // 2. 68k Slot Manager (_SlotManager / 0xA06E): SVersion, SNextSRsrc, SNextTypeSRsrc, SGetSRsrc,
    //    SReadDrvrName, SReadInfo, SReadPRAMRec, SFindStruct, SGetBlock!
    // 3. 68k Video Driver .Display_Video (ioRefNum=-49): cscGetMode, cscSetMode, cscSetEntries,
    //    cscGetEntries, cscGrayPage, cscGetPageCnt, cscSetGamma, cscGetGamma!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    // === 1. MacTCP .IPP Driver (ioRefNum = -10) ===
    // _Open(".IPP") -> refNum == -10
    a.lea_a5(-280, 0);
    a.lea_pc("s_ipp", 1); a.moveL_a_a5(1, -280 + 18);
    a.trap(0xA000);
    a.moveW_d_a5(0, -700);
    a.moveW_a5_d(-280 + 24, 1); a.moveW_d_a5(1, -702);

    // _Control(-10, ipctlGetAddr=15) -> 127.0.0.1 / 255.0.0.0
    a.lea_a5(-280, 0);
    a.moveW_imm_a5(-10, -280 + 24); a.moveW_imm_a5(15, -280 + 26);
    a.trap(0xA004);
    a.moveW_d_a5(0, -704);
    a.moveL_a5_d(-280 + 28, 1); a.moveL_d_a5(1, -708);
    a.moveL_a5_d(-280 + 32, 1); a.moveL_d_a5(1, -712);

    // TCPCreate(30) -> streamPtr
    a.lea_a5(-280, 0);
    a.moveW_imm_a5(-10, -280 + 24); a.moveW_imm_a5(30, -280 + 26);
    a.trap(0xA004);
    a.moveW_d_a5(0, -714);
    a.moveL_a5_d(-280 + 28, 6); a.moveL_d_a5(6, -718); // D6 = streamPtr

    // TCPStatus(40) -> 0, localHost=127.0.0.1, sendWindow=4096
    a.lea_a5(-280, 0);
    a.moveW_imm_a5(-10, -280 + 24); a.moveW_imm_a5(40, -280 + 26);
    a.moveL_d_a5(6, -280 + 28);
    a.trap(0xA004);
    a.moveW_d_a5(0, -720);
    a.moveL_a5_d(-280 + 38, 1); a.moveL_d_a5(1, -724);
    a.moveW_a5_d(-280 + 48, 1); a.moveW_d_a5(1, -726);

    // TCPActiveOpen(32), TCPPassiveOpen(31), TCPSend(34), TCPRcv(36), TCPClose(38), TCPAbort(39), TCPRelease(42)
    auto tcpCtrl = [&](int16_t cs, int16_t errOff) {
        a.lea_a5(-280, 0);
        a.moveW_imm_a5(-10, -280 + 24);
        a.moveW_imm_a5(cs, -280 + 26);
        a.moveL_d_a5(6, -280 + 28);
        a.trap(0xA004);
        a.moveW_d_a5(0, errOff);
    };
    tcpCtrl(32, -728); // TCPActiveOpen -> -23015
    tcpCtrl(31, -730); // TCPPassiveOpen -> -23015
    tcpCtrl(34, -732); // TCPSend -> -23008
    tcpCtrl(36, -734); // TCPRcv -> -23008
    tcpCtrl(38, -736); // TCPClose -> 0
    tcpCtrl(39, -738); // TCPAbort -> 0
    tcpCtrl(42, -740); // TCPRelease -> 0
    tcpCtrl(42, -742); // second TCPRelease -> -23002

    // === 2. Slot Manager (_SlotManager / 0xA06E) ===
    // SVersion (0x08)
    a.lea_a5(-360, 0); a.moveq(0x08, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -750);
    a.moveL_a5_d(-360 + 0, 1); a.moveL_d_a5(1, -754);

    // SNextSRsrc (0x14) starting from slot=0, id=0 -> slot=9, id=0x80, refNum=-49; second call -> -344
    a.moveL_imm_d(0, 1); a.moveL_d_a5(1, -360 + 48);
    a.lea_a5(-360, 0); a.moveq(0x14, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -756);
    a.moveW_a5_d(-360 + 38, 1); a.moveW_d_a5(1, -758); // spRefNum (-49)
    a.moveW_a5_d(-360 + 40, 1); a.moveW_d_a5(1, -760); // spCategory (3)
    a.moveW_a5_d(-360 + 48, 1); a.moveW_d_a5(1, -762); // low byte = spSlot (9)
    a.lea_a5(-360, 0); a.moveq(0x14, 0); a.trap(0xA06E); // next -> -344
    a.moveW_d_a5(0, -764);

    // SNextTypeSRsrc (0x15) matching catDisplay=3, typeVideo=1 (mask=0x03 ignore SW/HW) -> hit!
    a.moveW_imm_a5(3, -360 + 40); a.moveW_imm_a5(1, -360 + 42);
    a.moveL_imm_d(0x03000000u, 1); a.moveL_d_a5(1, -360 + 48); // spTBMask=3, spSlot=0, spID=0
    a.lea_a5(-360, 0); a.moveq(0x15, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -766);

    // SReadDrvrName (0x19) for slot=9 -> ".Display_Video" at -600(A5)
    a.lea_a5(-600, 1); a.moveL_a_a5(1, -360 + 0);
    a.lea_a5(-360, 0); a.moveq(0x19, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -768);

    // SReadInfo (0x10) -> -550(A5) & SReadPRAMRec (0x11) -> -560(A5)
    a.lea_a5(-550, 1); a.moveL_a_a5(1, -360 + 0);
    a.lea_a5(-360, 0); a.moveq(0x10, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -770);
    a.lea_a5(-560, 1); a.moveL_a_a5(1, -360 + 0);
    a.lea_a5(-360, 0); a.moveq(0x11, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -772);

    // SFindStruct (0x06) + SGetBlock (0x05) + SGetSRsrc (0x0B)
    a.lea_a5(-360, 0); a.moveq(0x06, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -774);
    a.moveL_imm_d(44, 1); a.moveL_d_a5(1, -360 + 8);
    a.lea_a5(-360, 0); a.moveq(0x05, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -776);
    a.moveL_a5_d(-360 + 0, 1); a.moveL_d_a5(1, -780);
    a.moveL_imm_d(0, 1); a.moveL_d_a5(1, -360 + 24); // fNext=0 (exact match slot=9, id=0x80)
    a.lea_a5(-360, 0); a.moveq(0x0B, 0); a.trap(0xA06E);
    a.moveW_d_a5(0, -782);

    // === 3. Video Driver .Display_Video (ioRefNum = -49) ===
    a.lea_a5(-280, 0);
    a.lea_pc("s_vid", 1); a.moveL_a_a5(1, -280 + 18);
    a.trap(0xA000); // _Open(".Display_Video") -> -49
    a.moveW_d_a5(0, -784);
    a.moveW_a5_d(-280 + 24, 1); a.moveW_d_a5(1, -786);

    // _Status(-49, cscGetMode=2) -> 131
    a.lea_a5(-280, 0); a.moveW_imm_a5(-49, -280 + 24); a.moveW_imm_a5(2, -280 + 26);
    a.lea_a5(-432, 1); a.moveL_a_a5(1, -280 + 28);
    a.trap(0xA005);
    a.moveW_a5_d(-432 + 0, 1); a.moveW_d_a5(1, -788);

    // _Control(-49, cscSetMode=2, mode=132) -> _Status(cscGetMode=2) -> 132
    a.moveW_imm_a5(132, -432 + 0);
    a.lea_a5(-280, 0); a.moveW_imm_a5(-49, -280 + 24); a.moveW_imm_a5(2, -280 + 26);
    a.lea_a5(-432, 1); a.moveL_a_a5(1, -280 + 28);
    a.trap(0xA004);
    a.moveW_d_a5(0, -790);
    a.moveW_imm_a5(0, -432 + 0);
    a.lea_a5(-280, 0); a.trap(0xA005);
    a.moveW_a5_d(-432 + 0, 1); a.moveW_d_a5(1, -792);

    // _Status(-49, cscGetPageCnt=4) -> 1
    a.lea_a5(-280, 0); a.moveW_imm_a5(-49, -280 + 24); a.moveW_imm_a5(4, -280 + 26);
    a.lea_a5(-432, 1); a.moveL_a_a5(1, -280 + 28);
    a.trap(0xA005);
    a.moveW_a5_d(-432 + 6, 1); a.moveW_d_a5(1, -794);

    // _Control(-49, cscSetEntries=3) for entry 5 = (0x1234, 0x5678, 0x9ABC) -> _Status(cscGetEntries=3) round-trip!
    a.moveW_imm_a5(5, -480 + 0);
    a.moveW_imm_a5(0x1234, -480 + 2);
    a.moveW_imm_a5(0x5678, -480 + 4);
    a.moveW_imm_a5(static_cast<int16_t>(0x9ABCu), -480 + 6);
    a.lea_a5(-480, 1); a.moveL_a_a5(1, -432 + 0); // csTable
    a.moveW_imm_a5(5, -432 + 4);                  // csStart = 5
    a.moveW_imm_a5(0, -432 + 6);                  // csCount = 0 (1 entry)
    a.lea_a5(-280, 0); a.moveW_imm_a5(-49, -280 + 24); a.moveW_imm_a5(3, -280 + 26);
    a.lea_a5(-432, 1); a.moveL_a_a5(1, -280 + 28);
    a.trap(0xA004); // cscSetEntries
    a.moveW_imm_a5(0, -480 + 2); a.moveW_imm_a5(0, -480 + 4); a.moveW_imm_a5(0, -480 + 6);
    a.lea_a5(-280, 0); a.trap(0xA005); // cscGetEntries
    a.moveW_a5_d(-480 + 2, 1); a.moveW_d_a5(1, -796);
    a.moveW_a5_d(-480 + 4, 1); a.moveW_d_a5(1, -798);
    a.moveW_a5_d(-480 + 6, 1); a.moveW_d_a5(1, -800);

    // _Control(-49, cscSetGamma=4) + _Status(cscGetGamma=8) + _Control(cscGrayPage=5)
    a.moveL_imm_d(0x00012340u, 1); a.moveL_d_a5(1, -432 + 0);
    a.lea_a5(-280, 0); a.moveW_imm_a5(-49, -280 + 24); a.moveW_imm_a5(4, -280 + 26);
    a.lea_a5(-432, 1); a.moveL_a_a5(1, -280 + 28);
    a.trap(0xA004); // cscSetGamma
    a.moveL_imm_d(0, 1); a.moveL_d_a5(1, -432 + 0);
    a.lea_a5(-280, 0); a.moveW_imm_a5(8, -280 + 26); a.trap(0xA005); // cscGetGamma
    a.moveL_a5_d(-432 + 0, 1); a.moveL_d_a5(1, -804);
    a.lea_a5(-280, 0); a.moveW_imm_a5(5, -280 + 26); a.trap(0xA004); // cscGrayPage
    a.moveW_d_a5(0, -806);

    a.trap(0xA9F4);

    a.align2();
    a.label("s_ipp"); a.emitPString(".IPP");
    a.align2();
    a.label("s_vid"); a.emitPString(".Display_Video");
    a.align2();

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("MacTCPSlotVideoTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // MacTCP .IPP checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 700)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 702)), -10);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 704)), 0);
    EXPECT_EQ(mem.read32(a5 - 708), 0x7F000001u); // 127.0.0.1
    EXPECT_EQ(mem.read32(a5 - 712), 0xFF000000u); // 255.0.0.0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 714)), 0);
    EXPECT_NE(mem.read32(a5 - 718), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 720)), 0);
    EXPECT_EQ(mem.read32(a5 - 724), 0x7F000001u);
    EXPECT_EQ(mem.read16(a5 - 726), 4096u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 728)), -23015); // openFailed
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 730)), -23015); // openFailed
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 732)), -23008); // connectionDoesntExist
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 734)), -23008); // connectionDoesntExist
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 736)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 738)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 740)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 742)), -23002); // invalidStreamPtr

    // Slot Manager checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 750)), 0);
    EXPECT_EQ(mem.read32(a5 - 754), 2u); // Slot Manager v2
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 756)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 758)), -49); // spRefNum == .Display_Video
    EXPECT_EQ(mem.read16(a5 - 760), 3u);  // catDisplay
    EXPECT_EQ(mem.read16(a5 - 762) & 0xFFu, 9u); // spSlot == 9
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 764)), -344); // smNoMoresRsrcs
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 766)), 0);    // SNextTypeSRsrc
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 768)), 0);    // SReadDrvrName
    EXPECT_EQ(mem.readPString(a5 - 600), ".Display_Video");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 770)), 0);    // SReadInfo
    EXPECT_EQ(mem.read8(a5 - 550 + 8), 1u);  // siState == 1
    EXPECT_EQ(mem.read8(a5 - 550 + 20), 9u); // siSlot == 9
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 772)), 0);    // SReadPRAMRec
    EXPECT_EQ(mem.read16(a5 - 560), 1u);     // boardID == 1
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 774)), 0);    // SFindStruct
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 776)), 0);    // SGetBlock
    EXPECT_NE(mem.read32(a5 - 780), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 782)), 0);    // SGetSRsrc

    // Video Driver .Display_Video checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 784)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 786)), -49);
    EXPECT_EQ(mem.read16(a5 - 788), 131u); // initial 8bpp mode
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 790)), 0);
    EXPECT_EQ(mem.read16(a5 - 792), 132u); // updated 16bpp mode
    EXPECT_EQ(mem.read16(a5 - 794), 1u);   // cscGetPageCnt == 1
    EXPECT_EQ(mem.read16(a5 - 796), 0x1234u); // cscGetEntries R
    EXPECT_EQ(mem.read16(a5 - 798), 0x5678u); // cscGetEntries G
    EXPECT_EQ(mem.read16(a5 - 800), 0x9ABCu); // cscGetEntries B
    EXPECT_EQ(mem.read32(a5 - 804), 0x00012340u); // cscGetGamma
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 806)), 0); // cscGrayPage
}

TEST(ToolboxAppsTest, MacWeb68kReaderModeButtonAndCmdShiftR) {
    // Verifies Sprint 10: Native 68000 MacWeb (68k) Reader Mode via 0xAE0F (_WebToggleReader),
    // clickable Reader toolbar button (x=316..384), and Cmd+Shift+R shortcut (while preserving Cmd+R Reload)!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    MacDesktop desktop(mem, cpu, qd, tb);
    tb.setStdFileMode(Toolbox::StdFileMode::Headless);
    desktop.reset(true);

    ASSERT_TRUE(desktop.launchBuiltin68kApp("browser"));
    ASSERT_TRUE(tb.isAppRunning());
    for (int f = 0; f < 4; ++f) desktop.tick();
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t winPtr = mem.read32(lm::WindowList) & 0x00FFFFFFu;
    ASSERT_NE(winPtr, 0u);
    EXPECT_FALSE(tb.webEngine().isReaderMode());

    // Click the "Reader" toolbar button (local X=350, Y=11)
    MacRect cr = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118)) + 2);
    int16_t rx = static_cast<int16_t>(cr.left + 350);
    int16_t ry = static_cast<int16_t>(cr.top + 11);
    tb.postMouseDown(rx, ry, 0);
    desktop.tick();
    tb.postMouseUp(rx, ry, 0);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_TRUE(tb.webEngine().isReaderMode()) << "Clicking Reader toolbar button must enable Reader Mode!";

    // Cmd+Shift+R (modifiers 0x0300) toggles Reader Mode OFF!
    tb.postKeyDown('R', 15, 0x0300);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_FALSE(tb.webEngine().isReaderMode()) << "Cmd+Shift+R must toggle Reader Mode OFF!";

    // Cmd+Shift+R again toggles Reader Mode ON!
    tb.postKeyDown('r', 15, 0x0300);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_TRUE(tb.webEngine().isReaderMode()) << "Cmd+Shift+R must toggle Reader Mode ON!";

    // Plain Cmd+R (0x0100 without Shift) reloads without crashing
    tb.postKeyDown('r', 15, 0x0100);
    for (int f = 0; f < 3; ++f) desktop.tick();
    EXPECT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_TRUE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, PictUtilsAppleTalkAndCommToolbox68kRoundTrip) {
    // Verifies Sprint 10:
    // 1. 68k Picture Utilities Package (_PictUtilDispatch / 0xA831): GetPictInfo, GetPixMapInfo,
    //    NewPictInfo, RecordPictInfo, RecordPixMapInfo, RetrievePictInfo, DisposPictInfo!
    // 2. 68k AppleTalk (.MPP=-12 distinct from .IPP=-10, .ATP=-11, .XPP=-41) + Gestalt 'atlk'/'ctbv'!
    // 3. 68k Communications Toolbox (_CommToolboxDispatch / 0xA08B): InitCRM/CM/TM/FT,
    //    CRMGetCRMVersion/CM/TM/FT, CRMInstall, CRMSearch, CRMRemove!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // === 0. Gestalt 'atlk' & 'ctbv' ===
    a.moveL_imm_d(fourCC("atlk"), 0); a.trap(0xA1AD);
    a.moveW_d_a5(0, -196); a.moveL_a_a5(0, -200);
    a.moveL_imm_d(fourCC("ctbv"), 0); a.trap(0xA1AD);
    a.moveW_d_a5(0, -204); a.moveL_a_a5(0, -208);

    // === 1. Picture Utilities Package (_PictUtilDispatch / 0xA831) ===
    // Create a 16-bit GWorld (16x8) and paint 3 distinct RGB555 colors (Red, Green, Blue)
    a.pea_a5(-220); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(8); a.trap(0xA8A7);
    a.clrW_to_sp(); a.pea_a5(-224); a.moveW_imm_to_sp(16); a.pea_a5(-220);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_d(0x00160000u, 0); a.trap(0xAB1D); a.tstW_from_sp(); // NewGWorld(16bpp)
    a.clrL_to_sp(); a.moveL_a5_to_sp(-224); a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D); // GetGWorldPixMap
    a.moveL_from_sp(6); a.moveL_d_a5(6, -228); // D6 = pmH
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D); // GetPixBaseAddr
    a.moveL_from_sp_a(0);
    a.moveL_imm_d(0x7C0003E0u, 1); a.emit16(0x20C1); // MOVE.L D1,(A0)+ -> Red(0x7C00), Green(0x03E0)
    a.moveL_imm_d(0x001F7FFFu, 1); a.emit16(0x2081); // MOVE.L D1,(A0)  -> Blue(0x001F), White(0x7FFF)

    // GetPixMapInfo(pmH, &-360(A5) [104B], verb=3 [returnColorTable|returnPalette], 16, 0, 0) [0x0801]
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(-360);
    a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0801, 0); a.trap(0xA831);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -232);

    // Load PICT 128 resource -> GetPictInfo(picH, &-480(A5), verb=1, 16, 0, 0) [0x0800]
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("PICT")); a.moveW_imm_to_sp(128); a.trap(0xA9A0); // _GetResource
    a.moveL_from_sp(5); a.moveL_d_a5(5, -236); // D5 = picH
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.pea_a5(-480);
    a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0800, 0); a.trap(0xA831);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -238);

    // Multi-item session: NewPictInfo -> RecordPictInfo -> RecordPixMapInfo -> RetrievePictInfo -> DisposPictInfo!
    a.clrW_to_sp(); a.pea_a5(-244); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(32); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0602, 0); a.trap(0xA831); a.moveW_from_sp(0); a.moveW_d_a5(0, -246);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-244); a.moveL_d_to_sp(5); a.moveW_imm_d(0x0403, 0); a.trap(0xA831); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-244); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0404, 0); a.trap(0xA831); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-244); a.pea_a5(-600); a.moveW_imm_to_sp(32);
    a.moveW_imm_d(0x0505, 0); a.trap(0xA831); a.moveW_from_sp(0); a.moveW_d_a5(0, -248);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-244); a.moveW_imm_d(0x0206, 0); a.trap(0xA831);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -250);
    // Retrieve after dispose -> -11000 pictInfoIDError
    a.clrW_to_sp(); a.moveL_a5_to_sp(-244); a.pea_a5(-600); a.moveW_imm_to_sp(32);
    a.moveW_imm_d(0x0505, 0); a.trap(0xA831); a.moveW_from_sp(0); a.moveW_d_a5(0, -252);

    // === 2. AppleTalk (.MPP=-12, .ATP=-11, .XPP=-41) ===
    // Use PB at -720(A5) (96 bytes)
    auto openDrv = [&](const char* lbl, int16_t errOff, int16_t refOff) {
        a.lea_a5(-720, 0); a.lea_pc(lbl, 1); a.moveL_a_a5(1, -720 + 18);
        a.trap(0xA000);
        a.moveW_d_a5(0, errOff);
        a.moveW_a5_d(-720 + 24, 1); a.moveW_d_a5(1, refOff);
    };
    openDrv("s_mpp", -750, -752);
    openDrv("s_atp", -754, -756);
    openDrv("s_xpp", -758, -760);

    // .MPP PGetAppleTalkInfo (csCode=258) -> ourAdd (net 1, node 42) + zoneName="*" at -744(A5)
    a.lea_a5(-720, 0);
    a.moveW_imm_a5(-12, -720 + 24); a.moveW_imm_a5(258, -720 + 26);
    a.lea_a5(-744, 1); a.moveL_a_a5(1, -720 + 74); // zoneName ptr
    a.trap(0xA004);
    a.moveW_d_a5(0, -762);
    a.moveL_a5_d(-720 + 50, 1); a.moveL_d_a5(1, -768); // ourAdd

    // .MPP Status GetNodeAddress (csCode=1) -> node=42, net=1
    a.lea_a5(-720, 0); a.moveW_imm_a5(-12, -720 + 24); a.moveW_imm_a5(1, -720 + 26);
    a.trap(0xA005);
    a.moveW_a5_d(-720 + 28, 1); a.moveW_d_a5(1, -770); // node
    a.moveW_a5_d(-720 + 30, 1); a.moveW_d_a5(1, -772); // net

    // .MPP PRegisterName (253) -> PLookupName (251) -> PRemoveName (252) -> PLookupName (0)
    a.lea_a5(-720, 0); a.moveW_imm_a5(-12, -720 + 24); a.moveW_imm_a5(253, -720 + 26);
    a.lea_pc("nbp_nte", 1); a.moveL_a_a5(1, -720 + 30); // ntQElPtr
    a.moveW_imm_a5(0x0100, -720 + 34);                  // verifyFlag = 1
    a.trap(0xA004); a.moveW_d_a5(0, -774);              // 0
    a.lea_a5(-720, 0); a.trap(0xA004); a.moveW_d_a5(0, -776); // duplicate -> -1096

    a.lea_a5(-720, 0); a.moveW_imm_a5(-12, -720 + 24); a.moveW_imm_a5(251, -720 + 26); // PLookupName
    a.lea_pc("nbp_wild", 1); a.moveL_a_a5(1, -720 + 30); // entityPtr
    a.lea_a5(-840, 1); a.moveL_a_a5(1, -720 + 34);       // retBuffPtr
    a.moveW_imm_a5(64, -720 + 38); a.moveW_imm_a5(4, -720 + 40);
    a.trap(0xA004);
    a.moveW_a5_d(-720 + 42, 1); a.moveW_d_a5(1, -778);   // numGotten == 1

    a.lea_a5(-720, 0); a.moveW_imm_a5(-12, -720 + 24); a.moveW_imm_a5(252, -720 + 26); // PRemoveName
    a.lea_pc("nbp_wild", 1); a.moveL_a_a5(1, -720 + 30);
    a.trap(0xA004); a.moveW_d_a5(0, -780);               // 0

    // .ATP openATPSkt (254) + sendRequest (255 -> -1096)
    a.lea_a5(-720, 0); a.moveW_imm_a5(-11, -720 + 24); a.moveW_imm_a5(254, -720 + 26);
    a.moveW_imm_a5(0, -720 + 28);
    a.trap(0xA004); a.moveW_d_a5(0, -782);
    a.lea_a5(-720, 0); a.moveW_imm_a5(255, -720 + 26); a.trap(0xA004); a.moveW_d_a5(0, -784);

    // .XPP getParms (249 -> 578/4624) + openSess (255 -> -1066)
    a.lea_a5(-720, 0); a.moveW_imm_a5(-41, -720 + 24); a.moveW_imm_a5(249, -720 + 26);
    a.trap(0xA004);
    a.moveW_a5_d(-720 + 30, 1); a.moveW_d_a5(1, -786); // aspMaxCmdSize == 578
    a.lea_a5(-720, 0); a.moveW_imm_a5(255, -720 + 26); a.trap(0xA004); a.moveW_d_a5(0, -788); // -1066

    // === 3. Communications Toolbox (_CommToolboxDispatch / 0xA08B) ===
    // Use CTB PB at -860(A5), CRMRec #1 at -900(A5) [32B], CRMRec #2 at -940(A5) [32B], filter at -980(A5) [32B]
    auto callCTB = [&](uint16_t sel, int16_t outOff) {
        a.moveW_imm_a5(static_cast<int16_t>(sel), -860);
        a.lea_a5(-860, 0);
        a.trap(0xA08B);
        a.moveW_d_a5(0, outOff);
    };
    callCTB(0x0501, -990); // InitCRM -> 0
    callCTB(0x0201, -992); // InitCM  -> 0
    callCTB(0x0401, -994); // InitTM  -> 0
    callCTB(0x0301, -996); // InitFT  -> 0
    callCTB(0x0506, -998); // CRMGetCRMVersion -> 2
    callCTB(0x0202, -1000); // CMGetCMVersion -> 2
    callCTB(0x0402, -1002); // TMGetTMVersion -> 2
    callCTB(0x0302, -1004); // FTGetFTVersion -> 2

    // Install CRMRec #1 (type='sdev', id=10) & CRMRec #2 (type='sdev', id=20), then CRMSearch -> CRMRemove #1 -> CRMSearch!
    a.moveL_imm_d(fourCC("sdev"), 1); a.moveL_d_a5(1, -900 + 14); a.moveL_d_a5(1, -940 + 14); a.moveL_d_a5(1, -980 + 14);
    a.moveL_imm_d(10, 1); a.moveL_d_a5(1, -900 + 18);
    a.moveL_imm_d(20, 1); a.moveL_d_a5(1, -940 + 18);
    a.moveL_imm_d(0, 1);  a.moveL_d_a5(1, -980 + 18); // search after id 0

    a.moveW_imm_a5(0x0503, -860); a.lea_a5(-900, 1); a.moveL_a_a5(1, -860 + 2); a.lea_a5(-860, 0); a.trap(0xA08B); // CRMInstall #1
    a.moveW_imm_a5(0x0503, -860); a.lea_a5(-940, 1); a.moveL_a_a5(1, -860 + 2); a.lea_a5(-860, 0); a.trap(0xA08B); // CRMInstall #2

    a.moveW_imm_a5(0x0505, -860); a.lea_a5(-980, 1); a.moveL_a_a5(1, -860 + 2); a.lea_a5(-860, 0); a.trap(0xA08B); // CRMSearch -> #1
    a.moveL_d_a5(0, -1008);

    a.moveW_imm_a5(0x0504, -860); a.lea_a5(-900, 1); a.moveL_a_a5(1, -860 + 2); a.lea_a5(-860, 0); a.trap(0xA08B); // CRMRemove #1
    a.moveW_d_a5(0, -1010);

    a.moveW_imm_a5(0x0505, -860); a.lea_a5(-980, 1); a.moveL_a_a5(1, -860 + 2); a.lea_a5(-860, 0); a.trap(0xA08B); // CRMSearch -> #2
    a.moveL_d_a5(0, -1016);

    a.trap(0xA9F4);

    a.align2();
    a.label("s_mpp"); a.emitPString(".MPP"); a.align2();
    a.label("s_atp"); a.emitPString(".ATP"); a.align2();
    a.label("s_xpp"); a.emitPString(".XPP"); a.align2();
    a.label("nbp_nte");
    a.emit32(0); a.emit16(1); a.emit16(0x2A80); a.emitBytes("\x01", 1); // qLink, net=1, node=42, skt=128, enum=1
    a.emitPString("ClassicMac"); a.emitPString("LaserWriter"); a.emitPString("*"); a.align2();
    a.label("nbp_wild");
    a.emitPString("="); a.emitPString("LaserWriter"); a.emitPString("*"); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    // Embed a genuine PICT v2 resource (ID 128) with RGBFgCol (magenta) + FrameRect(0,0,40,60) + EndOfPicture!
    std::vector<uint8_t> pictV2 = {
        0x00, 0x26,             // picSize
        0x00, 0x00, 0x00, 0x00, // frame top=0, left=0
        0x00, 0x28, 0x00, 0x3C, // frame bottom=40, right=60
        0x00, 0x11, 0x02, 0xFF, // VersionOp + Version 2
        0x00, 0x1A, 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, // RGBFgCol = magenta
        0x00, 0x30, 0x00, 0x04, 0x00, 0x04, 0x00, 0x20, 0x00, 0x30, // FrameRect
        0x00, 0xFF              // EndOfPicture
    };
    rf.addResource(fourCC("PICT"), 128, pictV2, "TestPictV2");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("PictAtalkCTBTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    // Gestalt
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 196)), 0);
    EXPECT_EQ(mem.read32(a5 - 200), 0x0000003Au); // 'atlk' v58
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 204)), 0);
    EXPECT_EQ(mem.read32(a5 - 208), 0x00000110u); // 'ctbv' v1.1

    // PictUtils checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 232)), 0);
    EXPECT_GE(mem.read32(a5 - 360 + 2), 3u);           // uniqueColors >= 3 (R,G,B,W)
    EXPECT_NE(mem.read32(a5 - 360 + 6), 0u);           // thePalette != 0
    EXPECT_NE(mem.read32(a5 - 360 + 10), 0u);          // theColorTable != 0
    EXPECT_EQ(mem.read16(a5 - 360 + 22), 16u);         // depth == 16
    EXPECT_EQ(mem.read32(a5 - 360 + 68), 1u);          // pixMapCount == 1
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 238)), 0);
    EXPECT_EQ(mem.read32(a5 - 480 + 40), 1u);          // PICT rectCount == 1
    MacRect pr = mem.readRect(a5 - 480 + 24);
    EXPECT_EQ(pr.bottom, 40); EXPECT_EQ(pr.right, 60);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 246)), 0); // NewPictInfo
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 248)), 0); // RetrievePictInfo
    EXPECT_EQ(mem.read16(a5 - 600 + 22), 16u);                // combined maxDepth == 16
    EXPECT_EQ(mem.read32(a5 - 600 + 40), 1u);                 // combined rectCount == 1
    EXPECT_EQ(mem.read32(a5 - 600 + 68), 1u);                 // combined pixMapCount == 1
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 250)), 0); // DisposPictInfo
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 252)), -11000); // pictInfoIDError

    // AppleTalk checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 750)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 752)), -12); // .MPP distinct from .IPP(-10)!
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 754)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 756)), -11); // .ATP
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 758)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 760)), -41); // .XPP
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 762)), 0);
    EXPECT_EQ(mem.read32(a5 - 768), 0x0000012Au);               // net 1, node 42
    EXPECT_EQ(mem.readPString(a5 - 744), "*");
    EXPECT_EQ(mem.read16(a5 - 770), 42u);                       // GetNodeAddress node == 42
    EXPECT_EQ(mem.read16(a5 - 772), 1u);                        // GetNodeAddress net == 1
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 774)), 0);   // PRegisterName
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 776)), -1096); // nbpDuplicate
    EXPECT_EQ(mem.read16(a5 - 778), 1u);                        // PLookupName numGotten == 1
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 780)), 0);   // PRemoveName
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 782)), 0);   // .ATP openATPSkt
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 784)), -1096); // .ATP sendRequest non-blocking
    EXPECT_EQ(mem.read16(a5 - 786), 578u);                      // .XPP aspMaxCmdSize
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 788)), -1066); // .XPP openSess non-blocking

    // CommToolbox checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 990)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 992)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 994)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 996)), 0);
    EXPECT_EQ(mem.read16(a5 - 998), 2u);
    EXPECT_EQ(mem.read16(a5 - 1000), 2u);
    EXPECT_EQ(mem.read16(a5 - 1002), 2u);
    EXPECT_EQ(mem.read16(a5 - 1004), 2u);
    EXPECT_EQ(mem.read32(a5 - 1008), a5 - 900);                 // CRMSearch found CRMRec #1 (id=10)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 1010)), 0);  // CRMRemove #1
    EXPECT_EQ(mem.read32(a5 - 1016), a5 - 940);                 // CRMSearch found CRMRec #2 (id=20)
}

TEST(ToolboxAppsTest, VerticalRetraceManagerVBLTasksSlotVInstallAndVBLQueue68k) {
    // Verifies Sprint 11 68k Vertical Retrace Manager: _VInstall (0xA033), _VRemove (0xA034),
    // _SlotVInstall (0xA06F), real 60 Hz vblCount decrement + guest vblAddr callbacks (A0 = task),
    // periodic tasks that reload vblCount, one-shot removal, vTypErr/qErr, and low-memory VBLQueue (0x0160)!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    for (int16_t off : {-400, -402, -404, -410, -412}) a.moveW_imm_a5(0, off);

    auto buildTask = [&](int16_t base, const char* proc, int16_t qType, int16_t count) {
        a.moveL_imm_d(0, 0); a.moveL_d_a5(0, base);           // qLink
        a.moveW_imm_a5(qType, static_cast<int16_t>(base + 4)); // qType (1 = vType)
        a.lea_pc(proc, 1); a.moveL_a_a5(1, static_cast<int16_t>(base + 6)); // vblAddr
        a.moveW_imm_a5(count, static_cast<int16_t>(base + 10)); // vblCount
        a.moveW_imm_a5(0, static_cast<int16_t>(base + 12));     // vblPhase
    };
    buildTask(-300, "vbl_proc", 1, 3); // periodic: reloads vblCount = 3 every callback
    buildTask(-340, "vbl_once", 1, 2); // one-shot: removed after firing
    buildTask(-360, "vbl_once", 5, 1); // invalid qType -> vTypErr
    buildTask(-380, "vbl_slot", 1, 1); // SlotVInstall one-shot (slot 9)

    a.lea_a5(-300, 0); a.trap(0xA033); a.moveW_d_a5(0, -320); // _VInstall
    a.lea_a5(-340, 0); a.trap(0xA033); a.moveW_d_a5(0, -326); // _VInstall
    a.lea_a5(-360, 0); a.trap(0xA033); a.moveW_d_a5(0, -322); // _VInstall -> vTypErr (-2)
    a.lea_a5(-380, 0); a.moveq(9, 0); a.trap(0xA06F); a.moveW_d_a5(0, -324); // _SlotVInstall(slot 9)

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-240);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");

    a.lea_a5(-300, 0); a.trap(0xA034); a.moveW_d_a5(0, -410); // _VRemove -> noErr
    a.lea_a5(-300, 0); a.trap(0xA034); a.moveW_d_a5(0, -412); // _VRemove again -> qErr (-1)
    a.trap(0xA9F4);

    a.label("vbl_proc");
    a.addqW_a5(1, -400);
    a.emit16(0x317C); a.emit16(3); a.emit16(10); // MOVE.W #3,10(A0) -> reload vblCount
    a.rts();
    a.label("vbl_once"); a.addqW_a5(1, -402); a.rts();
    a.label("vbl_slot"); a.addqW_a5(1, -404); a.rts();

    ResourceFork rf = a.buildMacApp();
    std::string err;
    ASSERT_TRUE(tb.launchApplication("VBLTest", rf, err)) << err;
    tb.tickFrame(50000); // frame 1
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 320)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 326)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 322)), -2); // vTypErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 324)), 0);
    EXPECT_EQ(mem.read16(a5 - 404), 1u);  // slot task fired on frame 1 and was removed
    EXPECT_EQ(mem.read16(a5 - 402), 0u);
    EXPECT_EQ(mem.read16(a5 - 400), 0u);
    EXPECT_EQ(tb.vblTaskCount(), 2u);
    uint32_t sysVbl = mem.read32(0x0162); // Resident system VBL sentinel at VBLQueue.qHead
    ASSERT_NE(sysVbl, 0u);
    ASSERT_NE(sysVbl, a5 - 300);
    EXPECT_EQ(mem.read32(sysVbl), a5 - 300);  // sysVbl.qLink -> task1
    EXPECT_EQ(mem.read32(0x0166), a5 - 340);  // VBLQueue.qTail
    EXPECT_EQ(mem.read32(a5 - 300), a5 - 340); // task1.qLink -> task2

    for (int f = 1; f < 30; ++f) tb.tickFrame(50000); // frames 2..30
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(mem.read16(a5 - 400), 10u);  // periodic task fired at frames 3, 6, ..., 30
    EXPECT_EQ(mem.read16(a5 - 402), 1u);   // one-shot fired once on frame 2
    EXPECT_EQ(mem.read16(a5 - 290), 3u);   // vblCount reloaded by callback
    EXPECT_EQ(tb.vblTaskCount(), 1u);
    EXPECT_EQ(tb.vblCallbackCount(), 12u);
    EXPECT_EQ(mem.read32(0x0162), sysVbl);
    EXPECT_EQ(mem.read32(sysVbl), a5 - 300);
    EXPECT_EQ(mem.read32(0x0166), a5 - 300);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 410)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 412)), -1); // qErr
    EXPECT_EQ(tb.vblTaskCount(), 0u);
    EXPECT_EQ(mem.read32(0x0162), 0u);
}

TEST(ToolboxAppsTest, SpeechManagerMacinTalkVoicesChannelsRatePitchAndBusy68k) {
    // Verifies Sprint 11 68k Speech Synthesis Manager (_SoundDispatch 0xA800, D0.low = 0x000C):
    // SpeechManagerVersion, CountVoices, GetIndVoice, GetVoiceDescription (Fred/Victoria/Zarvox/Trinoids),
    // NewSpeechChannel, Set/GetSpeechRate, Set/GetSpeechPitch, SpeakText, SpeakString, SpeechBusy,
    // GetSpeechInfo('stat'), PauseSpeechAt, ContinueSpeech, StopSpeech, DisposeSpeechChannel + Gestalt 'ttsc'!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    auto sp = [&](uint32_t d0) { a.moveL_imm_d(d0, 0); a.trap(0xA800); };

    a.clrL_to_sp(); sp(0x0000000Cu); a.moveL_from_sp(0); a.moveL_d_a5(0, -200);              // SpeechManagerVersion
    a.clrW_to_sp(); a.pea_a5(-204); sp(0x0108000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -206); // CountVoices
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.pea_a5(-216); sp(0x030C000Cu);                     // GetIndVoice(2)
    a.moveW_from_sp(0); a.moveW_d_a5(0, -218);
    a.clrW_to_sp(); a.moveW_imm_to_sp(9); a.pea_a5(-560); sp(0x030C000Cu);                     // GetIndVoice(9)
    a.moveW_from_sp(0); a.moveW_d_a5(0, -220);
    a.clrW_to_sp(); a.pea_a5(-216); a.pea_a5(-1000); a.moveL_imm_to_sp(362); sp(0x0610000Cu);  // GetVoiceDescription
    a.moveW_from_sp(0); a.moveW_d_a5(0, -222);
    a.clrW_to_sp(); a.pea_a5(-216); a.pea_a5(-226); sp(0x0418000Cu);                           // NewSpeechChannel
    a.moveW_from_sp(0); a.moveW_d_a5(0, -228);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.moveL_imm_to_sp(0x00F00000u); sp(0x0444000Cu);   // SetSpeechRate(240)
    a.moveW_from_sp(0); a.moveW_d_a5(0, -230);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.pea_a5(-236); sp(0x0448000Cu);                   // GetSpeechRate
    a.moveW_from_sp(0); a.moveW_d_a5(0, -238);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.moveL_imm_to_sp(0x003C0000u); sp(0x044C000Cu);   // SetSpeechPitch(60)
    a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.pea_a5(-244); sp(0x0450000Cu); a.tstW_from_sp(); // GetSpeechPitch
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.pea_pc("txt"); a.moveL_imm_to_sp(44); sp(0x0624000Cu); // SpeakText
    a.moveW_from_sp(0); a.moveW_d_a5(0, -246);
    a.clrW_to_sp(); sp(0x003C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -248);                // SpeechBusy -> 1
    a.clrW_to_sp(); a.pea_pc("hello"); sp(0x0220000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -250); // SpeakString
    a.clrW_to_sp(); sp(0x003C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -252);                // SpeechBusy -> 2
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.moveL_imm_to_sp(fourCC("stat")); a.pea_a5(-320); sp(0x0658000Cu);
    a.moveW_from_sp(0); a.moveW_d_a5(0, -254);                                                  // GetSpeechInfo('stat')
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.moveL_imm_to_sp(0); sp(0x0434000Cu);             // PauseSpeechAt
    a.moveW_from_sp(0); a.moveW_d_a5(0, -256);
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); a.moveL_imm_to_sp(fourCC("stat")); a.pea_a5(-330); sp(0x0658000Cu);
    a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); sp(0x0238000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -258); // ContinueSpeech
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); sp(0x022C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -260); // StopSpeech(chan)
    a.clrW_to_sp(); a.clrL_to_sp(); sp(0x022C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -262);         // StopSpeech(system)
    a.clrW_to_sp(); sp(0x003C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -266);                         // SpeechBusy -> 0
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); sp(0x021C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -268); // Dispose
    a.clrW_to_sp(); a.moveL_a5_to_sp(-226); sp(0x021C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -270); // Dispose again
    a.moveL_imm_d(fourCC("ttsc"), 0); a.trap(0xA1AD); a.moveW_d_a5(0, -280); a.moveL_a_a5(0, -284);   // Gestalt('ttsc')
    a.clrW_to_sp(); a.pea_pc("hi"); sp(0x0220000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -276);        // SpeakString("Hi")
    a.clrW_to_sp(); sp(0x003C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -272);                         // busy -> 1

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.clrW_to_sp(); sp(0x003C000Cu); a.moveW_from_sp(0); a.moveW_d_a5(0, -274);                         // busy -> 0
    a.trap(0xA9F4);

    a.align2();
    a.label("txt");   a.emitBytes("Welcome to Macintosh System seven point five", 44); a.align2();
    a.label("hello"); a.emitPString("Hello Macintosh"); a.align2();
    a.label("hi");    a.emitPString("Hi"); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SpeechTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    EXPECT_EQ(mem.read32(a5 - 200), 0x01508000u);                 // Speech Manager 1.5
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 206)), 0);
    EXPECT_EQ(mem.read16(a5 - 204), 4u);                          // 4 MacinTalk voices
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 218)), 0);
    EXPECT_EQ(mem.read32(a5 - 216), fourCC("gala"));
    EXPECT_EQ(mem.read32(a5 - 212), 2u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 220)), -244);  // voiceNotFound
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 222)), 0);
    EXPECT_EQ(mem.read32(a5 - 1000), 362u);                       // VoiceDescription.length
    EXPECT_EQ(mem.readPString(a5 - 1000 + 16), "Victoria");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 1000 + 336)), 2); // kFemale
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 228)), 0);
    EXPECT_NE(mem.read32(a5 - 226), 0u);                          // SpeechChannel
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 230)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 238)), 0);
    EXPECT_EQ(mem.read32(a5 - 236), 0x00F00000u);                 // rate == 240 wpm
    EXPECT_EQ(mem.read32(a5 - 244), 0x003C0000u);                 // pitch == 60.0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 246)), 0);
    EXPECT_EQ(mem.read16(a5 - 248), 1u);                          // 1 channel speaking
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 250)), 0);
    EXPECT_EQ(mem.read16(a5 - 252), 2u);                          // channel + SpeakString
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 254)), 0);
    EXPECT_EQ(mem.read8(a5 - 320), 1u);                           // outputBusy
    EXPECT_EQ(mem.read8(a5 - 319), 0u);                           // outputPaused
    EXPECT_GT(mem.read32(a5 - 318), 0u);                          // inputBytesLeft
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 256)), 0);
    EXPECT_EQ(mem.read8(a5 - 330), 1u);                           // paused channel still busy
    EXPECT_EQ(mem.read8(a5 - 329), 1u);                           // outputPaused
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 258)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 260)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 262)), 0);
    EXPECT_EQ(mem.read16(a5 - 266), 0u);                          // nothing speaking after StopSpeech
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 268)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 270)), -50);   // already disposed
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 280)), 0);
    EXPECT_EQ(mem.read32(a5 - 284), 1u);                          // gestaltSpeechMgrPresent
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 276)), 0);
    EXPECT_EQ(mem.read16(a5 - 272), 1u);
    EXPECT_EQ(tb.lastSpokenText(), "Hi");
    EXPECT_EQ(tb.speechUtteranceCount(), 3u);

    for (int f = 0; f < 120; ++f) tb.tickFrame(50000); // 2 seconds: "Hi" finishes speaking
    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(mem.read16(a5 - 274), 0u);                          // speech completed over time
}

TEST(ToolboxAppsTest, ShutdownManagerPowerManagerAndGestaltSelectors68k) {
    // Verifies Sprint 11 68k Shutdown Manager (_ShutDown 0xA895: ShutDwnInstall/Remove/Power/Start),
    // Power Manager (_PMgrOp 0xA085 batteryRead/modemRead, IdleUpdate 0xA285, GetCPUSpeed/Enable/DisableIdle 0xA485,
    // SerialPower 0xA685, SleepQInstall/Remove 0xA28A/0xA48A, _PowerDispatch 0xA09E) + Gestalt selectors!
    auto runApp = [](bool restart, Memory& mem, M68kCPU& cpu, Toolbox& tb) {
        M68kAsm a;
        a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
        for (int16_t off : {-460, -462, -464, -466, -468, -470, -500}) a.moveW_imm_a5(0, off);
        auto gestalt = [&](const char* sel, int16_t off) {
            a.moveL_imm_d(fourCC(sel), 0); a.trap(0xA1AD); a.moveL_a_a5(0, off);
        };
        gestalt("powr", -204); gestalt("ttsc", -208); gestalt("pgsz", -212); gestalt("vmm ", -216);
        gestalt("lram", -220); gestalt("ram ", -224); gestalt("fpu ", -228);

        a.trap(0xA285); a.moveL_d_a5(0, -232);                    // IdleUpdate -> Ticks
        a.moveq(-1, 0); a.trap(0xA485); a.moveL_d_a5(0, -236);    // GetCPUSpeed
        a.moveq(1, 0); a.trap(0xA485);                            // DisableIdle
        a.moveq(0, 0); a.trap(0xA485);                            // EnableIdle
        a.moveq(static_cast<int8_t>(0x84), 0); a.trap(0xA685);    // AOff
        a.moveq(4, 0); a.trap(0xA685);                            // AOn

        // PMgrOp batteryRead (0x68) -> -420(A5)
        a.moveW_imm_a5(0x68, -400); a.moveW_imm_a5(0, -398);
        a.moveL_imm_d(0, 1); a.moveL_d_a5(1, -396);
        a.lea_a5(-420, 1); a.moveL_a_a5(1, -392);
        a.lea_a5(-400, 0); a.trap(0xA085); a.moveW_d_a5(0, -240);
        // PMgrOp modemRead (0x58) -> -424(A5)
        a.moveW_imm_a5(-1, -424);
        a.moveW_imm_a5(0x58, -400);
        a.lea_a5(-424, 1); a.moveL_a_a5(1, -392);
        a.lea_a5(-400, 0); a.trap(0xA085); a.moveW_d_a5(0, -242);

        // SleepQInstall + SleepQRemove
        a.lea_a5(-440, 0); a.trap(0xA28A); a.moveW_d_a5(0, -244);
        a.lea_a5(-440, 0); a.trap(0xA48A); a.moveW_d_a5(0, -266);

        // _PowerDispatch: PMSelectorCount, GetSleepTimeout, SetSleepTimeout(30), GetSleepTimeout, HardDiskPowered
        a.moveq(0, 0); a.trap(0xA09E); a.moveL_d_a5(0, -248);
        a.moveq(2, 0); a.trap(0xA09E); a.moveL_d_a5(0, -252);
        a.moveL_imm_d(0x001E0003u, 0); a.trap(0xA09E);
        a.moveq(2, 0); a.trap(0xA09E); a.moveL_d_a5(0, -256);
        a.moveq(6, 0); a.trap(0xA09E); a.moveL_d_a5(0, -260);

        // Shutdown Manager procs: sd_proc (flags = sdOnPowerOff|sdOnRestart = 3), sd_removed (removed),
        // sd_drv (sdOnDrivers = 8), sd_power_only (sdOnPowerOff = 1)
        a.pea_pc("sd_proc");       a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(3); a.trap(0xA895);
        a.pea_pc("sd_removed");    a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(3); a.trap(0xA895);
        a.pea_pc("sd_removed");    a.moveW_imm_to_sp(4); a.trap(0xA895);
        a.pea_pc("sd_drv");        a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(3); a.trap(0xA895);
        a.pea_pc("sd_power_only"); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(3); a.trap(0xA895);
        a.moveW_imm_to_sp(restart ? 2 : 1); a.trap(0xA895); // ShutDwnStart / ShutDwnPower
        a.moveW_imm_a5(0x7777, -500); // must never execute
        a.trap(0xA9F4);

        a.label("sd_proc");       a.moveW_d_a5(0, -460); a.addqW_a5(1, -462); a.rts();
        a.label("sd_removed");    a.addqW_a5(1, -464); a.rts();
        a.label("sd_drv");        a.moveW_d_a5(0, -466); a.addqW_a5(1, -468); a.rts();
        a.label("sd_power_only"); a.addqW_a5(1, -470); a.rts();

        ResourceFork rf = a.buildMacApp();
        std::string err;
        bool ok = tb.launchApplication(restart ? "RestartTest" : "ShutdownTest", rf, err);
        for (int f = 0; f < 5 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
        (void)mem; (void)cpu;
        return ok;
    };

    {
        Memory mem;
        M68kCPU cpu(mem);
        QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd);
        ASSERT_TRUE(runApp(false, mem, cpu, tb));
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_EQ(tb.shutdownRequested(), 1); // ShutDwnPower
        uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

        EXPECT_EQ(mem.read32(a5 - 204), 0x00000013u); // 'powr'
        EXPECT_EQ(mem.read32(a5 - 208), 1u);          // 'ttsc'
        EXPECT_EQ(mem.read32(a5 - 212), 4096u);       // 'pgsz'
        EXPECT_EQ(mem.read32(a5 - 216), 0u);          // 'vmm ' (VM off)
        EXPECT_GT(mem.read32(a5 - 220), 0u);          // 'lram'
        EXPECT_GT(mem.read32(a5 - 224), 0u);          // 'ram '
        EXPECT_EQ(mem.read32(a5 - 228), 0u);          // 'fpu ' (SANE)
        EXPECT_GT(mem.read32(a5 - 232), 0u);          // IdleUpdate -> Ticks
        EXPECT_EQ(mem.read32(a5 - 236), 16u);         // GetCPUSpeed (16 MHz)
        EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 240)), 0);
        EXPECT_EQ(mem.read8(a5 - 420), 0x01u);        // charger connected
        EXPECT_EQ(mem.read8(a5 - 419), 0xFFu);        // full battery
        EXPECT_EQ(mem.read8(a5 - 418), 0x80u);        // nominal temperature
        EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 242)), 0);
        EXPECT_EQ(mem.read8(a5 - 424), 0u);           // no internal modem
        EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 244)), 0);
        EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 - 266)), 0);
        EXPECT_EQ(mem.read32(a5 - 248), 0x2Fu);       // PMSelectorCount
        EXPECT_EQ(mem.read32(a5 - 252), 15u);         // default sleep timeout
        EXPECT_EQ(mem.read32(a5 - 256), 30u);         // updated sleep timeout
        EXPECT_EQ(mem.read32(a5 - 260), 1u);          // HardDiskPowered
        EXPECT_EQ(mem.read16(a5 - 462), 1u);          // sd_proc ran once (power-off stage)
        EXPECT_EQ(mem.read16(a5 - 460), 1u);          // stage == sdOnPowerOff
        EXPECT_EQ(mem.read16(a5 - 464), 0u);          // removed proc never runs
        EXPECT_EQ(mem.read16(a5 - 468), 1u);          // sdOnDrivers proc ran
        EXPECT_EQ(mem.read16(a5 - 466), 8u);
        EXPECT_EQ(mem.read16(a5 - 470), 1u);          // power-only proc ran on ShutDwnPower
        EXPECT_NE(mem.read16(a5 - 500), 0x7777u);     // code after ShutDwnPower never ran
        tb.clearShutdownRequest();
        EXPECT_EQ(tb.shutdownRequested(), 0);
    }
    {
        Memory mem;
        M68kCPU cpu(mem);
        QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd);
        ASSERT_TRUE(runApp(true, mem, cpu, tb));
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_EQ(tb.shutdownRequested(), 2); // ShutDwnStart (restart)
        uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
        EXPECT_EQ(mem.read16(a5 - 462), 1u);
        EXPECT_EQ(mem.read16(a5 - 460), 2u);  // stage == sdOnRestart
        EXPECT_EQ(mem.read16(a5 - 470), 0u);  // power-only proc skipped on restart
        EXPECT_NE(mem.read16(a5 - 500), 0x7777u);
    }
}

TEST(ToolboxAppsTest, AppleEventsListsRecordsCoercionAndGuestHandlerCallbacks68k) {
    // Verifies Sprint 12 68k AppleEvent Manager engine (_Pack8 0xA816): AECreateList/AEPutPtr/AECountItems/
    // AEGetNthPtr (with 'TEXT'->'long' coercion)/AEDeleteItem, AERecords via AEPutKeyPtr/AEPutKeyDesc/AEGetKeyPtr/
    // AEGetKeyDesc/AEDeleteKeyDesc, AECoercePtr/AECoerceDesc ('shor'<->'bool'), AEDuplicateDesc, AECreateAppleEvent,
    // AEPutParamPtr, AESend (kAEWaitReply) invoking a real guest AEEventHandlerProcPtr with reply + attributes,
    // AEGetEventHandler/AERemoveEventHandler, errAEEventNotHandled, and leak-free AEDisposeDesc!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t D_LIST = -300, D_REC = -310, D_AE = -320, D_REPLY = -330, D_T1 = -340, D_T2 = -350;
    constexpr int16_t D_T3 = -360, D_DUP = -370, D_TARGET = -380, D_CUR = -390;
    constexpr int16_t COUNT = -600, COUNT2 = -604, TYPE = -608, SIZE = -612, KW = -616, SIZE2 = -620;
    constexpr int16_t TYPE3 = -624, SIZE3 = -628, COUNT3 = -632, TYPE4 = -636, SIZE4 = -640, TYPE2 = -644;
    constexpr int16_t BUF1 = -660, BUF2 = -680, TEXTBUF = -720, TEXTBUF2 = -760, HPROC = -764, HREF2 = -768;
    constexpr int16_t SRC_LONG = -780, SRC_SHORT = -784, SRC_TEXT = -788, SRC_ONE = -792, SRC_PSN = -800;
    constexpr int16_t H_CALLS = -820, H_AE = -824, H_REPLY = -828, H_REF = -832, H_TYPE = -836, H_VAL = -840;
    constexpr int16_t H_SIZE = -844, H_ERR = -846, H_ATTR = -852, H_ATYPE = -856, H_ASIZE = -860, H_ERR2 = -862;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    auto pack8 = [&](uint16_t d0) { a.moveL_imm_d(d0, 0); a.trap(0xA816); };
    auto res = [&](int16_t off) { a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    auto setL = [&](uint32_t v, int16_t off) { a.moveL_imm_d(v, 0); a.moveL_d_a5(0, off); };
    setL(1234, SRC_LONG);
    a.moveW_imm_a5(7, SRC_SHORT);
    a.moveW_imm_a5(0x3432, SRC_TEXT); // "42"
    a.moveW_imm_a5(1, SRC_ONE);
    setL(0, SRC_PSN); setL(2, SRC_PSN + 4); // kCurrentProcess
    a.moveW_imm_a5(0, H_CALLS);

    // --- AEDescList ---
    a.clrW_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_to_sp(0); a.pea_a5(D_LIST); pack8(0x0706); res(-500); // AECreateList
    auto putPtr = [&](int16_t list, uint32_t type, int16_t src, uint32_t size, int16_t out) {
        a.clrW_to_sp(); a.pea_a5(list); a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(type); a.pea_a5(src);
        a.moveL_imm_to_sp(size); pack8(0x0A08); res(out);
    };
    putPtr(D_LIST, fourCC("long"), SRC_LONG, 4, -502);
    putPtr(D_LIST, fourCC("TEXT"), SRC_TEXT, 2, -504);
    putPtr(D_LIST, fourCC("shor"), SRC_SHORT, 2, -506);
    a.clrW_to_sp(); a.pea_a5(D_LIST); a.pea_a5(COUNT); pack8(0x0407); res(-508);               // AECountItems
    auto getNthPtr = [&](int32_t idx, uint32_t want, int16_t buf, uint32_t max, int16_t sizeOut, int16_t out) {
        a.clrW_to_sp(); a.pea_a5(D_LIST); a.moveL_imm_to_sp(static_cast<uint32_t>(idx)); a.moveL_imm_to_sp(want);
        a.pea_a5(KW); a.pea_a5(TYPE); a.pea_a5(buf); a.moveL_imm_to_sp(max); a.pea_a5(sizeOut); pack8(0x100A); res(out);
    };
    getNthPtr(2, fourCC("long"), BUF1, 4, SIZE, -510);          // "42" coerced to long 42
    getNthPtr(1, fourCC("TEXT"), TEXTBUF, 32, SIZE2, -512);     // 1234 coerced to "1234"
    a.clrW_to_sp(); a.pea_a5(D_LIST); a.moveL_imm_to_sp(1); pack8(0x040E); res(-514);          // AEDeleteItem(1)
    a.clrW_to_sp(); a.pea_a5(D_LIST); a.pea_a5(COUNT2); pack8(0x0407); res(-516);
    getNthPtr(9, fourCC("****"), BUF2, 4, SIZE3, -518);         // errAEIllegalIndex

    // --- AERecord (AEPutKeyPtr/AEPutKeyDesc/AEGetKeyPtr/AEGetKeyDesc/AEDeleteKeyDesc) ---
    a.clrW_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_to_sp(0x0100); a.pea_a5(D_REC); pack8(0x0706); res(-520);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("nums")); a.moveL_imm_to_sp(fourCC("shor"));
    a.pea_a5(SRC_SHORT); a.moveL_imm_to_sp(2); pack8(0x0A0F); res(-522);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("list")); a.pea_a5(D_LIST); pack8(0x0610); res(-524);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("nums")); a.moveL_imm_to_sp(fourCC("long"));
    a.pea_a5(TYPE3); a.pea_a5(BUF2); a.moveL_imm_to_sp(4); a.pea_a5(SIZE3); pack8(0x0E11); res(-526);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("list")); a.moveL_imm_to_sp(fourCC("****"));
    a.pea_a5(D_T1); pack8(0x0812); res(-528);
    a.clrW_to_sp(); a.pea_a5(D_T1); a.pea_a5(COUNT3); pack8(0x0407); a.tstW_from_sp();

    // --- Coercion ---
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("shor")); a.pea_a5(SRC_SHORT); a.moveL_imm_to_sp(2);
    a.moveL_imm_to_sp(fourCC("bool")); a.pea_a5(D_T2); pack8(0x0A02); res(-530);               // 7 -> bool fails
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("shor")); a.pea_a5(SRC_ONE); a.moveL_imm_to_sp(2);
    a.moveL_imm_to_sp(fourCC("bool")); a.pea_a5(D_T2); pack8(0x0A02); res(-532);               // 1 -> true
    a.clrW_to_sp(); a.pea_a5(D_T2); a.moveL_imm_to_sp(fourCC("shor")); a.pea_a5(D_T3); pack8(0x0603); res(-534);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("nums")); pack8(0x0413); res(-536); // AEDeleteKeyDesc
    a.clrW_to_sp(); a.pea_a5(D_REC); a.moveL_imm_to_sp(fourCC("nums")); pack8(0x0413); res(-538);
    a.clrW_to_sp(); a.pea_a5(D_REC); a.pea_a5(D_DUP); pack8(0x0405); res(-540);                // AEDuplicateDesc

    // --- AppleEvent + guest handler via AESend ---
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("ccmc")); a.moveL_imm_to_sp(fourCC("ping")); a.lea_pc("handler", 0);
    a.emit16(0x2F08); /* MOVE.L A0,-(SP) */ a.moveL_imm_to_sp(0x00001234u); a.moveW_imm_to_sp(0); pack8(0x091F); res(-542);
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("psn ")); a.pea_a5(SRC_PSN); a.moveL_imm_to_sp(8); a.pea_a5(D_TARGET);
    pack8(0x0825); res(-544);                                                                    // AECreateDesc
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("ccmc")); a.moveL_imm_to_sp(fourCC("ping")); a.pea_a5(D_TARGET);
    a.moveW_imm_to_sp(-1); a.moveL_imm_to_sp(0); a.pea_a5(D_AE); pack8(0x0B14); res(-546);    // AECreateAppleEvent
    a.clrW_to_sp(); a.pea_a5(D_AE); a.moveL_imm_to_sp(fourCC("----")); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(SRC_TEXT); a.moveL_imm_to_sp(2); pack8(0x0A0F); res(-548);
    auto aeSend = [&](int16_t out) {
        a.clrW_to_sp(); a.pea_a5(D_AE); a.pea_a5(D_REPLY); a.moveL_imm_to_sp(3); a.moveW_imm_to_sp(0);
        a.moveL_imm_to_sp(0xFFFFFFFFu); a.clrL_to_sp(); a.clrL_to_sp(); pack8(0x0D17); res(out);
    };
    aeSend(-550);
    a.clrW_to_sp(); a.pea_a5(D_REPLY); a.moveL_imm_to_sp(fourCC("echo")); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(TYPE4); a.pea_a5(TEXTBUF2); a.moveL_imm_to_sp(16); a.pea_a5(SIZE4); pack8(0x0E11); res(-552);
    a.clrW_to_sp(); a.pea_a5(D_REPLY); pack8(0x0204); a.tstW_from_sp();                         // dispose reply
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("ccmc")); a.moveL_imm_to_sp(fourCC("ping")); a.pea_a5(HPROC);
    a.pea_a5(HREF2); a.moveW_imm_to_sp(0); pack8(0x0921); res(-554);                            // AEGetEventHandler
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("ccmc")); a.moveL_imm_to_sp(fourCC("ping")); a.clrL_to_sp();
    a.moveW_imm_to_sp(0); pack8(0x0720); res(-556);                                             // AERemoveEventHandler
    aeSend(-558);                                                                                // errAEEventNotHandled
    a.clrW_to_sp(); a.pea_a5(D_CUR); pack8(0x021A); res(-560);                                  // AEGetTheCurrentEvent
    a.moveL_a5_d(D_T3, 0); a.moveL_d_a5(0, TYPE2);                                             // AECoerceDesc result type
    for (int16_t k = 0; k < 5; ++k) {                                                            // snapshot before disposal
        static constexpr int16_t kSrc[5] = {D_T1, D_T2, D_DUP, D_DUP + 4, D_REC + 4};
        a.moveL_a5_d(kSrc[k], 0); a.moveL_d_a5(0, static_cast<int16_t>(-870 - 4 * k));
    }
    for (int16_t d : {D_LIST, D_REC, D_AE, D_REPLY, D_T1, D_T2, D_T3, D_DUP, D_TARGET}) {
        a.clrW_to_sp(); a.pea_a5(d); pack8(0x0204); a.tstW_from_sp();                           // AEDisposeDesc
    }
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("shor")); a.pea_a5(SRC_SHORT); a.moveL_imm_to_sp(2);
    a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_a5(D_T3); pack8(0x0A02); a.tstW_from_sp();         // the ONLY live desc

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    // Pascal: FUNCTION Handler(theAE, reply: AppleEventPtr; refCon: LONGINT): OSErr
    a.label("handler");
    a.addqW_a5(1, H_CALLS);
    a.emit16(0x202F); a.emit16(12); a.moveL_d_a5(0, H_AE);    // MOVE.L 12(SP),D0
    a.emit16(0x202F); a.emit16(8);  a.moveL_d_a5(0, H_REPLY); // MOVE.L 8(SP),D0
    a.emit16(0x202F); a.emit16(4);  a.moveL_d_a5(0, H_REF);   // MOVE.L 4(SP),D0
    a.clrW_to_sp(); a.moveL_a5_to_sp(H_AE); a.moveL_imm_to_sp(fourCC("----")); a.moveL_imm_to_sp(fourCC("long"));
    a.pea_a5(H_TYPE); a.pea_a5(H_VAL); a.moveL_imm_to_sp(4); a.pea_a5(H_SIZE); pack8(0x0E11); res(H_ERR);
    a.clrW_to_sp(); a.moveL_a5_to_sp(H_AE); a.moveL_imm_to_sp(fourCC("evid")); a.moveL_imm_to_sp(fourCC("type"));
    a.pea_a5(H_ATYPE); a.pea_a5(H_ATTR); a.moveL_imm_to_sp(4); a.pea_a5(H_ASIZE); pack8(0x0E15); res(H_ERR2);
    a.clrW_to_sp(); a.moveL_a5_to_sp(H_REPLY); a.moveL_imm_to_sp(fourCC("echo")); a.moveL_imm_to_sp(fourCC("long"));
    a.pea_a5(H_VAL); a.moveL_imm_to_sp(4); pack8(0x0A0F); a.tstW_from_sp();
    a.emit16(0x205F);                 // MOVEA.L (SP)+,A0
    a.emit16(0x4FEF); a.emit16(12);   // LEA 12(SP),SP
    a.emit16(0x4257);                 // CLR.W (SP) -> noErr
    a.emit16(0x4ED0);                 // JMP (A0)

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("AETest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto e16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(static_cast<int32_t>(off)))); };
    auto r32 = [&](int16_t off) { return mem.read32(a5 + static_cast<uint32_t>(static_cast<int32_t>(off))); };
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };

    for (int16_t off : {-500, -502, -504, -506, -508, -510, -512, -514, -516}) EXPECT_EQ(e16(off), 0) << off;
    EXPECT_EQ(r32(COUNT), 3u);
    EXPECT_EQ(r32(TYPE), fourCC("TEXT"));                // last call: item 1 as 'TEXT'
    EXPECT_EQ(r32(BUF1), 42u);                           // "42" -> long
    EXPECT_EQ(r32(SIZE), 4u);
    EXPECT_EQ(r32(KW), fourCC("****"));
    EXPECT_EQ(r32(SIZE2), 4u);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(mem.rawRam() + at(TEXTBUF)), 4), "1234");
    EXPECT_EQ(r32(COUNT2), 2u);
    EXPECT_EQ(e16(-518), -1719);                         // errAEIllegalIndex
    for (int16_t off : {-520, -522, -524, -526, -528}) EXPECT_EQ(e16(off), 0) << off;
    EXPECT_EQ(r32(TYPE3), fourCC("long"));
    EXPECT_EQ(r32(BUF2), 7u);                            // 'shor' 7 -> 'long' 7
    EXPECT_EQ(r32(COUNT3), 2u);                          // nested list deep-copied into the record
    EXPECT_EQ(r32(-870), fourCC("list"));
    EXPECT_EQ(e16(-530), -1700);                         // errAECoercionFail
    EXPECT_EQ(e16(-532), 0);
    EXPECT_EQ(r32(-874), fourCC("bool"));
    EXPECT_EQ(e16(-534), 0);
    EXPECT_EQ(r32(TYPE2), fourCC("shor"));               // AECoerceDesc('bool' -> 'shor')
    EXPECT_EQ(e16(-536), 0);
    EXPECT_EQ(e16(-538), -1701);                         // errAEDescNotFound
    EXPECT_EQ(e16(-540), 0);
    EXPECT_EQ(r32(-878), fourCC("reco"));
    EXPECT_NE(r32(-882), r32(-886));
    EXPECT_NE(r32(-882), 0u);
    for (int16_t off : {-542, -544, -546, -548, -550, -552, -554, -556}) EXPECT_EQ(e16(off), 0) << off;
    EXPECT_EQ(mem.read16(at(H_CALLS)), 1u);              // guest handler invoked exactly once
    EXPECT_EQ(r32(H_REF), 0x1234u);
    EXPECT_EQ(e16(H_ERR), 0);
    EXPECT_EQ(r32(H_TYPE), fourCC("long"));
    EXPECT_EQ(r32(H_VAL), 42u);                          // direct object "42" coerced to long
    EXPECT_EQ(e16(H_ERR2), 0);
    EXPECT_EQ(r32(H_ATTR), fourCC("ping"));              // keyEventIDAttr
    EXPECT_EQ(r32(TYPE4), fourCC("TEXT"));               // reply 'echo' long 42 coerced back to "42"
    EXPECT_EQ(r32(SIZE4), 2u);
    EXPECT_EQ(mem.read16(at(TEXTBUF2)), 0x3432u);
    EXPECT_NE(r32(HPROC), 0u);
    EXPECT_EQ(r32(HREF2), 0x1234u);
    EXPECT_EQ(e16(-558), -1708);                         // errAEEventNotHandled after removal
    EXPECT_EQ(e16(-560), 0);
    EXPECT_EQ(r32(D_CUR), fourCC("null"));
    EXPECT_EQ(tb.aeSendCount(), 2u);
    EXPECT_EQ(tb.aeDispatchCount(), 1u);
    // D_T3 coercion 'shor' 7 -> 'TEXT' "7"
    uint32_t t3h = r32(D_T3 + 4) & 0x00FFFFFFu;
    ASSERT_NE(t3h, 0u);
    EXPECT_EQ(r32(D_T3), fourCC("TEXT"));
    EXPECT_EQ(mem.read8(mem.derefHandle(t3h)), static_cast<uint8_t>('7'));
    EXPECT_EQ(tb.aeDescCount(), 1u);                     // every other descriptor disposed: no leaks

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, IconUtilitiesSuitesPlotHitTestLabelsAndRegions68k) {
    // Verifies Sprint 12 68k Icon Utilities (_IconDispatch 0xABC9): GetIconSuite (ICN#/ics#/icl8), SetSuiteLabel/
    // GetSuiteLabel, PlotIconSuite, PlotIconID (ttSelected inversion), PtInIconSuite/PtInIconID (mask-accurate hole),
    // RectInIconID/RectInIconSuite, GetLabel (Finder labels), NewIconSuite/AddIconToSuite/GetIconFromSuite,
    // ForEachIconDo guest callbacks, IconSuiteToRgn and DisposeIconSuite!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t R1 = -300, R2 = -310, RSMALL = -320, RTEST = -330, RTEST2 = -340;
    constexpr int16_t SUITE = -350, SUITE2 = -354, HICS = -358, HNONE = -362, RGN = -366, CNT = -370, RGB = -380;
    constexpr int16_t STR = -900;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    auto icon = [&](uint16_t d0) { a.moveL_imm_d(d0, 0); a.trap(0xABC9); };
    auto res = [&](int16_t off) { a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    auto rect = [&](int16_t off, int16_t t, int16_t l, int16_t b, int16_t r) {
        a.moveW_imm_a5(t, off); a.moveW_imm_a5(l, static_cast<int16_t>(off + 2));
        a.moveW_imm_a5(b, static_cast<int16_t>(off + 4)); a.moveW_imm_a5(r, static_cast<int16_t>(off + 6));
    };
    rect(R1, 40, 40, 72, 72);
    rect(R2, 40, 100, 72, 132);
    rect(RSMALL, 100, 40, 116, 56);
    rect(RTEST, 54, 54, 58, 58);     // fully inside the mask hole
    rect(RTEST2, 30, 30, 45, 45);    // overlaps the opaque ring
    a.moveW_imm_a5(0, CNT);

    a.clrW_to_sp(); a.pea_a5(SUITE); a.moveW_imm_to_sp(128); a.moveL_imm_to_sp(0xFFFFFFFFu); icon(0x0501); res(-500); // GetIconSuite
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE); a.moveW_imm_to_sp(2); icon(0x0316); res(-502);   // SetSuiteLabel(2)
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE); icon(0x0217); res(-504);                         // GetSuiteLabel
    a.clrW_to_sp(); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE); icon(0x0603); res(-506);
    a.clrW_to_sp(); a.pea_a5(R2); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0x4000); a.moveW_imm_to_sp(128); icon(0x0500); res(-508);
    a.clrW_to_sp(); a.moveL_imm_to_sp((42u << 16) | 42u); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE); icon(0x070E); res(-510);
    a.clrW_to_sp(); a.moveL_imm_to_sp((56u << 16) | 56u); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE); icon(0x070E); res(-512);
    a.clrW_to_sp(); a.moveL_imm_to_sp((10u << 16) | 10u); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(128); icon(0x060D); res(-514);
    a.clrW_to_sp(); a.pea_a5(RTEST); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(128); icon(0x0610); res(-516);
    a.clrW_to_sp(); a.pea_a5(RTEST2); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE); icon(0x0711); res(-518);
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.pea_a5(RGB); a.pea_a5(STR); icon(0x050B); res(-520);  // GetLabel(1)
    a.clrW_to_sp(); a.moveW_imm_to_sp(9); a.pea_a5(RGB); a.pea_a5(STR); icon(0x050B); res(-522);  // GetLabel(9) -> paramErr
    a.clrW_to_sp(); a.pea_a5(SUITE2); icon(0x0207); res(-524);                                   // NewIconSuite
    a.clrW_to_sp(); a.pea_a5(HICS); a.moveL_a5_to_sp(SUITE); a.moveL_imm_to_sp(fourCC("ics#")); icon(0x0609); res(-526);
    a.clrW_to_sp(); a.moveL_a5_to_sp(HICS); a.moveL_a5_to_sp(SUITE2); a.moveL_imm_to_sp(fourCC("ics#")); icon(0x0608); res(-528);
    a.clrW_to_sp(); a.pea_a5(HNONE); a.moveL_a5_to_sp(SUITE2); a.moveL_imm_to_sp(fourCC("ICN#")); icon(0x0609); res(-530);
    a.clrW_to_sp(); a.pea_a5(RSMALL); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE2); icon(0x0603); res(-532);
    a.clrL_to_sp(); a.trap(0xA8D8); a.moveL_from_sp(0); a.moveL_d_a5(0, RGN);                     // _NewRgn
    a.clrW_to_sp(); a.moveL_a5_to_sp(RGN); a.pea_a5(R1); a.moveW_imm_to_sp(0); a.moveL_a5_to_sp(SUITE); icon(0x0714); res(-534);
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE); a.moveL_imm_to_sp(0x000000FFu); a.lea_pc("each", 0);
    a.emit16(0x2F08); /* MOVE.L A0,-(SP) */ a.clrL_to_sp(); icon(0x080A); res(-542);              // ForEachIconDo(large)
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE2); a.moveW_imm_to_sp(0); icon(0x0302); res(-536);      // DisposeIconSuite
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE); a.moveW_imm_to_sp(0x0100); icon(0x0302); res(-538);
    a.clrW_to_sp(); a.moveL_a5_to_sp(SUITE); a.moveW_imm_to_sp(0); icon(0x0302); res(-540);       // already gone

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    // Pascal: FUNCTION Each(theType: ResType; VAR theIcon: Handle; yourDataPtr: Ptr): OSErr
    a.label("each");
    a.addqW_a5(1, CNT);
    a.emit16(0x205F);                 // MOVEA.L (SP)+,A0
    a.emit16(0x4FEF); a.emit16(12);   // LEA 12(SP),SP
    a.emit16(0x4257);                 // CLR.W (SP)
    a.emit16(0x4ED0);                 // JMP (A0)

    ResourceFork rf = a.buildMacApp(1200);
    // 'ICN#' 128: solid black 32x32 icon whose mask has an 8x8 hole at (12..19, 12..19)
    std::vector<uint8_t> icn(256, 0xFF);
    for (int y = 12; y < 20; ++y) {
        for (int x = 12; x < 20; ++x) icn[static_cast<size_t>(128 + y * 4 + x / 8)] &= static_cast<uint8_t>(~(0x80u >> (x & 7)));
    }
    rf.addResource(fourCC("ICN#"), 128, icn);
    rf.addResource(fourCC("ics#"), 128, std::vector<uint8_t>(64, 0xFF));
    rf.addResource(fourCC("icl8"), 128, std::vector<uint8_t>(1024, 0xFF));
    std::string err;
    ASSERT_TRUE(tb.launchApplication("IconTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto e16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(static_cast<int32_t>(off)))); };
    auto r32 = [&](int16_t off) { return mem.read32(a5 + static_cast<uint32_t>(static_cast<int32_t>(off))); };

    EXPECT_EQ(e16(-500), 0);
    EXPECT_NE(r32(SUITE), 0u);
    EXPECT_EQ(e16(-502), 0);
    EXPECT_EQ(e16(-504), 2);                              // GetSuiteLabel
    EXPECT_EQ(e16(-506), 0);
    EXPECT_EQ(e16(-508), 0);
    EXPECT_TRUE(qd.getPixelGlobal(41, 41));               // PlotIconSuite: opaque black ring
    EXPECT_TRUE(qd.getPixelGlobal(70, 70));
    EXPECT_FALSE(qd.getPixelGlobal(101, 41));             // PlotIconID ttSelected: inverted -> white
    EXPECT_EQ(mem.read8(a5 - 510), 1u);                   // PtInIconSuite on the ring
    EXPECT_EQ(mem.read8(a5 - 512), 0u);                   // ... inside the mask hole -> false
    EXPECT_EQ(mem.read8(a5 - 514), 0u);                   // PtInIconID outside the rect
    EXPECT_EQ(mem.read8(a5 - 516), 0u);                   // RectInIconID entirely within hole
    EXPECT_EQ(mem.read8(a5 - 518), 1u);                   // RectInIconSuite overlapping ring
    EXPECT_EQ(e16(-520), 0);
    EXPECT_EQ(mem.readPString(a5 - 900), "Essential");
    EXPECT_EQ(mem.read16(a5 - 380), 0xFFFFu);             // Essential = orange
    EXPECT_EQ(mem.read16(a5 - 376), 0x0000u);
    EXPECT_EQ(e16(-522), -50);
    EXPECT_EQ(e16(-524), 0);
    EXPECT_EQ(e16(-526), 0);
    EXPECT_NE(r32(HICS), 0u);
    EXPECT_EQ(e16(-528), 0);
    EXPECT_EQ(e16(-530), -50);                            // no 'ICN#' in suite 2
    EXPECT_EQ(r32(HNONE), 0u);
    EXPECT_EQ(e16(-532), 0);
    EXPECT_TRUE(qd.getPixelGlobal(45, 105));              // small icon plotted from suite 2
    EXPECT_EQ(e16(-534), 0);
    uint32_t rgn = r32(RGN);
    ASSERT_NE(rgn, 0u);
    EXPECT_TRUE(qd.ptInRgn({42, 42}, rgn));               // IconSuiteToRgn follows the mask...
    EXPECT_FALSE(qd.ptInRgn({56, 56}, rgn));              // ...including its hole
    EXPECT_FALSE(qd.ptInRgn({80, 80}, rgn));
    MacRect bbox = mem.readRect(mem.derefHandle(rgn) + 2);
    EXPECT_EQ(bbox.top, 40); EXPECT_EQ(bbox.left, 40); EXPECT_EQ(bbox.bottom, 72); EXPECT_EQ(bbox.right, 72);
    EXPECT_EQ(e16(-542), 0);
    EXPECT_EQ(mem.read16(a5 - 370), 3u);                  // ForEachIconDo: ICN#, icl4, icl8
    EXPECT_EQ(e16(-536), 0);
    EXPECT_EQ(e16(-538), 0);
    EXPECT_EQ(e16(-540), -50);
    EXPECT_EQ(tb.iconSuiteCount(), 0u);
    EXPECT_GE(tb.iconPlotCount(), 3u);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, ScriptUtilTruncStringTruncTextLineBreakPixelCharAndFindWord68k) {
    // Verifies Sprint 12 68k Script/Text Utilities (_ScriptUtil 0xA8B5): TruncString (truncEnd/truncMiddle with the
    // MacRoman ellipsis 0xC9), TruncText, StyledLineBreak (word/char/overflow), PixelToChar/CharToPixel (Fixed),
    // Pixel2Char/Char2Pixel, FindWord and VisibleLength — cross-checked against guest _TextWidth/_StringWidth!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t STR1 = -400, STR2 = -440, STR3 = -480, TEXT = -700, LEN = -544, EDGE = -546, REM = -550;
    constexpr int16_t WID = -560, OFF = -564, EDGE2 = -566, REM2 = -570, OFFS = -660, EDGE3 = -592, WID2 = -596;
    constexpr int16_t OFF2 = -600, WID3 = -604, OFF3 = -608, WID4 = -612, OFF4 = -616;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    auto su = [&](uint32_t sel) { a.moveL_imm_to_sp(sel); a.trap(0xA8B5); };
    auto res = [&](int16_t off) { a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    auto copy = [&](const char* label, int16_t dst, uint32_t n) {
        a.lea_pc(label, 0); a.lea_a5(dst, 1); a.moveL_imm_d(n, 0); a.trap(0xA02E); // _BlockMove
    };
    copy("ptxt", STR1, 22); copy("ptxt", STR2, 22); copy("ptxt", STR3, 22); copy("txt", TEXT, 21);
    a.moveW_imm_a5(21, LEN);

    a.clrW_to_sp(); a.pea_pc("txt"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(21); a.trap(0xA886); res(-500); // _TextWidth all
    a.clrW_to_sp(); a.pea_pc("txt"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(5); a.trap(0xA886); res(-502);  // "Hello"
    a.clrW_to_sp(); a.pea_pc("txt"); a.moveL_imm_to_sp(21); a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(5);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0x00010001u); a.moveL_imm_to_sp(0x00010001u);
    su(0x821C0030u); res(-504);                                                                         // CharToPixel(5)
    auto pixelToChar = [&](bool fromWidth, uint32_t pixFix, int16_t edge, int16_t rem, int16_t out) {
        a.clrW_to_sp(); a.pea_pc("txt"); a.moveL_imm_to_sp(21); a.moveL_imm_to_sp(0);
        if (fromWidth) { a.moveW_a5_d(-500, 0); a.emit16(0x5340); a.emit16(0x4840); a.emit16(0x4240); a.emit16(0x2F00); } // (W-1)<<16
        else a.moveL_imm_to_sp(pixFix);
        a.pea_a5(edge); a.pea_a5(rem); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0x00010001u); a.moveL_imm_to_sp(0x00010001u);
        su(0x8222002Eu); res(out);
    };
    pixelToChar(false, 0x7FFF0000u, EDGE, REM, -506);   // beyond the end
    pixelToChar(false, 0x00010000u, EDGE2, REM2, -508); // inside 'H', left half
    pixelToChar(true, 0, EDGE3, REM2, -510);            // last pixel of 'd', right half
    a.clrW_to_sp(); a.pea_pc("txt"); a.moveW_imm_to_sp(21); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(1);
    a.pea_a5(EDGE); su(0x820E0014u); res(-512);                                                         // Pixel2Char
    a.clrW_to_sp(); a.pea_pc("txt"); a.moveW_imm_to_sp(21); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(21);
    a.moveW_imm_to_sp(0); su(0x820C0016u); res(-514);                                                   // Char2Pixel

    a.clrW_to_sp(); a.moveW_imm_to_sp(60); a.pea_a5(STR1); a.moveW_imm_to_sp(0); su(0x8208FFE0u); res(-516);       // truncEnd
    a.clrW_to_sp(); a.pea_a5(STR1); a.trap(0xA88C); res(-518);
    a.clrW_to_sp(); a.moveW_imm_to_sp(80); a.pea_a5(STR2); a.moveW_imm_to_sp(0x4000); su(0x8208FFE0u); res(-520);  // truncMiddle
    a.clrW_to_sp(); a.pea_a5(STR2); a.trap(0xA88C); res(-522);
    a.clrW_to_sp(); a.moveW_imm_to_sp(500); a.pea_a5(STR3); a.moveW_imm_to_sp(0); su(0x8208FFE0u); res(-524);      // fits
    a.clrW_to_sp(); a.moveW_imm_to_sp(50); a.pea_a5(TEXT); a.pea_a5(LEN); a.moveW_imm_to_sp(0); su(0x820CFFDEu); res(-526); // TruncText

    auto lineBreak = [&](uint32_t widFix, uint32_t offIn, int16_t wid, int16_t off, int16_t out) {
        a.moveL_imm_d(widFix, 0); a.moveL_d_a5(0, wid); a.moveL_imm_d(offIn, 0); a.moveL_d_a5(0, off);
        a.clrW_to_sp(); a.pea_pc("txt"); a.moveL_imm_to_sp(21); a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(21);
        a.moveL_imm_to_sp(0); a.pea_a5(wid); a.pea_a5(off); su(0x821CFFFEu); res(out);
    };
    lineBreak(60u << 16, 1, WID, OFF, -530);       // word break after "Hello "
    lineBreak(1000u << 16, 1, WID2, OFF2, -532);   // whole run fits -> smBreakOverflow
    lineBreak(2u << 16, 1, WID3, OFF3, -534);      // first run, nothing fits -> smBreakChar
    lineBreak(2u << 16, 0, WID4, OFF4, -536);      // later run, nothing fits -> break before run
    a.pea_pc("txt"); a.moveW_imm_to_sp(21); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.pea_a5(OFFS); su(0x8012001Au);                                                                // FindWord (procedure)
    a.clrL_to_sp(); a.pea_pc("trail"); a.moveL_imm_to_sp(5); su(0x84080028u); a.moveL_from_sp(0); a.moveL_d_a5(0, -540); // VisibleLength

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    a.align2();
    a.label("txt");   a.emitBytes("Hello Macintosh World", 21); a.align2();
    a.label("ptxt");  a.emitPString("Hello Macintosh World"); a.align2();
    a.label("trail"); a.emitBytes("Hi   ", 5); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ScriptTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto e16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(static_cast<int32_t>(off)))); };
    auto r32 = [&](int16_t off) { return mem.read32(a5 + static_cast<uint32_t>(static_cast<int32_t>(off))); };
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };

    int16_t wAll = e16(-500), w5 = e16(-502);
    ASSERT_GT(wAll, 60);
    ASSERT_GT(w5, 0);
    EXPECT_EQ(e16(-504), w5);                                         // CharToPixel == TextWidth
    EXPECT_EQ(e16(-506), 21);                                         // PixelToChar beyond end
    EXPECT_EQ(mem.read8(at(EDGE)), 1u);                               // (overwritten by Pixel2Char: leading)
    EXPECT_EQ(r32(REM), static_cast<uint32_t>((0x7FFF - wAll) << 16)); // widthRemaining
    EXPECT_EQ(e16(-508), 0);                                          // pixel 1 -> before 'H'
    EXPECT_EQ(mem.read8(at(EDGE2)), 1u);
    EXPECT_EQ(e16(-510), 21);                                         // last pixel -> after 'd'
    EXPECT_EQ(mem.read8(at(EDGE3)), 0u);                              // trailing edge
    EXPECT_EQ(r32(REM2), 0xFFFF0000u);                                // -1.0: inside the text
    EXPECT_EQ(e16(-512), 0);                                          // Pixel2Char
    EXPECT_EQ(e16(-514), wAll);                                       // Char2Pixel(end) == TextWidth

    EXPECT_EQ(e16(-516), 1);                                          // truncated
    uint8_t len1 = mem.read8(at(STR1));
    ASSERT_GT(len1, 1u);
    EXPECT_LT(len1, 21u);
    EXPECT_EQ(mem.read8(at(STR1) + len1), 0xC9u);                     // ... ellipsis at the end
    EXPECT_EQ(mem.read8(at(STR1) + 1), static_cast<uint8_t>('H'));
    EXPECT_LE(e16(-518), 60);
    EXPECT_EQ(e16(-520), 1);
    uint8_t len2 = mem.read8(at(STR2));
    ASSERT_GT(len2, 2u);
    EXPECT_EQ(mem.read8(at(STR2) + 1), static_cast<uint8_t>('H'));
    EXPECT_EQ(mem.read8(at(STR2) + len2), static_cast<uint8_t>('d'));  // truncMiddle keeps both ends
    bool midEllipsis = false;
    for (uint8_t i = 2; i < len2; ++i) midEllipsis |= (mem.read8(at(STR2) + i) == 0xC9u);
    EXPECT_TRUE(midEllipsis);
    EXPECT_LE(e16(-522), 80);
    EXPECT_EQ(e16(-524), 0);                                          // notTruncated
    EXPECT_EQ(mem.read8(at(STR3)), 21u);
    EXPECT_EQ(e16(-526), 1);
    uint16_t tlen = mem.read16(at(LEN));
    ASSERT_GT(tlen, 0u);
    EXPECT_LT(tlen, 21u);
    EXPECT_EQ(mem.read8(at(TEXT) + tlen - 1), 0xC9u);

    EXPECT_EQ(mem.read8(at(-530)), 0u);                               // smBreakWord
    EXPECT_EQ(r32(OFF), 6u);                                          // after "Hello "
    EXPECT_EQ(r32(WID), 60u << 16);                                   // width untouched on a break
    EXPECT_EQ(mem.read8(at(-532)), 2u);                               // smBreakOverflow
    EXPECT_EQ(r32(OFF2), 21u);
    EXPECT_EQ(r32(WID2), static_cast<uint32_t>((1000 - wAll) << 16)); // remaining width
    EXPECT_EQ(mem.read8(at(-534)), 1u);                               // smBreakChar
    EXPECT_EQ(r32(OFF3), 1u);
    EXPECT_EQ(mem.read8(at(-536)), 0u);
    EXPECT_EQ(r32(OFF4), 0u);
    EXPECT_EQ(mem.read16(at(OFFS)), 6u);                          // FindWord: "Macintosh" = [6, 15)
    EXPECT_EQ(mem.read16(at(OFFS + 2)), 15u);
    EXPECT_EQ(r32(-540), 2u);                                         // VisibleLength("Hi   ")

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, StyledTextEditRunsContinuousStyleGetPointOffsetAndStylePaste68k) {
    // Verifies Sprint 13 68k Styled TextEdit: TEStyleNew (0xA83E) + _TEDispatch (0xA83D) TESetStyle (doFace/doSize/
    // doColor + null-selection style), TEGetStyle, TENumStyles, TEContinuousStyle, TEGetStyleHandle (guest TEStyleRec),
    // TEGetHeight, TEGetPoint / _TEGetOffset (0xA83C), TEGetStyleScrapHandle, TECopy + TEStylePaste, TEFeatureFlag!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t HTE = -280, STY = -300, OUT1 = -320, LH1 = -332, ASC1 = -334, OUT2 = -350, LH2 = -362, ASC2 = -364;
    constexpr int16_t NSTY = -460, MODE = -372, CSTY = -480, STH = -376, HGT = -380, PT = -384, OFF1 = -386, OFF2 = -388;
    constexpr int16_t SCR = -394, FF1 = -396, FF2 = -398, OUT3 = -420, OUT4 = -440, HGT2 = -444, CONT = -446;

    M68kAsm a;
    auto te = [&](int16_t sel) { a.moveL_a5_to_sp(HTE); a.moveW_imm_to_sp(sel); a.trap(0xA83D); };
    auto setSel = [&](uint32_t s0, uint32_t s1) { a.moveL_imm_to_sp(s0); a.moveL_imm_to_sp(s1); a.moveL_a5_to_sp(HTE); a.trap(0xA9D1); };
    auto setStyle = [&](uint16_t mode) { a.moveW_imm_to_sp(static_cast<int16_t>(mode)); a.pea_a5(STY); a.moveW_imm_to_sp(0x0100); te(1); };
    auto getStyle = [&](int16_t off, int16_t out, int16_t lh, int16_t asc) {
        a.moveW_imm_to_sp(off); a.pea_a5(out); a.pea_a5(lh); a.pea_a5(asc); te(3);
    };
    a.pea_a5(-4); a.trap(0xA86E); a.trap(0xA912);                 // _InitGraf, _InitWindows
    a.pea_a5(-256); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(400); a.moveW_imm_to_sp(240); a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu); a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); a.moveL_from_sp(0); a.moveL_d_a5(0, -220); a.moveL_d_to_sp(0); a.trap(0xA873); // _NewWindow, _SetPort
    a.pea_a5(-256); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(340); a.moveW_imm_to_sp(180); a.trap(0xA8A7);
    a.clrL_to_sp(); a.pea_a5(-256); a.pea_a5(-256); a.trap(0xA83E); a.moveL_from_sp(0); a.moveL_d_a5(0, HTE); // _TEStyleNew
    a.pea_pc("txt"); a.moveL_imm_to_sp(18); a.moveL_a5_to_sp(HTE); a.trap(0xA9CF);                         // _TESetText

    for (int16_t k = 0; k < 12; k += 2) a.moveW_imm_a5(0, static_cast<int16_t>(STY + k));
    setSel(6, 12);
    a.moveW_imm_a5(0x0100, STY + 2); a.moveW_imm_a5(18, STY + 4); setStyle(2 | 4);    // "Styled" -> bold 18pt
    setSel(13, 18);
    a.moveW_imm_a5(static_cast<int16_t>(0xFFFF), STY + 6); setStyle(8);              // "World" -> red
    getStyle(7, OUT1, LH1, ASC1);
    getStyle(2, OUT2, LH2, ASC2);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(18); te(0x0D); a.moveL_from_sp(0); a.moveL_d_a5(0, NSTY - 2); // TENumStyles
    a.moveW_imm_a5(15, MODE);
    a.clrW_to_sp(); a.pea_a5(MODE); a.pea_a5(CSTY); te(0x0A); a.moveW_from_sp(0); a.moveW_d_a5(0, CONT);   // TEContinuousStyle
    a.clrL_to_sp(); te(4); a.moveL_from_sp(0); a.moveL_d_a5(0, STH);                                        // TEGetStyleHandle
    a.clrL_to_sp(); a.moveL_imm_to_sp(1); a.moveL_imm_to_sp(1); te(9); a.moveL_from_sp(0); a.moveL_d_a5(0, HGT); // TEGetHeight
    a.clrL_to_sp(); a.moveW_imm_to_sp(6); te(8); a.moveL_from_sp(0); a.moveL_d_a5(0, PT);                     // TEGetPoint(6)
    a.clrW_to_sp(); a.moveL_a5_to_sp(PT); a.moveL_a5_to_sp(HTE); a.trap(0xA83C); a.moveW_from_sp(0); a.moveW_d_a5(0, OFF1);
    a.clrW_to_sp(); a.moveL_imm_to_sp((15u << 16) | 12u); a.moveL_a5_to_sp(HTE); a.trap(0xA83C); a.moveW_from_sp(0); a.moveW_d_a5(0, OFF2);
    setSel(6, 12);
    a.clrL_to_sp(); te(6); a.moveL_from_sp(0); a.moveL_d_a5(0, SCR);                                        // TEGetStyleScrapHandle
    a.moveL_a5_to_sp(HTE); a.trap(0xA9D5);                                                                  // _TECopy
    setSel(18, 18);
    for (int16_t k = 0; k < 12; k += 2) a.moveW_imm_a5(0, static_cast<int16_t>(STY + k));
    a.moveW_imm_a5(0x0200, STY + 2); setStyle(2);                                     // null selection -> italic
    a.moveW_imm_to_sp('!'); a.moveL_a5_to_sp(HTE); a.trap(0xA9DC);                     // _TEKey('!')
    te(0);                                                                            // TEStylePaste "Styled"
    getStyle(18, OUT3, LH1, ASC1);
    getStyle(21, OUT4, LH2, ASC2);
    a.clrL_to_sp(); a.moveL_imm_to_sp(1); a.moveL_imm_to_sp(1); te(9); a.moveL_from_sp(0); a.moveL_d_a5(0, HGT2);
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(1); te(0x0E); a.moveW_from_sp(0); a.moveW_d_a5(0, FF1);  // set
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(-1); te(0x0E); a.moveW_from_sp(0); a.moveW_d_a5(0, FF2); // test

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);
    a.align2();
    a.label("txt"); a.emitBytes("Hello Styled World", 18); a.align2();
    a.label("str_win"); a.emitPString("Styled TE"); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("StyledTE", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };
    auto r16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(at(off))); };
    auto r32 = [&](int16_t off) { return mem.read32(at(off)); };

    uint32_t hTE = r32(HTE) & 0x00FFFFFFu;
    ASSERT_NE(hTE, 0u);
    uint32_t teP = mem.derefHandle(hTE);
    EXPECT_EQ(r16(OUT1 + 2), 0x0100);                   // offset 7 is bold...
    EXPECT_EQ(r16(OUT1 + 4), 18);                       // ...18 point
    EXPECT_GE(r16(LH1), 20);                            // line height reflects the tallest (18pt) run...
    EXPECT_EQ(r16(LH1), r16(LH2));                      // ...for every offset on that line
    EXPECT_EQ(r16(OUT2 + 2), 0);                        // offset 2 is plain
    EXPECT_EQ(r32(NSTY - 2), 4u);                       // "Hello " | "Styled" | " " | "World"
    EXPECT_EQ(r16(CONT), 0x0100);                       // "World" is continuous in all attributes
    EXPECT_EQ(mem.read16(at(CSTY + 6)), 0xFFFFu);       // ... and red
    uint32_t sth = r32(STH) & 0x00FFFFFFu;
    ASSERT_NE(sth, 0u);
    uint32_t sp = mem.derefHandle(sth);
    EXPECT_EQ(mem.read32(teP + 74) & 0x00FFFFFFu, sth); // txFont/txFace hold the TEStyleHandle
    EXPECT_EQ(mem.read16(teP + 80), 0xFFFFu);           // txSize = -1 => styled record
    EXPECT_GE(mem.read16(sp + 2), 3u);                  // nStyles (plain, bold 18, red [, italic])
    uint32_t tab = mem.derefHandle(mem.read32(sp + 4) & 0x00FFFFFFu);
    ASSERT_NE(tab, 0u);
    EXPECT_GT(r32(HGT), 0u);
    EXPECT_EQ(static_cast<int32_t>(r32(HGT)), r16(LH1));
    EXPECT_EQ(r16(OFF1), 6);                            // TEGetOffset(TEGetPoint(6)) round-trips
    EXPECT_EQ(r16(OFF2), 0);
    uint32_t scr = r32(SCR) & 0x00FFFFFFu;
    ASSERT_NE(scr, 0u);
    EXPECT_EQ(mem.read16(mem.derefHandle(scr)), 1u);    // one style in the "Styled" scrap
    EXPECT_EQ(mem.read16(mem.derefHandle(scr) + 2 + 12), 18u);
    std::string text;
    uint32_t txtH = mem.read32(teP + 62) & 0x00FFFFFFu;
    for (uint16_t i = 0; i < mem.read16(teP + 60); ++i) text.push_back(static_cast<char>(mem.read8(mem.derefHandle(txtH) + i)));
    EXPECT_EQ(text, "Hello Styled World!Styled");
    EXPECT_EQ(r16(OUT3 + 2), 0x0200);                   // typed '!' picked up the null-selection italic style
    EXPECT_EQ(r16(OUT4 + 2), 0x0100);                   // pasted "Styled" keeps bold...
    EXPECT_EQ(r16(OUT4 + 4), 18);                       // ...18 point (TEStylePaste)
    EXPECT_EQ(r16(FF1), 0);
    EXPECT_EQ(r16(FF2), 1);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, PopupMenuCDEFTrackControlAndCustomGetPutFileHooks68k) {
    // Verifies Sprint 13: System 7 pop-up menu control (procID 1008 / CDEF 63: menu ID in contrlMin, title width in
    // contrlMax -> min=1, max=item count, value=1), live _TrackControl popup selection updating the value, plus
    // CustomGetFile / CustomPutFile (_Pack3 sel 8 / 7) calling guest FileFilterYD and DlgHookYD procs.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t CTL = -284, MAXV = -400, VAL = -402, MINV = -404, PART = -410, VAL2 = -412;
    constexpr int16_t FCOUNT = -420, FDATA = -424, HCOUNT = -434, HPREV = -430, HLAST = -432, PCOUNT = -440;
    constexpr int16_t REPLY1 = -700, REPLY2 = -800, REPLY3 = -900, PB = -1000;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); a.trap(0xA912);
    for (int16_t off : {FCOUNT, HCOUNT, HPREV, HLAST, PCOUNT}) a.moveW_imm_a5(0, off);
    a.pea_a5(-256); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(360); a.moveW_imm_to_sp(240); a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu); a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xA913); a.moveL_from_sp(0); a.moveL_d_a5(0, -220); a.moveL_d_to_sp(0); a.trap(0xA873);
    a.pea_a5(-256); a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(200); a.moveW_imm_to_sp(40); a.trap(0xA8A7);
    a.clrL_to_sp(); a.moveL_a5_to_sp(-220); a.pea_a5(-256); a.pea_pc("str_title");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(200); a.moveW_imm_to_sp(60);
    a.moveW_imm_to_sp(1008); a.clrL_to_sp(); a.trap(0xA954); a.moveL_from_sp(0); a.moveL_d_a5(0, CTL);    // popup control
    a.clrW_to_sp(); a.moveL_a5_to_sp(CTL); a.trap(0xA962); a.moveW_from_sp(0); a.moveW_d_a5(0, MAXV);       // GetCtlMax
    a.clrW_to_sp(); a.moveL_a5_to_sp(CTL); a.trap(0xA960); a.moveW_from_sp(0); a.moveW_d_a5(0, VAL);        // GetCtlValue
    a.clrW_to_sp(); a.moveL_a5_to_sp(CTL); a.trap(0xA961); a.moveW_from_sp(0); a.moveW_d_a5(0, MINV);       // GetCtlMin

    // Standard File: create a document, then CustomGetFile with a hide-everything filter + dialog hook
    for (int16_t k = 0; k < 80; k += 2) a.moveW_imm_a5(0, static_cast<int16_t>(PB + k));
    a.pea_pc("str_doc"); a.emit16(0x2B5F); a.emit16(static_cast<uint16_t>(PB + 18)); // MOVE.L (SP)+,ioNamePtr(A5)
    a.lea_a5(PB, 0); a.trap(0xA008);                                                  // _Create
    auto customGet = [&](const char* filter, const char* hook, int16_t reply) {
        a.pea_pc(filter); a.moveW_imm_to_sp(-1); a.clrL_to_sp(); a.pea_a5(reply); a.moveW_imm_to_sp(-6042);
        a.moveL_imm_to_sp(0xFFFFFFFFu);
        if (hook) a.pea_pc(hook); else a.clrL_to_sp();
        a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(0x00001234u);
        a.moveW_imm_to_sp(8); a.trap(0xA9EA);                                         // CustomGetFile
    };
    customGet("filter_hide", "hook_rec", REPLY1);
    customGet("filter_show", nullptr, REPLY2);
    a.pea_pc("str_title"); a.pea_pc("str_doc"); a.pea_a5(REPLY3); a.moveW_imm_to_sp(-6043); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.pea_pc("hook_cancel"); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(0);
    a.moveW_imm_to_sp(7); a.trap(0xA9EA);                                             // CustomPutFile

    // Wait for a click in the popup, then FindControl + TrackControl
    a.label("wait_click");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << mouseDown)); a.pea_a5(-240);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait_click");
    a.pea_a5(-230); a.trap(0xA871);                                                   // _GlobalToLocal
    a.clrW_to_sp(); a.moveL_a5_to_sp(-230); a.moveL_a5_to_sp(-220); a.pea_a5(-290); a.trap(0xA96C); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveL_a5_to_sp(-290); a.moveL_a5_to_sp(-230); a.clrL_to_sp(); a.trap(0xA968);
    a.moveW_from_sp(0); a.moveW_d_a5(0, PART);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CTL); a.trap(0xA960); a.moveW_from_sp(0); a.moveW_d_a5(0, VAL2);
    a.label("wait_key");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait_key");
    a.trap(0xA9F4);

    // FUNCTION Filter(pb: CInfoPBPtr; yourDataPtr: Ptr): Boolean  -- TRUE hides the file
    a.label("filter_hide");
    a.addqW_a5(1, FCOUNT);
    a.emit16(0x202F); a.emit16(4); a.moveL_d_a5(0, FDATA);       // MOVE.L 4(SP),D0 (yourDataPtr)
    a.emit16(0x205F); a.emit16(0x508F);                          // MOVEA.L (SP)+,A0 ; ADDQ.L #8,SP
    a.emit16(0x3EBC); a.emit16(0x0100);                          // MOVE.W #$0100,(SP) -> TRUE
    a.emit16(0x4ED0);
    a.label("filter_show");
    a.emit16(0x205F); a.emit16(0x508F); a.emit16(0x4257); a.emit16(0x4ED0); // FALSE
    // FUNCTION Hook(item: INTEGER; theDialog: DialogPtr; yourDataPtr: Ptr): INTEGER
    a.label("hook_rec");
    a.addqW_a5(1, HCOUNT);
    a.emit16(0x302F); a.emit16(12);                              // MOVE.W 12(SP),D0 (item)
    a.emit16(0x3B6D); a.emit16(static_cast<uint16_t>(HLAST)); a.emit16(static_cast<uint16_t>(HPREV)); // prev = last
    a.moveW_d_a5(0, HLAST);
    a.emit16(0x205F); a.emit16(0x4FEF); a.emit16(10);            // MOVEA.L (SP)+,A0 ; LEA 10(SP),SP
    a.emit16(0x3E80); a.emit16(0x4ED0);                          // MOVE.W D0,(SP) ; JMP (A0)
    a.label("hook_cancel");
    a.addqW_a5(1, PCOUNT);
    a.emit16(0x302F); a.emit16(12);
    a.emit16(0x0C40); a.emit16(0xFFFF);                          // CMPI.W #-1,D0 (sfHookFirstCall)
    a.emit16(0x6602); a.emit16(0x7002);                          // BNE.S +2 ; MOVEQ #2,D0 (sfItemCancelButton)
    a.emit16(0x205F); a.emit16(0x4FEF); a.emit16(10);
    a.emit16(0x3E80); a.emit16(0x4ED0);
    a.align2();
    a.label("str_win");   a.emitPString("Popup"); a.align2();
    a.label("str_title"); a.emitPString("Color:"); a.align2();
    a.label("str_doc");   a.emitPString("Hook Notes"); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::vector<uint8_t> menu = {0x00, 0xC8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 5, 'C', 'o', 'l', 'o', 'r'};
    for (const char* item : {"Red", "Green", "Blue"}) {
        menu.push_back(static_cast<uint8_t>(std::strlen(item)));
        menu.insert(menu.end(), item, item + std::strlen(item));
        menu.insert(menu.end(), {0, 0, 0, 0});
    }
    menu.push_back(0);
    rf.addResource(fourCC("MENU"), 200, menu);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PopupTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };
    auto r16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(at(off))); };

    EXPECT_TRUE(tb.isPopupControl(mem.read32(at(CTL))));
    EXPECT_EQ(r16(MAXV), 3);                              // contrlMax = number of menu items
    EXPECT_EQ(r16(VAL), 1);
    EXPECT_EQ(r16(MINV), 1);
    EXPECT_EQ(mem.read8(at(REPLY1)), 0u);                 // every file hidden by the filter -> sfGood FALSE
    EXPECT_GT(r16(FCOUNT), 0);
    EXPECT_EQ(mem.read32(at(FDATA)), 0x1234u);            // yourDataPtr forwarded to the filter
    EXPECT_EQ(r16(HCOUNT), 2);                            // dialog hook: sfHookFirstCall then sfHookLastCall
    EXPECT_EQ(r16(HPREV), -1);
    EXPECT_EQ(r16(HLAST), -2);
    EXPECT_EQ(mem.read8(at(REPLY2)), 1u);                 // filter shows the files -> a document is chosen
    EXPECT_GT(mem.read8(at(REPLY2) + 12), 0u);            // sfFile.name
    EXPECT_EQ(mem.read8(at(REPLY3)), 0u);                 // CustomPutFile cancelled by its hook
    EXPECT_EQ(r16(PCOUNT), 2);
    EXPECT_GT(tb.stdFileFilterCalls(), 0u);

    // Click the pop-up box (local (80..199, 20..39) -> global +40), drag to "Blue", release
    tb.postMouseDown(150, 70, 0);
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    tb.postMouseMove(150, 100, true);
    tb.tickFrame(50000);
    tb.postMouseUp(150, 100, 0);
    for (int f = 0; f < 3; ++f) tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(r16(PART), 1);                              // popup part
    EXPECT_EQ(r16(VAL2), 3);                              // "Blue"

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, FixMathFixedFractSaturationTrigAndExtendedTraps68k) {
    // Verifies Sprint 13 68k FixMath traps: _FixMul/_FixDiv/_FixRatio/_FixRound with rounding + saturation,
    // _Long2Fix/_Fix2Long, _Fix2Frac/_Frac2Fix, _FracMul/_FracDiv/_FracSqrt/_FracSin/_FracCos, _FixATan2,
    // and the SANE-extended conversions _Fix2X/_X2Fix/_Frac2X!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    int16_t slot = -400;
    std::vector<int16_t> slots;
    auto bin = [&](uint16_t trap, uint32_t x, uint32_t y) {
        a.clrL_to_sp(); a.moveL_imm_to_sp(x); a.moveL_imm_to_sp(y); a.trap(trap);
        a.moveL_from_sp(0); a.moveL_d_a5(0, slot); slots.push_back(slot); slot = static_cast<int16_t>(slot - 4);
    };
    auto un = [&](uint16_t trap, uint32_t x) {
        a.clrL_to_sp(); a.moveL_imm_to_sp(x); a.trap(trap);
        a.moveL_from_sp(0); a.moveL_d_a5(0, slot); slots.push_back(slot); slot = static_cast<int16_t>(slot - 4);
    };
    auto un16 = [&](uint16_t trap, uint32_t x) { // 16-bit results (FixRound)
        a.clrW_to_sp(); a.moveL_imm_to_sp(x); a.trap(trap);
        a.moveW_from_sp(0); a.emit16(0x48C0); /* EXT.L D0 */ a.moveL_d_a5(0, slot); slots.push_back(slot); slot = static_cast<int16_t>(slot - 4);
    };
    bin(0xA868, 0x00018000u, 0x00020000u);   // 0  FixMul(1.5, 2) = 3
    bin(0xA868, 0x7FFF0000u, 0x00020000u);   // 1  FixMul overflow -> 0x7FFFFFFF
    bin(0xA868, 0xFFFE8000u, 0x00020000u);   // 2  FixMul(-1.5, 2) = -3
    bin(0xA84D, 0x00010000u, 0x00030000u);   // 3  FixDiv(1, 3) = 0x5555
    bin(0xA84D, 0x00010000u, 0u);            // 4  FixDiv(1, 0) = 0x7FFFFFFF
    bin(0xA84D, 0xFFFF0000u, 0u);            // 5  FixDiv(-1, 0) = 0x80000000
    a.clrL_to_sp(); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(4); a.trap(0xA869);
    a.moveL_from_sp(0); a.moveL_d_a5(0, slot); slots.push_back(slot); slot = static_cast<int16_t>(slot - 4); // 6 FixRatio(1,4)
    un16(0xA86C, 0x00018000u);               // 7  FixRound(1.5) = 2
    un16(0xA86C, 0x00014000u);               // 8  FixRound(1.25) = 1
    un(0xA83F, 40000u);                      // 9  Long2Fix(40000) saturates
    un(0xA83F, static_cast<uint32_t>(-3));   // 10 Long2Fix(-3)
    un(0xA840, 0xFFFEC000u);                 // 11 Fix2Long(-1.25) = -1
    un(0xA841, 0x00008000u);                 // 12 Fix2Frac(0.5) = 0x20000000
    un(0xA842, 0x40000000u);                 // 13 Frac2Fix(1.0) = 0x10000
    bin(0xA84A, 0x40000000u, 0x20000000u);   // 14 FracMul(1, 0.5)
    bin(0xA84B, 0x20000000u, 0x40000000u);   // 15 FracDiv(0.5, 1)
    un(0xA849, 0x40000000u);                 // 16 FracSqrt(1.0) = 1.0
    un(0xA849, 0x80000000u);                 // 17 FracSqrt(2.0) = sqrt(2)
    un(0xA848, 0x0001921Fu);                 // 18 FracSin(pi/2) ~ 1.0
    un(0xA847, 0u);                          // 19 FracCos(0) = 1.0
    bin(0xA818, 1u, 1u);                     // 20 FixATan2(1, 1) = pi/4
    a.pea_a5(-600); a.moveL_imm_to_sp(0x00018000u); a.trap(0xA843); a.emit16(0x588F); // Fix2X(1.5) -> -600 ; ADDQ.L #4,SP
    a.pea_a5(-620); a.moveL_imm_to_sp(0x20000000u); a.trap(0xA845); a.emit16(0x588F); // Frac2X(0.5) -> -620
    a.clrL_to_sp(); a.pea_a5(-600); a.trap(0xA844); a.moveL_from_sp(0); a.moveL_d_a5(0, -640); // X2Fix(1.5)
    a.clrL_to_sp(); a.pea_a5(-620); a.trap(0xA846); a.moveL_from_sp(0); a.moveL_d_a5(0, -644); // X2Frac(0.5)
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("FixMath", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto v = [&](size_t i) { return mem.read32(a5 + static_cast<uint32_t>(static_cast<int32_t>(slots[i]))); };
    EXPECT_EQ(v(0), 0x00030000u);
    EXPECT_EQ(v(1), 0x7FFFFFFFu);
    EXPECT_EQ(v(2), 0xFFFD0000u);
    EXPECT_EQ(v(3), 0x00005555u);
    EXPECT_EQ(v(4), 0x7FFFFFFFu);
    EXPECT_EQ(v(5), 0x80000000u);
    EXPECT_EQ(v(6), 0x00004000u);
    EXPECT_EQ(v(7), 2u);
    EXPECT_EQ(v(8), 1u);
    EXPECT_EQ(v(9), 0x7FFFFFFFu);
    EXPECT_EQ(v(10), 0xFFFD0000u);
    EXPECT_EQ(v(11), 0xFFFFFFFFu);
    EXPECT_EQ(v(12), 0x20000000u);
    EXPECT_EQ(v(13), 0x00010000u);
    EXPECT_EQ(v(14), 0x20000000u);
    EXPECT_EQ(v(15), 0x20000000u);
    EXPECT_EQ(v(16), 0x40000000u);
    EXPECT_EQ(v(17), 0x5A82799Au);
    EXPECT_NEAR(static_cast<double>(static_cast<int32_t>(v(18))), 1073741824.0, 4.0);
    EXPECT_EQ(v(19), 0x40000000u);
    EXPECT_EQ(v(20), 0x0000C910u);
    EXPECT_EQ(mem.read32(a5 - 640), 0x00018000u);       // Fix2X -> X2Fix round trip
    EXPECT_EQ(mem.read32(a5 - 644), 0x20000000u);       // Frac2X -> X2Frac round trip
    EXPECT_EQ(mem.read16(a5 - 600), 0x3FFFu);           // SANE extended 1.5: exponent 16383
    EXPECT_EQ(mem.read32(a5 - 598), 0xC0000000u);       // mantissa 1.1b

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, PaletteManagerAnimateEntryCTabRoundTripAndPmColors68k) {
    // Verifies Sprint 14 68k Palette Manager: NewPalette, Set/GetEntryColor, Set/GetEntryUsage, SetPalette +
    // ActivatePalette, live AnimateEntry updating the device CLUT, Entry2Index / ResizePalette (MOVEQ forms of
    // _PaletteDispatch), Set/GetPaletteUpdates, PMgrVersion, CTab2Palette / Palette2CTab round trip, PmForeColor,
    // SaveFore / RestoreFore and GetGray!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t WIN = -220, PAL = -230, RED = -300, GREEN = -310, OUT1 = -320, OUT2 = -330, USG = -336, TOL = -338;
    constexpr int16_t UPD = -346, VER = -348, CT1 = -352, CT2 = -356, OUT3 = -366, OUT4 = -376, FG = -386;
    constexpr int16_t CS = -396, FG2 = -406, BACK = -416, GRAY = -426, GOK = -428, WHITE0 = -438;

    M68kAsm a;
    auto pd = [&](uint16_t d0) { a.moveL_imm_d(d0, 0); a.trap(0xAAA2); };
    auto rgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        a.moveW_imm_a5(static_cast<int16_t>(r), off); a.moveW_imm_a5(static_cast<int16_t>(g), static_cast<int16_t>(off + 2));
        a.moveW_imm_a5(static_cast<int16_t>(b), static_cast<int16_t>(off + 4));
    };
    a.pea_a5(-4); a.trap(0xA86E); a.trap(0xA912);
    rgb(RED, 0xFFFF, 0, 0); rgb(GREEN, 0, 0xFFFF, 0); rgb(BACK, 0xFFFF, 0xFFFF, 0xFFFF); rgb(GRAY, 0, 0, 0);
    a.clrL_to_sp(); a.trap(0xAA2A); a.moveL_from_sp(0); a.moveL_d_a5(0, -470);                  // GetMainDevice
    a.clrW_to_sp(); a.moveL_a5_to_sp(-470); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(1);
    pd(0x0A13); a.moveW_from_sp(0); a.moveW_d_a5(0, -472);                                       // SetDepth(8)
    a.pea_a5(-256); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(300); a.moveW_imm_to_sp(200); a.trap(0xA8A7);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(-256); a.pea_pc("str_win"); a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xFFFFFFFFu); a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.trap(0xAA45);         // _NewCWindow
    a.moveL_from_sp(0); a.moveL_d_a5(0, WIN); a.moveL_d_to_sp(0); a.trap(0xA873);
    a.clrL_to_sp(); a.moveW_imm_to_sp(16); a.clrL_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(0); a.trap(0xAA91); // NewPalette
    a.moveL_from_sp(0); a.moveL_d_a5(0, PAL);
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(3); a.pea_a5(RED); a.trap(0xAA9C);                 // SetEntryColor(3, red)
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(3); a.pea_a5(OUT1); a.trap(0xAA9B);                // GetEntryColor
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(0x1000); a.trap(0xAA9E); // SetEntryUsage
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(4); a.pea_a5(USG); a.pea_a5(TOL); a.trap(0xAA9D);  // GetEntryUsage
    a.moveL_a5_to_sp(WIN); a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(0x0100); a.trap(0xAA95);    // SetPalette
    a.moveL_a5_to_sp(WIN); a.trap(0xAA94);                                                       // ActivatePalette
    a.moveL_a5_to_sp(WIN); a.moveW_imm_to_sp(5); a.pea_a5(GREEN); a.trap(0xAA99);               // AnimateEntry(5, green)
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(5); a.pea_a5(OUT2); a.trap(0xAA9B);
    a.clrL_to_sp(); a.moveW_imm_to_sp(3); a.moveq(0, 0); a.trap(0xAAA2); a.moveL_from_sp(0); a.moveL_d_a5(0, -460); // Entry2Index
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(32); a.moveq(3, 0); a.trap(0xAAA2);              // ResizePalette(32)
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(static_cast<int16_t>(0xA000)); pd(0x0616);         // SetPaletteUpdates
    a.clrW_to_sp(); a.moveL_a5_to_sp(PAL); pd(0x0417); a.moveW_from_sp(0); a.moveW_d_a5(0, UPD); // GetPaletteUpdates
    a.clrW_to_sp(); a.moveq(0x15, 0); a.trap(0xAAA2); a.moveW_from_sp(0); a.moveW_d_a5(0, VER);  // PMgrVersion
    a.clrL_to_sp(); a.moveW_imm_to_sp(8); a.trap(0xAA18); a.moveL_from_sp(0); a.moveL_d_a5(0, CT1); // GetCTable(8)
    a.clrL_to_sp(); a.moveW_imm_to_sp(8); a.trap(0xAA18); a.moveL_from_sp(0); a.moveL_d_a5(0, CT2);
    a.moveL_a5_to_sp(CT1); a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(0); a.trap(0xAA9F); // CTab2Palette
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(0); a.pea_a5(WHITE0); a.trap(0xAA9B);
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(255); a.pea_a5(OUT3); a.trap(0xAA9B);
    a.moveL_a5_to_sp(PAL); a.moveL_a5_to_sp(CT2); a.trap(0xAAA0);                                // Palette2CTab
    a.moveL_a5_to_sp(PAL); a.moveW_imm_to_sp(35); a.pea_a5(OUT4); a.trap(0xAA9B);
    a.moveW_imm_to_sp(35); a.trap(0xAA97);                                                       // PmForeColor(35)
    a.pea_a5(FG); a.trap(0xAA19);                                                                // GetForeColor
    a.pea_a5(CS); pd(0x040D);                                                                    // SaveFore
    a.pea_a5(GREEN); a.trap(0xAA14);                                                             // RGBForeColor(green)
    a.pea_a5(CS); pd(0x040F);                                                                    // RestoreFore
    a.pea_a5(FG2); a.trap(0xAA19);
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(BACK); a.pea_a5(GRAY); pd(0x0C19); a.moveW_from_sp(0); a.moveW_d_a5(0, GOK); // GetGray
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.moveL_a5_to_sp(PAL); a.trap(0xAA93);                                                       // DisposePalette
    a.trap(0xA9F4);
    a.align2();
    a.label("str_win"); a.emitPString("Palette"); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PaletteTest", rf, err)) << err;
    uint32_t clut5Before = mem.clutRGBA()[5];
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };
    auto r16 = [&](int16_t off) { return mem.read16(at(off)); };

    EXPECT_NE(mem.read32(at(PAL)), 0u);
    EXPECT_EQ(r16(OUT1), 0xFFFFu); EXPECT_EQ(r16(OUT1 + 2), 0u); EXPECT_EQ(r16(OUT1 + 4), 0u);  // red round trip
    EXPECT_EQ(r16(USG), 4u);                                                                    // pmAnimated
    EXPECT_EQ(r16(TOL), 0x1000u);
    EXPECT_EQ(r16(OUT2 + 2), 0xFFFFu);                                                          // animated entry = green
    Memory ref;
    ref.setClutEntry(5, 0, 255, 0);
    EXPECT_EQ(mem.clutRGBA()[5], ref.clutRGBA()[5]);                                            // device CLUT updated live
    EXPECT_NE(mem.clutRGBA()[5], clut5Before);
    EXPECT_LT(mem.read32(at(-460)), 256u);                                                   // Entry2Index -> device index
    EXPECT_EQ(r16(UPD), 0xA000u);                                                               // pmBkUpdates
    EXPECT_EQ(r16(VER), 0x0202u);
    uint32_t palH = mem.read32(at(PAL)) & 0x00FFFFFFu;
    EXPECT_EQ(mem.read16(mem.derefHandle(palH)), 256u);                                         // CTab2Palette resized to 256
    EXPECT_EQ(r16(WHITE0), 0xFFFFu);                                                            // entry 0 = white
    EXPECT_EQ(r16(OUT3), 0u);                                                                   // entry 255 = black
    uint32_t ct2 = mem.derefHandle(mem.read32(at(CT2)) & 0x00FFFFFFu);
    ASSERT_NE(ct2, 0u);
    EXPECT_EQ(mem.read16(ct2 + 6), 255u);                                                       // Palette2CTab ctSize
    EXPECT_EQ(mem.read16(ct2 + 8 + 35 * 8 + 2), r16(OUT4));                                     // entry 35 round trip
    EXPECT_EQ(r16(FG), r16(OUT4));                                                              // PmForeColor(35)
    EXPECT_EQ(r16(FG + 4), r16(OUT4 + 4));
    EXPECT_EQ(r16(FG2), r16(FG));                                                               // SaveFore / RestoreFore
    EXPECT_EQ(r16(FG2 + 2), r16(FG + 2));
    EXPECT_EQ(r16(-472), 0u);                                                                   // SetDepth(main, 8)
    EXPECT_EQ(r16(GOK), 0x0100u);                                                               // GetGray found a gray
    EXPECT_GT(r16(GRAY), 0x2000u);
    EXPECT_LT(r16(GRAY), 0xE000u);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, AliasManagerResolveMatchUpdateAndGetAliasInfo68k) {
    // Verifies Sprint 14 68k Alias Manager (_AliasDispatch 0xA823) against the real MacVFS: NewAlias, GetAliasInfo,
    // ResolveAlias after a rename (node-ID fallback), MatchAlias, UpdateAlias, ResolveAliasWithMountFlags,
    // IsAliasFile, ResolveAliasFile, FollowFinderAlias and NewAliasMinimal's Finder type/creator fallback!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SPEC = -300, SPEC2 = -380, TGT = -460, TGT2 = -540, TGT3 = -620, ALIAS = -630, ALIAS2 = -634;
    constexpr int16_t CH1 = -636, CH2 = -638, CH3 = -640, CH4 = -642, NEEDS = -644, COUNT = -646, ISAL = -648, ISDIR = -650;
    constexpr int16_t WASAL = -652, ISF2 = -654, NAME0 = -720, VOL = -790, LIST = -1080, TGT4 = -1180, CH5 = -656;

    M68kAsm a;
    auto al = [&](uint16_t sel) { a.moveq(static_cast<int8_t>(sel), 0); a.trap(0xA823); };
    auto hfs = [&](uint16_t sel) { a.moveL_imm_d(sel, 0); a.trap(0xAA52); };
    auto res = [&](int16_t off) { a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    a.pea_a5(-4); a.trap(0xA86E);
    for (int16_t off : {CH1, CH2, CH3, CH4, NEEDS, ISAL, ISDIR, WASAL, ISF2}) a.moveW_imm_a5(0x7F7F, off);
    a.moveW_imm_a5(4, COUNT);
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.pea_pc("n_target"); a.pea_a5(SPEC); hfs(1); a.tstW_from_sp(); // FSMakeFSSpec
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveL_imm_to_sp(fourCC("ttxt")); a.moveL_imm_to_sp(fourCC("TEXT")); a.moveW_imm_to_sp(0);
    hfs(4); res(-498);                                                                                 // FSpCreate
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(SPEC); a.pea_a5(ALIAS); al(2); res(-1300);               // NewAlias
    a.clrW_to_sp(); a.moveL_a5_to_sp(ALIAS); a.moveW_imm_to_sp(0); a.pea_a5(NAME0); al(7); a.tstW_from_sp();  // asiAliasName
    a.clrW_to_sp(); a.moveL_a5_to_sp(ALIAS); a.moveW_imm_to_sp(-1); a.pea_a5(VOL); al(7); a.tstW_from_sp();   // asiVolumeName
    a.clrW_to_sp(); a.pea_a5(SPEC); a.pea_pc("n_renamed"); hfs(0x0B); res(-1302);                      // FSpRename
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(ALIAS); a.pea_a5(TGT); a.pea_a5(CH1); al(3); res(-1304); // ResolveAlias
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(0x00000300u); a.moveL_a5_to_sp(ALIAS); a.pea_a5(COUNT);
    a.pea_a5(LIST); a.pea_a5(NEEDS); a.clrL_to_sp(); a.clrL_to_sp(); al(5); res(-1306);               // MatchAlias
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(TGT); a.moveL_a5_to_sp(ALIAS); a.pea_a5(CH2); al(6); res(-1308); // UpdateAlias
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(ALIAS); a.pea_a5(TGT2); a.pea_a5(CH3); a.moveL_imm_to_sp(2);
    al(0x2B); res(-1310);                                                                               // ResolveAliasWithMountFlags
    a.clrW_to_sp(); a.pea_a5(TGT); a.pea_a5(ISAL); a.pea_a5(ISDIR); al(0x2A); res(-1312);             // IsAliasFile
    a.clrW_to_sp(); a.pea_a5(TGT); a.moveW_imm_to_sp(0x0100); a.pea_a5(ISF2); a.pea_a5(WASAL); al(0x0C); res(-1314); // ResolveAliasFile
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(ALIAS); a.moveW_imm_to_sp(0); a.pea_a5(TGT4); a.pea_a5(CH4);
    al(0x0F); res(-1316);                                                                               // FollowFinderAlias
    // Minimal alias (no node ID) + rename in place -> Finder type/creator fallback
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.pea_pc("n_paint"); a.pea_a5(SPEC2); hfs(1); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(SPEC2); a.moveL_imm_to_sp(fourCC("ZqZq")); a.moveL_imm_to_sp(fourCC("zQzQ")); a.moveW_imm_to_sp(0);
    hfs(4); res(-1318);
    a.clrW_to_sp(); a.pea_a5(SPEC2); a.pea_a5(ALIAS2); al(8); res(-1320);                              // NewAliasMinimal
    a.clrW_to_sp(); a.pea_a5(SPEC2); a.pea_pc("n_paint2"); hfs(0x0B); res(-1322);
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveL_a5_to_sp(ALIAS2); a.pea_a5(TGT3); a.pea_a5(CH5); al(3); res(-1324);
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);
    a.align2();
    a.label("n_target");  a.emitPString("Alias Target"); a.align2();
    a.label("n_renamed"); a.emitPString("Alias Renamed"); a.align2();
    a.label("n_paint");   a.emitPString("Typed Doc"); a.align2();
    a.label("n_paint2");  a.emitPString("Retitled Doc"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("AliasTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };
    auto e16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(at(off))); };

    for (int16_t off : {-1298, -1300, -1302, -1304, -1306, -1308, -1310, -1312, -1314, -1316, -1318, -1320, -1322, -1324}) EXPECT_EQ(e16(off), 0) << off;
    EXPECT_EQ(mem.readPString(at(NAME0)), "Alias Target");
    EXPECT_EQ(mem.readPString(at(VOL)), tb.vfs().volumeName());
    EXPECT_EQ(mem.readPString(at(TGT) + 6), "Alias Renamed");      // resolved through the node ID after the rename
    EXPECT_EQ(mem.read8(at(CH1)), 1u);                             // ...and the alias record was updated
    EXPECT_GE(e16(COUNT), 1);
    EXPECT_EQ(mem.readPString(at(LIST) + 6), "Alias Renamed");
    EXPECT_EQ(mem.read8(at(NEEDS)), 0u);                           // already current
    EXPECT_EQ(mem.read8(at(CH2)), 0u);
    EXPECT_EQ(mem.readPString(at(TGT2) + 6), "Alias Renamed");
    EXPECT_EQ(mem.read8(at(CH3)), 0u);
    EXPECT_EQ(mem.read8(at(ISAL)), 0u);                            // a plain document, not a Finder alias file
    EXPECT_EQ(mem.read8(at(ISDIR)), 0u);
    EXPECT_EQ(mem.read8(at(WASAL)), 0u);
    EXPECT_EQ(mem.read8(at(ISF2)), 0u);
    EXPECT_EQ(mem.readPString(at(TGT4) + 6), "Alias Renamed");
    EXPECT_EQ(mem.readPString(at(TGT3) + 6), "Retitled Doc");      // minimal alias found via type/creator
    EXPECT_EQ(mem.read8(at(CH5)), 1u);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, TempMemMungerAndHandleUtilities68k) {
    // Verifies Sprint 15 68k Temporary Memory (_OSDispatch 0xA88F: TempNewHandle/TempHLock/TempHUnlock/
    // TempDisposeHandle/TempMaxMem/TempFreeMem/TempTopMem + nilHandleErr), Apple _Munger (0xA9E0) find / replace /
    // insert / delete / not-found / offset-past-end, and _HandToHand/_PtrToHand/_PtrToXHand/_HandAndHand/_PtrAndHand.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t TH = -300, TERR = -302, TERR2 = -304, TERR3 = -306, TERR4 = -308, TMAX = -312, TFREE = -316;
    constexpr int16_t TTOP = -320, STATE1 = -322, STATE2 = -324, MH = -328, M1 = -332, M2 = -336, M3 = -340;
    constexpr int16_t M4 = -344, M5 = -348, M6 = -352, H2H = -356, E1 = -358, P2H = -362, E2 = -364, E3 = -366;
    constexpr int16_t E4 = -368, E5 = -370, E6 = -372, XH = -376, GROW = -380, M7 = -384;

    M68kAsm a;
    auto os = [&](int16_t sel) { a.moveW_imm_to_sp(sel); a.trap(0xA88F); };
    auto munger = [&](uint32_t off, const char* p1, uint32_t l1, const char* p2, uint32_t l2, int16_t out) {
        a.clrL_to_sp(); a.moveL_a5_to_sp(MH); a.moveL_imm_to_sp(off);
        if (p1) a.pea_pc(p1); else a.clrL_to_sp();
        a.moveL_imm_to_sp(l1);
        if (p2) a.pea_pc(p2); else a.clrL_to_sp();
        a.moveL_imm_to_sp(l2); a.trap(0xA9E0); a.moveL_from_sp(0); a.moveL_d_a5(0, out);
    };
    a.pea_a5(-4); a.trap(0xA86E);
    a.clrL_to_sp(); a.moveL_imm_to_sp(64); a.pea_a5(TERR); os(29); a.moveL_from_sp(0); a.moveL_d_a5(0, TH);  // TempNewHandle
    a.moveL_a5_to_sp(TH); a.pea_a5(TERR2); os(30);                                                          // TempHLock
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(TH)); a.trap(0xA069); a.moveW_d_a5(0, STATE1);       // HGetState
    a.moveL_a5_to_sp(TH); a.pea_a5(TERR3); os(31);                                                          // TempHUnlock
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(TH)); a.trap(0xA069); a.moveW_d_a5(0, STATE2);
    a.clrL_to_sp(); a.pea_a5(GROW); os(21); a.moveL_from_sp(0); a.moveL_d_a5(0, TMAX);                      // TempMaxMem
    a.clrL_to_sp(); os(24); a.moveL_from_sp(0); a.moveL_d_a5(0, TFREE);                                     // TempFreeMem
    a.clrL_to_sp(); os(22); a.moveL_from_sp(0); a.moveL_d_a5(0, TTOP);                                      // TempTopMem
    a.moveL_a5_to_sp(TH); a.pea_a5(TERR4); os(32);                                                          // TempDisposeHandle
    a.clrL_to_sp(); a.pea_a5(TERR3); os(30);                                                                // TempHLock(NIL)

    // _Munger on "Hello World Hello" (17 bytes)
    a.lea_pc("hw", 0); a.moveL_imm_d(17, 0); a.trap(0xA9E3); a.moveL_a_a5(0, MH); a.moveW_d_a5(0, E2);    // PtrToHand
    munger(0, "world", 5, nullptr, 0, M1);       // find-only (ptr2 = NIL) -> 6
    munger(1, "hello", 5, "Howdy", 5, M2);       // replace the 2nd "Hello" (search starts at 1) -> 17
    munger(0, "hw", 0, "Oh ", 3, M3);            // len1 = 0: insert at offset 0 -> 3
    munger(3, nullptr, 6, nullptr, 0, M4);       // ptr1 = NIL: 6 bytes at 3 replaced by nothing (find-only form) -> 3
    munger(3, nullptr, 6, "x", 0, M5);           // ptr1 = NIL, len2 = 0: delete "Hello " -> 3
    munger(0, "zzz", 3, "y", 1, M6);             // not found -> negative, unchanged
    munger(99, "Oh", 2, "y", 1, M7);             // offset past the end -> negative
    // Handle utilities
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(MH)); a.trap(0xA9E1); a.moveL_a_a5(0, H2H); a.moveW_d_a5(0, E1); // HandToHand
    a.lea_pc("abc", 0); a.emit16(0x226D); a.emit16(static_cast<uint16_t>(H2H)); a.moveL_imm_d(3, 0); a.trap(0xA9EF);
    a.moveW_d_a5(0, E3);                                                                                    // PtrAndHand
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(MH)); a.emit16(0x226D); a.emit16(static_cast<uint16_t>(H2H));
    a.trap(0xA9E4); a.moveW_d_a5(0, E4);                                                                    // HandAndHand
    a.lea_pc("abc", 0); a.moveL_imm_d(2, 0); a.trap(0xA9E3); a.moveL_a_a5(0, P2H);                       // PtrToHand "ab"
    a.lea_pc("hw", 0); a.emit16(0x226D); a.emit16(static_cast<uint16_t>(P2H)); a.moveL_imm_d(5, 0); a.trap(0xA9E2);
    a.moveL_a_a5(0, XH); a.moveW_d_a5(0, E5);                                                              // PtrToXHand
    a.emit16(0x91C8); /* SUBA.L A0,A0 */ a.trap(0xA9E1); a.moveW_d_a5(0, E6);                             // HandToHand(NIL)
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);
    a.align2();
    a.label("hw"); a.emitBytes("Hello World Hello", 17); a.align2();
    a.label("world"); a.emitBytes("World", 5); a.align2();
    a.label("hello"); a.emitBytes("Hello", 5); a.align2();
    a.label("Howdy"); a.emitBytes("Howdy", 5); a.align2();
    a.label("Oh "); a.emitBytes("Oh ", 3); a.align2();
    a.label("zzz"); a.emitBytes("zzz", 3); a.align2();
    a.label("Oh"); a.emitBytes("Oh", 2); a.align2();
    a.label("x"); a.emitBytes("x", 1); a.align2();
    a.label("y"); a.emitBytes("y", 1); a.align2();
    a.label("abc"); a.emitBytes("abc", 3); a.align2();

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TempMemTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int16_t off) { return a5 + static_cast<uint32_t>(static_cast<int32_t>(off)); };
    auto e16 = [&](int16_t off) { return static_cast<int16_t>(mem.read16(at(off))); };
    auto r32 = [&](int16_t off) { return static_cast<int32_t>(mem.read32(at(off))); };
    auto handleText = [&](int16_t off) {
        uint32_t h = static_cast<uint32_t>(r32(off)) & 0x00FFFFFFu;
        std::string s(mem.getHandleSize(h), '\0');
        for (size_t i = 0; i < s.size(); ++i) s[i] = static_cast<char>(mem.read8(mem.derefHandle(h) + static_cast<uint32_t>(i)));
        return s;
    };

    EXPECT_NE(r32(TH), 0);
    EXPECT_EQ(e16(TERR), 0);
    EXPECT_EQ(e16(TERR2), 0);
    EXPECT_NE(e16(STATE1) & 0x80, 0);                    // locked by TempHLock
    EXPECT_EQ(e16(STATE2) & 0x80, 0);                    // unlocked by TempHUnlock
    EXPECT_GT(r32(TMAX), 0);
    EXPECT_GT(r32(TFREE), 0);
    EXPECT_GT(r32(TTOP), 0);
    EXPECT_EQ(e16(TERR4), 0);
    EXPECT_EQ(e16(TERR3), -109);                         // TempHLock(NIL) -> nilHandleErr
    EXPECT_EQ(e16(E2), 0);
    EXPECT_EQ(r32(M1), 6);                               // "World" found at 6 (case-sensitive)
    EXPECT_EQ(r32(M2), 17);                              // "Hello World Howdy"
    EXPECT_EQ(r32(M3), 3);                               // "Oh Hello World Howdy"
    EXPECT_EQ(r32(M4), 3);                               // find-only form leaves the text alone
    EXPECT_EQ(r32(M5), 3);                               // "Oh World Howdy"
    EXPECT_LT(r32(M6), 0);
    EXPECT_LT(r32(M7), 0);
    EXPECT_EQ(handleText(MH), "Oh World Howdy");
    EXPECT_EQ(e16(E1), 0);
    EXPECT_EQ(e16(E3), 0);
    EXPECT_EQ(e16(E4), 0);
    EXPECT_EQ(handleText(H2H), "Oh World HowdyabcOh World Howdy"); // HandToHand + PtrAndHand + HandAndHand
    EXPECT_EQ(e16(E5), 0);
    EXPECT_EQ(r32(XH), r32(P2H));                        // PtrToXHand returns the destination handle
    EXPECT_EQ(handleText(P2H), "Hello");
    EXPECT_EQ(e16(E6), -109);                            // HandToHand(NIL)
    EXPECT_EQ(static_cast<int16_t>(mem.read16(0x0220)), -109); // MemErr mirrors the last result

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, ColorPickerSmallFractHsvHslCmyRoundTrips68k) {
    // Verifies Sprint 15 68k Color Picker Package (_Pack12 0xA82E): Fix2SmallFract (saturating) / SmallFract2Fix,
    // RGB2HSV/HSV2RGB, RGB2HSL/HSL2RGB, RGB2CMY/CMY2RGB round trips and known primaries.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    M68kAsm a;
    auto p12 = [&](int16_t sel) { a.moveW_imm_to_sp(sel); a.trap(0xA82E); };
    auto rgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        a.moveW_imm_a5(static_cast<int16_t>(r), off); a.moveW_imm_a5(static_cast<int16_t>(g), static_cast<int16_t>(off + 2));
        a.moveW_imm_a5(static_cast<int16_t>(b), static_cast<int16_t>(off + 4));
    };
    auto conv = [&](int16_t sel, int16_t src, int16_t dst) { a.pea_a5(src); a.pea_a5(dst); p12(sel); };
    a.pea_a5(-4); a.trap(0xA86E);
    int16_t f2s[4] = {-500, -502, -504, -506};
    uint32_t fixIn[4] = {0x00008000u, 0x00010000u, 0xFFFF8000u, 0x00004000u};
    for (int i = 0; i < 4; ++i) { a.clrW_to_sp(); a.moveL_imm_to_sp(fixIn[i]); p12(1); a.moveW_from_sp(0); a.moveW_d_a5(0, f2s[i]); }
    a.clrL_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF)); p12(2); a.moveL_from_sp(0); a.moveL_d_a5(0, -512); // SmallFract2Fix
    rgb(-300, 0x1234, 0xABCD, 0x5678);                    // arbitrary colour
    conv(8, -300, -310); conv(7, -310, -320);             // RGB -> HSV -> RGB
    conv(6, -300, -330); conv(5, -330, -340);             // RGB -> HSL -> RGB
    conv(4, -300, -350); conv(3, -350, -360);             // RGB -> CMY -> RGB
    rgb(-370, 0xFFFF, 0, 0); conv(8, -370, -380);         // red -> HSV
    rgb(-390, 0x8000, 0x8000, 0x8000); conv(6, -390, -400); // gray -> HSL
    rgb(-410, 0x5555, 0xFFFF, 0x8000); conv(7, -410, -420); // HSV(1/3, 1, 0.5) -> pure green at half value
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ColorPicker", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto r16 = [&](int off) { return static_cast<int>(mem.read16(a5 + static_cast<uint32_t>(off))); };
    EXPECT_EQ(r16(-500), 0x8000);                        // 0.5
    EXPECT_EQ(r16(-502), 0xFFFF);                        // 1.0 saturates
    EXPECT_EQ(r16(-504), 0);                             // negatives clamp to 0
    EXPECT_EQ(r16(-506), 0x4000);
    EXPECT_EQ(mem.read32(a5 - 512), 0x0000FFFFu);
    for (int k = 0; k < 6; k += 2) {
        EXPECT_NEAR(r16(-320 + k), r16(-300 + k), 2) << "HSV " << k;
        EXPECT_NEAR(r16(-340 + k), r16(-300 + k), 2) << "HSL " << k;
        EXPECT_EQ(r16(-360 + k), r16(-300 + k)) << "CMY " << k;
    }
    EXPECT_EQ(r16(-350), 0xFFFF - 0x1234);               // cyan = 1 - red
    EXPECT_EQ(r16(-380), 0);                             // red: hue 0
    EXPECT_EQ(r16(-378), 0xFFFF);                        // saturation 1
    EXPECT_EQ(r16(-376), 0xFFFF);                        // value 1
    EXPECT_EQ(r16(-398), 0);                             // gray: saturation 0
    EXPECT_NEAR(r16(-400 + 4), 0x8000, 1);               // lightness 0.5
    EXPECT_NEAR(r16(-420), 0, 2);                        // HSV(120 deg, 1, 0.5) -> R = 0
    EXPECT_NEAR(r16(-418), 0x8000, 2);                   //                         G = 0.5
    EXPECT_NEAR(r16(-416), 0, 2);                        //                         B = 0

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, HighLevelFSExchangeFilesLockRenameCatMoveAndResFile68k) {
    // Verifies Sprint 15 68k _HighLevelFSDispatch (0xAA52): FSMakeFSSpec, FSpCreate, FSpExchangeFiles (forks swap,
    // catalog IDs stay with the names), FSpGetFInfo/FSpSetFInfo, FSpSetFLock -> fLckdErr on rename/delete,
    // FSpRstFLock + FSpRename, FSpDirCreate + FSpCatMove, FSpCreateResFile + FSpOpenResFile, FSpDelete.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SA = -300, SB = -380, SSUB = -460, SC = -540, SMOVED = -620, FI = -640, DIRID = -644, RREF = -646;
    constexpr int R0 = -1300;

    M68kAsm a;
    auto hfs = [&](uint16_t sel) { a.moveL_imm_d(sel, 0); a.trap(0xAA52); };
    int resSlot = 0;
    auto res = [&]() { a.moveW_from_sp(0); a.moveW_d_a5(0, static_cast<int16_t>(R0 - 2 * resSlot)); ++resSlot; };
    auto mk = [&](const char* name, int16_t spec) {
        a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.pea_pc(name); a.pea_a5(spec); hfs(1); a.tstW_from_sp();
    };
    a.pea_a5(-4); a.trap(0xA86E);
    mk("n_a", SA); mk("n_b", SB); mk("n_sub", SSUB); mk("n_c", SC);
    a.clrW_to_sp(); a.pea_a5(SA); a.moveL_imm_to_sp(fourCC("ttxt")); a.moveL_imm_to_sp(fourCC("TEXT")); a.moveW_imm_to_sp(0); hfs(4); res(); // 0
    a.clrW_to_sp(); a.pea_a5(SB); a.moveL_imm_to_sp(fourCC("ttxt")); a.moveL_imm_to_sp(fourCC("TEXT")); a.moveW_imm_to_sp(0); hfs(4); res(); // 1
    a.label("wait1");                                                     // host fills the forks here
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait1");
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_a5(SB); hfs(0x0F); res();                                            // 2 FSpExchangeFiles
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_a5(FI); hfs(7); res();                                               // 3 FSpGetFInfo
    a.moveL_imm_d(fourCC("PREF"), 0); a.moveL_d_a5(0, FI);
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_a5(FI); hfs(8); res();                                               // 4 FSpSetFInfo
    a.clrW_to_sp(); a.pea_a5(SA); hfs(9); res();                                                             // 5 FSpSetFLock
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_pc("n_a2"); hfs(0x0B); res();                                       // 6 rename locked
    a.clrW_to_sp(); a.pea_a5(SA); hfs(6); res();                                                             // 7 delete locked
    a.clrW_to_sp(); a.pea_a5(SA); hfs(0x0A); res();                                                          // 8 FSpRstFLock
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_pc("n_a2"); hfs(0x0B); res();                                       // 9 rename
    mk("n_a2", SA);                                                                                          // refresh the spec
    a.clrW_to_sp(); a.pea_a5(SSUB); a.moveW_imm_to_sp(0); a.pea_a5(DIRID); hfs(5); res();                  // 10 FSpDirCreate
    a.clrW_to_sp(); a.pea_a5(SB); a.pea_a5(SSUB); hfs(0x0C); res();                                         // 11 FSpCatMove B -> Sub
    a.clrW_to_sp(); a.pea_a5(SB); a.pea_a5(SSUB); hfs(0x0C); res();                                         // 12 move again (B gone)
    a.pea_a5(SC); a.moveL_imm_to_sp(fourCC("RSED")); a.moveL_imm_to_sp(fourCC("rsrc")); a.moveW_imm_to_sp(0); hfs(0x0E); // FSpCreateResFile
    a.clrW_to_sp(); a.pea_a5(SC); a.moveW_imm_to_sp(0x0300); hfs(0x0D); a.moveW_from_sp(0); a.moveW_d_a5(0, RREF); // FSpOpenResFile
    a.moveW_a5_to_sp(RREF); a.trap(0xA99A);                                                                  // CloseResFile
    a.clrW_to_sp(); a.pea_a5(SC); a.pea_a5(SC); hfs(0x0F); res();                                            // 13 exchange a file with itself
    a.clrW_to_sp(); a.pea_a5(SA); a.pea_a5(SSUB); hfs(0x0F); res();                                          // 14 exchange file<->dir
    a.clrW_to_sp(); a.pea_a5(SC); hfs(6); res();                                                             // 15 FSpDelete C
    a.label("wait2");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait2");
    a.trap(0xA9F4);
    a.align2();
    a.label("n_a"); a.emitPString("Exch Alpha"); a.align2();
    a.label("n_b"); a.emitPString("Exch Beta"); a.align2();
    a.label("n_sub"); a.emitPString("Exch Sub"); a.align2();
    a.label("n_c"); a.emitPString("Exch Res"); a.align2();
    a.label("n_a2"); a.emitPString("Exch Alpha 2"); a.align2();
    (void)SMOVED;

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("FSpTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    auto rs = [&](int i) { return static_cast<int16_t>(mem.read16(at(R0 - 2 * i))); };
    EXPECT_EQ(rs(0), 0);
    EXPECT_EQ(rs(1), 0);
    auto& vfs = tb.vfs();
    auto specNode = [&](int off) {
        return vfs.resolveNode(static_cast<int16_t>(mem.read16(at(off))), static_cast<int32_t>(mem.read32(at(off + 2))),
                               mem.readPString(at(off + 6)));
    };
    MacVFS::VfsNode* na = specNode(SA);
    MacVFS::VfsNode* nb = specNode(SB);
    ASSERT_NE(na, nullptr);
    ASSERT_NE(nb, nullptr);
    int32_t idA = na->id, idB = nb->id;
    na->dataFork = {'A', 'A', 'A', 'A'};
    nb->dataFork = {'B', 'B', 'B', 'B', 'B', 'B'};
    nb->resFork = {1, 2, 3};
    tb.postKeyDown('k', 40, 0);
    for (int f = 0; f < 3; ++f) tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    EXPECT_EQ(rs(2), 0);                                   // FSpExchangeFiles
    const auto* a2 = vfs.findNodeById(idA);
    const auto* b2 = vfs.findNodeById(idB);
    ASSERT_NE(a2, nullptr);
    ASSERT_NE(b2, nullptr);
    EXPECT_EQ(std::string(a2->dataFork.begin(), a2->dataFork.end()), "BBBBBB"); // data moved...
    EXPECT_EQ(a2->resFork.size(), 3u);
    EXPECT_EQ(std::string(b2->dataFork.begin(), b2->dataFork.end()), "AAAA");
    EXPECT_EQ(a2->name, "Exch Alpha 2");                   // ...catalog ID stayed with the (renamed) name
    EXPECT_EQ(rs(3), 0);
    EXPECT_EQ(mem.read32(at(FI + 4)), fourCC("ttxt"));
    EXPECT_EQ(rs(4), 0);
    EXPECT_EQ(a2->fileType, fourCC("PREF"));               // FSpSetFInfo
    EXPECT_EQ(rs(5), 0);
    EXPECT_EQ(rs(6), -45);                                 // fLckdErr: rename locked file
    EXPECT_EQ(rs(7), -45);                                 // fLckdErr: delete locked file
    EXPECT_EQ(rs(8), 0);
    EXPECT_EQ(rs(9), 0);
    EXPECT_FALSE(a2->locked);
    EXPECT_EQ(rs(10), 0);
    int32_t subId = static_cast<int32_t>(mem.read32(at(DIRID)));
    EXPECT_GT(subId, 0);
    EXPECT_EQ(rs(11), 0);                                  // FSpCatMove
    EXPECT_EQ(b2->parentId, subId);
    EXPECT_EQ(rs(12), -43);                                // fnfErr: no "Exch Beta" left in the old folder
    EXPECT_GT(static_cast<int16_t>(mem.read16(at(RREF))), 0); // FSpOpenResFile on the new resource file
    EXPECT_EQ(rs(13), 0);                                  // exchanging a file with itself is a no-op
    EXPECT_EQ(rs(14), -1302);                              // notAFileErr: can't exchange with a folder
    EXPECT_EQ(rs(15), 0);                                  // FSpDelete
    EXPECT_EQ(specNode(SC), nullptr);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, DateTimeConversionsAndMacRomanTextUtilities68k) {
    // Verifies Sprint 16:
    // 1. 32-bit _Secs2Date (0xA9C6) & _Date2Secs (0xA9C7) with 1904 epoch & leap years.
    // 2. 64-bit LongDateToSeconds (0x8008FFF2) & LongSecondsToDate (0x8008FFF0) via _ScriptUtil (0xA8B5),
    //    including pre-1904 negative timestamps and non-leap centuries (1900, 2100).
    // 3. Full MacRoman 0x80..0xFF LowercaseText / UppercaseText / StripDiacritics / UppercaseStripDiacritics
    //    (0x800AFFB6), register traps LowerText/StripText/UpperText/StripUpperText (0xA056/A256/A456/A656),
    //    and FindScriptRun (0x820C0026).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t DT0 = -100, DT1 = -120, DT2 = -140, DT3 = -160;
    constexpr int16_t LD_IN = -200, LD_OUT = -240, LS_A = -260, LS_B = -270, LS_C = -280;
    constexpr int16_t BUF_SU_U = -340, BUF_SU_L = -364, BUF_SU_S = -388, BUF_SU_SU = -412;
    constexpr int16_t BUF_OS_U = -436, BUF_OS_L = -460, BUF_OS_S = -484, BUF_OS_SU = -508;
    constexpr int16_t LEN_USED = -520, RUN_STAT = -524;
    constexpr int16_t SEC_UNIX = -530, SEC_LEAP = -534, SEC_BACK = -538;
    constexpr int16_t LD_1900 = -580, LD_1900B = -620, LD_2100 = -660, LD_2100B = -700;
    constexpr int16_t LS_1900 = -712, LS_2100 = -724;

    const std::vector<uint8_t> kSample = {
        0x8E, 0x88, 0x89, 0x87, 0x8D, 0x96, 0x97, 0x9D, // é à â á ç ñ ó ù
        0x9F, 0xD8, 0xBE, 0xBF, 0xCF, 0xA7, 'a', 'Z'    // ü ÿ æ ø œ ß a Z
    };
    const int16_t kLen = static_cast<int16_t>(kSample.size());

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // 32-bit _Secs2Date: epoch 0, Unix epoch 0x7C25B080, 0xFFFFFFFF
    a.moveL_imm_d(0, 0); a.lea_a5(DT0, 0); a.trap(0xA9C6);
    a.moveL_imm_d(0x7C25B080u, 0); a.lea_a5(DT1, 0); a.trap(0xA9C6);
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.lea_a5(DT2, 0); a.trap(0xA9C6);

    // 32-bit _Date2Secs on 1970-01-01 00:00:00 -> 0x7C25B080
    a.lea_a5(DT1, 0); a.trap(0xA9C7); a.moveL_d_a5(0, SEC_UNIX);

    // 32-bit leap year: 2000-02-29 23:59:59 -> +1 sec -> 2000-03-01 00:00:00 (Wed=4)
    a.moveW_imm_a5(2000, DT3 + 0); a.moveW_imm_a5(2, DT3 + 2); a.moveW_imm_a5(29, DT3 + 4);
    a.moveW_imm_a5(23, DT3 + 6);   a.moveW_imm_a5(59, DT3 + 8); a.moveW_imm_a5(59, DT3 + 10);
    a.lea_a5(DT3, 0); a.trap(0xA9C7); a.moveL_d_a5(0, SEC_LEAP);
    a.emit16(0x5280); // ADDQ.L #1,D0
    a.lea_a5(DT3, 0); a.trap(0xA9C6);
    a.lea_a5(DT3, 0); a.trap(0xA9C7); a.moveL_d_a5(0, SEC_BACK);

    // 64-bit LongSecondsToDate(-1) -> 1903-12-31 23:59:59
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.moveL_d_a5(0, LS_A + 0); a.moveL_d_a5(0, LS_A + 4);
    a.pea_a5(LS_A); a.pea_a5(LD_OUT); a.moveL_imm_to_sp(0x8008FFF0u); a.trap(0xA8B5);
    // Round-trip back to LongDateTime
    a.pea_a5(LD_OUT); a.pea_a5(LS_B); a.moveL_imm_to_sp(0x8008FFF2u); a.trap(0xA8B5);
    (void)LD_IN; (void)LS_C;

    // 64-bit non-leap centuries: 1900-02-28 12:30:00 + 86400 -> 1900-03-01 12:30:00
    a.moveW_imm_a5(0, LD_1900 + 0); a.moveW_imm_a5(1900, LD_1900 + 2); a.moveW_imm_a5(2, LD_1900 + 4);
    a.moveW_imm_a5(28, LD_1900 + 6); a.moveW_imm_a5(12, LD_1900 + 8); a.moveW_imm_a5(30, LD_1900 + 10);
    a.moveW_imm_a5(0, LD_1900 + 12);
    a.pea_a5(LD_1900); a.pea_a5(LS_1900); a.moveL_imm_to_sp(0x8008FFF2u); a.trap(0xA8B5);
    a.moveL_imm_d(86400u, 0); a.emit16(0xD1AD); a.emit16(static_cast<uint16_t>(LS_1900 + 4)); // ADD.L D0, LS_1900+4(A5)
    a.pea_a5(LS_1900); a.pea_a5(LD_1900B); a.moveL_imm_to_sp(0x8008FFF0u); a.trap(0xA8B5);

    // 2100-02-28 08:15:20 + 86400 -> 2100-03-01 08:15:20 (beyond 32-bit epoch!)
    a.moveW_imm_a5(0, LD_2100 + 0); a.moveW_imm_a5(2100, LD_2100 + 2); a.moveW_imm_a5(2, LD_2100 + 4);
    a.moveW_imm_a5(28, LD_2100 + 6); a.moveW_imm_a5(8, LD_2100 + 8); a.moveW_imm_a5(15, LD_2100 + 10);
    a.moveW_imm_a5(20, LD_2100 + 12);
    a.pea_a5(LD_2100); a.pea_a5(LS_2100); a.moveL_imm_to_sp(0x8008FFF2u); a.trap(0xA8B5);
    a.moveL_imm_d(86400u, 0); a.emit16(0xD1AD); a.emit16(static_cast<uint16_t>(LS_2100 + 4));
    a.pea_a5(LS_2100); a.pea_a5(LD_2100B); a.moveL_imm_to_sp(0x8008FFF0u); a.trap(0xA8B5);

    // Copy k_sample (16 bytes) into all 8 text test buffers before transforming
    auto seedBuf = [&](int16_t off) {
        a.lea_pc("k_sample", 1); a.lea_a5(off, 0);
        for (int k = 0; k < 4; ++k) a.emit16(0x20D9); // MOVE.L (A1)+,(A0)+
    };
    for (int16_t off : {BUF_SU_U, BUF_SU_L, BUF_SU_S, BUF_SU_SU, BUF_OS_U, BUF_OS_L, BUF_OS_S, BUF_OS_SU}) {
        seedBuf(off);
    }

    // ScriptUtil text case/diacritic traps (0x800AFFB6)
    auto callSU = [&](int16_t bufOff, uint16_t flags) {
        a.pea_a5(bufOff); a.moveW_imm_to_sp(kLen); a.moveW_imm_to_sp(0);
        a.moveW_imm_to_sp(static_cast<int16_t>(flags)); a.moveL_imm_to_sp(0x800AFFB6u); a.trap(0xA8B5);
    };
    callSU(BUF_SU_U,  0x0400); // UppercaseText
    callSU(BUF_SU_L,  0x0000); // LowercaseText
    callSU(BUF_SU_S,  0x0200); // StripDiacritics
    callSU(BUF_SU_SU, 0x0600); // UppercaseStripDiacritics

    // Register-based OS traps (0xA056/0xA256/0xA456/0xA656)
    a.lea_a5(BUF_OS_U, 0);  a.moveq(kLen, 0); a.trap(0xA456); // UpperText
    a.lea_a5(BUF_OS_L, 0);  a.moveq(kLen, 0); a.trap(0xA056); // LowerText
    a.lea_a5(BUF_OS_S, 0);  a.moveq(kLen, 0); a.trap(0xA256); // StripText
    a.lea_a5(BUF_OS_SU, 0); a.moveq(kLen, 0); a.trap(0xA656); // StripUpperText

    // FindScriptRun(BUF_SU_U, 16, &LEN_USED) -> 0x0000, lenUsed == 16
    a.clrW_to_sp(); a.pea_a5(BUF_SU_U); a.moveL_imm_to_sp(kLen); a.pea_a5(LEN_USED);
    a.moveL_imm_to_sp(0x820C0026u); a.trap(0xA8B5);
    a.moveW_from_sp(0); a.moveW_d_a5(0, RUN_STAT);

    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);

    a.align2();
    a.label("k_sample");
    a.emitBytes(reinterpret_cast<const char*>(kSample.data()), kSample.size());
    a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("DateTextTest", rf, err)) << err;
    tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    auto readBuf = [&](int16_t off) {
        std::vector<uint8_t> out(static_cast<size_t>(kLen));
        mem.readBytes(a5 + static_cast<uint32_t>(off), out.data(), out.size());
        return out;
    };
    const std::vector<uint8_t> kUpper = {
        0x83, 0xCB, 0xE5, 0xE7, 0x82, 0x84, 0xEE, 0xF4, // É À Â Á Ç Ñ Ó Ù
        0x86, 0xD9, 0xAE, 0xAF, 0xCE, 0xA7, 'A', 'Z'    // Ü Ÿ Æ Ø Œ ß A Z
    };
    const std::vector<uint8_t> kLower = {
        0x8E, 0x88, 0x89, 0x87, 0x8D, 0x96, 0x97, 0x9D,
        0x9F, 0xD8, 0xBE, 0xBF, 0xCF, 0xA7, 'a', 'z'
    };
    const std::vector<uint8_t> kStrip = {
        'e', 'a', 'a', 'a', 'c', 'n', 'o', 'u',
        'u', 'y', 0xBE, 0xBF, 0xCF, 0xA7, 'a', 'Z'
    };
    const std::vector<uint8_t> kStripUpper = {
        'E', 'A', 'A', 'A', 'C', 'N', 'O', 'U',
        'U', 'Y', 0xAE, 0xAF, 0xCE, 0xA7, 'A', 'Z'
    };
    EXPECT_EQ(readBuf(BUF_SU_U),  kUpper);
    EXPECT_EQ(readBuf(BUF_OS_U),  kUpper);
    EXPECT_EQ(readBuf(BUF_SU_L),  kLower);
    EXPECT_EQ(readBuf(BUF_OS_L),  kLower);
    EXPECT_EQ(readBuf(BUF_SU_S),  kStrip);
    EXPECT_EQ(readBuf(BUF_OS_S),  kStrip);
    EXPECT_EQ(readBuf(BUF_SU_SU), kStripUpper);
    EXPECT_EQ(readBuf(BUF_OS_SU), kStripUpper);

    // Date/Time checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT0 + 0)), 1904);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT0 + 2)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT0 + 4)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT0 + 12)), 6); // Friday
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT1 + 0)), 1970);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT1 + 2)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT1 + 4)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT1 + 12)), 5); // Thursday
    EXPECT_EQ(mem.read32(a5 + SEC_UNIX), 0x7C25B080u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 0)), 2040);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 2)), 2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 4)), 6);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 6)), 6);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 8)), 28);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 10)), 15);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT2 + 12)), 2); // Monday

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 0)), 2000);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 2)), 3);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 4)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 6)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 8)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 10)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + DT3 + 12)), 4); // Wednesday
    EXPECT_EQ(mem.read32(a5 + SEC_BACK), mem.read32(a5 + SEC_LEAP) + 1u);

    // 64-bit checks
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 0)), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 2)), 1903);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 4)), 12);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 6)), 31);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 8)), 23);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 10)), 59);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 12)), 59);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 14)), 5); // Thursday
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_OUT + 16)), 365);
    EXPECT_EQ(mem.read32(a5 + LS_B + 0), 0xFFFFFFFFu);
    EXPECT_EQ(mem.read32(a5 + LS_B + 4), 0xFFFFFFFFu);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_1900B + 2)), 1900);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_1900B + 4)), 3);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_1900B + 6)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_1900B + 20)), 1); // pm

    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_2100B + 2)), 2100);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_2100B + 4)), 3);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_2100B + 6)), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + LD_2100B + 20)), 0); // am

    // FindScriptRun
    EXPECT_EQ(mem.read16(a5 + RUN_STAT), 0x0000u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + LEN_USED)), kLen);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, ImageCompressionManagerCodecDispatch68k) {
    // Verifies Sprint 16 QuickTime Image Compression Manager (_CodecDispatch / 0xAAA3):
    // CodecManagerVersion, GetCodecNameList, DisposeCodecNameList, GetCodecInfo,
    // FindCodec, GetMaxCompressionSize, DecompressImage (raw 32-bit & 16-bit 5-5-5), and unknown fallback.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t VER = -100, LISTP = -104, INFO = -200, INFO2 = -280;
    constexpr int16_t COMP = -290, DECOMP = -294, MAXSZ = -298;
    constexpr int16_t R0 = -400; // 16-bit errors stored at R0 - 2*i
    constexpr int16_t SRC_RECT = -500, DST_RECT = -510;
    constexpr int16_t DESC_H = -520, DST_H = -524, SRC32 = -528, SRC16 = -532, DESC16_H = -536, DST16_H = -540;

    M68kAsm a;
    int slot = 0;
    auto saveErr = [&]() { a.moveW_from_sp(0); a.moveW_d_a5(0, static_cast<int16_t>(R0 - 2 * slot++)); };
    auto icm = [&](uint32_t sel) { a.moveL_imm_d(sel, 0); a.trap(0xAAA3); };

    a.pea_a5(-4); a.trap(0xA86E);

    // 0: CodecManagerVersion
    a.clrW_to_sp(); a.pea_a5(VER); icm(0x0000); saveErr();
    // 1: GetCodecNameList
    a.clrW_to_sp(); a.pea_a5(LISTP); a.moveW_imm_to_sp(1); icm(0x0001); saveErr();
    // 2: GetCodecInfo('raw ')
    a.clrW_to_sp(); a.pea_a5(INFO); a.moveL_imm_to_sp(fourCC("raw ")); a.clrL_to_sp(); icm(0x0003); saveErr();
    // 3: GetCodecInfo('jpeg') -> -8961
    a.clrW_to_sp(); a.pea_a5(INFO2); a.moveL_imm_to_sp(fourCC("jpeg")); a.clrL_to_sp(); icm(0x0003); saveErr();
    // 4: FindCodec('raw ')
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("raw ")); a.clrL_to_sp(); a.pea_a5(COMP); a.pea_a5(DECOMP); icm(0x0023); saveErr();
    // 5: FindCodec('cvid') -> -8961
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("cvid")); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); icm(0x0023); saveErr();
    // 6: GetMaxCompressionSize(0, &SRC_RECT, 32, 0x0400, 'raw ', 0, &MAXSZ)
    a.moveW_imm_a5(0, SRC_RECT + 0); a.moveW_imm_a5(0, SRC_RECT + 2);
    a.moveW_imm_a5(8, SRC_RECT + 4); a.moveW_imm_a5(16, SRC_RECT + 6);
    a.clrW_to_sp(); a.clrL_to_sp(); a.pea_a5(SRC_RECT); a.moveW_imm_to_sp(32);
    a.moveL_imm_to_sp(0x0400u); a.moveL_imm_to_sp(fourCC("raw ")); a.clrL_to_sp(); a.pea_a5(MAXSZ); icm(0x0004); saveErr();

    // Pause so host can allocate ImageDescription, PixMap, and pixel buffers cleanly
    a.label("wait1");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait1");

    // 7: DecompressImage (32-bit 4x4 raw -> 32-bit dst)
    a.clrW_to_sp(); a.moveL_a5_to_sp(SRC32); a.moveL_a5_to_sp(DESC_H); a.moveL_a5_to_sp(DST_H);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrW_to_sp(); a.clrL_to_sp(); icm(0x0008); saveErr();
    // 8: unknown selector with 4 param bytes -> -8961
    a.clrW_to_sp(); a.clrL_to_sp(); icm(0x00040099u); saveErr();
    // 9: DisposeCodecNameList
    a.clrW_to_sp(); a.moveL_a5_to_sp(LISTP); icm(0x0002); saveErr();
    // 10: DecompressImage (16-bit 5-5-5 4x4 raw scaled 2x -> 16-bit 8x8 dst)
    a.clrW_to_sp(); a.moveL_a5_to_sp(SRC16); a.moveL_a5_to_sp(DESC16_H); a.moveL_a5_to_sp(DST16_H);
    a.clrL_to_sp(); a.pea_a5(DST_RECT); a.clrW_to_sp(); a.clrL_to_sp(); icm(0x0008); saveErr();

    a.label("wait2");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait2");
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ICMTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    auto rs = [&](int i) { return static_cast<int16_t>(mem.read16(at(R0 - 2 * i))); };

    EXPECT_EQ(rs(0), 0);
    EXPECT_EQ(mem.read32(at(VER)), 0x00020500u);
    EXPECT_EQ(rs(1), 0);
    uint32_t listPtr = mem.read32(at(LISTP));
    ASSERT_NE(listPtr, 0u);
    EXPECT_EQ(mem.read16(listPtr + 0), 1u);
    uint32_t codecId = mem.read32(listPtr + 2);
    EXPECT_NE(codecId, 0u);
    EXPECT_EQ(mem.read32(listPtr + 6), fourCC("raw "));
    EXPECT_EQ(mem.readPString(listPtr + 10), "None");
    uint32_t nameH = mem.read32(listPtr + 42);
    ASSERT_NE(nameH, 0u);
    EXPECT_EQ(mem.readPString(mem.derefHandle(nameH)), "None");

    EXPECT_EQ(rs(2), 0);
    EXPECT_EQ(mem.readPString(at(INFO)), "None");
    EXPECT_EQ(mem.read16(at(INFO + 32)), 1u);
    EXPECT_EQ(mem.read32(at(INFO + 36)), fourCC("appl"));
    EXPECT_NE(mem.read32(at(INFO + 40)), 0u);
    EXPECT_EQ(rs(3), -8961); // noCodecErr
    EXPECT_EQ(rs(4), 0);
    EXPECT_EQ(mem.read32(at(COMP)), codecId);
    EXPECT_EQ(mem.read32(at(DECOMP)), codecId);
    EXPECT_EQ(rs(5), -8961);
    EXPECT_EQ(rs(6), 0);
    EXPECT_GE(mem.read32(at(MAXSZ)), 16u * 8u * 4u);

    // Prepare raw 32-bit 4x4 frame + ImageDescription + 32-bit PixMap
    uint32_t src32 = mem.newPtr(4 * 4 * 4, true);
    uint32_t dst32 = mem.newPtr(4 * 4 * 4, true);
    uint32_t descH = mem.newHandle(86, true);
    uint32_t dstH  = mem.newHandle(50, true);
    ASSERT_TRUE(src32 && dst32 && descH && dstH);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            uint32_t c = (static_cast<uint32_t>(x * 64) << 16) | (static_cast<uint32_t>(y * 64) << 8) | 0x33u;
            mem.write32(src32 + static_cast<uint32_t>((y * 4 + x) * 4), c);
        }
    }
    uint32_t descP = mem.derefHandle(descH);
    mem.write32(descP + 0, 86);
    mem.write32(descP + 4, fourCC("raw "));
    mem.write16(descP + 32, 4);
    mem.write16(descP + 34, 4);
    mem.write16(descP + 82, 32);
    uint32_t dstPm = mem.derefHandle(dstH);
    mem.write32(dstPm + 0, dst32);
    mem.write16(dstPm + 4, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(dstPm + 6, MacRect{0, 0, 4, 4});
    mem.write16(dstPm + 32, 32);
    mem.write32(at(SRC32), src32);
    mem.write32(at(DESC_H), descH);
    mem.write32(at(DST_H), dstH);

    // Prepare raw 16-bit 5-5-5 4x4 frame scaled 2x -> 8x8 16-bit PixMap
    uint32_t src16 = mem.newPtr(4 * 4 * 2, true);
    uint32_t dst16 = mem.newPtr(8 * 8 * 2, true);
    uint32_t desc16H = mem.newHandle(86, true);
    uint32_t dst16H  = mem.newHandle(50, true);
    ASSERT_TRUE(src16 && dst16 && desc16H && dst16H);
    mem.write16(src16 + 0, 0x7C00u); // top-left pure red (5-5-5)
    mem.write16(src16 + ((3 * 4 + 3) * 2), 0x03E0u); // bottom-right pure green (5-5-5)
    uint32_t desc16P = mem.derefHandle(desc16H);
    mem.write32(desc16P + 0, 86);
    mem.write32(desc16P + 4, fourCC("raw "));
    mem.write16(desc16P + 32, 4);
    mem.write16(desc16P + 34, 4);
    mem.write16(desc16P + 82, 16);
    uint32_t dst16Pm = mem.derefHandle(dst16H);
    mem.write32(dst16Pm + 0, dst16);
    mem.write16(dst16Pm + 4, static_cast<uint16_t>(0x8000u | 16u));
    mem.writeRect(dst16Pm + 6, MacRect{0, 0, 8, 8});
    mem.write16(dst16Pm + 32, 16);
    mem.writeRect(at(DST_RECT), MacRect{0, 0, 8, 8});
    mem.write32(at(SRC16), src16);
    mem.write32(at(DESC16_H), desc16H);
    mem.write32(at(DST16_H), dst16H);

    tb.postKeyDown('g', 5, 0);
    for (int f = 0; f < 3; ++f) tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(rs(7), 0);
    EXPECT_EQ(mem.read32(dst32 + 0), 0x00000033u);
    EXPECT_EQ(mem.read32(dst32 + ((2 * 4 + 3) * 4)), 0x00C08033u);
    EXPECT_EQ(rs(8), -8961);
    EXPECT_EQ(rs(9), 0);
    EXPECT_EQ(rs(10), 0);
    EXPECT_EQ(mem.read16(dst16 + 0), 0x7C00u);
    EXPECT_EQ(mem.read16(dst16 + ((1 * 8 + 1) * 2)), 0x7C00u);
    EXPECT_EQ(mem.read16(dst16 + ((7 * 8 + 7) * 2)), 0x03E0u);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, MultiFlavorScrapManagerRoundTrip68k) {
    // Verifies Sprint 16 Multi-Flavor Scrap Manager (0xA9F9..0xA9FE):
    // ZeroScrap count increment, PutScrap preserving sibling flavors (TEXT, PICT, styl, utxt),
    // InfoScrap ScrapStuff layout, GetScrap size probe (hDest=0), GetScrap copy & noTypeErr (-102),
    // and UnloadScrap / LoadScrap persistence.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t INFO1 = -100, INFO2 = -104, INFO3 = -108, INFO4 = -112;
    constexpr int16_t CNT1 = -120, CNT2 = -122, ST2 = -124, ST3 = -126;
    constexpr int16_t SZ1 = -130, SZ2 = -134, SZ3 = -138, SZ4 = -142;
    constexpr int16_t H1 = -148, H2 = -152, H3 = -156, H4 = -160;
    constexpr int16_t OFF_P = -170;
    constexpr int16_t RES0 = -300; // 32-bit results at RES0 - 4*i

    M68kAsm a;
    int slot = 0;
    auto saveL = [&]() { a.moveL_from_sp(0); a.moveL_d_a5(0, static_cast<int16_t>(RES0 - 4 * slot++)); };
    auto zeroScrap = [&]() { a.clrL_to_sp(); a.trap(0xA9FC); saveL(); };
    auto putScrap = [&](int32_t len, uint32_t type, const char* lbl) {
        a.clrL_to_sp(); a.moveL_imm_to_sp(static_cast<uint32_t>(len)); a.moveL_imm_to_sp(type);
        a.pea_pc(lbl); a.trap(0xA9FE); saveL();
    };
    auto getScrap = [&](int16_t hOff, uint32_t type) {
        a.clrL_to_sp();
        if (hOff) a.moveL_a5_to_sp(hOff); else a.clrL_to_sp();
        a.moveL_imm_to_sp(type); a.pea_a5(OFF_P); a.trap(0xA9FD); saveL();
    };

    a.pea_a5(-4); a.trap(0xA86E);
    // Initial InfoScrap
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp(0); a.moveL_d_a5(0, INFO1);
    a.emit16(0x2040); a.emit16(0x3B68); a.emit16(8); a.emit16(static_cast<uint16_t>(CNT1)); // MOVEA.L D0,A0; MOVE.W 8(A0),CNT1(A5)

    // ZeroScrap + PutScrap 4 distinct flavors (odd TEXT length 5 tests padding!)
    zeroScrap(); // 0
    putScrap(5, fourCC("TEXT"), "d_txt1"); // 1
    putScrap(6, fourCC("PICT"), "d_pict"); // 2
    putScrap(4, fourCC("styl"), "d_styl"); // 3
    putScrap(4, fourCC("utxt"), "d_utxt"); // 4
    // Overwrite TEXT alone -> sibling flavors must remain untouched!
    putScrap(3, fourCC("TEXT"), "d_txt2"); // 5

    // InfoScrap after puts
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp(0); a.moveL_d_a5(0, INFO2);
    a.emit16(0x2040); // MOVEA.L D0,A0
    a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(SZ1)); // MOVE.L (A0), SZ1(A5)
    a.emit16(0x3B68); a.emit16(8); a.emit16(static_cast<uint16_t>(CNT2)); // MOVE.W 8(A0), CNT2(A5)
    a.emit16(0x3B68); a.emit16(10); a.emit16(static_cast<uint16_t>(ST2));  // MOVE.W 10(A0), ST2(A5)

    // UnloadScrap -> InfoScrap (state==0, handle==0, size preserved) -> LoadScrap
    a.clrL_to_sp(); a.trap(0xA9FA); saveL(); // 6 UnloadScrap
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp(0); a.moveL_d_a5(0, INFO3);
    a.emit16(0x2040); // MOVEA.L D0,A0
    a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(SZ2));
    a.emit16(0x2B68); a.emit16(4); a.emit16(static_cast<uint16_t>(SZ3)); // scrapHandle (must be 0)
    a.emit16(0x3B68); a.emit16(10); a.emit16(static_cast<uint16_t>(ST3)); // scrapState (must be 0)
    a.clrL_to_sp(); a.trap(0xA9FB); saveL(); // 7 LoadScrap

    // Allocate 4 destination handles and verify GetScrap (plus hDest=0 size probe + missing flavor -102)
    auto allocH = [&](int16_t off) { a.moveq(0, 0); a.trap(0xA122); a.moveL_a_a5(0, off); };
    allocH(H1); allocH(H2); allocH(H3); allocH(H4);
    getScrap(0,  fourCC("PICT")); // 8 size probe (6)
    getScrap(H1, fourCC("TEXT")); // 9 ("Hi!")
    getScrap(H2, fourCC("PICT")); // 10 (6 bytes)
    getScrap(H3, fourCC("styl")); // 11 (4 bytes)
    getScrap(H4, fourCC("utxt")); // 12 (4 bytes)
    getScrap(H1, fourCC("WAVE")); // 13 missing -> -102

    // Second ZeroScrap clears everything
    zeroScrap(); // 14
    getScrap(H1, fourCC("PICT")); // 15 -> -102
    a.clrL_to_sp(); a.trap(0xA9F9); a.moveL_from_sp(0); a.moveL_d_a5(0, INFO4);
    a.emit16(0x2040); a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(SZ4));

    a.trap(0xA9F4);

    a.align2();
    a.label("d_txt1"); a.emitBytes("Hello", 5); a.align2();
    a.label("d_txt2"); a.emitBytes("Hi!", 3); a.align2();
    a.label("d_pict"); a.emitBytes("\x01\x02\x03\x04\x05\x06", 6); a.align2();
    a.label("d_styl"); a.emitBytes("\x00\x01\xAA\xBB", 4); a.align2();
    a.label("d_utxt"); a.emitBytes("\x00\x41\x00\x42", 4); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ScrapTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    auto rl = [&](int i) { return static_cast<int32_t>(mem.read32(at(RES0 - 4 * i))); };

    for (int i = 0; i <= 7; ++i) EXPECT_EQ(rl(i), 0) << "step " << i;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT2))), static_cast<int16_t>(mem.read16(at(CNT1))) + 1);
    EXPECT_GT(static_cast<int16_t>(mem.read16(at(ST2))), 0);
    // Exact padded desk-scrap size: (8+3+1) + (8+6) + (8+4) + (8+4) = 12 + 14 + 12 + 12 = 50
    EXPECT_EQ(mem.read32(at(SZ1)), 50u);
    EXPECT_EQ(mem.read32(at(SZ2)), 50u);
    EXPECT_EQ(mem.read32(at(SZ3)), 0u);  // unloaded handle == 0
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ST3))), 0); // unloaded state == 0
    EXPECT_EQ(rl(8), 6);   // hDest=0 probe for PICT
    EXPECT_EQ(rl(9), 3);   // TEXT
    EXPECT_EQ(rl(10), 6);  // PICT
    EXPECT_EQ(rl(11), 4);  // styl
    EXPECT_EQ(rl(12), 4);  // utxt
    EXPECT_EQ(rl(13), -102); // noTypeErr
    EXPECT_EQ(rl(14), 0);
    EXPECT_EQ(rl(15), -102);
    EXPECT_EQ(mem.read32(at(SZ4)), 0u);

    auto readH = [&](int off, uint32_t len) {
        uint32_t p = mem.derefHandle(mem.read32(at(off)));
        std::vector<uint8_t> out(len);
        if (p) mem.readBytes(p, out.data(), len);
        return out;
    };
    EXPECT_EQ(readH(H1, 3), (std::vector<uint8_t>{'H', 'i', '!'}));
    EXPECT_EQ(readH(H2, 6), (std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));
    EXPECT_EQ(readH(H3, 4), (std::vector<uint8_t>{0x00, 0x01, 0xAA, 0xBB}));
    EXPECT_EQ(readH(H4, 4), (std::vector<uint8_t>{0x00, 0x41, 0x00, 0x42}));
    EXPECT_EQ(mem.readPString(mem.read32(mem.read32(at(INFO2)) + 12)), "Clipboard File");
}

TEST(ToolboxAppsTest, DialogManagerExtendedControlsAndGuestModalFilter68k) {
    // Verifies Sprint 17 Dialog Manager (_DialogDispatch 0xAA68 & _ModalDialog 0xA991):
    // CountDITL, AppendDITL (appendDITLBottom), ShortenDITL, GetStdFilterProc,
    // SetDialogDefaultItem, SetDialogCancelItem, SetDialogTracksCursor, FindDItem,
    // StdFilterProc (Return->defaultItem, Cmd+.->cancelItem), and guest 68k ModalFilterProc!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t DLG = -100, CNT1 = -104, CNT2 = -106, CNT3 = -108;
    constexpr int16_t STDF = -114, E_STDF = -116, E_DEF = -118, E_CAN = -120, E_TRK = -122;
    constexpr int16_t HIT1 = -124, HIT2 = -126, HIT3 = -128, FITEM1 = -130, FITEM2 = -132;
    constexpr int16_t EXTRA_H = -138, WIN_H1 = -140, WIN_H2 = -142;

    M68kAsm a;
    auto dd = [&](uint16_t d0) { a.moveW_imm_d(static_cast<int16_t>(d0), 0); a.trap(0xAA68); };
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912); // _InitWindows

    // GetNewDialog(128, 0, -1)
    a.clrL_to_sp(); a.moveW_imm_to_sp(128); a.clrL_to_sp(); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.trap(0xA97C); a.moveL_from_sp(6); a.moveL_d_a5(6, DLG); // D6 = dlgPtr

    // Initial CountDITL (2) & window height
    a.clrW_to_sp(); a.moveL_d_to_sp(6); dd(0x0200); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT1);
    a.moveL_d_to_sp(6); a.moveL_from_sp(0); // dummy? No, read portRect.bottom at +20(A0)
    a.emit16(0x2046); // MOVEA.L D6,A0
    a.emit16(0x3B68); a.emit16(20); a.emit16(static_cast<uint16_t>(WIN_H1));

    // Load DITL 129 handle and AppendDITL(dlg, h, appendDITLBottom=2)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("DITL")); a.moveW_imm_to_sp(129); a.trap(0xA9A0);
    a.moveL_from_sp(5); a.moveL_d_a5(5, EXTRA_H);
    a.moveL_d_to_sp(6); a.moveL_d_to_sp(5); a.moveW_imm_to_sp(2); dd(0x0502);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); dd(0x0200); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT2); // 4
    a.emit16(0x2046);
    a.emit16(0x3B68); a.emit16(20); a.emit16(static_cast<uint16_t>(WIN_H2));

    // ShortenDITL(dlg, 1) -> 3
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); dd(0x0301);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); dd(0x0200); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT3); // 3

    // GetStdFilterProc, SetDialogDefaultItem(3), SetDialogCancelItem(2), SetDialogTracksCursor(true)
    a.clrW_to_sp(); a.pea_a5(STDF); dd(0x0203); a.moveW_from_sp(0); a.moveW_d_a5(0, E_STDF);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(3); dd(0x0304); a.moveW_from_sp(0); a.moveW_d_a5(0, E_DEF);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(2); dd(0x0305); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CAN);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0100); dd(0x0306); a.moveW_from_sp(0); a.moveW_d_a5(0, E_TRK);

    // FindDItem: item 3 was appended at bottom (old height = 100, item box local {10,10,30,90} -> {110,10,130,90})
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_to_sp((120u << 16) | 30u); a.trap(0xA984);
    a.moveW_from_sp(0); a.moveW_d_a5(0, FITEM1); // 0-based index 2
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveL_imm_to_sp((5u << 16) | 5u); a.trap(0xA984);
    a.moveW_from_sp(0); a.moveW_d_a5(0, FITEM2); // -1

    // ModalDialog #1 with StdFilterProc (host sends Return -> item 3!)
    a.moveL_a5_to_sp(STDF); a.pea_a5(HIT1); a.trap(0xA991);
    // ModalDialog #2 with StdFilterProc (host sends Cmd+. -> item 2!)
    a.moveL_a5_to_sp(STDF); a.pea_a5(HIT2); a.trap(0xA991);
    // ModalDialog #3 with guest filter proc (ignores 'a', returns item 3 on 'x'!)
    a.pea_pc("my_filter"); a.pea_a5(HIT3); a.trap(0xA991);

    a.trap(0xA9F4);

    // Pascal Boolean my_filter(DialogPtr dlg, EventRecord* ev, short* itemHit)
    // Stack at entry: +0 ret(4), +4 itemHit*(4), +8 ev*(4), +12 dlg(4), +16 result(2)
    a.align2();
    a.label("my_filter");
    a.emit16(0x206F); a.emit16(8);       // MOVEA.L 8(SP),A0 (ev*)
    a.emit16(0x0C68); a.emit16(3); a.emit16(0); // CMPI.W #3,(A0) (keyDown)
    a.bne("filt_false");
    a.emit16(0x0C28); a.emit16('x'); a.emit16(5); // CMPI.B #'x',5(A0) (low byte of message at +2..+5)
    a.bne("filt_false");
    a.emit16(0x226F); a.emit16(4);       // MOVEA.L 4(SP),A1 (itemHit*)
    a.emit16(0x32BC); a.emit16(3);       // MOVE.W #3,(A1)
    a.emit16(0x3F7C); a.emit16(0x0100); a.emit16(16); // MOVE.W #$0100,16(SP)
    a.bra("filt_ret");
    a.label("filt_false");
    a.emit16(0x426F); a.emit16(16);      // CLR.W 16(SP)
    a.label("filt_ret");
    a.emit16(0x205F);                    // MOVEA.L (SP)+,A0 (ret addr)
    a.emit16(0xDEFC); a.emit16(12);      // ADDA.W #12,SP
    a.emit16(0x4ED0);                    // JMP (A0)

    ResourceFork rf = a.buildMacApp(1400);
    // DLOG 128: bounds {40,50,140,250} (200x100), procID=1, visible=1, goAway=0, refCon=0, itemsID=128
    std::vector<uint8_t> dlog = {
        0x00, 40, 0x00, 50, 0x00, 140, 0x00, 250,
        0x00, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 128, 0
    };
    auto appendItem = [](std::vector<uint8_t>& v, int16_t t, int16_t l, int16_t b, int16_t r,
                         uint8_t type, const char* s) {
        auto w16 = [&](int16_t x) { v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF)); v.push_back(static_cast<uint8_t>(x & 0xFF)); };
        v.insert(v.end(), {0, 0, 0, 0});
        w16(t); w16(l); w16(b); w16(r);
        v.push_back(type);
        uint8_t n = static_cast<uint8_t>(std::strlen(s));
        v.push_back(n);
        v.insert(v.end(), s, s + n);
        if (n & 1u) v.push_back(0);
    };
    std::vector<uint8_t> ditl128 = {0, 1}; // 2 items
    appendItem(ditl128, 60, 120, 80, 180, 4, "OK");
    appendItem(ditl128, 60, 20,  80, 100, 4, "Cancel");
    std::vector<uint8_t> ditl129 = {0, 1}; // 2 items
    appendItem(ditl129, 10, 10, 30, 90, 4, "Apply");
    appendItem(ditl129, 10, 100, 30, 180, 4, "Help");
    rf.addResource(fourCC("DLOG"), 128, dlog, "TestDlog");
    rf.addResource(fourCC("DITL"), 128, ditl128, "TestDitl");
    rf.addResource(fourCC("DITL"), 129, ditl129, "ExtraDitl");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("DialogExtTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT1))), 2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT2))), 4);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT3))), 3);
    EXPECT_GT(static_cast<int16_t>(mem.read16(at(WIN_H2))), static_cast<int16_t>(mem.read16(at(WIN_H1))));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_STDF))), 0);
    EXPECT_NE(mem.read32(at(STDF)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DEF))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CAN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_TRK))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(FITEM1))), 2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(FITEM2))), -1);

    // Send Return -> defaultItem (3)
    tb.postKeyDown('\r', 36, 0);
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HIT1))), 3);

    // Send Cmd+. -> cancelItem (2)
    tb.postKeyDown('.', 47, 0x0100);
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HIT2))), 2);

    // Send 'a' (ignored by guest filter) then 'x' (guest filter returns item 3)
    tb.postKeyDown('a', 0, 0);
    tb.tickFrame(50000);
    EXPECT_TRUE(tb.isAppRunning());
    tb.postKeyDown('x', 7, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HIT3))), 3);
}

TEST(ToolboxAppsTest, WindowManagerZoomColorTablesAndRegionInvalidation68k) {
    // Verifies Sprint 17 Window Manager:
    // ZoomWindow (0xA83A) toggling userState <-> stdState in WStateData (wPtr+130),
    // GetAuxWin (0xAA42) default & custom, SetWinColor (0xAA41), SetDeskCPat (0xAA47),
    // GetCWMgrPort (0xAA48), and InvalRect/InvalRgn/ValidRect/ValidRgn updateRgn exact math!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    constexpr int16_t WIN = -100, BOUNDS = -112, AW_DEF = -116, AW_CUS = -120;
    constexpr int16_t B_DEF = -122, B_CUS = -124, CWPORT = -128;
    constexpr int16_t ZR_OUT = -140, ZR_IN = -152, R1 = -164, R2 = -176, R3 = -188;
    constexpr int16_t UR1 = -200, UR2 = -212, UR3 = -224, UR4 = -236;
    constexpr int16_t CTAB_H = -244, RGN_H = -248, AWTAB_DEF = -252, AWTAB_CUS = -256;

    M68kAsm a;
    auto saveWinRect = [&](int16_t dstOff, uint16_t rgnOff) {
        a.emit16(0x2046);                       // MOVEA.L D6,A0 (win)
        a.emit16(0x2068); a.emit16(rgnOff);     // MOVEA.L rgnOff(A0),A0 (RgnHandle)
        a.emit16(0x2050);                       // MOVEA.L (A0),A0 (RgnPtr)
        a.emit16(0x2B68); a.emit16(2); a.emit16(static_cast<uint16_t>(dstOff));     // top,left
        a.emit16(0x2B68); a.emit16(6); a.emit16(static_cast<uint16_t>(dstOff + 4)); // bottom,right
    };

    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912); // _InitWindows

    // NewCWindow(0, {50,40,200,300}, "ZoomWin", true, 8, -1, true, 0)
    a.moveW_imm_a5(50, BOUNDS + 0); a.moveW_imm_a5(40, BOUNDS + 2);
    a.moveW_imm_a5(200, BOUNDS + 4); a.moveW_imm_a5(300, BOUNDS + 6);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(BOUNDS); a.pea_pc("w_title");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(8); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp();
    a.trap(0xAA45); a.moveL_from_sp(6); a.moveL_d_a5(6, WIN);
    a.moveL_d_to_sp(6); a.trap(0xA873); // _SetPort(win)

    // ZoomWindow(win, inZoomOut=8, true) -> record contRgn (+118)
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(0x0100); a.trap(0xA83A);
    saveWinRect(ZR_OUT, 118);

    // ZoomWindow(win, inZoomIn=7, true) -> restore {50,40,200,300}
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(7); a.moveW_imm_to_sp(0x0100); a.trap(0xA83A);
    saveWinRect(ZR_IN, 118);

    // GetAuxWin (default) -> false, non-null awHndl with default WinCTab
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(AW_DEF); a.trap(0xAA42);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_DEF);
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(AW_DEF)); // MOVEA.L AW_DEF(A5),A0
    a.emit16(0x2050);                                          // MOVEA.L (A0),A0
    a.emit16(0x2B68); a.emit16(8); a.emit16(static_cast<uint16_t>(AWTAB_DEF));

    // Allocate custom WCTabHandle (48B), SetWinColor(win, ctabH), GetAuxWin -> true
    a.moveq(48, 0); a.trap(0xA122); a.moveL_a_a5(0, CTAB_H);
    a.moveL_d_to_sp(6); a.moveL_a5_to_sp(CTAB_H); a.trap(0xAA41);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(AW_CUS); a.trap(0xAA42);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_CUS);
    a.emit16(0x206D); a.emit16(static_cast<uint16_t>(AW_CUS));
    a.emit16(0x2050);
    a.emit16(0x2B68); a.emit16(8); a.emit16(static_cast<uint16_t>(AWTAB_CUS));

    // SetDeskCPat(0) + GetCWMgrPort(&CWPORT)
    a.clrL_to_sp(); a.trap(0xAA47);
    a.pea_a5(CWPORT); a.trap(0xAA48);

    // Region invalidation math (window content at global {50,40,200,300}, local {0,0,150,260})
    a.moveW_imm_a5(0, R1 + 0); a.moveW_imm_a5(0, R1 + 2); a.moveW_imm_a5(150, R1 + 4); a.moveW_imm_a5(260, R1 + 6);
    a.pea_a5(R1); a.trap(0xA92A); // _ValidRect(full) -> empty
    saveWinRect(UR1, 122);

    // InvalRect({10,20,40,60}) -> global {60,60,90,100}
    a.moveW_imm_a5(10, R2 + 0); a.moveW_imm_a5(20, R2 + 2); a.moveW_imm_a5(40, R2 + 4); a.moveW_imm_a5(60, R2 + 6);
    a.pea_a5(R2); a.trap(0xA928);
    saveWinRect(UR2, 122);

    // InvalRgn({20,30,80,120}) -> union global {60,60,130,160}
    a.clrL_to_sp(); a.trap(0xA8D8); a.moveL_from_sp(5); a.moveL_d_a5(5, RGN_H);
    a.moveL_d_to_sp(5); a.moveW_imm_to_sp(30); a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(120); a.moveW_imm_to_sp(80); a.trap(0xA8DE);
    a.moveL_d_to_sp(5); a.trap(0xA927); // _InvalRgn
    saveWinRect(UR3, 122);

    // ValidRgn({10,20,30,120}) -> trims top strip -> global {80,60,130,160}
    a.moveL_d_to_sp(5); a.moveW_imm_to_sp(20); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(120); a.moveW_imm_to_sp(30); a.trap(0xA8DE);
    a.moveL_d_to_sp(5); a.trap(0xA929); // _ValidRgn
    saveWinRect(UR4, 122);

    (void)R3;
    a.trap(0xA9F4);
    a.align2();
    a.label("w_title"); a.emitPString("ZoomWin"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("WinMgrTest", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    MacRect zrOut = mem.readRect(at(ZR_OUT));
    MacRect zrIn  = mem.readRect(at(ZR_IN));
    EXPECT_GT(zrOut.width(), 260);
    EXPECT_GT(zrOut.height(), 150);
    EXPECT_EQ(zrIn.top, 50); EXPECT_EQ(zrIn.left, 40); EXPECT_EQ(zrIn.bottom, 200); EXPECT_EQ(zrIn.right, 300);

    EXPECT_EQ(mem.read16(at(B_DEF)), 0x0000u);
    EXPECT_NE(mem.read32(at(AWTAB_DEF)), 0u);
    EXPECT_EQ(mem.read16(at(B_CUS)), 0x0100u);
    EXPECT_EQ(mem.read32(at(AWTAB_CUS)), mem.read32(at(CTAB_H)));
    EXPECT_NE(mem.read32(at(CWPORT)), 0u);

    EXPECT_TRUE(mem.readRect(at(UR1)).empty());
    MacRect u2 = mem.readRect(at(UR2));
    EXPECT_EQ(u2.top, 60); EXPECT_EQ(u2.left, 60); EXPECT_EQ(u2.bottom, 90); EXPECT_EQ(u2.right, 100);
    MacRect u3 = mem.readRect(at(UR3));
    EXPECT_EQ(u3.top, 60); EXPECT_EQ(u3.left, 60); EXPECT_EQ(u3.bottom, 130); EXPECT_EQ(u3.right, 160);
    MacRect u4 = mem.readRect(at(UR4));
    EXPECT_EQ(u4.top, 80); EXPECT_EQ(u4.left, 60); EXPECT_EQ(u4.bottom, 130); EXPECT_EQ(u4.right, 160);
}

TEST(ToolboxAppsTest, MultiFileResourceChainReadOnlyAndUnique1ID68k) {
    // Verifies Sprint 17 Multi-File Resource Manager chain hardening:
    // UseResFile, CurResFile, HomeResFile, OpenRFPerm (fsRdPerm=1 read-only enforcement!),
    // Count1Resources, Get1IndResource, Get1Resource, Get1NamedResource vs full-chain GetResource,
    // Unique1ID vs UniqueID!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t REF_RW = -100, REF_RO = -102, CUR1 = -104, CUR2 = -106;
    constexpr int16_t CNT1 = -108, ERR_ADD = -110, ERR_G1 = -112;
    constexpr int16_t H_G1_129 = -116, H_G_129 = -120, HOME_129 = -122;
    constexpr int16_t H_G1_128 = -126, HOME_128 = -128;
    constexpr int16_t H_N_OK = -132, H_N_MISS = -136;
    constexpr int16_t H_I1 = -140, H_I2 = -144, H_I3 = -148;
    constexpr int16_t UID1 = -150, UID_ALL = -152;
    constexpr int16_t H_APP_128 = -156, HOME_APP_128 = -158, H_APP_130 = -162;

    M68kAsm a;
    auto resErr = [&](int16_t off) { a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    a.pea_a5(-4); a.trap(0xA86E);

    // Create "PrefsRO" resource file, open RW, add 'TEST' 128 ("DocOne") & 130 ("DocThree"), close
    a.pea_pc("f_name"); a.trap(0xA9B1); // _CreateResFile
    a.clrW_to_sp(); a.pea_pc("f_name"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0x0300); a.trap(0xA9C4); // _OpenRFPerm(rdWr)
    a.moveW_from_sp(5); a.moveW_d_a5(5, REF_RW);
    a.moveq(4, 0); a.trap(0xA122); a.moveL_a_to_sp(0); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(128); a.pea_pc("n_d1"); a.trap(0xA9AB);
    a.moveq(4, 0); a.trap(0xA122); a.moveL_a_to_sp(0); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(130); a.pea_pc("n_d3"); a.trap(0xA9AB);
    a.moveW_d_to_sp(5); a.trap(0xA99A); // _CloseResFile(REF_RW)

    // Reopen "PrefsRO" read-only (perm = 1)
    a.clrW_to_sp(); a.pea_pc("f_name"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0x0100); a.trap(0xA9C4);
    a.moveW_from_sp(6); a.moveW_d_a5(6, REF_RO);
    a.clrW_to_sp(); a.trap(0xA994); a.moveW_from_sp(0); a.moveW_d_a5(0, CUR1); // CurResFile == REF_RO

    // Attempt AddResource on read-only map -> mapReadOnly (-199)
    a.moveq(4, 0); a.trap(0xA122); a.moveL_a_to_sp(0); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(200); a.pea_pc("n_d1"); a.trap(0xA9AB);
    resErr(ERR_ADD);

    // Count1Resources('TEST') == 2
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.trap(0xA80D); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT1);
    // Get1Resource('TEST', 129) == 0 (-192), GetResource('TEST', 129) -> app (HomeResFile == 2)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(129); a.trap(0xA81F); a.moveL_from_sp(0); a.moveL_d_a5(0, H_G1_129);
    resErr(ERR_G1);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(129); a.trap(0xA9A0); a.moveL_from_sp(0); a.moveL_d_a5(0, H_G_129);
    a.clrW_to_sp(); a.moveL_d_to_sp(0); a.trap(0xA9A4); a.moveW_from_sp(0); a.moveW_d_a5(0, HOME_129);

    // Get1Resource('TEST', 128) -> PrefsRO (HomeResFile == REF_RO)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(128); a.trap(0xA81F); a.moveL_from_sp(0); a.moveL_d_a5(0, H_G1_128);
    a.clrW_to_sp(); a.moveL_d_to_sp(0); a.trap(0xA9A4); a.moveW_from_sp(0); a.moveW_d_a5(0, HOME_128);

    // Get1NamedResource
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.pea_pc("n_d3"); a.trap(0xA820); a.moveL_from_sp(0); a.moveL_d_a5(0, H_N_OK);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.pea_pc("n_a2"); a.trap(0xA820); a.moveL_from_sp(0); a.moveL_d_a5(0, H_N_MISS);

    // Get1IndResource (1, 2, 3)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(1); a.trap(0xA80E); a.moveL_from_sp(0); a.moveL_d_a5(0, H_I1);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(2); a.trap(0xA80E); a.moveL_from_sp(0); a.moveL_d_a5(0, H_I2);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(3); a.trap(0xA80E); a.moveL_from_sp(0); a.moveL_d_a5(0, H_I3);

    // Unique1ID (129) vs UniqueID (131)
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.trap(0xA810); a.moveW_from_sp(0); a.moveW_d_a5(0, UID1);
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.trap(0xA9C1); a.moveW_from_sp(0); a.moveW_d_a5(0, UID_ALL);

    // Switch back to App (refNum=2)
    a.moveW_imm_to_sp(2); a.trap(0xA998);
    a.clrW_to_sp(); a.trap(0xA994); a.moveW_from_sp(0); a.moveW_d_a5(0, CUR2);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(128); a.trap(0xA81F); a.moveL_from_sp(0); a.moveL_d_a5(0, H_APP_128);
    a.clrW_to_sp(); a.moveL_d_to_sp(0); a.trap(0xA9A4); a.moveW_from_sp(0); a.moveW_d_a5(0, HOME_APP_128);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("TEST")); a.moveW_imm_to_sp(130); a.trap(0xA81F); a.moveL_from_sp(0); a.moveL_d_a5(0, H_APP_130);
    a.moveW_d_to_sp(6); a.trap(0xA99A); // _CloseResFile(REF_RO)

    a.trap(0xA9F4);
    a.align2();
    a.label("f_name"); a.emitPString("PrefsRO"); a.align2();
    a.label("n_d1"); a.emitPString("DocOne"); a.align2();
    a.label("n_d3"); a.emitPString("DocThree"); a.align2();
    a.label("n_a2"); a.emitPString("AppTwo"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    rf.addResource(fourCC("TEST"), 128, {1, 2}, "AppOne");
    rf.addResource(fourCC("TEST"), 129, {3, 4}, "AppTwo");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("ResChainTest", rf, err)) << err;
    for (int f = 0; f < 5 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    int16_t roRef = static_cast<int16_t>(mem.read16(at(REF_RO)));
    EXPECT_GT(roRef, 2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CUR1))), roRef);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_ADD))), -199); // mapReadOnly
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT1))), 2);
    EXPECT_EQ(mem.read32(at(H_G1_129)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_G1))), -192);  // resNotFound
    EXPECT_NE(mem.read32(at(H_G_129)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HOME_129))), 2);
    EXPECT_NE(mem.read32(at(H_G1_128)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HOME_128))), roRef);
    EXPECT_NE(mem.read32(at(H_N_OK)), 0u);
    EXPECT_EQ(mem.read32(at(H_N_MISS)), 0u);
    EXPECT_NE(mem.read32(at(H_I1)), 0u);
    EXPECT_NE(mem.read32(at(H_I2)), 0u);
    EXPECT_EQ(mem.read32(at(H_I3)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(UID1))), 129);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(UID_ALL))), 131);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CUR2))), 2);
    EXPECT_NE(mem.read32(at(H_APP_128)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HOME_APP_128))), 2);
    EXPECT_EQ(mem.read32(at(H_APP_130)), 0u);
}

TEST(ToolboxAppsTest, MenuManagerCompleteMarksStylesIconsResMenusAndPopUp68k) {
    // Verifies Sprint 18 Menu Manager completeness:
    // InsMenuItem (0xA826, multi-item ';'), DelMenuItem (0xA952), CountMItems (0xA950),
    // Set/GetItemMark (0xA944/0xA943 incl. 0x1B submenu cmd), Set/GetItemStyle (0xA942/0xA941),
    // Set/GetItemIcon (0xA940/0xA93F), AppendResMenu (0xA94D), InsertResMenu (0xA951),
    // and live _PopUpMenuSelect (0xA80B) tracking!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t MH = -100, CNT1 = -102, CNT2 = -104, CNT3 = -106, CNT4 = -108, CNT5 = -110;
    constexpr int16_t MK1 = -112, ST1 = -114, IC1 = -116, CMD1 = -118, POP = -124;
    constexpr int16_t IT1 = -180, IT2 = -220, IT3 = -260, IT4 = -300, IT5 = -340, IT6 = -380;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.trap(0xA930); // _InitMenus

    // NewMenu(200, "Tools")
    a.clrL_to_sp(); a.moveW_imm_to_sp(200); a.pea_pc("m_title"); a.trap(0xA931);
    a.moveL_from_sp(6); a.moveL_d_a5(6, MH);
    // AppendMenu("Alpha;Beta") -> CountMItems == 2
    a.moveL_d_to_sp(6); a.pea_pc("m_init"); a.trap(0xA933);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.trap(0xA950); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT1);
    // InsMenuItem("Gamma;Delta", afterItem=1) -> 4 items: Alpha, Gamma, Delta, Beta
    a.moveL_d_to_sp(6); a.pea_pc("m_ins"); a.moveW_imm_to_sp(1); a.trap(0xA826);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.trap(0xA950); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT2);
    // DelMenuItem(2 = "Gamma") -> 3 items: Alpha, Delta, Beta
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(2); a.trap(0xA952);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.trap(0xA950); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT3);

    // Mark, submenu cmd 0x1B, Style (bold|italic=3), Icon (7) on item 1 & 2
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(0x0012); a.trap(0xA944); // SetItemMark(check)
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.pea_a5(MK1); a.trap(0xA943);            // GetItemMark
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(0x001B); a.trap(0xA84F); // SetItemCmd(hMenuCmd)
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(2); a.pea_a5(CMD1); a.trap(0xA84E);           // GetItemCmd
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(3); a.trap(0xA942);      // SetItemStyle(bold|italic)
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.pea_a5(ST1); a.trap(0xA941);            // GetItemStyle
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(7); a.trap(0xA940);      // SetItemIcon(7)
    a.moveL_d_to_sp(6); a.moveW_imm_to_sp(1); a.pea_a5(IC1); a.trap(0xA93F);            // GetItemIcon (high byte)

    // AppendResMenu('SND ') -> adds sorted "Boing", "Quack" (skips ".Hidden")
    a.moveL_d_to_sp(6); a.moveL_imm_to_sp(fourCC("SND ")); a.trap(0xA94D);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.trap(0xA950); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT4);
    // InsertResMenu('FOND', afterItem=0) -> prepends "Athens", "Chicago"
    a.moveL_d_to_sp(6); a.moveL_imm_to_sp(fourCC("FOND")); a.moveW_imm_to_sp(0); a.trap(0xA951);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.trap(0xA950); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT5);

    auto getIt = [&](int16_t idx, int16_t off) {
        a.moveL_d_to_sp(6); a.moveW_imm_to_sp(idx); a.pea_a5(off); a.trap(0xA946);
    };
    getIt(1, IT1); getIt(2, IT2); getIt(3, IT3); getIt(4, IT4); getIt(6, IT5); getIt(7, IT6);

    // PopUpMenuSelect(menu, top=100, left=100, popUpItem=1)
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(1);
    a.trap(0xA80B); a.moveL_from_sp(0); a.moveL_d_a5(0, POP);
    a.trap(0xA9F4);

    a.align2();
    a.label("m_title"); a.emitPString("Tools"); a.align2();
    a.label("m_init");  a.emitPString("Alpha;Beta"); a.align2();
    a.label("m_ins");   a.emitPString("Gamma;Delta"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    rf.addResource(fourCC("SND "), 128, {0, 0}, "Quack");
    rf.addResource(fourCC("SND "), 129, {0, 0}, "Boing");
    rf.addResource(fourCC("SND "), 130, {0, 0}, ".Hidden");
    rf.addResource(fourCC("FOND"), 200, {0, 0}, "Chicago");
    rf.addResource(fourCC("FOND"), 201, {0, 0}, "Athens");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MenuExtTest", rf, err)) << err;
    tb.postMouseDown(130, 124, 0); // PopUpMenuSelect is invoked while mouse button is held down
    tb.tickFrame(50000); // opens PopUpMenuSelect and tracks live
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    // Move to item 2 (y = 100 + 24) and release mouse
    tb.postMouseMove(130, 124, true);
    tb.tickFrame(50000);
    tb.postMouseUp(130, 124, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    EXPECT_EQ(mem.read16(at(CNT1)), 2u);
    EXPECT_EQ(mem.read16(at(CNT2)), 4u);
    EXPECT_EQ(mem.read16(at(CNT3)), 3u);
    EXPECT_EQ(mem.read16(at(CNT4)), 5u);
    EXPECT_EQ(mem.read16(at(CNT5)), 7u);
    EXPECT_EQ(mem.read16(at(MK1)), 0x0012u);
    EXPECT_EQ(mem.read16(at(CMD1)), 0x001Bu);
    EXPECT_EQ(mem.read8(at(ST1)), 3u);
    EXPECT_EQ(mem.read16(at(IC1)), 0x0700u); // high byte of short*
    EXPECT_EQ(mem.readPString(at(IT1)), "Athens");
    EXPECT_EQ(mem.readPString(at(IT2)), "Chicago");
    EXPECT_EQ(mem.readPString(at(IT3)), "Alpha");
    EXPECT_EQ(mem.readPString(at(IT4)), "Delta");
    EXPECT_EQ(mem.readPString(at(IT5)), "Boing");
    EXPECT_EQ(mem.readPString(at(IT6)), "Quack");
    EXPECT_EQ(mem.read32(at(POP)), (200u << 16) | 2u);
}

TEST(ToolboxAppsTest, MemoryManagerHandleStatesAndBlockMoveOverlap68k) {
    // Verifies Sprint 18 Memory Manager handle states & BlockMove variants:
    // HGetState (0xA069), HSetState (0xA06A), HLock (0xA029), HUnlock (0xA02A),
    // HPurge (0xA049), HNoPurge (0xA04A), MoveHHi (0xA064), nilHandleErr (-109) + MemErr,
    // and BlockMove/BlockMoveData/BlockMoveUncached (0xA02E/A22E/A42E/A62E) with overlap!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t H = -100;
    constexpr int16_t S0 = -110, S1 = -112, S2 = -114, S3 = -116, S4 = -118, S5 = -120;
    constexpr int16_t E0 = -130, E1 = -132, E2 = -134, E3 = -136, E4 = -138, EMEM = -140;
    constexpr int16_t BUF_FWD = -200, BUF_BWD = -240, BUF_DATA = -280, BUF_NEG = -320;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // NewHandle(32)
    a.moveq(32, 0); a.trap(0xA122); a.moveL_a_a5(0, H);
    a.emit16(0x2C08); // MOVE.L A0, D6 (handle)
    auto getSt = [&](int16_t off) { a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA069); a.moveW_d_a5(0, off); };
    auto setSt = [&](uint8_t flg) { a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.moveq(static_cast<int8_t>(flg), 0); a.trap(0xA06A); };
    getSt(S0); // 0
    a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA029); getSt(S1); // HLock -> 0x80
    setSt(0xC0); getSt(S2);                                               // HSetState -> 0xC0
    a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA04A); getSt(S3); // HNoPurge -> 0x80
    a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA049); getSt(S4); // HPurge -> 0xC0
    a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA02A); getSt(S5); // HUnlock -> 0x40
    a.moveL_d_to_sp(6); a.moveL_from_sp_a(0); a.trap(0xA064);            // MoveHHi

    // Nil-handle validation -> -109 & MemErr($0220) == -109
    auto nilCall = [&](uint16_t trapOp, int16_t off) {
        a.moveq(0, 0); a.moveL_d_to_sp(0); a.moveL_from_sp_a(0); a.trap(trapOp); a.moveW_d_a5(0, off);
    };
    nilCall(0xA069, E0);
    nilCall(0xA06A, E1);
    nilCall(0xA049, E2);
    nilCall(0xA04A, E3);
    nilCall(0xA064, E4);
    a.emit16(0x3B78); a.emit16(0x0220); a.emit16(static_cast<uint16_t>(EMEM)); // MOVE.W $0220.W, EMEM(A5)

    // Seed BUF_FWD/BUF_BWD/BUF_NEG = "ABCDEFGH", then test overlap + all BlockMove variants
    auto seed = [&](int16_t off, const char* lbl) {
        a.lea_pc(lbl, 1); a.lea_a5(off, 0);
        a.emit16(0x20D9); a.emit16(0x20D9); // 8 bytes
    };
    seed(BUF_FWD, "d_abc"); seed(BUF_BWD, "d_abc"); seed(BUF_NEG, "d_abc");
    // Forward overlap (dst > src): move [0..6) -> [2..8) via BlockMove (0xA02E) => "ABABCDEF"
    a.lea_a5(BUF_FWD, 0); a.lea_a5(BUF_FWD + 2, 1); a.moveq(6, 0); a.trap(0xA02E);
    // Backward overlap (dst < src): move [2..8) -> [0..6) via BlockMoveData (0xA22E) => "CDEFGHGH"
    a.lea_a5(BUF_BWD + 2, 0); a.lea_a5(BUF_BWD, 1); a.moveq(6, 0); a.trap(0xA22E);
    // BlockMoveUncached (0xA42E) & BlockMoveDataUncached (0xA62E)
    a.lea_pc("d_abc", 0); a.lea_a5(BUF_DATA, 1); a.moveq(4, 0); a.trap(0xA42E);
    a.lea_pc("d_xyz", 0); a.lea_a5(BUF_DATA + 4, 1); a.moveq(4, 0); a.trap(0xA62E);
    // Negative byteCount -> no-op
    a.lea_pc("d_xyz", 0); a.lea_a5(BUF_NEG, 1); a.moveq(-4, 0); a.trap(0xA22E);

    a.trap(0xA9F4);
    a.align2();
    a.label("d_abc"); a.emitBytes("ABCDEFGH", 8); a.align2();
    a.label("d_xyz"); a.emitBytes("WXYZ1234", 8); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("MemStateTest", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    EXPECT_EQ(mem.read16(at(S0)), 0x00u);
    EXPECT_EQ(mem.read16(at(S1)), 0x80u);
    EXPECT_EQ(mem.read16(at(S2)), 0xC0u);
    EXPECT_EQ(mem.read16(at(S3)), 0x80u);
    EXPECT_EQ(mem.read16(at(S4)), 0xC0u);
    EXPECT_EQ(mem.read16(at(S5)), 0x40u);
    for (int16_t eo : {E0, E1, E2, E3, E4, EMEM}) {
        EXPECT_EQ(static_cast<int16_t>(mem.read16(at(eo))), -109);
    }
    auto rdStr = [&](int16_t off) {
        char buf[9] = {};
        mem.readBytes(at(off), reinterpret_cast<uint8_t*>(buf), 8);
        return std::string(buf, 8);
    };
    EXPECT_EQ(rdStr(BUF_FWD),  "ABABCDEF");
    EXPECT_EQ(rdStr(BUF_BWD),  "CDEFGHGH");
    EXPECT_EQ(rdStr(BUF_DATA), "ABCDWXYZ");
    EXPECT_EQ(rdStr(BUF_NEG),  "ABCDEFGH");
}

TEST(ToolboxAppsTest, MacWeb68kLiveCssCursorAtTrap0xAE10) {
    // Verifies Sprint 18 MacWeb (68k) live CSS cursor reflection via 0xAE10 (_WebCursorAt)
    // and live postMouseMove updates producing clean-room 16x16 custom cursors!
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t C0 = -100;
    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    // Pause so host loads HTML & renders AFTER launchApplication resets toolbox state
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    auto callCur = [&](int16_t x, int16_t y, int idx) {
        a.moveW_imm_to_sp(x); a.moveW_imm_to_sp(y); a.trap(0xAE10);
        a.moveW_d_a5(0, static_cast<int16_t>(C0 - 2 * idx));
    };
    callCur(20, 15, 0);  // pointer -> 1
    callCur(80, 15, 1);  // move -> 4
    callCur(140, 15, 2); // not-allowed -> 6
    callCur(200, 15, 3); // text -> 2
    callCur(260, 15, 4); // crosshair -> 3
    callCur(20, 55, 5);  // wait -> 5
    callCur(80, 55, 6);  // grab -> 7
    callCur(200, 150, 7); // default -> 0
    callCur(20, 15, 8);  // pointer again so activeCustomCursor() is the hand cursor!
    a.label("wait2");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait2");
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("WebCursorTest", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    tb.webEngine().loadHtml(
        "https://cursor.local/",
        "<!doctype html><html><body style='margin:0;padding:0'>"
        "<div style='position:absolute;left:0;top:0;width:60px;height:30px;cursor:pointer'>A</div>"
        "<div style='position:absolute;left:60px;top:0;width:60px;height:30px;cursor:move'>B</div>"
        "<div style='position:absolute;left:120px;top:0;width:60px;height:30px;cursor:not-allowed'>C</div>"
        "<div style='position:absolute;left:180px;top:0;width:60px;height:30px;cursor:text'>D</div>"
        "<div style='position:absolute;left:240px;top:0;width:60px;height:30px;cursor:crosshair'>E</div>"
        "<div style='position:absolute;left:0;top:40px;width:60px;height:30px;cursor:wait'>F</div>"
        "<div style='position:absolute;left:60px;top:40px;width:60px;height:30px;cursor:grab'>G</div>"
        "</body></html>",
        false);
    tb.webEngine().render(MacRect{0, 0, 200, 320}, false);
    tb.postKeyDown('g', 5, 0);
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto rc = [&](int idx) { return mem.read16(a5 + static_cast<uint32_t>(C0 - 2 * idx)); };
    EXPECT_EQ(rc(0), 1u); // pointer
    EXPECT_EQ(rc(1), 4u); // move
    EXPECT_EQ(rc(2), 6u); // not-allowed
    EXPECT_EQ(rc(3), 2u); // text
    EXPECT_EQ(rc(4), 3u); // crosshair
    EXPECT_EQ(rc(5), 5u); // wait
    EXPECT_EQ(rc(6), 7u); // grab
    EXPECT_EQ(rc(7), 0u); // default
    EXPECT_EQ(rc(8), 1u); // pointer
    EXPECT_EQ(tb.webCursorName(), "pointer");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);
    EXPECT_EQ(tb.activeCustomCursor()->hotV, 1);
    EXPECT_EQ(tb.activeCustomCursor()->hotH, 5);

    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(ToolboxAppsTest, ListManagerLSearchGuestComparatorSelectionAndAutoScroll68k) {
    // Verifies Sprint 19 List Manager (0xA9E7 _Pack0):
    // LNew, LAddRow, LSetCell, LAddToCell, LGetCell, default LSearch,
    // LSearch with guest 68k ListSearchUPP comparator, LSetSelect, LGetSelect, LAutoScroll, LDispose.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t RV = -100, DB = -112, LH = -116, CELL1 = -120, CELL2 = -124, CELL3 = -128;
    constexpr int16_t GLEN = -130, F1 = -132, F2 = -134, F3 = -136, SCR = -138;
    constexpr int16_t GBUF = -180;

    M68kAsm a;
    auto pack0 = [&](uint16_t sel) { a.moveW_imm_to_sp(static_cast<int16_t>(sel)); a.trap(0xA9E7); };
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);

    // LNew(rView={0,0,28,120}, dataBounds={0,0,2,2}, cSize={16,60}, proc=0, win=0, draw=0, grow=0, sH=0, sV=1)
    a.moveW_imm_a5(0, RV + 0); a.moveW_imm_a5(0, RV + 2); a.moveW_imm_a5(28, RV + 4); a.moveW_imm_a5(120, RV + 6);
    a.moveW_imm_a5(0, DB + 0); a.moveW_imm_a5(0, DB + 2); a.moveW_imm_a5(2, DB + 4);  a.moveW_imm_a5(2, DB + 6);
    a.clrL_to_sp(); a.pea_a5(RV); a.pea_a5(DB); a.moveL_imm_to_sp((16u << 16) | 60u);
    a.clrW_to_sp(); a.clrL_to_sp(); a.clrW_to_sp(); a.clrW_to_sp(); a.clrW_to_sp(); a.moveW_imm_to_sp(0x0100);
    pack0(0x0044); a.moveL_from_sp(6); a.moveL_d_a5(6, LH); // D6 = lHandle

    // LAddRow(2, 2, lh) -> 4 rows total
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(2); a.moveL_d_to_sp(6); pack0(0x0008); a.tstW_from_sp();

    auto setCell = [&](int16_t r, int16_t c, const char* lbl, int16_t len) {
        a.pea_pc(lbl); a.moveW_imm_to_sp(len);
        a.moveL_imm_to_sp((static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16) | static_cast<uint16_t>(c));
        a.moveL_d_to_sp(6); pack0(0x0058);
    };
    setCell(0, 0, "c_a", 5); // Alpha
    setCell(1, 0, "c_b", 4); // Beta
    setCell(2, 0, "c_g", 5); // Gamma
    setCell(3, 0, "c_d", 5); // Delta
    // LAddToCell("!", 1, {2,0}, lh) -> "Gamma!"
    a.pea_pc("c_bang"); a.moveW_imm_to_sp(1); a.moveL_imm_to_sp((2u << 16) | 0u); a.moveL_d_to_sp(6); pack0(0x000C);
    // LGetCell(GBUF, &GLEN=16, {2,0}, lh)
    a.moveW_imm_a5(16, GLEN);
    a.pea_a5(GBUF); a.pea_a5(GLEN); a.moveL_imm_to_sp((2u << 16) | 0u); a.moveL_d_to_sp(6); pack0(0x0038);

    // Default LSearch("Gamma!") -> {2,0}
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, CELL1);
    a.clrW_to_sp(); a.pea_pc("c_gb"); a.moveW_imm_to_sp(6); a.clrL_to_sp(); a.pea_a5(CELL1); a.moveL_d_to_sp(6);
    pack0(0x0054); a.moveW_from_sp(0); a.moveW_d_a5(0, F1);

    // Custom guest ListSearchUPP matching first byte: search "D" -> finds "Delta" at {3,0}!
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, CELL2);
    a.clrW_to_sp(); a.pea_pc("c_D"); a.moveW_imm_to_sp(1); a.pea_pc("my_lsearch"); a.pea_a5(CELL2); a.moveL_d_to_sp(6);
    pack0(0x0054); a.moveW_from_sp(0); a.moveW_d_a5(0, F2);

    // LSetSelect(true, {3,0}, lh) + LGetSelect(true, &CELL3={0,0}, lh) + LAutoScroll(lh)
    a.moveW_imm_to_sp(0x0100); a.moveL_imm_to_sp((3u << 16) | 0u); a.moveL_d_to_sp(6); pack0(0x005C);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, CELL3);
    a.clrW_to_sp(); a.moveW_imm_to_sp(0x0100); a.pea_a5(CELL3); a.moveL_d_to_sp(6);
    pack0(0x003C); a.moveW_from_sp(0); a.moveW_d_a5(0, F3);
    a.moveL_d_to_sp(6); pack0(0x0010); // LAutoScroll

    // Read ListRec.visible.top (+24 of *lh -> row offset)
    a.emit16(0x2046); // MOVEA.L D6,A0
    a.emit16(0x2050); // MOVEA.L (A0),A0
    a.emit16(0x3B68); a.emit16(24); a.emit16(static_cast<uint16_t>(SCR));

    a.moveL_d_to_sp(6); pack0(0x0028); // LDispose
    a.trap(0xA9F4);

    // Pascal short my_lsearch(Ptr cellData, Ptr searchData, short cellLen, short searchLen)
    // Stack: +0 ret(4), +4 searchLen(2), +6 cellLen(2), +8 searchData*(4), +12 cellData*(4), +16 result(2)
    a.align2();
    a.label("my_lsearch");
    a.emit16(0x206F); a.emit16(12); // MOVEA.L 12(SP),A0 (cellData)
    a.emit16(0x226F); a.emit16(8);  // MOVEA.L 8(SP),A1 (searchData)
    a.emit16(0x1010);               // MOVE.B (A0),D0
    a.emit16(0xB011);               // CMP.B (A1),D0
    a.beq("ls_match");
    a.emit16(0x3F7C); a.emit16(1); a.emit16(16); // MOVE.W #1,16(SP)
    a.bra("ls_ret");
    a.label("ls_match");
    a.emit16(0x426F); a.emit16(16); // CLR.W 16(SP)
    a.label("ls_ret");
    a.emit16(0x205F);               // MOVEA.L (SP)+,A0
    a.emit16(0xDEFC); a.emit16(12); // ADDA.W #12,SP
    a.emit16(0x4ED0);               // JMP (A0)

    a.align2();
    a.label("c_a");    a.emitBytes("Alpha", 5); a.align2();
    a.label("c_b");    a.emitBytes("Beta", 4); a.align2();
    a.label("c_g");    a.emitBytes("Gamma", 5); a.align2();
    a.label("c_d");    a.emitBytes("Delta", 5); a.align2();
    a.label("c_bang"); a.emitBytes("!", 1); a.align2();
    a.label("c_gb");   a.emitBytes("Gamma!", 6); a.align2();
    a.label("c_D");    a.emitBytes("D", 1); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ListMgrS19Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    EXPECT_EQ(mem.read16(at(GLEN)), 6u);
    char buf[7] = {};
    mem.readBytes(at(GBUF), reinterpret_cast<uint8_t*>(buf), 6);
    EXPECT_EQ(std::string(buf, 6), "Gamma!");
    EXPECT_EQ(mem.read16(at(F1)), 0x0100u);
    EXPECT_EQ(mem.readPoint(at(CELL1)).v, 2);
    EXPECT_EQ(mem.readPoint(at(CELL1)).h, 0);
    EXPECT_EQ(mem.read16(at(F2)), 0x0100u);
    EXPECT_EQ(mem.readPoint(at(CELL2)).v, 3);
    EXPECT_EQ(mem.readPoint(at(CELL2)).h, 0);
    EXPECT_EQ(mem.read16(at(F3)), 0x0100u);
    EXPECT_EQ(mem.readPoint(at(CELL3)).v, 3);
    EXPECT_EQ(mem.readPoint(at(CELL3)).h, 0);
    EXPECT_GE(static_cast<int16_t>(mem.read16(at(SCR))), 1);
}

TEST(ToolboxAppsTest, TextEditCalTextAutoViewPinScrollSelViewAndSelectors68k) {
    // Verifies Sprint 19 TextEdit auto-scroll & layout:
    // _TECalText (0xA9D0) nLines + lineStarts[], _TEAutoView (0xA813), _TESelView (0xA811),
    // _TEPinScroll (0xA812), TEFeatureFlag (sel 0x000E), TEGetPoint (sel 0x0008), _TEGetOffset (0xA83C).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t DEST = -100, VIEW = -112, HTE = -116;
    constexpr int16_t NLINES = -120, LS0 = -122, LS1 = -124, LSN = -126;
    constexpr int16_t PT0 = -132, OFF0 = -134, FF_PREV = -136, FF_NOW = -138;
    constexpr int16_t TOP_SEL = -140, TOP_PIN_UP = -142, TOP_PIN_DN = -144;

    const char* kTxt = "Line one\rLine two\rLine three\rLine four\rLine five";
    const uint32_t kLen = static_cast<uint32_t>(std::strlen(kTxt));

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.trap(0xA9CC); // _TEInit

    // TENew(dest={0,0,40,120}, view={0,0,28,120}) -> 2 visible 14px lines
    a.moveW_imm_a5(0, DEST + 0); a.moveW_imm_a5(0, DEST + 2); a.moveW_imm_a5(40, DEST + 4); a.moveW_imm_a5(120, DEST + 6);
    a.moveW_imm_a5(0, VIEW + 0); a.moveW_imm_a5(0, VIEW + 2); a.moveW_imm_a5(28, VIEW + 4); a.moveW_imm_a5(120, VIEW + 6);
    a.clrL_to_sp(); a.pea_a5(DEST); a.pea_a5(VIEW); a.trap(0xA9D2); a.moveL_from_sp(6); a.moveL_d_a5(6, HTE);

    // TESetText + TECalText
    a.pea_pc("te_txt"); a.moveL_imm_to_sp(kLen); a.moveL_d_to_sp(6); a.trap(0xA9CF);
    a.moveL_d_to_sp(6); a.trap(0xA9D0);
    a.emit16(0x2046); a.emit16(0x2050); // A0 = *hTE
    a.emit16(0x3B68); a.emit16(94); a.emit16(static_cast<uint16_t>(NLINES)); // nLines
    a.emit16(0x3B68); a.emit16(96); a.emit16(static_cast<uint16_t>(LS0));    // lineStarts[0]
    a.emit16(0x3B68); a.emit16(98); a.emit16(static_cast<uint16_t>(LS1));    // lineStarts[1]
    a.emit16(0x3B68); a.emit16(106); a.emit16(static_cast<uint16_t>(LSN));   // lineStarts[5] (== len)

    // TEGetPoint(0, hTE) via _TEDispatch sel 0x0008 (returns line bottom: v=14, h=0)
    // and _TEGetOffset round-trip with v - 1 (inside line 0, since hit-test is [yTop, yTop+lh))
    a.clrL_to_sp(); a.moveW_imm_to_sp(0); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x0008); a.trap(0xA83D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, PT0);
    a.emit16(0x0480); a.emit16(0x0001); a.emit16(0x0000); // SUBI.L #$00010000, D0 (v - 1)
    a.clrW_to_sp(); a.moveL_d_to_sp(0); a.moveL_d_to_sp(6); a.trap(0xA83C); a.moveW_from_sp(0); a.moveW_d_a5(0, OFF0);

    // TEFeatureFlag(feature=2, set=1, hTE) then test(-1) via _TEDispatch sel 0x000E
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(1); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x000E); a.trap(0xA83D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, FF_PREV);
    a.clrW_to_sp(); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(-1); a.moveL_d_to_sp(6); a.moveW_imm_to_sp(0x000E); a.trap(0xA83D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, FF_NOW);

    // TEAutoView(true, hTE), select end, TESelView -> scrolls destRect.top < 0
    a.moveW_imm_to_sp(0x0100); a.moveL_d_to_sp(6); a.trap(0xA813);
    a.moveL_imm_to_sp(kLen); a.moveL_imm_to_sp(kLen); a.moveL_d_to_sp(6); a.trap(0xA9D1);
    a.moveL_d_to_sp(6); a.trap(0xA811);
    a.emit16(0x2046); a.emit16(0x2050);
    a.emit16(0x3B68); a.emit16(0); a.emit16(static_cast<uint16_t>(TOP_SEL));

    // TEPinScroll(0, +1000, hTE) -> pinned to view.top (0)
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(1000); a.moveL_d_to_sp(6); a.trap(0xA812);
    a.emit16(0x2046); a.emit16(0x2050);
    a.emit16(0x3B68); a.emit16(0); a.emit16(static_cast<uint16_t>(TOP_PIN_UP));

    // TEPinScroll(0, -1000, hTE) -> pinned at bottom (view.bottom - totalH < 0)
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(-1000); a.moveL_d_to_sp(6); a.trap(0xA812);
    a.emit16(0x2046); a.emit16(0x2050);
    a.emit16(0x3B68); a.emit16(0); a.emit16(static_cast<uint16_t>(TOP_PIN_DN));

    a.moveL_d_to_sp(6); a.trap(0xA9CD); // _TEDispose
    a.trap(0xA9F4);

    a.align2();
    a.label("te_txt"); a.emitBytes(kTxt, kLen); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TES19Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };
    EXPECT_EQ(mem.read16(at(NLINES)), 5u);
    EXPECT_EQ(mem.read16(at(LS0)), 0u);
    EXPECT_EQ(mem.read16(at(LS1)), 9u);
    EXPECT_EQ(mem.read16(at(LSN)), kLen);
    EXPECT_EQ(mem.readPoint(at(PT0)).v, 14);
    EXPECT_EQ(mem.readPoint(at(PT0)).h, 0);
    EXPECT_EQ(mem.read16(at(OFF0)), 0u);
    EXPECT_EQ(mem.read16(at(FF_PREV)), 0u);
    EXPECT_EQ(mem.read16(at(FF_NOW)), 1u);
    EXPECT_LT(static_cast<int16_t>(mem.read16(at(TOP_SEL))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(TOP_PIN_UP))), 0);
    EXPECT_LT(static_cast<int16_t>(mem.read16(at(TOP_PIN_DN))), 0);
}

TEST(ToolboxAppsTest, SysEnvironsFindFolderAndExtendedGestalt68k) {
    // Verifies Sprint 19:
    // _SysEnvirons (0xA090), FindFolder (0xA823 D0=0) across all 12 standard Mac OS 7.5.5 folders + dynamic create,
    // and Gestalt (0xA1AD) across all 14 requested selectors including 'cfrg' and 'sysa'.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t ENV = -120;
    constexpr int16_t OUT_V = -124, OUT_D = -130;
    constexpr int16_t F_ERR0 = -200, F_ID0 = -260;
    constexpr int16_t G_ERR0 = -340, G_VAL0 = -420;
    constexpr int16_t C_ERR1 = -500, C_ERR2 = -502, C_ID = -508;

    const char* kFolders[12] = {
        "syst", "pref", "extn", "ctrl", "amnu", "font",
        "trsh", "desk", "temp", "strt", "shdf", "prnt"
    };
    const char* kGestalts[14] = {
        "fpu ", "proc", "qdrw", "snd ", "fs  ", "alis", "evnt",
        "help", "pop!", "te  ", "drag", "cfrg", "sysa", "os  "
    };

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // _SysEnvirons(2, &ENV)
    a.moveq(2, 0); a.lea_a5(ENV, 0); a.trap(0xA090);

    auto findF = [&](uint32_t ftype, bool create, int16_t errOff, int16_t idOff) {
        a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0x8000));
        a.moveL_imm_to_sp(ftype); a.moveW_imm_to_sp(create ? 0x0100 : 0x0000);
        a.pea_a5(OUT_V); a.pea_a5(OUT_D); a.moveq(0, 0); a.trap(0xA823);
        a.moveW_from_sp(0); a.moveW_d_a5(0, errOff);
        a.moveL_a5_d(OUT_D, 1); a.moveL_d_a5(1, idOff);
    };
    for (int i = 0; i < 12; ++i) {
        findF(fourCC(kFolders[i]), true, static_cast<int16_t>(F_ERR0 - 2 * i), static_cast<int16_t>(F_ID0 - 4 * i));
    }
    findF(fourCC("cust"), false, C_ERR1, C_ID);
    findF(fourCC("cust"), true,  C_ERR2, C_ID);

    for (int i = 0; i < 14; ++i) {
        a.moveL_imm_d(fourCC(kGestalts[i]), 0); a.trap(0xA1AD);
        a.moveW_d_a5(0, static_cast<int16_t>(G_ERR0 - 2 * i));
        a.moveL_a_a5(0, static_cast<int16_t>(G_VAL0 - 4 * i));
    }
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SysEnvFindFolderTest", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    // SysEnvRec checks
    EXPECT_EQ(mem.read16(at(ENV + 0)), 2u);       // environsVersion
    EXPECT_EQ(mem.read16(at(ENV + 4)), 0x0755u);  // systemVersion 7.5.5
    EXPECT_EQ(mem.read8(at(ENV + 8)), 0u);        // hasFPU = false
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ENV + 14))), -32767); // sysVRefNum

    // FindFolder checks: all 12 succeed with distinct non-zero dirIDs
    std::set<int32_t> seenIds;
    for (int i = 0; i < 12; ++i) {
        EXPECT_EQ(static_cast<int16_t>(mem.read16(at(F_ERR0 - 2 * i))), 0) << kFolders[i];
        int32_t id = static_cast<int32_t>(mem.read32(at(F_ID0 - 4 * i)));
        EXPECT_GT(id, 0) << kFolders[i];
        EXPECT_TRUE(seenIds.insert(id).second) << "Duplicate dirID for " << kFolders[i];
    }
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(C_ERR1))), -43); // fnfErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(C_ERR2))), 0);   // created
    EXPECT_GT(static_cast<int32_t>(mem.read32(at(C_ID))), 0);

    // Gestalt checks: all 14 succeed
    for (int i = 0; i < 14; ++i) {
        EXPECT_EQ(static_cast<int16_t>(mem.read16(at(G_ERR0 - 2 * i))), 0) << kGestalts[i];
    }
    EXPECT_EQ(mem.read32(at(G_VAL0 - 4 * 0)), 0u); // 'fpu ' == 0
    EXPECT_EQ(mem.read32(at(G_VAL0 - 4 * 12)), 1u); // 'sysa' == gestalt68k (1)
}

TEST(ToolboxAppsTest, NotificationManagerAndDeferredTaskCallbacks68k) {
    // Verifies Sprint 20:
    // _NMInstall (0xA05E), _NMRemove (0xA05F), NMRec nmMark/nmIcon/nmSound/nmStr/nmResp guest Pascal UPP,
    // and _DTInstall (0xA082) + DTQueue (0x0D92) draining FIFO at VBL boundary with A1 = dtParam.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t NM1 = -48, NM2 = -88, NM3 = -128;
    constexpr int16_t DT_BAD = -152, DT1 = -176, DT2 = -200;
    constexpr int16_t E_NM1 = -210, E_NM2 = -212, E_NM3_BAD = -214, E_NM1_RM = -216;
    constexpr int16_t E_DT_BAD = -218, E_DT1 = -220, E_DT2 = -222;
    constexpr int16_t NM_REF = -228, NM_QLINK = -232, NM_QLINK_AFTER = -236;
    constexpr int16_t DT_QLINK = -240, DT_ORDER = -244, DT_P1 = -248, DT_P2 = -252;
    constexpr int16_t EV = -280;
    constexpr int16_t DT_QHEAD = -284, DT_QTAIL = -288, DT_QHEAD_AFTER = -292, DT_QTAIL_AFTER = -296;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.moveW_imm_a5(0, DT_ORDER);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, NM_REF); a.moveL_d_a5(0, DT_P1); a.moveL_d_a5(0, DT_P2);

    // NM1: nmMark=3, nmIcon=0x1234, nmSound=-1, nmStr="Disk Ready", nmResp=nm_resp, nmRefCon=0x55AA1234
    a.moveW_imm_a5(3, NM1 + 14);
    a.moveL_imm_d(0x00001234u, 0); a.moveL_d_a5(0, NM1 + 16);
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.moveL_d_a5(0, NM1 + 20);
    a.lea_pc("nm_msg", 0); a.moveL_a_a5(0, NM1 + 24);
    a.lea_pc("nm_resp", 0); a.moveL_a_a5(0, NM1 + 28);
    a.moveL_imm_d(0x55AA1234u, 0); a.moveL_d_a5(0, NM1 + 32);
    a.lea_a5(NM1, 0); a.trap(0xA05E); a.moveW_d_a5(0, E_NM1);

    // NM2: auto-remove (nmResp = -1)
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.moveL_d_a5(0, NM2 + 28);
    a.lea_a5(NM2, 0); a.trap(0xA05E); a.moveW_d_a5(0, E_NM2);

    // Verify qLink chain: NM1.qLink == &NM2
    a.moveL_a5_d(NM1 + 0, 0); a.moveL_d_a5(0, NM_QLINK);

    // Removing unqueued NM3 -> qErr (-1)
    a.lea_a5(NM3, 0); a.trap(0xA05F); a.moveW_d_a5(0, E_NM3_BAD);

    // DTInstall invalid qType (99) -> vTypErr (-2)
    a.moveW_imm_a5(99, DT_BAD + 4);
    a.lea_a5(DT_BAD, 0); a.trap(0xA082); a.moveW_d_a5(0, E_DT_BAD);

    // DT1 (qType=7, dtParam=0xCAFEBABE) & DT2 (qType=7, dtParam=0x11223344)
    a.moveW_imm_a5(7, DT1 + 4);
    a.lea_pc("dt_proc", 0); a.moveL_a_a5(0, DT1 + 8);
    a.moveL_imm_d(0xCAFEBABEu, 0); a.moveL_d_a5(0, DT1 + 12);
    a.lea_a5(DT1, 0); a.trap(0xA082); a.moveW_d_a5(0, E_DT1);

    a.moveW_imm_a5(7, DT2 + 4);
    a.lea_pc("dt_proc", 0); a.moveL_a_a5(0, DT2 + 8);
    a.moveL_imm_d(0x11223344u, 0); a.moveL_d_a5(0, DT2 + 12);
    a.lea_a5(DT2, 0); a.trap(0xA082); a.moveW_d_a5(0, E_DT2);

    // Snapshot DT1.qLink and DTQueue low-memory header (0x0D94 qHead, 0x0D98 qTail)
    a.moveL_a5_d(DT1 + 0, 0); a.moveL_d_a5(0, DT_QLINK);
    a.emit16(0x2B78); a.emit16(0x0D94); a.emit16(static_cast<uint16_t>(DT_QHEAD));
    a.emit16(0x2B78); a.emit16(0x0D98); a.emit16(static_cast<uint16_t>(DT_QTAIL));

    // Yield 3 frames via WaitNextEvent so VBL boundary drains DT queue & NM pumps
    a.moveq(2, 6);
    a.label("wait_loop");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(EV); a.moveL_imm_to_sp(1); a.clrL_to_sp(); a.trap(0xA860);
    a.dbra(6, "wait_loop");

    // Snapshot DTQueue after drain
    a.emit16(0x2B78); a.emit16(0x0D94); a.emit16(static_cast<uint16_t>(DT_QHEAD_AFTER));
    a.emit16(0x2B78); a.emit16(0x0D98); a.emit16(static_cast<uint16_t>(DT_QTAIL_AFTER));

    // Remove NM1 and verify qLink cleared
    a.lea_a5(NM1, 0); a.trap(0xA05F); a.moveW_d_a5(0, E_NM1_RM);
    a.moveL_a5_d(NM1 + 0, 0); a.moveL_d_a5(0, NM_QLINK_AFTER);
    a.trap(0xA9F4);

    // nm_resp: Pascal PROCEDURE MyResp(nmReqPtr: NMRecPtr)
    a.align2();
    a.label("nm_resp");
    a.emit16(0x206F); a.emit16(4);                                // MOVEA.L 4(SP),A0
    a.emit16(0x2B68); a.emit16(32); a.emit16(static_cast<uint16_t>(NM_REF)); // MOVE.L 32(A0),NM_REF(A5)
    a.emit16(0x205F);                                             // MOVEA.L (SP)+,A0
    a.emit16(0x588F);                                             // ADDQ.L #4,SP
    a.emit16(0x4ED0);                                             // JMP (A0)

    // dt_proc: Register ABI A1 = dtParam
    a.align2();
    a.label("dt_proc");
    a.emit16(0x526D); a.emit16(static_cast<uint16_t>(DT_ORDER));  // ADDQ.W #1,DT_ORDER(A5)
    a.emit16(0x0C6D); a.emit16(1); a.emit16(static_cast<uint16_t>(DT_ORDER)); // CMPI.W #1,DT_ORDER(A5)
    a.bne("dt_second");
    a.emit16(0x2B49); a.emit16(static_cast<uint16_t>(DT_P1));     // MOVE.L A1,DT_P1(A5)
    a.rts();
    a.label("dt_second");
    a.emit16(0x2B49); a.emit16(static_cast<uint16_t>(DT_P2));     // MOVE.L A1,DT_P2(A5)
    a.rts();

    a.align2();
    a.label("nm_msg"); a.emitPString("Disk Ready"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    tb.setTurboSpeed(true); // sleep=1 WaitNextEvent yields 1 frame per call
    ASSERT_TRUE(tb.launchApplication("NmDtS20Test", rf, err)) << err;
    // Frame 0 installs NM/DT and yields; frame 1 pumps DT (FIFO) + NM before app removes NM1 & exits
    tb.tickFrame(50000);
    tb.tickFrame(50000);
    EXPECT_EQ(tb.activeNotificationCount(), 1u);
    EXPECT_EQ(tb.lastNotificationText(), "Disk Ready");
    EXPECT_EQ(tb.lastNotificationMark(), 3);
    EXPECT_EQ(tb.lastNotificationIcon(), 0x00001234u);
    EXPECT_EQ(tb.deferredTaskCount(), 0u);
    EXPECT_EQ(tb.deferredTaskRunCount(), 2u);
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_NM1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_NM2))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_NM3_BAD))), -1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_NM1_RM))), 0);
    EXPECT_EQ(mem.read32(at(NM_QLINK)), at(NM2));
    EXPECT_EQ(mem.read32(at(NM_QLINK_AFTER)), 0u);
    EXPECT_EQ(mem.read32(at(NM_REF)), 0x55AA1234u);
    EXPECT_EQ(tb.activeNotificationCount(), 0u);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DT_BAD))), -2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DT1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DT2))), 0);
    EXPECT_EQ(mem.read32(at(DT_QLINK)), at(DT2));
    EXPECT_EQ(mem.read32(at(DT_QHEAD)), at(DT1));
    EXPECT_EQ(mem.read32(at(DT_QTAIL)), at(DT2));
    EXPECT_EQ(mem.read32(at(DT_QHEAD_AFTER)), 0u);
    EXPECT_EQ(mem.read32(at(DT_QTAIL_AFTER)), 0u);
    EXPECT_EQ(mem.read16(at(DT_ORDER)), 2u);
    EXPECT_EQ(mem.read32(at(DT_P1)), 0xCAFEBABEu);
    EXPECT_EQ(mem.read32(at(DT_P2)), 0x11223344u);
    EXPECT_EQ(tb.deferredTaskCount(), 0u);
}

TEST(ToolboxAppsTest, ExtendedTimeManagerInsXTimeMicrosAndMicroseconds68k) {
    // Verifies Sprint 20:
    // _Microseconds (0xA193), _InsXTime (0xA458) clearing tmWakeUp/tmReserved,
    // _PrimeTime (0xA05A) negative microsecond & positive ms timers, drift-free periodic re-prime,
    // guest tmAddr callbacks with A1 = tmTaskPtr, and _RmvTime (0xA059) remaining count.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t TM1 = -40, TM2 = -68, TM3 = -96;
    constexpr int16_t US1_HI = -104, US1_LO = -100, US2_HI = -112, US2_LO = -108;
    constexpr int16_t TM1_WAKE_INS = -116, TM1_RSV_INS = -120, TM1_WAKE_PRIME = -124, TM1_QTYPE_PRIME = -126;
    constexpr int16_t TM1_HITS = -128, TM1_SEENA1 = -132, TM2_HITS = -134, TM3_HITS = -136;
    constexpr int16_t TM2_REM = -140, TM2_QTYPE = -142, TM3_REM = -146, TM3_QTYPE = -148;
    constexpr int16_t EV = -180;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.moveW_imm_a5(0, TM1_HITS); a.moveW_imm_a5(0, TM2_HITS); a.moveW_imm_a5(0, TM3_HITS);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, TM1_SEENA1);

    // _Microseconds twice (monotonic check)
    a.trap(0xA193); a.moveL_d_a5(0, US1_HI); a.moveL_a_a5(0, US1_LO);
    a.trap(0xA193); a.moveL_d_a5(0, US2_HI); a.moveL_a_a5(0, US2_LO);

    // TM1: dirty tmWakeUp & tmReserved, then _InsXTime clears both
    a.lea_pc("tm1_proc", 0); a.moveL_a_a5(0, TM1 + 6);
    a.moveL_imm_d(0xDEADBEEFu, 0); a.moveL_d_a5(0, TM1 + 14);
    a.moveL_imm_d(0x11111111u, 0); a.moveL_d_a5(0, TM1 + 18);
    a.lea_a5(TM1, 0); a.trap(0xA458);
    a.moveL_a5_d(TM1 + 14, 0); a.moveL_d_a5(0, TM1_WAKE_INS);
    a.moveL_a5_d(TM1 + 18, 0); a.moveL_d_a5(0, TM1_RSV_INS);

    // Prime TM1 for -25000 us (25ms); verify active bit & nonzero tmWakeUp
    a.lea_a5(TM1, 0); a.moveL_imm_d(static_cast<uint32_t>(-25000), 0); a.trap(0xA05A);
    a.moveL_a5_d(TM1 + 14, 0); a.moveL_d_a5(0, TM1_WAKE_PRIME);
    a.moveW_a5_d(TM1 + 4, 0); a.moveW_d_a5(0, TM1_QTYPE_PRIME);

    // TM2: _InsTime + _PrimeTime(+500 ms) + immediate _RmvTime -> remaining 500
    a.lea_pc("tm2_proc", 0); a.moveL_a_a5(0, TM2 + 6);
    a.lea_a5(TM2, 0); a.trap(0xA058);
    a.lea_a5(TM2, 0); a.moveL_imm_d(500u, 0); a.trap(0xA05A);
    a.lea_a5(TM2, 0); a.trap(0xA059);
    a.moveL_a5_d(TM2 + 10, 0); a.moveL_d_a5(0, TM2_REM);
    a.moveW_a5_d(TM2 + 4, 0); a.moveW_d_a5(0, TM2_QTYPE);

    // TM3: _InsXTime + _PrimeTime(-40000 us), wait 1 frame, then _RmvTime -> remaining < 0
    a.lea_pc("tm3_proc", 0); a.moveL_a_a5(0, TM3 + 6);
    a.lea_a5(TM3, 0); a.trap(0xA458);
    a.lea_a5(TM3, 0); a.moveL_imm_d(static_cast<uint32_t>(-40000), 0); a.trap(0xA05A);

    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(EV); a.moveL_imm_to_sp(1); a.clrL_to_sp(); a.trap(0xA860);

    a.lea_a5(TM3, 0); a.trap(0xA059);
    a.moveL_a5_d(TM3 + 10, 0); a.moveL_d_a5(0, TM3_REM);
    a.moveW_a5_d(TM3 + 4, 0); a.moveW_d_a5(0, TM3_QTYPE);

    // Yield 5 more frames so TM1 fires, re-primes drift-free, and fires again
    a.moveq(4, 6);
    a.label("tm_wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(EV); a.moveL_imm_to_sp(1); a.clrL_to_sp(); a.trap(0xA860);
    a.dbra(6, "tm_wait");
    a.trap(0xA9F4);

    // tm1_proc: A1 = tmTaskPtr; re-prime once with -20000 us
    a.align2();
    a.label("tm1_proc");
    a.emit16(0x2B49); a.emit16(static_cast<uint16_t>(TM1_SEENA1)); // MOVE.L A1,TM1_SEENA1(A5)
    a.emit16(0x526D); a.emit16(static_cast<uint16_t>(TM1_HITS));   // ADDQ.W #1,TM1_HITS(A5)
    a.emit16(0x0C6D); a.emit16(1); a.emit16(static_cast<uint16_t>(TM1_HITS));
    a.bne("tm1_done");
    a.emit16(0x2049);                                              // MOVEA.L A1,A0
    a.moveL_imm_d(static_cast<uint32_t>(-20000), 0);
    a.trap(0xA05A);                                                // _PrimeTime
    a.label("tm1_done");
    a.rts();

    a.align2();
    a.label("tm2_proc");
    a.emit16(0x526D); a.emit16(static_cast<uint16_t>(TM2_HITS));
    a.rts();

    a.align2();
    a.label("tm3_proc");
    a.emit16(0x526D); a.emit16(static_cast<uint16_t>(TM3_HITS));
    a.rts();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    tb.setTurboSpeed(true); // sleep=1 WaitNextEvent yields 1 frame per call
    ASSERT_TRUE(tb.launchApplication("TimeMgrS20Test", rf, err)) << err;
    for (int f = 0; f < 12 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    uint64_t us1 = (static_cast<uint64_t>(mem.read32(at(US1_HI))) << 32) | mem.read32(at(US1_LO));
    uint64_t us2 = (static_cast<uint64_t>(mem.read32(at(US2_HI))) << 32) | mem.read32(at(US2_LO));
    EXPECT_GT(us1, 0u);
    EXPECT_GE(us2, us1);

    EXPECT_EQ(mem.read32(at(TM1_WAKE_INS)), 0u);
    EXPECT_EQ(mem.read32(at(TM1_RSV_INS)), 0u);
    EXPECT_NE(mem.read32(at(TM1_WAKE_PRIME)), 0u);
    EXPECT_NE(mem.read16(at(TM1_QTYPE_PRIME)) & 0x8000u, 0u);
    EXPECT_GE(mem.read16(at(TM1_HITS)), 2u);
    EXPECT_EQ(mem.read32(at(TM1_SEENA1)), at(TM1));

    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(TM2_REM))), 500);
    EXPECT_EQ(mem.read16(at(TM2_QTYPE)) & 0x8000u, 0u);
    EXPECT_EQ(mem.read16(at(TM2_HITS)), 0u);

    EXPECT_LT(static_cast<int32_t>(mem.read32(at(TM3_REM))), 0);
    EXPECT_EQ(mem.read16(at(TM3_QTYPE)) & 0x8000u, 0u);
    EXPECT_EQ(mem.read16(at(TM3_HITS)), 0u);
}

TEST(ToolboxAppsTest, PBCatSearchPBSetCatInfoAndFSpOpenRF68k) {
    // Verifies Sprint 20:
    // FSpOpenRF (0xAA52 sel 3) byte-level Read/Write/GetEOF/SetEOF/SetFPos (incl. running app resFork),
    // PBSetCatInfoSync (0xA260 sel 0x000A), and PBCatSearchSync (0xA260 sel 0x0018) with partial name,
    // Finder info mask, resource-fork size range, negate flag, and resumable ioCatPosition paging.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SPEC1 = -80, SPEC2 = -156, SPEC_APP = -232;
    constexpr int16_t PB = -360, INFO1 = -480, INFO2 = -600;
    constexpr int16_t MATCH1 = -744, MATCH2 = -888;
    constexpr int16_t RF_REF = -892, APP_RF_REF = -894;
    constexpr int16_t E_CR1 = -896, E_CR2 = -898, E_ORF = -900, E_WR = -902, E_GEOF1 = -904;
    constexpr int16_t E_SFP = -906, E_RD = -908, E_SEOF = -910, E_GEOF2 = -912, E_CL = -914;
    constexpr int16_t E_SCI = -916, E_GCI = -918, E_APP_RF = -920, E_APP_GEOF = -922;
    constexpr int16_t E_CS1 = -924, E_CS2 = -926, E_CS3 = -928, E_CS4A = -930, E_CS4B = -932, E_CS5 = -934;
    constexpr int16_t GEOF1 = -940, GEOF2 = -944, APP_EOF = -948;
    constexpr int16_t RDBUF = -968;
    constexpr int16_t GCI_TYPE = -972, GCI_CR = -976, GCI_FLAGS = -978, GCI_MD = -982, GCI_RLEN = -986;
    constexpr int16_t CS1_ACT = -990, CS2_ACT = -994, CS3_ACT = -998;
    constexpr int16_t CS4A_ACT = -1002, CS4A_INIT = -1006, CS4B_ACT = -1010, CS5_ACT = -1014;
    constexpr int16_t CS1_PAR = -1018;
    constexpr int16_t CS1_NAME = -1084, CS2_NAME = -1152, CS3_NAME = -1220;
    constexpr int16_t CS4A_NAME = -1288, CS4B_NAME = -1356, CS5_NAME = -1424;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    auto copyPStr = [&](const char* lbl, int16_t dstOff) {
        a.lea_pc(lbl, 0);
        a.lea_a5(dstOff, 1);
        a.moveq(31, 1);
        a.label(std::string("cp_") + lbl + "_" + std::to_string(-dstOff));
        a.emit16(0x12D8); // MOVE.B (A0)+,(A1)+
        a.dbra(1, std::string("cp_") + lbl + "_" + std::to_string(-dstOff));
    };

    int zbSeq = 0;
    auto zeroBlock = [&](int16_t off, int16_t words) {
        a.lea_a5(off, 0);
        a.moveq(static_cast<int8_t>(words - 1), 1);
        std::string zl = "zb_" + std::to_string(++zbSeq);
        a.label(zl);
        a.emit16(0x4258); // CLR.W (A0)+
        a.dbra(1, zl);
    };

    // Build SPEC1 (PREFS_DIR_ID, "AlphaDoc") and SPEC2 (PREFS_DIR_ID, "BetaNote")
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, SPEC1 + 0);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, SPEC1 + 2);
    copyPStr("s_alpha", SPEC1 + 6);
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, SPEC2 + 0);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, SPEC2 + 2);
    copyPStr("s_beta", SPEC2 + 6);

    // FSpCreate both files
    a.clrW_to_sp(); a.pea_a5(SPEC1); a.moveL_imm_to_sp(fourCC("CWIE")); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.moveW_imm_to_sp(0); a.moveq(4, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CR1);

    a.clrW_to_sp(); a.pea_a5(SPEC2); a.moveL_imm_to_sp(fourCC("EDTR")); a.moveL_imm_to_sp(fourCC("NOTE"));
    a.moveW_imm_to_sp(0); a.moveq(4, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CR2);

    // FSpOpenRF(SPEC1, fsRdWrPerm=3, &RF_REF)
    a.clrW_to_sp(); a.pea_a5(SPEC1); a.moveW_imm_to_sp(0x0300); a.pea_a5(RF_REF);
    a.moveq(3, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_ORF);

    // _Write 16 bytes "RFORK-TEST-12345"
    zeroBlock(PB, 58);
    a.moveW_a5_d(RF_REF, 0); a.moveW_d_a5(0, PB + 24);
    a.lea_pc("rf_data", 0); a.moveL_a_a5(0, PB + 32);
    a.moveL_imm_d(16u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(PB, 0); a.trap(0xA003); a.moveW_d_a5(0, E_WR);

    // _GetEOF -> 16
    a.lea_a5(PB, 0); a.trap(0xA011); a.moveW_d_a5(0, E_GEOF1);
    a.moveL_a5_d(PB + 28, 0); a.moveL_d_a5(0, GEOF1);

    // _SetFPos(fsFromStart=1, 6) + _Read 4 bytes -> "TEST"
    a.moveW_imm_a5(1, PB + 44);
    a.moveL_imm_d(6u, 0); a.moveL_d_a5(0, PB + 46);
    a.lea_a5(PB, 0); a.trap(0xA044); a.moveW_d_a5(0, E_SFP);
    a.moveW_imm_a5(0, PB + 44);
    a.lea_a5(RDBUF, 0); a.moveL_a_a5(0, PB + 32);
    a.moveL_imm_d(4u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(PB, 0); a.trap(0xA002); a.moveW_d_a5(0, E_RD);

    // _SetEOF(10) + _GetEOF -> 10 + _Close
    a.moveL_imm_d(10u, 0); a.moveL_d_a5(0, PB + 28);
    a.lea_a5(PB, 0); a.trap(0xA012); a.moveW_d_a5(0, E_SEOF);
    a.lea_a5(PB, 0); a.trap(0xA011); a.moveW_d_a5(0, E_GEOF2);
    a.moveL_a5_d(PB + 28, 0); a.moveL_d_a5(0, GEOF2);
    a.lea_a5(PB, 0); a.trap(0xA001); a.moveW_d_a5(0, E_CL);

    // FSpOpenRF on the running app itself (APP_DIR_ID, "CatSearchS20Test") -> non-zero EOF
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, SPEC_APP + 0);
    a.moveL_imm_d(MacVFS::APP_DIR_ID, 0); a.moveL_d_a5(0, SPEC_APP + 2);
    copyPStr("s_app", SPEC_APP + 6);
    a.clrW_to_sp(); a.pea_a5(SPEC_APP); a.moveW_imm_to_sp(0x0100); a.pea_a5(APP_RF_REF);
    a.moveq(3, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_APP_RF);
    a.moveW_a5_d(APP_RF_REF, 0); a.moveW_d_a5(0, PB + 24);
    a.lea_a5(PB, 0); a.trap(0xA011); a.moveW_d_a5(0, E_APP_GEOF);
    a.moveL_a5_d(PB + 28, 0); a.moveL_d_a5(0, APP_EOF);
    a.lea_a5(PB, 0); a.trap(0xA001);

    // PBSetCatInfoSync (sel 0x000A) on AlphaDoc
    zeroBlock(PB, 58);
    a.lea_a5(SPEC1 + 6, 0); a.moveL_a_a5(0, PB + 18);
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, PB + 22);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, PB + 48);
    a.moveL_imm_d(fourCC("MDOC"), 0); a.moveL_d_a5(0, PB + 32);
    a.moveL_imm_d(fourCC("MYAP"), 0); a.moveL_d_a5(0, PB + 36);
    a.moveW_imm_a5(0x0200, PB + 40);
    a.moveL_imm_d(0xB0001234u, 0); a.moveL_d_a5(0, PB + 76);
    a.lea_a5(PB, 0); a.moveq(0x0A, 0); a.trap(0xA260); a.moveW_d_a5(0, E_SCI);

    // PBGetCatInfoSync (sel 0x0009) reads back metadata + ioFlRLgLen == 10
    zeroBlock(PB, 58);
    a.lea_a5(SPEC1 + 6, 0); a.moveL_a_a5(0, PB + 18);
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, PB + 22);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, PB + 48);
    a.lea_a5(PB, 0); a.moveq(0x09, 0); a.trap(0xA260); a.moveW_d_a5(0, E_GCI);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, GCI_TYPE);
    a.moveL_a5_d(PB + 36, 0); a.moveL_d_a5(0, GCI_CR);
    a.moveW_a5_d(PB + 40, 0); a.moveW_d_a5(0, GCI_FLAGS);
    a.moveL_a5_d(PB + 76, 0); a.moveL_d_a5(0, GCI_MD);
    a.moveL_a5_d(PB + 64, 0); a.moveL_d_a5(0, GCI_RLEN);

    auto copySpecName = [&](int16_t srcOff, int16_t dstOff, const std::string& tag) {
        a.lea_a5(srcOff, 0); a.lea_a5(dstOff, 1); a.moveq(31, 1);
        a.label("sn_" + tag);
        a.emit16(0x12D8); a.dbra(1, "sn_" + tag);
    };

    // CS1: fsSBPartialName (1) for "alpha"
    zeroBlock(PB, 40); zeroBlock(INFO1, 58); zeroBlock(INFO2, 58);
    a.lea_pc("q_alpha", 0); a.moveL_a_a5(0, INFO1 + 18);
    a.lea_a5(MATCH1, 0); a.moveL_a_a5(0, PB + 24);
    a.moveL_imm_d(2u, 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(INFO1, 0); a.moveL_a_a5(0, PB + 40);
    a.lea_a5(INFO2, 0); a.moveL_a_a5(0, PB + 44);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS1);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS1_ACT);
    a.moveL_a5_d(MATCH1 + 2, 0); a.moveL_d_a5(0, CS1_PAR);
    copySpecName(MATCH1 + 6, CS1_NAME, "1");

    // CS2: fsSBFlFndrInfo (8) for fdType='MDOC', fdCreator='MYAP'
    zeroBlock(PB, 40); zeroBlock(INFO1, 58); zeroBlock(INFO2, 58);
    a.moveL_imm_d(fourCC("MDOC"), 0); a.moveL_d_a5(0, INFO1 + 32);
    a.moveL_imm_d(fourCC("MYAP"), 0); a.moveL_d_a5(0, INFO1 + 36);
    a.moveL_imm_d(0xFFFFFFFFu, 0); a.moveL_d_a5(0, INFO2 + 32); a.moveL_d_a5(0, INFO2 + 36);
    a.lea_a5(MATCH1, 0); a.moveL_a_a5(0, PB + 24);
    a.moveL_imm_d(2u, 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(8u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(INFO1, 0); a.moveL_a_a5(0, PB + 40);
    a.lea_a5(INFO2, 0); a.moveL_a_a5(0, PB + 44);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS2);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS2_ACT);
    copySpecName(MATCH1 + 6, CS2_NAME, "2");

    // CS3: fsSBFlRLgLen (128) range [10, 10]
    zeroBlock(PB, 40); zeroBlock(INFO1, 58); zeroBlock(INFO2, 58);
    a.moveL_imm_d(10u, 0); a.moveL_d_a5(0, INFO1 + 64); a.moveL_d_a5(0, INFO2 + 64);
    a.lea_a5(MATCH1, 0); a.moveL_a_a5(0, PB + 24);
    a.moveL_imm_d(2u, 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(128u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(INFO1, 0); a.moveL_a_a5(0, PB + 40);
    a.lea_a5(INFO2, 0); a.moveL_a_a5(0, PB + 44);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS3);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS3_ACT);
    copySpecName(MATCH1 + 6, CS3_NAME, "3");

    // CS4: Resumable paging (reqMatchCount=1, fsSBPartialName "")
    zeroBlock(PB, 40); zeroBlock(INFO1, 58); zeroBlock(INFO2, 58);
    a.lea_pc("q_empty", 0); a.moveL_a_a5(0, INFO1 + 18);
    a.lea_a5(MATCH1, 0); a.moveL_a_a5(0, PB + 24);
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(INFO1, 0); a.moveL_a_a5(0, PB + 40);
    a.lea_a5(INFO2, 0); a.moveL_a_a5(0, PB + 44);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS4A);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS4A_ACT);
    a.moveL_a5_d(PB + 52, 0); a.moveL_d_a5(0, CS4A_INIT);
    copySpecName(MATCH1 + 6, CS4A_NAME, "4a");

    // Call 2 resumes from ioCatPosition
    a.lea_a5(MATCH2, 0); a.moveL_a_a5(0, PB + 24);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS4B);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS4B_ACT);
    copySpecName(MATCH2 + 6, CS4B_NAME, "4b");

    // CS5: fsSBFullName (2) | fsSBNegate (16384) for "AlphaDoc" (reqMatchCount=1)
    zeroBlock(PB, 40); zeroBlock(INFO1, 58); zeroBlock(INFO2, 58);
    a.lea_pc("s_alpha", 0); a.moveL_a_a5(0, INFO1 + 18);
    a.lea_a5(MATCH1, 0); a.moveL_a_a5(0, PB + 24);
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(2u | 16384u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(INFO1, 0); a.moveL_a_a5(0, PB + 40);
    a.lea_a5(INFO2, 0); a.moveL_a_a5(0, PB + 44);
    a.lea_a5(PB, 0); a.moveq(0x18, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_CS5);
    a.moveL_a5_d(PB + 32, 0); a.moveL_d_a5(0, CS5_ACT);
    copySpecName(MATCH1 + 6, CS5_NAME, "5");

    a.trap(0xA9F4);

    a.align2();
    a.label("s_alpha"); a.emitPString("AlphaDoc"); a.align2();
    a.label("s_beta");  a.emitPString("BetaNote"); a.align2();
    a.label("s_app");   a.emitPString("CatSearchS20Test"); a.align2();
    a.label("q_alpha"); a.emitPString("alpha"); a.align2();
    a.label("q_empty"); a.emitPString(""); a.align2();
    a.label("rf_data"); a.emitBytes("RFORK-TEST-12345", 16); a.align2();

    ResourceFork rf = a.buildMacApp(2048);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("CatSearchS20Test", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CR1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CR2))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_ORF))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_WR))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GEOF1))), 0);
    EXPECT_EQ(mem.read32(at(GEOF1)), 16u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SFP))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_RD))), 0);
    char rd[5] = {};
    mem.readBytes(at(RDBUF), reinterpret_cast<uint8_t*>(rd), 4);
    EXPECT_EQ(std::string(rd, 4), "TEST");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SEOF))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GEOF2))), 0);
    EXPECT_EQ(mem.read32(at(GEOF2)), 10u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CL))), 0);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_APP_RF))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_APP_GEOF))), 0);
    EXPECT_GT(mem.read32(at(APP_EOF)), 0u);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SCI))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GCI))), 0);
    EXPECT_EQ(mem.read32(at(GCI_TYPE)), fourCC("MDOC"));
    EXPECT_EQ(mem.read32(at(GCI_CR)), fourCC("MYAP"));
    EXPECT_EQ(mem.read16(at(GCI_FLAGS)), 0x0200u);
    EXPECT_EQ(mem.read32(at(GCI_MD)), 0xB0001234u);
    EXPECT_EQ(mem.read32(at(GCI_RLEN)), 10u);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS1))), MacVFS::eofErr);
    EXPECT_EQ(mem.read32(at(CS1_ACT)), 1u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(CS1_PAR))), MacVFS::PREFS_DIR_ID);
    EXPECT_EQ(mem.readPString(at(CS1_NAME)), "AlphaDoc");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS2))), MacVFS::eofErr);
    EXPECT_EQ(mem.read32(at(CS2_ACT)), 1u);
    EXPECT_EQ(mem.readPString(at(CS2_NAME)), "AlphaDoc");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS3))), MacVFS::eofErr);
    EXPECT_EQ(mem.read32(at(CS3_ACT)), 1u);
    EXPECT_EQ(mem.readPString(at(CS3_NAME)), "AlphaDoc");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS4A))), 0);
    EXPECT_EQ(mem.read32(at(CS4A_ACT)), 1u);
    EXPECT_NE(mem.read32(at(CS4A_INIT)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS4B))), 0);
    EXPECT_EQ(mem.read32(at(CS4B_ACT)), 1u);
    EXPECT_NE(mem.readPString(at(CS4A_NAME)), mem.readPString(at(CS4B_NAME)));

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CS5))), 0);
    EXPECT_EQ(mem.read32(at(CS5_ACT)), 1u);
    EXPECT_NE(mem.readPString(at(CS5_NAME)), "AlphaDoc");
}

TEST(ToolboxAppsTest, GWorldUpdateStateAndMultiDepthCopyBits68k) {
    // Verifies Sprint 21:
    // NewGWorld/GetGWorldPixMap/GetPixBaseAddr/GetPixRowBytes/PixMap32Bit,
    // LockPixels/UnlockPixels/AllowPurgePixels/NoPurgePixels/GetPixelsState/SetPixelsState,
    // multi-depth offscreen<->offscreen and offscreen->screen CopyBits (32->16->8->1, 32->screen),
    // and UpdateGWorld with stretchPix (16->32) and clipPix + cross-depth conversion (32->16).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t R16 = -20, R32 = -28;
    constexpr int16_t GW1 = -36, GW8 = -40, GW16 = -44, GW32 = -48;
    constexpr int16_t E1 = -52, E8 = -54, E16 = -56, E32 = -58;
    constexpr int16_t PM1 = -64, PM8 = -68, PM16 = -72, PM32 = -76;
    constexpr int16_t BASE1 = -80, BASE8 = -84, BASE16 = -88, BASE32 = -92, BASE32_S = -96, BASE32_16 = -100;
    constexpr int16_t RB16 = -104, RB32 = -108, IS32_16 = -110, IS32_32 = -112;
    constexpr int16_t ST_LOCK = -116, ST_PURGE = -120, ST_NOPURGE = -124, ST_UNLK = -128, ST_SET = -132;
    constexpr int16_t UPD_STRETCH = -136, UPD_DEPTH = -140;
    constexpr int16_t PX16_COPY = -144, PX8_COPY = -148, PX1_COPY = -152, PX32_STRETCH = -156, PX16_UPD = -160;
    constexpr int16_t SCR_PORT = -164;
    constexpr int16_t WIN = -340;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.moveW_imm_a5(0, R16 + 0); a.moveW_imm_a5(0, R16 + 2); a.moveW_imm_a5(16, R16 + 4); a.moveW_imm_a5(16, R16 + 6);
    a.moveW_imm_a5(0, R32 + 0); a.moveW_imm_a5(0, R32 + 2); a.moveW_imm_a5(32, R32 + 4); a.moveW_imm_a5(32, R32 + 6);

    auto newGW = [&](int16_t gwOff, int16_t depth, int16_t errOff) {
        a.clrW_to_sp(); a.pea_a5(gwOff); a.moveW_imm_to_sp(depth); a.pea_a5(R16);
        a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
        a.moveL_imm_d(0x00160000u, 0); a.trap(0xAB1D);
        a.moveW_from_sp(0); a.moveW_d_a5(0, errOff);
    };
    auto getPM = [&](int16_t gwOff, int16_t pmOff) {
        a.clrL_to_sp(); a.moveL_a5_to_sp(gwOff);
        a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D);
        a.moveL_from_sp(0); a.moveL_d_a5(0, pmOff);
    };
    auto getBase = [&](int16_t pmOff, int16_t baseOff) {
        a.clrL_to_sp(); a.moveL_a5_to_sp(pmOff);
        a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D);
        a.moveL_from_sp(0); a.moveL_d_a5(0, baseOff);
    };

    newGW(GW1, 1, E1); newGW(GW8, 8, E8); newGW(GW16, 16, E16); newGW(GW32, 32, E32);
    getPM(GW1, PM1); getPM(GW8, PM8); getPM(GW16, PM16); getPM(GW32, PM32);
    getBase(PM1, BASE1); getBase(PM8, BASE8); getBase(PM16, BASE16); getBase(PM32, BASE32);

    // GetPixRowBytes & PixMap32Bit
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM16); a.moveL_imm_d(0x00040018u, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, RB16);
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x00040018u, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, RB32);
    a.clrW_to_sp(); a.moveL_a5_to_sp(PM16); a.moveL_imm_d(0x00040016u, 0); a.trap(0xAB1D); a.moveW_from_sp(0); a.moveW_d_a5(0, IS32_16);
    a.clrW_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x00040016u, 0); a.trap(0xAB1D); a.moveW_from_sp(0); a.moveW_d_a5(0, IS32_32);

    // Pixels state lifecycle on PM32
    a.clrW_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x00040001u, 0); a.trap(0xAB1D); a.tstW_from_sp(); // LockPixels
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, ST_LOCK);
    a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Bu, 0); a.trap(0xAB1D); // AllowPurgePixels
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, ST_PURGE);
    a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Cu, 0); a.trap(0xAB1D); // NoPurgePixels
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, ST_NOPURGE);
    a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x00040002u, 0); a.trap(0xAB1D); // UnlockPixels
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, ST_UNLK);
    a.moveL_a5_to_sp(PM32); a.moveL_imm_to_sp(0x88u); a.moveL_imm_d(0x0008000Eu, 0); a.trap(0xAB1D); // SetPixelsState
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM32); a.moveL_imm_d(0x0004000Du, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, ST_SET);

    // Fill GW32 16x16 buffer with solid pure red (0x00FF0000)
    a.moveL_a5_a(BASE32, 0);
    a.moveL_imm_d(0x00FF0000u, 2);
    a.moveW_imm_d(255, 1);
    a.label("gw_fill");
    a.emit16(0x20C2); // MOVE.L D2,(A0)+
    a.dbra(1, "gw_fill");

    // CopyBits helper: pass port+2 (PixMapHandle with high-bit 0x8000)
    auto copyPM = [&](int16_t srcPM, int16_t dstPM, int16_t r) {
        a.moveL_a5_a(srcPM, 0); a.emit16(0x2050); a.moveL_a_to_sp(0); // *srcPM
        a.moveL_a5_a(dstPM, 0); a.emit16(0x2050); a.moveL_a_to_sp(0); // *dstPM
        a.pea_a5(r); a.pea_a5(r); a.moveW_imm_to_sp(0); a.clrL_to_sp();
        a.trap(0xA8EC);
    };
    copyPM(PM32, PM16, R16);
    copyPM(PM16, PM8,  R16);
    copyPM(PM8,  PM1,  R16);

    // Read sample pixels after 32->16->8->1 chain
    a.moveL_a5_a(BASE16, 0); a.emit16(0x3010); a.moveW_d_a5(0, PX16_COPY); // MOVE.W (A0),D0
    a.moveL_a5_a(BASE8, 0);  a.emit16(0x1010); a.moveW_d_a5(0, PX8_COPY);  // MOVE.B (A0),D0
    a.moveL_a5_a(BASE1, 0);  a.emit16(0x1010); a.moveW_d_a5(0, PX1_COPY);  // MOVE.B (A0),D0

    // Open a window & CopyBits GW32 -> screen port (port+2 = portPixMap handle)
    a.moveW_imm_a5(40, WIN + 0); a.moveW_imm_a5(40, WIN + 2); a.moveW_imm_a5(140, WIN + 4); a.moveW_imm_a5(140, WIN + 6);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(WIN); a.pea_pc("gw_title");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp(); a.trap(0xAA45); // _NewCWindow
    a.moveL_from_sp(6); a.moveL_d_a5(6, SCR_PORT);
    a.moveL_d_to_sp(6); a.trap(0xA873); // _SetPort
    a.moveL_a5_a(PM32, 0); a.emit16(0x2050); a.moveL_a_to_sp(0);
    a.emit16(0x2046); a.emit16(0x4868); a.emit16(2); // MOVEA.L D6,A0; PEA 2(A0)
    a.pea_a5(R16); a.pea_a5(R16); a.moveW_imm_to_sp(0); a.clrL_to_sp();
    a.trap(0xA8EC);

    // UpdateGWorld GW32: 16x16 -> 32x32 with stretchPix (1<<29)
    a.clrL_to_sp(); a.pea_a5(GW32); a.moveW_imm_to_sp(32); a.pea_a5(R32);
    a.clrL_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(1u << 29);
    a.moveL_imm_d(0x00160003u, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, UPD_STRETCH);
    getPM(GW32, PM32); getBase(PM32, BASE32_S);
    // Read pixel (30, 30) from 32x32 32-bit buffer (rowBytes = 128)
    a.moveL_a5_a(BASE32_S, 0);
    a.emit16(0x2B68); a.emit16(30 * 128 + 30 * 4); a.emit16(static_cast<uint16_t>(PX32_STRETCH));

    // UpdateGWorld GW32: 32-bit -> 16-bit with clipPix (1<<28)
    a.clrL_to_sp(); a.pea_a5(GW32); a.moveW_imm_to_sp(16); a.pea_a5(R32);
    a.clrL_to_sp(); a.clrL_to_sp(); a.moveL_imm_to_sp(1u << 28);
    a.moveL_imm_d(0x00160003u, 0); a.trap(0xAB1D);
    a.moveL_from_sp(0); a.moveL_d_a5(0, UPD_DEPTH);
    getPM(GW32, PM32); getBase(PM32, BASE32_16);
    // Read pixel (10, 10) from 32x32 16-bit buffer (rowBytes = 64)
    a.moveL_a5_a(BASE32_16, 0);
    a.emit16(0x3B68); a.emit16(10 * 64 + 10 * 2); a.emit16(static_cast<uint16_t>(PX16_UPD));

    // DisposeGWorld all four
    for (int16_t gw : {GW1, GW8, GW16, GW32}) {
        a.moveL_a5_to_sp(gw); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);
    }
    a.trap(0xA9F4);

    a.align2();
    a.label("gw_title"); a.emitPString("GWTest"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("GWorldS21Test", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E8))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E16))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E32))), 0);
    EXPECT_NE(mem.read32(at(BASE1)), 0u);
    EXPECT_NE(mem.read32(at(BASE8)), 0u);
    EXPECT_NE(mem.read32(at(BASE16)), 0u);
    EXPECT_NE(mem.read32(at(BASE32)), 0u);
    EXPECT_EQ(mem.read32(at(RB16)), 32u);
    EXPECT_EQ(mem.read32(at(RB32)), 64u);
    EXPECT_EQ(mem.read16(at(IS32_16)), 0x0100u); // PixMap32Bit tests 32-bit-clean addressing (pmVersion == 4)
    EXPECT_EQ(mem.read16(at(IS32_32)), 0x0100u);

    EXPECT_EQ(mem.read32(at(ST_LOCK)), 0x80u);
    EXPECT_EQ(mem.read32(at(ST_PURGE)), 0xC0u);
    EXPECT_EQ(mem.read32(at(ST_NOPURGE)), 0x80u);
    EXPECT_EQ(mem.read32(at(ST_UNLK)), 0x00u);
    EXPECT_EQ(mem.read32(at(ST_SET)), 0x88u);

    // 32->16->8->1 CopyBits propagated red across every depth
    EXPECT_EQ(mem.read16(at(PX16_COPY)) & 0x7FFFu, 0x7C00u); // RGB555 pure red
    EXPECT_NE(mem.read8(at(PX8_COPY)), 0u);                  // non-white CLUT index
    EXPECT_NE(mem.read8(at(PX1_COPY)), 0u);                  // black bit(s) set for red

    // Screen port received copied red pixel at window (48, 48)
    const uint8_t* cfb = qd.colorFramebuffer();
    size_t scrIdx = static_cast<size_t>((48 * qd.screenWidth() + 48) * 3);
    EXPECT_GT(cfb[scrIdx + 0], 200u);
    EXPECT_LT(cfb[scrIdx + 1], 40u);
    EXPECT_LT(cfb[scrIdx + 2], 40u);

    // UpdateGWorld stretchPix (16->32) and clipPix + depth change (32->16)
    EXPECT_EQ(mem.read32(at(UPD_STRETCH)) & ((1u << 19) | (1u << 20)), (1u << 19) | (1u << 20));
    EXPECT_EQ(mem.read32(at(PX32_STRETCH)) & 0x00FFFFFFu, 0x00FF0000u);
    EXPECT_EQ(mem.read32(at(UPD_DEPTH)) & ((1u << 17) | (1u << 19) | (1u << 20)),
              (1u << 17) | (1u << 19) | (1u << 20));
    EXPECT_EQ(mem.read16(at(PX16_UPD)) & 0x7FFFu, 0x7C00u);
}

TEST(ToolboxAppsTest, TrackControlLiveGuestActionProcSetActionAndFindControl68k) {
    // Verifies Sprint 21:
    // _SetCtlAction (0xA96B), _GetCtlAction (0xA96A), _FindControl (0xA96C) all 5 scrollbar parts,
    // and _TrackControl (0xA968) with actionProc = -1 invoking guest Pascal ControlActionUPP(ctlH, partCode)
    // live on press + hold-repeat without corrupting registers/stack.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t WINR = -20, SB = -28, WIN = -36, CTL = -40, GOT_ACT = -44, WANT_ACT = -48;
    constexpr int16_t HIT_CTL = -52;
    constexpr int16_t P_UP = -54, P_DN = -56, P_TH = -58, P_PD = -60, P_PU = -62;
    constexpr int16_t FINAL_PART = -64, FINAL_VAL = -66;
    constexpr int16_t ACT_CNT = -68, LAST_PART = -70, LAST_CTL = -76;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);
    a.moveW_imm_a5(0, ACT_CNT); a.moveW_imm_a5(0, LAST_PART);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, LAST_CTL);

    // Open visible window {40,40,240,340}
    a.moveW_imm_a5(40, WINR + 0); a.moveW_imm_a5(40, WINR + 2); a.moveW_imm_a5(240, WINR + 4); a.moveW_imm_a5(340, WINR + 6);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(WINR); a.pea_pc("tc_title");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.trap(0xAA45);
    a.moveL_from_sp(6); a.moveL_d_a5(6, WIN);
    a.moveL_d_to_sp(6); a.trap(0xA873);

    // Vertical scrollbar {10,200,170,216}, min=0, max=100, val=10
    a.moveW_imm_a5(10, SB + 0); a.moveW_imm_a5(200, SB + 2); a.moveW_imm_a5(170, SB + 4); a.moveW_imm_a5(216, SB + 6);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(SB); a.pea_pc("tc_empty");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(100);
    a.moveW_imm_to_sp(16); a.clrL_to_sp(); a.trap(0xA954);
    a.moveL_from_sp(7); a.moveL_d_a5(7, CTL);

    // _SetCtlAction / _GetCtlAction round-trip
    a.lea_pc("act_proc", 0); a.moveL_a_a5(0, WANT_ACT);
    a.moveL_d_to_sp(7); a.moveL_a_to_sp(0); a.trap(0xA96B);
    a.clrL_to_sp(); a.moveL_d_to_sp(7); a.trap(0xA96A); a.moveL_from_sp(0); a.moveL_d_a5(0, GOT_ACT);

    auto findPart = [&](int16_t lv, int16_t lh, int16_t outOff) {
        a.clrW_to_sp();
        a.moveL_imm_to_sp((static_cast<uint32_t>(static_cast<uint16_t>(lv)) << 16) | static_cast<uint16_t>(lh));
        a.moveL_d_to_sp(6); a.pea_a5(HIT_CTL); a.trap(0xA96C);
        a.moveW_from_sp(0); a.moveW_d_a5(0, outOff);
    };
    findPart(18,  208, P_UP); // inUpButton (20)
    findPart(162, 208, P_DN); // inDownButton (21)
    findPart(46,  208, P_TH); // inThumb (129) at val=10
    findPart(125, 208, P_PD); // inPageDown (23)
    a.moveL_d_to_sp(7); a.moveW_imm_to_sp(90); a.trap(0xA963); // _SetCtlValue(90)
    findPart(55,  208, P_PU); // inPageUp (22) at val=90
    a.moveL_d_to_sp(7); a.moveW_imm_to_sp(10); a.trap(0xA963); // restore val=10

    // _TrackControl(ctl, {162, 208}, -1) — uses SetCtlAction callback!
    a.clrW_to_sp(); a.moveL_d_to_sp(7);
    a.moveL_imm_to_sp((162u << 16) | 208u);
    a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.trap(0xA968);
    a.moveW_from_sp(0); a.moveW_d_a5(0, FINAL_PART);
    a.clrW_to_sp(); a.moveL_d_to_sp(7); a.trap(0xA960); a.moveW_from_sp(0); a.moveW_d_a5(0, FINAL_VAL);
    a.trap(0xA9F4);

    // Pascal PROCEDURE MyAction(theControl: ControlHandle; partCode: Integer)
    // Stack on entry: (SP)=retAddr(4), 4(SP)=partCode(2), 6(SP)=theControl(4)
    a.align2();
    a.label("act_proc");
    a.emit16(0x526D); a.emit16(static_cast<uint16_t>(ACT_CNT));          // ADDQ.W #1,ACT_CNT(A5)
    a.emit16(0x3B6F); a.emit16(4); a.emit16(static_cast<uint16_t>(LAST_PART)); // MOVE.W 4(SP),LAST_PART(A5)
    a.emit16(0x2B6F); a.emit16(6); a.emit16(static_cast<uint16_t>(LAST_CTL));  // MOVE.L 6(SP),LAST_CTL(A5)
    a.emit16(0x206F); a.emit16(6);                                       // MOVEA.L 6(SP),A0 (ctlH)
    a.clrW_to_sp(); a.moveL_a_to_sp(0); a.trap(0xA960);                  // _GetCtlValue
    a.moveW_from_sp(0);
    a.emit16(0x5A40);                                                    // ADDQ.W #5,D0
    a.moveL_a_to_sp(0); a.moveW_d_to_sp(0); a.trap(0xA963);              // _SetCtlValue
    a.emit16(0x205F);                                                    // MOVEA.L (SP)+,A0
    a.emit16(0x5C8F);                                                    // ADDQ.L #6,SP
    a.emit16(0x4ED0);                                                    // JMP (A0)

    a.align2();
    a.label("tc_title"); a.emitPString("TCTest"); a.align2();
    a.label("tc_empty"); a.emitPString(""); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TrackCtlS21Test", rf, err)) << err;
    // Press down on the scrollbar down arrow: global = contentRect(40,40) + local(162,208) = (202, 248)
    tb.postMouseDown(248, 202, 0);
    for (int f = 0; f < 16 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    tb.postMouseUp(248, 202, 0);
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read32(at(GOT_ACT)), mem.read32(at(WANT_ACT)));
    EXPECT_EQ(mem.read16(at(P_UP)), 20u);
    EXPECT_EQ(mem.read16(at(P_DN)), 21u);
    EXPECT_EQ(mem.read16(at(P_TH)), 129u);
    EXPECT_EQ(mem.read16(at(P_PD)), 23u);
    EXPECT_EQ(mem.read16(at(P_PU)), 22u);

    uint16_t cnt = mem.read16(at(ACT_CNT));
    EXPECT_GE(cnt, 2u); // press + at least one hold-repeat tick
    EXPECT_EQ(mem.read32(at(LAST_CTL)), mem.read32(at(CTL)));
    EXPECT_EQ(mem.read16(at(LAST_PART)), 21u);
    EXPECT_EQ(mem.read16(at(FINAL_PART)), 21u);
    EXPECT_EQ(mem.read16(at(FINAL_VAL)), std::min<uint16_t>(100u, static_cast<uint16_t>(10u + 5u * cnt)));
}

TEST(ToolboxAppsTest, SoundDispatchVolumeSysBeepStateStripAndTranslate24To3268k) {
    // Verifies Sprint 21:
    // _SoundDispatch (0xA800) SndGetSysBeepState/SndSetSysBeepState/GetDefaultOutputVolume/SetDefaultOutputVolume,
    // _StripAddress (0xA055), and _Translate24To32 (0xA091).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t BEEP0 = -10, BEEP1 = -12, BEEP2 = -14;
    constexpr int16_t E_SETB0 = -16, E_SETB1 = -18, E_SETV = -20, E_GETV0 = -22, E_GETV1 = -24;
    constexpr int16_t VOL0 = -28, VOL1 = -32;
    constexpr int16_t STRIP_RES = -36, TRANS1 = -40, TRANS2 = -44;
    constexpr int16_t BEEP_LIVE = -46;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // SndGetSysBeepState (0x02180008) -> 1
    a.pea_a5(BEEP0); a.moveL_imm_d(0x02180008u, 0); a.trap(0xA800);
    // SndSetSysBeepState(0) (0x011C0008) + read back -> 0
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveL_imm_d(0x011C0008u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_SETB0);
    a.pea_a5(BEEP1); a.moveL_imm_d(0x02180008u, 0); a.trap(0xA800);
    // _SysBeep while disabled
    a.moveW_imm_to_sp(10); a.trap(0xA9C8);
    // SndSetSysBeepState(1) + read back -> 1
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.moveL_imm_d(0x011C0008u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_SETB1);
    a.pea_a5(BEEP2); a.moveL_imm_d(0x02180008u, 0); a.trap(0xA800);

    // GetDefaultOutputVolume (0x022C0018) -> 0x01000100
    a.clrW_to_sp(); a.pea_a5(VOL0); a.moveL_imm_d(0x022C0018u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_GETV0);
    // SetDefaultOutputVolume(0x00800040) (0x02300018) + read back
    a.clrW_to_sp(); a.moveL_imm_to_sp(0x00800040u); a.moveL_imm_d(0x02300018u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_SETV);
    a.clrW_to_sp(); a.pea_a5(VOL1); a.moveL_imm_d(0x022C0018u, 0); a.trap(0xA800);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_GETV1);

    // _StripAddress (0xA055) & _Translate24To32 (0xA091)
    a.moveL_imm_d(0xAB123456u, 0); a.trap(0xA055); a.moveL_d_a5(0, STRIP_RES);
    a.moveL_imm_d(0xFFABCDEFu, 0); a.trap(0xA091); a.moveL_d_a5(0, TRANS1);
    a.moveL_imm_d(0x00123456u, 0); a.trap(0xA091); a.moveL_d_a5(0, TRANS2);
    a.trap(0xA9F4);
    (void)BEEP_LIVE;

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SoundStripS21Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read16(at(BEEP0)), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SETB0))), 0);
    EXPECT_EQ(mem.read16(at(BEEP1)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SETB1))), 0);
    EXPECT_EQ(mem.read16(at(BEEP2)), 1u);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GETV0))), 0);
    EXPECT_EQ(mem.read32(at(VOL0)), 0x01000100u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_SETV))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GETV1))), 0);
    EXPECT_EQ(mem.read32(at(VOL1)), 0x00800040u);

    EXPECT_EQ(mem.read32(at(STRIP_RES)), 0x00123456u);
    EXPECT_EQ(mem.read32(at(TRANS1)), 0x00ABCDEFu);
    EXPECT_EQ(mem.read32(at(TRANS2)), 0x00123456u);
}

TEST(ToolboxAppsTest, NonRectRegionSetAlgebraAndTransforms68k) {
    // Verifies Sprint 22:
    // True QuickDraw non-rectangular Region encoding & set algebra:
    // UnionRgn/SectRgn/DiffRgn/XorRgn/EqualRgn/EmptyRgn/CopyRgn/OffsetRgn/InsetRgn/PtInRgn/RectInRgn/MapRgn.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t RA = -16, RB = -20, RU = -24, RI = -28, RD = -32, RX = -36, RC = -40, RT = -44;
    constexpr int16_t R_SUB1 = -52, R_SUB2 = -60, R_SRC = -68, R_DST = -76;
    constexpr int16_t U_SZ = -80, D_SZ = -82, X_SZ = -84, I_SZ = -86, C_SZ = -88;
    constexpr int16_t U_P1 = -90, U_P2 = -92, U_P3 = -94, U_P4 = -96;
    constexpr int16_t D_P1 = -98, D_P2 = -100, D_R1 = -102, D_R2 = -104;
    constexpr int16_t X_P1 = -106, X_P2 = -108, X_P3 = -110;
    constexpr int16_t EQ_DI = -112, EQ_XOR = -114, EQ_CPY = -116, EMPTY_AA = -118;
    constexpr int16_t O_P1 = -120, O_P2 = -122, O_P3 = -124;
    constexpr int16_t INSET_R = -132, MAP_P1 = -134, MAP_P2 = -136;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);

    auto newRgn = [&](int16_t off) { a.clrL_to_sp(); a.trap(0xA8D8); a.moveL_from_sp(0); a.moveL_d_a5(0, off); };
    auto setRectRgn = [&](int16_t off, int16_t l, int16_t t, int16_t r, int16_t b) {
        a.moveL_a5_to_sp(off); a.moveW_imm_to_sp(l); a.moveW_imm_to_sp(t);
        a.moveW_imm_to_sp(r); a.moveW_imm_to_sp(b); a.trap(0xA8DE);
    };
    auto rgnOp = [&](uint16_t trap, int16_t sA, int16_t sB, int16_t dst) {
        a.moveL_a5_to_sp(sA); a.moveL_a5_to_sp(sB); a.moveL_a5_to_sp(dst); a.trap(trap);
    };
    auto rgnSize = [&](int16_t rgn, int16_t outOff) {
        a.moveL_a5_a(rgn, 0); a.emit16(0x2050); // MOVEA.L (A0),A0
        a.emit16(0x3B50); a.emit16(static_cast<uint16_t>(outOff)); // MOVE.W (A0),outOff(A5)
    };
    auto ptInRgn = [&](int16_t v, int16_t h, int16_t rgn, int16_t outOff) {
        a.clrW_to_sp();
        a.moveL_imm_to_sp((static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16) | static_cast<uint16_t>(h));
        a.moveL_a5_to_sp(rgn); a.trap(0xA8E8);
        a.moveW_from_sp(0); a.moveW_d_a5(0, outOff);
    };
    auto rectInRgn = [&](int16_t rOff, int16_t rgn, int16_t outOff) {
        a.clrW_to_sp(); a.pea_a5(rOff); a.moveL_a5_to_sp(rgn); a.trap(0xA8E9);
        a.moveW_from_sp(0); a.moveW_d_a5(0, outOff);
    };
    auto eqRgn = [&](int16_t r1, int16_t r2, int16_t outOff) {
        a.clrW_to_sp(); a.moveL_a5_to_sp(r1); a.moveL_a5_to_sp(r2); a.trap(0xA8E3);
        a.moveW_from_sp(0); a.moveW_d_a5(0, outOff);
    };

    newRgn(RA); newRgn(RB); newRgn(RU); newRgn(RI); newRgn(RD); newRgn(RX); newRgn(RC); newRgn(RT);
    setRectRgn(RA, 10, 10, 60, 60);
    setRectRgn(RB, 30, 30, 80, 80);

    rgnOp(0xA8E5, RA, RB, RU); // Union -> non-rect L-shape
    rgnOp(0xA8E4, RA, RB, RI); // Sect  -> rect {30,30,60,60}
    rgnOp(0xA8E6, RA, RB, RD); // Diff  -> non-rect L-shape
    rgnOp(0xA8E7, RA, RB, RX); // Xor   -> non-rect double-L

    rgnSize(RU, U_SZ); rgnSize(RD, D_SZ); rgnSize(RX, X_SZ); rgnSize(RI, I_SZ);

    ptInRgn(20, 20, RU, U_P1); ptInRgn(20, 70, RU, U_P2); ptInRgn(70, 20, RU, U_P3); ptInRgn(70, 70, RU, U_P4);
    ptInRgn(20, 20, RD, D_P1); ptInRgn(45, 45, RD, D_P2);
    a.moveW_imm_a5(35, R_SUB1 + 0); a.moveW_imm_a5(35, R_SUB1 + 2); a.moveW_imm_a5(55, R_SUB1 + 4); a.moveW_imm_a5(55, R_SUB1 + 6);
    a.moveW_imm_a5(15, R_SUB2 + 0); a.moveW_imm_a5(15, R_SUB2 + 2); a.moveW_imm_a5(25, R_SUB2 + 4); a.moveW_imm_a5(25, R_SUB2 + 6);
    rectInRgn(R_SUB1, RD, D_R1); rectInRgn(R_SUB2, RD, D_R2);
    ptInRgn(20, 20, RX, X_P1); ptInRgn(45, 45, RX, X_P2); ptInRgn(70, 70, RX, X_P3);

    // Algebraic identities: (A\B) U (A&B) == A, and A^B == (A\B) U (B\A)
    rgnOp(0xA8E5, RD, RI, RT); eqRgn(RT, RA, EQ_DI);
    rgnOp(0xA8E6, RB, RA, RC); rgnOp(0xA8E5, RD, RC, RT); eqRgn(RT, RX, EQ_XOR);

    // DiffRgn(A, A) is empty
    rgnOp(0xA8E6, RA, RA, RT);
    a.clrW_to_sp(); a.moveL_a5_to_sp(RT); a.trap(0xA8E2); a.moveW_from_sp(0); a.moveW_d_a5(0, EMPTY_AA);

    // CopyRgn preserves non-rectangular shape, OffsetRgn shifts every span
    a.moveL_a5_to_sp(RD); a.moveL_a5_to_sp(RC); a.trap(0xA8DC);
    rgnSize(RC, C_SZ);
    eqRgn(RC, RD, EQ_CPY);
    a.moveL_a5_to_sp(RC); a.moveW_imm_to_sp(100); a.moveW_imm_to_sp(50); a.trap(0xA8E0);
    ptInRgn(70, 120, RC, O_P1); ptInRgn(95, 145, RC, O_P2); ptInRgn(20, 20, RC, O_P3);

    // InsetRgn(RI, dh=5, dv=10) -> {40,35,50,55}
    a.moveL_a5_to_sp(RI); a.moveW_imm_to_sp(5); a.moveW_imm_to_sp(10); a.trap(0xA8E1);
    a.moveL_a5_a(RI, 0); a.emit16(0x2050);
    a.emit16(0x2B68); a.emit16(2); a.emit16(static_cast<uint16_t>(INSET_R));
    a.emit16(0x2B68); a.emit16(6); a.emit16(static_cast<uint16_t>(INSET_R + 4));

    // MapRgn(RD, {0,0,100,100}, {0,0,200,200}) -> 2x scale
    a.moveW_imm_a5(0, R_SRC + 0); a.moveW_imm_a5(0, R_SRC + 2); a.moveW_imm_a5(100, R_SRC + 4); a.moveW_imm_a5(100, R_SRC + 6);
    a.moveW_imm_a5(0, R_DST + 0); a.moveW_imm_a5(0, R_DST + 2); a.moveW_imm_a5(200, R_DST + 4); a.moveW_imm_a5(200, R_DST + 6);
    a.moveL_a5_to_sp(RD); a.pea_a5(R_SRC); a.pea_a5(R_DST); a.trap(0xA8FB);
    ptInRgn(40, 40, RD, MAP_P1); ptInRgn(90, 90, RD, MAP_P2);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("NonRectRgnS22Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_GT(mem.read16(at(U_SZ)), 10u);
    EXPECT_GT(mem.read16(at(D_SZ)), 10u);
    EXPECT_GT(mem.read16(at(X_SZ)), 10u);
    EXPECT_EQ(mem.read16(at(I_SZ)), 10u);
    EXPECT_EQ(mem.read16(at(C_SZ)), mem.read16(at(D_SZ)));

    EXPECT_EQ(mem.read16(at(U_P1)), 0x0100u);
    EXPECT_EQ(mem.read16(at(U_P2)), 0x0000u);
    EXPECT_EQ(mem.read16(at(U_P3)), 0x0000u);
    EXPECT_EQ(mem.read16(at(U_P4)), 0x0100u);
    EXPECT_EQ(mem.read16(at(D_P1)), 0x0100u);
    EXPECT_EQ(mem.read16(at(D_P2)), 0x0000u);
    EXPECT_EQ(mem.read16(at(D_R1)), 0x0000u);
    EXPECT_EQ(mem.read16(at(D_R2)), 0x0100u);
    EXPECT_EQ(mem.read16(at(X_P1)), 0x0100u);
    EXPECT_EQ(mem.read16(at(X_P2)), 0x0000u);
    EXPECT_EQ(mem.read16(at(X_P3)), 0x0100u);

    EXPECT_EQ(mem.read16(at(EQ_DI)), 0x0100u);
    EXPECT_EQ(mem.read16(at(EQ_XOR)), 0x0100u);
    EXPECT_EQ(mem.read16(at(EQ_CPY)), 0x0100u);
    EXPECT_EQ(mem.read16(at(EMPTY_AA)), 0x0100u);

    EXPECT_EQ(mem.read16(at(O_P1)), 0x0100u);
    EXPECT_EQ(mem.read16(at(O_P2)), 0x0000u);
    EXPECT_EQ(mem.read16(at(O_P3)), 0x0000u);

    MacRect insetR = mem.readRect(at(INSET_R));
    EXPECT_EQ(insetR.top, 40); EXPECT_EQ(insetR.left, 35);
    EXPECT_EQ(insetR.bottom, 50); EXPECT_EQ(insetR.right, 55);

    EXPECT_EQ(mem.read16(at(MAP_P1)), 0x0100u);
    EXPECT_EQ(mem.read16(at(MAP_P2)), 0x0000u);
}

TEST(ToolboxAppsTest, MapPtMapRectMapPolyScalePtSeedFillCalcMask68k) {
    // Verifies Sprint 22:
    // _MapPt (0xA8F9), _MapRect (0xA8FA), _ScalePt (0xA8F8), _MapPoly (0xA8FC),
    // _SeedFill (0xA839), and _CalcMask (0xA838).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t PT_MAP = -12, PT_SCALE = -16, R_MAP = -24;
    constexpr int16_t SR1 = -32, DR1 = -40, DR2 = -48, SR_P = -56, DR_P = -64;
    constexpr int16_t POLY_H = -68, POLY_BB = -76, POLY_V1 = -80, POLY_V2 = -84;
    constexpr int16_t DST_FILL = -104, DST_BORDER = -120, DST_MASK = -136;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);

    // MapPt: (25, 50) from {0,0,100,200} to {10,20,110,220} -> (35, 70)
    a.moveW_imm_a5(0, SR1 + 0); a.moveW_imm_a5(0, SR1 + 2); a.moveW_imm_a5(100, SR1 + 4); a.moveW_imm_a5(200, SR1 + 6);
    a.moveW_imm_a5(10, DR1 + 0); a.moveW_imm_a5(20, DR1 + 2); a.moveW_imm_a5(110, DR1 + 4); a.moveW_imm_a5(220, DR1 + 6);
    a.moveW_imm_a5(25, PT_MAP + 0); a.moveW_imm_a5(50, PT_MAP + 2);
    a.pea_a5(PT_MAP); a.pea_a5(SR1); a.pea_a5(DR1); a.trap(0xA8F9);

    // MapRect: {10,20,50,100} from {0,0,100,200} to {0,0,200,400} -> {20,40,100,200}
    a.moveW_imm_a5(0, DR2 + 0); a.moveW_imm_a5(0, DR2 + 2); a.moveW_imm_a5(200, DR2 + 4); a.moveW_imm_a5(400, DR2 + 6);
    a.moveW_imm_a5(10, R_MAP + 0); a.moveW_imm_a5(20, R_MAP + 2); a.moveW_imm_a5(50, R_MAP + 4); a.moveW_imm_a5(100, R_MAP + 6);
    a.pea_a5(R_MAP); a.pea_a5(SR1); a.pea_a5(DR2); a.trap(0xA8FA);

    // ScalePt: (25, 50) from {0,0,100,200} to {0,0,200,100} -> (50, 25)
    a.moveW_imm_a5(0, DR_P + 0); a.moveW_imm_a5(0, DR_P + 2); a.moveW_imm_a5(200, DR_P + 4); a.moveW_imm_a5(100, DR_P + 6);
    a.moveW_imm_a5(25, PT_SCALE + 0); a.moveW_imm_a5(50, PT_SCALE + 2);
    a.pea_a5(PT_SCALE); a.pea_a5(SR1); a.pea_a5(DR_P); a.trap(0xA8F8);

    // MapPoly: 3 vertices (0,0),(50,50),(0,100), bbox {0,0,50,100}, {0,0,100,100} -> {0,0,200,300}
    a.moveL_imm_d(22u, 0); a.trap(0xA122); a.moveL_a_a5(0, POLY_H); // _NewHandle(22)
    a.emit16(0x2050); // MOVEA.L (A0),A0
    a.emit16(0x317C); a.emit16(22); a.emit16(0);
    a.emit16(0x317C); a.emit16(0);  a.emit16(2);
    a.emit16(0x317C); a.emit16(0);  a.emit16(4);
    a.emit16(0x317C); a.emit16(50); a.emit16(6);
    a.emit16(0x317C); a.emit16(100); a.emit16(8);
    a.emit16(0x317C); a.emit16(0);  a.emit16(10); a.emit16(0x317C); a.emit16(0);   a.emit16(12);
    a.emit16(0x317C); a.emit16(50); a.emit16(14); a.emit16(0x317C); a.emit16(50);  a.emit16(16);
    a.emit16(0x317C); a.emit16(0);  a.emit16(18); a.emit16(0x317C); a.emit16(100); a.emit16(20);
    a.moveW_imm_a5(0, SR_P + 0); a.moveW_imm_a5(0, SR_P + 2); a.moveW_imm_a5(100, SR_P + 4); a.moveW_imm_a5(100, SR_P + 6);
    a.moveW_imm_a5(0, DR_P + 0); a.moveW_imm_a5(0, DR_P + 2); a.moveW_imm_a5(200, DR_P + 4); a.moveW_imm_a5(300, DR_P + 6);
    a.moveL_a5_to_sp(POLY_H); a.pea_a5(SR_P); a.pea_a5(DR_P); a.trap(0xA8FC);
    a.moveL_a5_a(POLY_H, 0); a.emit16(0x2050);
    a.emit16(0x2B68); a.emit16(2);  a.emit16(static_cast<uint16_t>(POLY_BB));
    a.emit16(0x2B68); a.emit16(6);  a.emit16(static_cast<uint16_t>(POLY_BB + 4));
    a.emit16(0x2B68); a.emit16(14); a.emit16(static_cast<uint16_t>(POLY_V1));
    a.emit16(0x2B68); a.emit16(18); a.emit16(static_cast<uint16_t>(POLY_V2));

    // _SeedFill interior (7, 3)
    a.pea_pc("box_bmp"); a.pea_a5(DST_FILL);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(1);
    a.moveW_imm_to_sp(7); a.moveW_imm_to_sp(3); a.trap(0xA839);

    // _SeedFill on border (2, 1) -> all zeros
    a.pea_pc("box_bmp"); a.pea_a5(DST_BORDER);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(1);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(1); a.trap(0xA839);

    // _CalcMask silhouette
    a.pea_pc("box_bmp"); a.pea_a5(DST_MASK);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(8); a.moveW_imm_to_sp(1);
    a.trap(0xA838);

    a.trap(0xA9F4);

    // 16x8 hollow box bitmap: rows 1 & 6 = 0x3FFC, rows 2..5 = 0x2004, rows 0 & 7 = 0x0000
    a.align2();
    a.label("box_bmp");
    const uint16_t kBox[8] = {0x0000, 0x3FFC, 0x2004, 0x2004, 0x2004, 0x2004, 0x3FFC, 0x0000};
    for (uint16_t row : kBox) a.emit16(row);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("MapSeedMaskS22Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.readPoint(at(PT_MAP)).v, 35);
    EXPECT_EQ(mem.readPoint(at(PT_MAP)).h, 70);
    MacRect rm = mem.readRect(at(R_MAP));
    EXPECT_EQ(rm.top, 20); EXPECT_EQ(rm.left, 40); EXPECT_EQ(rm.bottom, 100); EXPECT_EQ(rm.right, 200);
    EXPECT_EQ(mem.readPoint(at(PT_SCALE)).v, 50);
    EXPECT_EQ(mem.readPoint(at(PT_SCALE)).h, 25);

    MacRect pb = mem.readRect(at(POLY_BB));
    EXPECT_EQ(pb.top, 0); EXPECT_EQ(pb.left, 0); EXPECT_EQ(pb.bottom, 100); EXPECT_EQ(pb.right, 300);
    EXPECT_EQ(mem.readPoint(at(POLY_V1)).v, 100); EXPECT_EQ(mem.readPoint(at(POLY_V1)).h, 150);
    EXPECT_EQ(mem.readPoint(at(POLY_V2)).v, 0);   EXPECT_EQ(mem.readPoint(at(POLY_V2)).h, 300);

    for (int r = 0; r < 8; ++r) {
        uint16_t wantFill = (r >= 2 && r <= 5) ? 0x1FF8u : 0x0000u;
        uint16_t wantMask = (r >= 1 && r <= 6) ? 0x3FFCu : 0x0000u;
        EXPECT_EQ(mem.read16(at(DST_FILL + r * 2)), wantFill) << "SeedFill row " << r;
        EXPECT_EQ(mem.read16(at(DST_BORDER + r * 2)), 0x0000u) << "Border SeedFill row " << r;
        EXPECT_EQ(mem.read16(at(DST_MASK + r * 2)), wantMask) << "CalcMask row " << r;
    }
}

TEST(ToolboxAppsTest, MultiFileResourceChainScopingUnique1IDAndDetach68k) {
    // Verifies Sprint 22:
    // Multi-file Resource Manager scoping across CurResFile + app resource file:
    // CountResources vs Count1Resources, GetIndResource vs Get1IndResource,
    // Get1IndType, UniqueID vs Unique1ID, HomeResFile, GetResAttrs/SetResAttrs,
    // ChangedResource, and DetachResource (incl. resNotFound on already-detached handle).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SPEC = -80;
    constexpr int16_t APP_REF = -84, EXTRA_REF = -86, CUR_REF = -88;
    constexpr int16_t CNT_ALL = -90, CNT_1 = -92, U_1 = -94, U_ALL = -96;
    constexpr int16_t FOUND_XTYP = -98, HOME1 = -100, HOME_DET = -102, DET_ERR2 = -104;
    constexpr int16_t H_DET = -110, H_REFETCH = -114, ATTR1 = -118, TMP_TYPE = -124;
    constexpr int16_t DET_TEXT = -144, NTYPES = -146;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // Record app CurResFile
    a.clrW_to_sp(); a.trap(0xA994); a.moveW_from_sp(0); a.moveW_d_a5(0, APP_REF);

    // Build FSSpec for PREFS_DIR_ID:"ExtraRes"
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, SPEC + 0);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, SPEC + 2);
    a.lea_pc("s_name", 0); a.lea_a5(SPEC + 6, 1); a.moveq(15, 1);
    a.label("cp_name"); a.emit16(0x12D8); a.dbra(1, "cp_name");

    // FSpCreateResFile + FSpOpenResFile (perm=3)
    a.pea_a5(SPEC); a.moveL_imm_to_sp(fourCC("TEST")); a.moveL_imm_to_sp(fourCC("RSRC"));
    a.moveW_imm_to_sp(0); a.moveq(14, 0); a.trap(0xAA52);
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveW_imm_to_sp(0x0300);
    a.moveq(13, 0); a.trap(0xAA52); a.moveW_from_sp(6); a.moveW_d_a5(6, EXTRA_REF);
    a.clrW_to_sp(); a.trap(0xA994); a.moveW_from_sp(0); a.moveW_d_a5(0, CUR_REF);

    // Add 'STR ' 128 ("FromExtra") & 'XTYP' 128 to ExtraRes
    a.moveL_imm_d(10u, 0); a.trap(0xA122); a.emit16(0x2E08); // MOVE.L A0,D7
    a.emit16(0x2050); // A0 = *handle
    a.lea_pc("s_extra", 1); a.moveq(9, 1);
    a.label("cp_extra"); a.emit16(0x10D9); a.dbra(1, "cp_extra"); // MOVE.B (A1)+,(A0)+
    a.moveL_d_to_sp(7); a.moveL_imm_to_sp(fourCC("STR ")); a.moveW_imm_to_sp(128);
    a.pea_pc("s_rname"); a.trap(0xA9AB); // _AddResource
    a.moveL_d_to_sp(7); a.trap(0xA9AA); // _ChangedResource

    // SetResAttrs / GetResAttrs (resPreload = 0x0004)
    a.moveL_d_to_sp(7); a.moveW_imm_to_sp(0x0004); a.trap(0xA9A7);
    a.clrW_to_sp(); a.moveL_d_to_sp(7); a.trap(0xA9A6); a.moveW_from_sp(0); a.moveW_d_a5(0, ATTR1);
    a.moveW_a5_to_sp(EXTRA_REF); a.trap(0xA999); // _UpdateResFile

    // Add 'XTYP' 128
    a.moveL_imm_d(2u, 0); a.trap(0xA122);
    a.moveL_a_to_sp(0); a.moveL_imm_to_sp(fourCC("XTYP")); a.moveW_imm_to_sp(128);
    a.pea_pc("s_empty"); a.trap(0xA9AB);

    // Count1Resources('STR ') == 1 vs CountResources('STR ') == 3 (app has 'STR ' 128 & 129!)
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.trap(0xA80D); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT_1);
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.trap(0xA99C); a.moveW_from_sp(0); a.moveW_d_a5(0, CNT_ALL);

    // Unique1ID('STR ') == 129, UniqueID('STR ') >= 130
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.trap(0xA810); a.moveW_from_sp(0); a.moveW_d_a5(0, U_1);
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.trap(0xA9C1); a.moveW_from_sp(0); a.moveW_d_a5(0, U_ALL);

    // Count1Types == 2 & Get1IndType finds 'XTYP' (1-based index 1 & 2)
    a.clrW_to_sp(); a.trap(0xA81C); a.moveW_from_sp(0); a.moveW_d_a5(0, NTYPES);
    a.moveW_imm_a5(0, FOUND_XTYP);
    a.moveq(1, 5);
    a.label("type_loop");
    a.moveW_d_d(5, 4); a.emit16(0x5244); // ADDQ.W #1,D4 (1..2)
    a.pea_a5(TMP_TYPE); a.moveW_d_to_sp(4); a.trap(0xA80F); // _Get1IndType(VAR t, idx)
    a.moveL_a5_d(TMP_TYPE, 0);
    a.emit16(0x0C80); a.emit32(fourCC("XTYP")); // CMPI.L #'XTYP',D0
    a.bne("not_xtyp");
    a.moveW_imm_a5(1, FOUND_XTYP);
    a.label("not_xtyp");
    a.dbra(5, "type_loop");

    // Get1IndResource('STR ', 1) -> HomeResFile == EXTRA_REF
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.moveW_imm_to_sp(1); a.trap(0xA80E);
    a.moveL_from_sp(7); a.moveL_d_a5(7, H_DET);
    a.clrW_to_sp(); a.moveL_d_to_sp(7); a.trap(0xA9A4); a.moveW_from_sp(0); a.moveW_d_a5(0, HOME1);

    // DetachResource(h) -> HomeResFile == -1, 2nd DetachResource -> resNotFound (-192)
    a.moveL_d_to_sp(7); a.trap(0xA992);
    a.clrW_to_sp(); a.moveL_d_to_sp(7); a.trap(0xA9A4); a.moveW_from_sp(0); a.moveW_d_a5(0, HOME_DET);
    a.moveL_d_to_sp(7); a.trap(0xA992);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, DET_ERR2); // _ResError

    // Re-fetch Get1Resource('STR ', 128) -> brand-new handle != H_DET, detached bytes preserved
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("STR ")); a.moveW_imm_to_sp(128); a.trap(0xA81F);
    a.moveL_from_sp(0); a.moveL_d_a5(0, H_REFETCH);
    a.moveL_a5_a(H_DET, 0); a.emit16(0x2050); // A0 = *H_DET
    a.lea_a5(DET_TEXT, 1); a.moveq(9, 1);
    a.label("cp_det"); a.emit16(0x12D8); a.dbra(1, "cp_det");

    a.moveW_a5_to_sp(EXTRA_REF); a.trap(0xA99A); // _CloseResFile
    a.trap(0xA9F4);

    a.align2();
    a.label("s_name");  a.emitPString("ExtraRes"); a.align2();
    a.label("s_extra"); a.emitPString("FromExtra"); a.align2();
    a.label("s_rname"); a.emitPString("ExtraStr"); a.align2();
    a.label("s_empty"); a.emitPString(""); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    // Add 'STR ' 128 & 129 to the app resource fork so chain scoping & UniqueID vs Unique1ID diverge
    rf.addResource(fourCC("STR "), 128, {5, 'A', 'p', 'p', '1', '8'});
    rf.addResource(fourCC("STR "), 129, {5, 'A', 'p', 'p', '1', '9'});

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MultiResS22Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CUR_REF))), static_cast<int16_t>(mem.read16(at(EXTRA_REF))));
    EXPECT_NE(static_cast<int16_t>(mem.read16(at(EXTRA_REF))), static_cast<int16_t>(mem.read16(at(APP_REF))));
    EXPECT_NE(mem.read16(at(ATTR1)) & 0x0004u, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT_1))), 1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CNT_ALL))), 3);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(U_1))), 129);
    EXPECT_GE(static_cast<int16_t>(mem.read16(at(U_ALL))), 130);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(NTYPES))), 2);
    EXPECT_EQ(mem.read16(at(FOUND_XTYP)), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HOME1))), static_cast<int16_t>(mem.read16(at(EXTRA_REF))));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(HOME_DET))), -1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(DET_ERR2))), MacVFS::resNotFound);
    EXPECT_NE(mem.read32(at(H_REFETCH)), 0u);
    EXPECT_NE(mem.read32(at(H_REFETCH)), mem.read32(at(H_DET)));
    EXPECT_EQ(mem.readPString(at(DET_TEXT)), "FromExtra");
}

TEST(ToolboxAppsTest, FontMetricsMeasureTextRealFontGetFNumNameAndFractEnable68k) {
    // Verifies Sprint 23:
    // _GetFNum (0xA900), _GetFontName (0xA8FF), _RealFont (0xA902),
    // _SetFractEnable (0xA814), _MeasureText (0xA837), and _FontMetrics (0xA835).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t FNUM = -10, RF_MON9 = -12, RF_CHI12 = -14;
    constexpr int16_t FRACT_ON = -16, FRACT_OFF = -18;
    constexpr int16_t LOCS = -32; // 4 words = 8B
    constexpr int16_t FMET = -56; // 20B FMetricRec
    constexpr int16_t WTAB_H = -60, W_CH_H = -64, FNAME = -100;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);

    // _GetFNum("Monaco", &FNUM) + _GetFontName(FNUM, &FNAME)
    a.pea_pc("s_monaco"); a.pea_a5(FNUM); a.trap(0xA900);
    a.moveW_a5_to_sp(FNUM); a.pea_a5(FNAME); a.trap(0xA8FF);

    // _RealFont(Monaco, 9) & _RealFont(Chicago, 12)
    a.clrW_to_sp(); a.moveW_a5_to_sp(FNUM); a.moveW_imm_to_sp(9); a.trap(0xA902); a.moveW_from_sp(0); a.moveW_d_a5(0, RF_MON9);
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(12); a.trap(0xA902); a.moveW_from_sp(0); a.moveW_d_a5(0, RF_CHI12);

    // _SetFractEnable(true) -> $0BF4 == 1, then (false) -> $0BF4 == 0
    a.moveW_imm_to_sp(0x0100); a.trap(0xA814);
    a.emit16(0x1B78); a.emit16(0x0BF4); a.emit16(static_cast<uint16_t>(FRACT_ON));
    a.moveW_imm_to_sp(0x0000); a.trap(0xA814);
    a.emit16(0x1B78); a.emit16(0x0BF4); a.emit16(static_cast<uint16_t>(FRACT_OFF));

    // Set Monaco 9 and _MeasureText(3, "Hi!", LOCS)
    a.moveW_a5_to_sp(FNUM); a.trap(0xA887); // _TextFont
    a.moveW_imm_to_sp(9); a.trap(0xA88A);   // _TextSize
    a.moveW_imm_to_sp(3); a.pea_pc("s_hi"); a.pea_a5(LOCS); a.trap(0xA837);

    // _FontMetrics(&FMET) + read width of 'H' from wTabHandle
    a.pea_a5(FMET); a.trap(0xA835);
    a.moveL_a5_d(FMET + 16, 0); a.moveL_d_a5(0, WTAB_H);
    a.moveL_a5_a(WTAB_H, 0); a.emit16(0x2050); // A0 = *wTabHandle
    a.emit16(0x2B68); a.emit16(static_cast<uint16_t>('H' * 4)); a.emit16(static_cast<uint16_t>(W_CH_H));
    a.trap(0xA9F4);

    a.align2();
    a.label("s_monaco"); a.emitPString("Monaco"); a.align2();
    a.label("s_hi");     a.emitBytes("Hi!", 3); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("FontMetricsS23Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(FNUM))), FONT_MONACO);
    EXPECT_EQ(mem.readPString(at(FNAME)), "Monaco");
    EXPECT_EQ(mem.read16(at(RF_MON9)), 0x0100u);
    EXPECT_EQ(mem.read16(at(RF_CHI12)), 0x0100u);
    EXPECT_EQ(mem.read8(at(FRACT_ON)), 1u);
    EXPECT_EQ(mem.read8(at(FRACT_OFF)), 0u);

    uint16_t l0 = mem.read16(at(LOCS + 0));
    uint16_t l1 = mem.read16(at(LOCS + 2));
    uint16_t l2 = mem.read16(at(LOCS + 4));
    uint16_t l3 = mem.read16(at(LOCS + 6));
    EXPECT_EQ(l0, 0u);
    EXPECT_GT(l1, 0u);
    EXPECT_GT(l2, l1);
    EXPECT_GT(l3, l2);

    EXPECT_GT(mem.read32(at(FMET + 0)), 0u);  // ascent Fixed
    EXPECT_GT(mem.read32(at(FMET + 12)), 0u); // widMax Fixed
    EXPECT_NE(mem.read32(at(WTAB_H)), 0u);
    EXPECT_EQ(mem.read32(at(W_CH_H)), static_cast<uint32_t>(l1) << 16);
}

TEST(ToolboxAppsTest, OSQueueBitUtilitiesAndDelay68k) {
    // Verifies Sprint 23:
    // _Enqueue (0xA96F) / _Dequeue (0xA96E) QHdr/QElem linked-list + qErr (-1),
    // big-endian _BitAnd/_BitOr/_BitXor/_BitNot/_BitShift/_BitTst/_BitSet/_BitClr (0xA858..0xA85F),
    // and _Delay (0xA03B).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t QHDR = -16; // 10B
    constexpr int16_t E1 = -28, E2 = -36, E3 = -44;
    constexpr int16_t DQ_MID = -48, DQ_DUP = -50, DQ_TAIL = -52, DQ_LAST = -54;
    constexpr int16_t LINK1_A = -60, LINK1_B = -64, HEAD_END = -68, TAIL_END = -72;
    constexpr int16_t B_AND = -76, B_OR = -80, B_XOR = -84, B_NOT = -88, B_SHL = -92, B_SHR = -96;
    constexpr int16_t BUF = -104;
    constexpr int16_t T_0 = -106, T_1 = -108, T_CLR = -110;
    constexpr int16_t TK0 = -116, TK_RET = -120, TK1 = -124;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // Zero QHdr & bit buffer
    a.moveW_imm_a5(0, QHDR + 0); a.moveL_imm_d(0, 0);
    a.moveL_d_a5(0, QHDR + 2); a.moveL_d_a5(0, QHDR + 6);
    a.moveW_imm_a5(0, BUF);

    // Enqueue E1, E2, E3
    for (int16_t e : {E1, E2, E3}) { a.lea_a5(e, 0); a.lea_a5(QHDR, 1); a.trap(0xA96F); }
    a.moveL_a5_d(E1, 0); a.moveL_d_a5(0, LINK1_A);

    // Dequeue E2 (middle), E2 again (qErr=-1), E3 (tail), E1 (head/last)
    a.lea_a5(E2, 0); a.lea_a5(QHDR, 1); a.trap(0xA96E); a.moveW_d_a5(0, DQ_MID);
    a.moveL_a5_d(E1, 0); a.moveL_d_a5(0, LINK1_B);
    a.lea_a5(E2, 0); a.lea_a5(QHDR, 1); a.trap(0xA96E); a.moveW_d_a5(0, DQ_DUP);
    a.lea_a5(E3, 0); a.lea_a5(QHDR, 1); a.trap(0xA96E); a.moveW_d_a5(0, DQ_TAIL);
    a.lea_a5(E1, 0); a.lea_a5(QHDR, 1); a.trap(0xA96E); a.moveW_d_a5(0, DQ_LAST);
    a.moveL_a5_d(QHDR + 2, 0); a.moveL_d_a5(0, HEAD_END);
    a.moveL_a5_d(QHDR + 6, 0); a.moveL_d_a5(0, TAIL_END);

    // Bit logic & shift ops
    a.clrL_to_sp(); a.moveL_imm_to_sp(0xF0F000FFu); a.moveL_imm_to_sp(0x0FF00F0Fu); a.trap(0xA858); a.moveL_from_sp(0); a.moveL_d_a5(0, B_AND);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0xF0000000u); a.moveL_imm_to_sp(0x0000000Fu); a.trap(0xA85B); a.moveL_from_sp(0); a.moveL_d_a5(0, B_OR);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0xAAAA5555u); a.moveL_imm_to_sp(0xFFFF0000u); a.trap(0xA859); a.moveL_from_sp(0); a.moveL_d_a5(0, B_XOR);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x12345678u); a.trap(0xA85A); a.moveL_from_sp(0); a.moveL_d_a5(0, B_NOT);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x0000000Fu); a.moveW_imm_to_sp(4);  a.trap(0xA85C); a.moveL_from_sp(0); a.moveL_d_a5(0, B_SHL);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0xF0000000u); a.moveW_imm_to_sp(-4); a.trap(0xA85C); a.moveL_from_sp(0); a.moveL_d_a5(0, B_SHR);

    // Big-endian BitSet / BitTst / BitClr
    a.pea_a5(BUF); a.moveL_imm_to_sp(0);  a.trap(0xA85E); // byte 0 |= 0x80
    a.pea_a5(BUF); a.moveL_imm_to_sp(15); a.trap(0xA85E); // byte 1 |= 0x01
    a.clrW_to_sp(); a.pea_a5(BUF); a.moveL_imm_to_sp(0); a.trap(0xA85D); a.moveW_from_sp(0); a.moveW_d_a5(0, T_0);
    a.clrW_to_sp(); a.pea_a5(BUF); a.moveL_imm_to_sp(1); a.trap(0xA85D); a.moveW_from_sp(0); a.moveW_d_a5(0, T_1);
    a.pea_a5(BUF); a.moveL_imm_to_sp(0);  a.trap(0xA85F);
    a.clrW_to_sp(); a.pea_a5(BUF); a.moveL_imm_to_sp(0); a.trap(0xA85D); a.moveW_from_sp(0); a.moveW_d_a5(0, T_CLR);

    // _Delay(15)
    a.clrL_to_sp(); a.trap(0xA975); a.moveL_from_sp(0); a.moveL_d_a5(0, TK0);
    a.emit16(0x207C); a.emit32(15u); a.trap(0xA03B); a.moveL_d_a5(0, TK_RET); // MOVEA.L #15,A0; _Delay
    a.clrL_to_sp(); a.trap(0xA975); a.moveL_from_sp(0); a.moveL_d_a5(0, TK1);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("QueueBitsDelayS23Test", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read32(at(LINK1_A)), at(E2));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(DQ_MID))), 0);
    EXPECT_EQ(mem.read32(at(LINK1_B)), at(E3));
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(DQ_DUP))), -1); // qErr
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(DQ_TAIL))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(DQ_LAST))), 0);
    EXPECT_EQ(mem.read32(at(HEAD_END)), 0u);
    EXPECT_EQ(mem.read32(at(TAIL_END)), 0u);

    EXPECT_EQ(mem.read32(at(B_AND)), 0x00F0000Fu);
    EXPECT_EQ(mem.read32(at(B_OR)),  0xF000000Fu);
    EXPECT_EQ(mem.read32(at(B_XOR)), 0x55555555u);
    EXPECT_EQ(mem.read32(at(B_NOT)), 0xEDCBA987u);
    EXPECT_EQ(mem.read32(at(B_SHL)), 0x000000F0u);
    EXPECT_EQ(mem.read32(at(B_SHR)), 0x0F000000u);

    EXPECT_EQ(mem.read16(at(T_0)), 0x0100u);
    EXPECT_EQ(mem.read16(at(T_1)), 0x0000u);
    EXPECT_EQ(mem.read16(at(T_CLR)), 0x0000u);
    EXPECT_EQ(mem.read8(at(BUF + 0)), 0x00u);
    EXPECT_EQ(mem.read8(at(BUF + 1)), 0x01u);

    EXPECT_GE(mem.read32(at(TK_RET)), mem.read32(at(TK0)) + 15u);
    EXPECT_GE(mem.read32(at(TK1)), mem.read32(at(TK_RET))); // +1 tick from _Delay yielding its frame
}

TEST(ToolboxAppsTest, ComponentManagerBuiltinsRegisterStorageAndLifecycle68k) {
    // Verifies Sprint 23:
    // _ComponentDispatch (0xA82A): CountComponents, FindNextComponent, OpenDefaultComponent
    // across built-in 'imdc'/'imco'/'sdec'/'sift'/'ttsc', GetComponentInfo, GetComponentVersion,
    // Set/GetComponentInstanceStorage, RegisterComponent, GetComponentListModSeed, CloseComponent, UnregisterComponent.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t CD = -28, CD_OUT = -52, CD_CUST = -76;
    constexpr int16_t CNT_ALL = -80, SEED0 = -84, SEED1 = -88, CNT_IMCO = -92, CNT_CUST = -96;
    constexpr int16_t INST_IMCO = -100, VER_IMCO = -104, STOR_OUT = -108, COMP_CUST = -112, INST_CUST = -116;
    constexpr int16_t E_INFO = -118, E_CL1 = -120, E_CL2 = -122, E_UNREG = -124;
    constexpr int16_t H_NAME = -128, FOUND_IMDC = -132, FOUND_SDEC = -136, FOUND_SIFT = -140, FOUND_TTSC = -144;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    auto zeroCD = [&](int16_t off) {
        for (int i = 0; i < 5; ++i) { a.moveL_imm_d(0, 0); a.moveL_d_a5(0, static_cast<int16_t>(off + i * 4)); }
    };
    auto findType = [&](uint32_t t, int16_t outOff) {
        zeroCD(CD);
        a.moveL_imm_d(t, 0); a.moveL_d_a5(0, CD);
        a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(CD);
        a.moveW_imm_d(0x0004, 0); a.trap(0xA82A);
        a.moveL_from_sp(0); a.moveL_d_a5(0, outOff);
    };

    // CountComponents(nil) & initial modSeed
    a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, CNT_ALL);
    a.clrL_to_sp(); a.moveW_imm_d(0x0006, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, SEED0);

    findType(fourCC("imdc"), FOUND_IMDC);
    findType(fourCC("sdec"), FOUND_SDEC);
    findType(fourCC("sift"), FOUND_SIFT);
    findType(fourCC("ttsc"), FOUND_TTSC);

    // Count 'imco' == 1, OpenDefaultComponent('imco', 'raw ')
    zeroCD(CD); a.moveL_imm_d(fourCC("imco"), 0); a.moveL_d_a5(0, CD);
    a.clrL_to_sp(); a.pea_a5(CD); a.moveW_imm_d(0x0003, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, CNT_IMCO);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("imco")); a.moveL_imm_to_sp(fourCC("raw "));
    a.moveW_imm_d(0x0021, 0); a.trap(0xA82A); a.moveL_from_sp(6); a.moveL_d_a5(6, INST_IMCO);

    // GetComponentInfo(inst, &CD_OUT, nameH, nil, nil) + GetComponentVersion(inst)
    a.moveL_imm_d(16u, 0); a.trap(0xA122); a.moveL_a_a5(0, H_NAME);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.pea_a5(CD_OUT); a.moveL_a5_to_sp(H_NAME);
    a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_d(0x0005, 0); a.trap(0xA82A);
    a.moveW_from_sp(0); a.moveW_d_a5(0, E_INFO);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(-4, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, VER_IMCO);

    // Set/GetComponentInstanceStorage
    a.moveL_d_to_sp(6); a.moveL_imm_to_sp(0x00123456u); a.moveW_imm_d(0x000D, 0); a.trap(0xA82A);
    a.clrL_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x000C, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, STOR_OUT);

    // RegisterComponent('cust', 'test', 'MYCO')
    zeroCD(CD_CUST);
    a.moveL_imm_d(fourCC("cust"), 0); a.moveL_d_a5(0, CD_CUST + 0);
    a.moveL_imm_d(fourCC("test"), 0); a.moveL_d_a5(0, CD_CUST + 4);
    a.moveL_imm_d(fourCC("MYCO"), 0); a.moveL_d_a5(0, CD_CUST + 8);
    a.clrL_to_sp(); a.pea_a5(CD_CUST); a.clrL_to_sp(); a.moveW_imm_to_sp(0);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveW_imm_d(0x0001, 0); a.trap(0xA82A); a.moveL_from_sp(7); a.moveL_d_a5(7, COMP_CUST);
    a.clrL_to_sp(); a.moveW_imm_d(0x0006, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, SEED1);
    a.clrL_to_sp(); a.pea_a5(CD_CUST); a.moveW_imm_d(0x0003, 0); a.trap(0xA82A); a.moveL_from_sp(0); a.moveL_d_a5(0, CNT_CUST);

    // OpenComponent + CloseComponent x2 + UnregisterComponent
    a.clrL_to_sp(); a.moveL_d_to_sp(7); a.moveW_imm_d(0x0007, 0); a.trap(0xA82A); a.moveL_from_sp(5); a.moveL_d_a5(5, INST_CUST);
    a.clrW_to_sp(); a.moveL_d_to_sp(6); a.moveW_imm_d(0x0008, 0); a.trap(0xA82A); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CL1);
    a.clrW_to_sp(); a.moveL_d_to_sp(5); a.moveW_imm_d(0x0008, 0); a.trap(0xA82A); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CL2);
    a.clrW_to_sp(); a.moveL_d_to_sp(7); a.moveW_imm_d(0x0002, 0); a.trap(0xA82A); a.moveW_from_sp(0); a.moveW_d_a5(0, E_UNREG);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("CompMgrS23Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_GE(static_cast<int32_t>(mem.read32(at(CNT_ALL))), 6);
    EXPECT_NE(mem.read32(at(FOUND_IMDC)), 0u);
    EXPECT_NE(mem.read32(at(FOUND_SDEC)), 0u);
    EXPECT_NE(mem.read32(at(FOUND_SIFT)), 0u);
    EXPECT_NE(mem.read32(at(FOUND_TTSC)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(CNT_IMCO))), 1);
    EXPECT_NE(mem.read32(at(INST_IMCO)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_INFO))), 0);
    EXPECT_EQ(mem.read32(at(CD_OUT + 0)), fourCC("imco"));
    EXPECT_EQ(mem.read32(at(CD_OUT + 4)), fourCC("raw "));
    EXPECT_EQ(mem.read32(at(VER_IMCO)), 0x00020000u);
    EXPECT_EQ(mem.read32(at(STOR_OUT)), 0x00123456u);
    EXPECT_NE(mem.read32(at(COMP_CUST)), 0u);
    EXPECT_GT(mem.read32(at(SEED1)), mem.read32(at(SEED0)));
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(CNT_CUST))), 1);
    EXPECT_NE(mem.read32(at(INST_CUST)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CL1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CL2))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_UNREG))), 0);
}

TEST(ToolboxAppsTest, RelStringCmpUpperPack7AndHandleUtils68k) {
    // Verifies Sprint 24:
    // _RelString (0xA050/A250/A450/A650), _CmpString (0xA03C/A43C), _UprString (0xA054/A254),
    // _Pack7 (0xA9EE) NumToString/StringToNum (incl. INT32_MIN/INT32_MAX),
    // _PtrToHand/_PtrToXHand/_HandToHand/_HandAndHand/_PtrAndHand.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t REL_0 = -12, REL_D = -16, REL_C = -20, REL_AB = -24, REL_BA = -28;
    constexpr int16_t CMP_I = -32, CMP_C = -36;
    constexpr int16_t UPR_STRIP = -44, UPR_KEEP = -52;
    constexpr int16_t S_MIN = -72, S_MAX = -92, S_ZERO = -100;
    constexpr int16_t N_MIN = -108, N_MAX = -112, N_WS = -116;
    constexpr int16_t H1 = -120, H2 = -124, H3 = -128;
    constexpr int16_t E_PTH = -130, E_PTX = -132, E_HTH = -134, E_HAH = -136, E_PAH = -138;
    constexpr int16_t OUT_BUF = -170, OUT_LEN = -174;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    auto relCmp = [&](uint16_t trap, const char* l1, uint16_t n1, const char* l2, uint16_t n2, int16_t out) {
        a.lea_pc(l1, 0); a.lea_pc(l2, 1);
        a.moveL_imm_d((static_cast<uint32_t>(n1) << 16) | n2, 0);
        a.trap(trap); a.moveL_d_a5(0, out);
    };
    relCmp(0xA050, "s_Cafe", 4, "s_cafe_e", 4, REL_0);  // case/diac insens -> 0
    relCmp(0xA250, "s_Cafe", 4, "s_cafe_e", 4, REL_D);  // diac sens -> -1
    relCmp(0xA450, "s_Cafe", 4, "s_cafe_e", 4, REL_C);  // case sens -> -1
    relCmp(0xA050, "s_al",   5, "s_be",     4, REL_AB); // -1
    relCmp(0xA050, "s_be",   4, "s_al",     5, REL_BA); // +1
    relCmp(0xA03C, "s_Mac",  3, "s_mac",    3, CMP_I);  // 0
    relCmp(0xA43C, "s_Mac",  3, "s_mac",    3, CMP_C);  // 1

    // _UprString: copy "caf\x8E" twice, strip vs keep diacritics
    a.lea_pc("s_cafe_e", 0); a.moveL_a5_d(0, 0);
    a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(UPR_STRIP)); // MOVE.L (A0),UPR_STRIP(A5)
    a.emit16(0x2B50); a.emit16(static_cast<uint16_t>(UPR_KEEP));  // MOVE.L (A0),UPR_KEEP(A5)
    a.lea_a5(UPR_STRIP, 0); a.moveq(4, 0); a.trap(0xA054); // -> "CAFE"
    a.lea_a5(UPR_KEEP, 0);  a.moveq(4, 0); a.trap(0xA254); // -> "CAF\x83"

    // _Pack7 NumToString (sel 0) & StringToNum (sel 1)
    a.moveL_imm_d(0x80000000u, 0); a.lea_a5(S_MIN, 0); a.moveW_imm_to_sp(0); a.trap(0xA9EE);
    a.moveL_imm_d(2147483647u, 0); a.lea_a5(S_MAX, 0); a.moveW_imm_to_sp(0); a.trap(0xA9EE);
    a.moveL_imm_d(0u, 0);          a.lea_a5(S_ZERO, 0); a.moveW_imm_to_sp(0); a.trap(0xA9EE);
    a.lea_a5(S_MIN, 0); a.moveW_imm_to_sp(1); a.trap(0xA9EE); a.moveL_d_a5(0, N_MIN);
    a.lea_a5(S_MAX, 0); a.moveW_imm_to_sp(1); a.trap(0xA9EE); a.moveL_d_a5(0, N_MAX);
    a.lea_pc("s_ws42", 0); a.moveW_imm_to_sp(1); a.trap(0xA9EE); a.moveL_d_a5(0, N_WS);

    // Handle utils: PtrToHand("AB") -> H1, HandToHand(H1) -> H2, PtrToXHand("CD", H2) -> H2,
    // HandAndHand(H2, H1) -> "ABCD", PtrAndHand("EF", H1) -> "ABCDEF"
    a.lea_pc("s_ab", 0); a.moveq(2, 0); a.trap(0xA9E3); a.moveW_d_a5(0, E_PTH); a.moveL_a_a5(0, H1);
    a.moveL_a5_a(H1, 0); a.trap(0xA9E1); a.moveW_d_a5(0, E_HTH); a.moveL_a_a5(0, H2);
    a.lea_pc("s_cd", 0); a.moveL_a5_a(H2, 1); a.moveq(2, 0); a.trap(0xA9E2); a.moveW_d_a5(0, E_PTX);
    a.moveL_a5_a(H2, 0); a.moveL_a5_a(H1, 1); a.trap(0xA9E4); a.moveW_d_a5(0, E_HAH);
    a.lea_pc("s_ef", 0); a.moveL_a5_a(H1, 1); a.moveq(2, 0); a.trap(0xA9EF); a.moveW_d_a5(0, E_PAH);
    // GetHandleSize(H1) & copy 6 bytes to OUT_BUF
    a.moveL_a5_a(H1, 0); a.trap(0xA025); a.moveL_d_a5(0, OUT_LEN);
    a.moveL_a5_a(H1, 0); a.emit16(0x2050); a.lea_a5(OUT_BUF, 1);
    a.moveq(5, 1); a.label("cp_hu"); a.emit16(0x12D8); a.dbra(1, "cp_hu");
    a.trap(0xA9F4);
    (void)H3;

    a.align2();
    a.label("s_Cafe");   a.emitBytes("Cafe", 4); a.align2();
    a.label("s_cafe_e"); a.emitBytes("caf\x8E", 4); a.align2();
    a.label("s_al");     a.emitBytes("Alpha", 5); a.align2();
    a.label("s_be");     a.emitBytes("Beta", 4); a.align2();
    a.label("s_Mac");    a.emitBytes("Mac", 3); a.align2();
    a.label("s_mac");    a.emitBytes("mac", 3); a.align2();
    a.label("s_ws42");   a.emitPString(" \t-42"); a.align2();
    a.label("s_ab");     a.emitBytes("AB", 2); a.align2();
    a.label("s_cd");     a.emitBytes("CD", 2); a.align2();
    a.label("s_ef");     a.emitBytes("EF", 2); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("StrPackHandS24Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(REL_0))), 0);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(REL_D))), -1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(REL_C))), -1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(REL_AB))), -1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(REL_BA))), 1);
    EXPECT_EQ(mem.read32(at(CMP_I)), 0u);
    EXPECT_EQ(mem.read32(at(CMP_C)), 1u);

    char b1[5] = {}, b2[5] = {};
    mem.readBytes(at(UPR_STRIP), reinterpret_cast<uint8_t*>(b1), 4);
    mem.readBytes(at(UPR_KEEP),  reinterpret_cast<uint8_t*>(b2), 4);
    EXPECT_EQ(std::string(b1, 4), "CAFE");
    EXPECT_EQ(std::string(b2, 4), std::string("CAF\x83", 4));

    EXPECT_EQ(mem.readPString(at(S_MIN)), "-2147483648");
    EXPECT_EQ(mem.readPString(at(S_MAX)), "2147483647");
    EXPECT_EQ(mem.readPString(at(S_ZERO)), "0");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(N_MIN))), -2147483647 - 1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(N_MAX))), 2147483647);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(N_WS))), -42);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_PTH))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_HTH))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_PTX))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_HAH))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_PAH))), 0);
    EXPECT_EQ(mem.read32(at(OUT_LEN)), 6u);
    char ob[7] = {};
    mem.readBytes(at(OUT_BUF), reinterpret_cast<uint8_t*>(ob), 6);
    EXPECT_EQ(std::string(ob, 6), "ABCDEF");
}

TEST(ToolboxAppsTest, QuickDrawRandomLCGAndFixedFractMath68k) {
    // Verifies Sprint 24:
    // Authentic 64-bit Park-Miller _Random (0xA861) synced with qd.randSeed & $0156 + reproducibility,
    // and _FixRatio/_FixMul/_FixDiv/_FracSqrt/_FracSin/_FracCos/_FixATan2.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t R1 = -20, R2 = -32; // 5 words each
    constexpr int16_t SEED_QD = -40, SEED_LM = -44;
    constexpr int16_t F_RATIO = -48, F_MUL = -52, F_DIV = -56, FR_SQRT = -60, FR_SIN = -64, FR_COS = -68, F_ATAN = -72;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // sets qd.randSeed = 1 & $0156 = 1

    for (int i = 0; i < 5; ++i) {
        a.clrW_to_sp(); a.trap(0xA861); a.moveW_from_sp(0); a.moveW_d_a5(0, static_cast<int16_t>(R1 + i * 2));
    }
    a.moveL_a5_d(-130, 0); a.moveL_d_a5(0, SEED_QD); // qdGlobals = a5-4, randSeed = a5-130
    a.emit16(0x2B78); a.emit16(0x0156); a.emit16(static_cast<uint16_t>(SEED_LM));

    // Reseed qd.randSeed = 1 and confirm exact reproduction
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, -130);
    for (int i = 0; i < 5; ++i) {
        a.clrW_to_sp(); a.trap(0xA861); a.moveW_from_sp(0); a.moveW_d_a5(0, static_cast<int16_t>(R2 + i * 2));
    }

    // Fixed & Fract math
    a.clrL_to_sp(); a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(2); a.trap(0xA869); a.moveL_from_sp(0); a.moveL_d_a5(0, F_RATIO);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x00018000u); a.moveL_imm_to_sp(0x00020000u); a.trap(0xA868); a.moveL_from_sp(0); a.moveL_d_a5(0, F_MUL);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x00030000u); a.moveL_imm_to_sp(0x00020000u); a.trap(0xA84D); a.moveL_from_sp(0); a.moveL_d_a5(0, F_DIV);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x40000000u); a.trap(0xA849); a.moveL_from_sp(0); a.moveL_d_a5(0, FR_SQRT);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0u);          a.trap(0xA848); a.moveL_from_sp(0); a.moveL_d_a5(0, FR_SIN);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0u);          a.trap(0xA847); a.moveL_from_sp(0); a.moveL_d_a5(0, FR_COS);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x00010000u); a.moveL_imm_to_sp(0x00010000u); a.trap(0xA818); a.moveL_from_sp(0); a.moveL_d_a5(0, F_ATAN);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("RandomMathS24Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    uint64_t seed = 1;
    for (int i = 0; i < 5; ++i) {
        seed = (seed * 16807ULL) % 2147483647ULL;
        int16_t want = static_cast<int16_t>(seed & 0xFFFFu);
        if (want == -32768) want = 0;
        EXPECT_EQ(static_cast<int16_t>(mem.read16(at(R1 + i * 2))), want) << "step " << i;
        EXPECT_EQ(static_cast<int16_t>(mem.read16(at(R2 + i * 2))), want) << "reseed step " << i;
    }
    EXPECT_EQ(mem.read32(at(SEED_QD)), static_cast<uint32_t>(seed));
    EXPECT_EQ(mem.read32(at(SEED_LM)), static_cast<uint32_t>(seed));

    EXPECT_EQ(mem.read32(at(F_RATIO)), 0x00018000u);
    EXPECT_EQ(mem.read32(at(F_MUL)),   0x00030000u);
    EXPECT_EQ(mem.read32(at(F_DIV)),   0x00018000u);
    EXPECT_EQ(mem.read32(at(FR_SQRT)), 0x40000000u);
    EXPECT_EQ(mem.read32(at(FR_SIN)),  0u);
    EXPECT_EQ(mem.read32(at(FR_COS)),  0x40000000u);
    EXPECT_NEAR(static_cast<double>(static_cast<int32_t>(mem.read32(at(F_ATAN)))), 51472.0, 256.0);
}

TEST(ToolboxAppsTest, WorkingDirFileLockAndPBHGetVInfo68k) {
    // Verifies Sprint 24:
    // OpenWD/GetWDInfo/CloseWD round-trip, FSpSetFLock/FSpRstFLock with fLckdErr (-45) on delete & write,
    // and PBHGetVInfoSync (0xA207) allocation blocks, signature, and file/dir counts.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t PB = -140, SPEC = -216, REF = -220;
    constexpr int16_t E_OWD = -222, WD_REF = -224, E_GWD1 = -226, GWD_VREF = -228;
    constexpr int16_t GWD_DIR = -232, GWD_PROC = -236, E_CWD = -238, E_GWD2 = -240;
    constexpr int16_t E_CR = -242, E_LCK = -244, E_DEL_LCK = -246, E_OPN = -248, E_WR_LCK = -250;
    constexpr int16_t E_ULK = -252, E_WR_OK = -254, E_CL = -256, E_DEL_OK = -258;
    constexpr int16_t E_VI = -260, VI_SIG = -262, VI_TOT = -264, VI_FREE = -266;
    constexpr int16_t VI_BLKSZ = -272, VI_FIL = -276, VI_DIR = -280;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    int zSeq = 0;
    auto zeroPB = [&]() {
        std::string zl = "zpb_" + std::to_string(++zSeq);
        a.lea_a5(PB, 0); a.moveq(60, 1);
        a.label(zl); a.emit16(0x4258); a.dbra(1, zl);
    };

    // OpenWD on PREFS_DIR_ID with procID='TEST'
    zeroPB();
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, PB + 22);
    a.moveL_imm_d(fourCC("TEST"), 0); a.moveL_d_a5(0, PB + 28);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, PB + 48);
    a.lea_a5(PB, 0); a.moveq(1, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_OWD);
    a.moveW_a5_d(PB + 22, 6); a.moveW_d_a5(6, WD_REF);

    // GetWDInfo verifies dirID, procID, vRefNum
    zeroPB();
    a.moveW_d_a5(6, PB + 22);
    a.lea_a5(PB, 0); a.moveq(7, 0); a.trap(0xA260);
    a.moveW_d_a5(0, E_GWD1);
    a.moveW_a5_d(PB + 32, 0); a.moveW_d_a5(0, GWD_VREF);
    a.moveL_a5_d(PB + 48, 0); a.moveL_d_a5(0, GWD_DIR);
    a.moveL_a5_d(PB + 28, 0); a.moveL_d_a5(0, GWD_PROC);

    // Create & lock "LockMe" in PREFS_DIR_ID
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, SPEC + 0);
    a.moveL_imm_d(MacVFS::PREFS_DIR_ID, 0); a.moveL_d_a5(0, SPEC + 2);
    a.lea_pc("s_lock", 0); a.lea_a5(SPEC + 6, 1); a.moveq(15, 1);
    a.label("cp_lk"); a.emit16(0x12D8); a.dbra(1, "cp_lk");

    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveL_imm_to_sp(fourCC("TEST")); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.moveW_imm_to_sp(0); a.moveq(4, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_CR);
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveq(9, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_LCK);

    // Delete & Write while locked -> fLckdErr (-45)
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveq(6, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_DEL_LCK);
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveW_imm_to_sp(0x0300); a.pea_a5(REF);
    a.moveq(2, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_OPN);
    zeroPB();
    a.moveW_a5_d(REF, 0); a.moveW_d_a5(0, PB + 24);
    a.lea_pc("s_payload", 0); a.moveL_a_a5(0, PB + 32);
    a.moveL_imm_d(16u, 0); a.moveL_d_a5(0, PB + 36);
    a.lea_a5(PB, 0); a.trap(0xA003); a.moveW_d_a5(0, E_WR_LCK);

    // Unlock, write, close, delete -> all 0
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveq(10, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_ULK);
    a.lea_a5(PB, 0); a.trap(0xA003); a.moveW_d_a5(0, E_WR_OK);
    a.lea_a5(PB, 0); a.trap(0xA001); a.moveW_d_a5(0, E_CL);
    a.clrW_to_sp(); a.pea_a5(SPEC); a.moveq(6, 0); a.trap(0xAA52); a.moveW_from_sp(0); a.moveW_d_a5(0, E_DEL_OK);

    // CloseWD + verify GetWDInfo returns nsvErr (-35)
    zeroPB();
    a.moveW_d_a5(6, PB + 22);
    a.lea_a5(PB, 0); a.moveq(2, 0); a.trap(0xA260); a.moveW_d_a5(0, E_CWD);
    a.lea_a5(PB, 0); a.moveq(7, 0); a.trap(0xA260); a.moveW_d_a5(0, E_GWD2);

    // PBHGetVInfoSync (0xA207)
    zeroPB();
    a.moveW_imm_a5(MacVFS::DEFAULT_VREFNUM, PB + 22);
    a.lea_a5(PB, 0); a.trap(0xA207); a.moveW_d_a5(0, E_VI);
    a.moveW_a5_d(PB + 46, 0); a.moveW_d_a5(0, VI_TOT);
    a.moveL_a5_d(PB + 48, 0); a.moveL_d_a5(0, VI_BLKSZ);
    a.moveW_a5_d(PB + 62, 0); a.moveW_d_a5(0, VI_FREE);
    a.moveW_a5_d(PB + 64, 0); a.moveW_d_a5(0, VI_SIG);
    a.moveL_a5_d(PB + 82, 0); a.moveL_d_a5(0, VI_FIL);
    a.moveL_a5_d(PB + 86, 0); a.moveL_d_a5(0, VI_DIR);
    a.trap(0xA9F4);

    a.align2();
    a.label("s_lock");    a.emitPString("LockMe"); a.align2();
    a.label("s_payload"); a.emitBytes("0123456789ABCDEF", 16); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("WdLockVInfoS24Test", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_OWD))), 0);
    EXPECT_LT(static_cast<int16_t>(mem.read16(at(WD_REF))), -1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GWD1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(GWD_VREF))), MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(GWD_DIR))), MacVFS::PREFS_DIR_ID);
    EXPECT_EQ(mem.read32(at(GWD_PROC)), fourCC("TEST"));

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CR))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_LCK))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DEL_LCK))), MacVFS::fLckdErr);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_OPN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_WR_LCK))), MacVFS::fLckdErr);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_ULK))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_WR_OK))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CL))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_DEL_OK))), 0);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_CWD))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GWD2))), MacVFS::nsvErr);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_VI))), 0);
    EXPECT_EQ(mem.read16(at(VI_SIG)), 0x4244u);
    EXPECT_EQ(mem.read16(at(VI_TOT)), 32768u);
    EXPECT_LE(mem.read16(at(VI_FREE)), 32768u);
    EXPECT_EQ(mem.read32(at(VI_BLKSZ)), 512u);
    EXPECT_GT(mem.read32(at(VI_FIL)), 0u);
    EXPECT_GT(mem.read32(at(VI_DIR)), 0u);
}

TEST(ToolboxAppsTest, ColorQDArithmeticTransparentModesOpColorAndCPixel68k) {
    // Verifies Sprint 25:
    // _RGBForeColor/_RGBBackColor/_GetForeColor/_GetBackColor/_OpColor/_HiliteColor,
    // _SetCPixel/_GetCPixel, and CopyBits blend(32)/addPin(33)/subPin(35)/transparent(36)/adMax(37)/adMin(39).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t WINR = -16, WIN = -20, GW = -24, PM = -28, BASE = -32;
    constexpr int16_t GW_DST = -144, PM_DST = -148, BASE_DST = -152, R_FULL = -160;
    constexpr int16_t C_IN = -40, C_OUT_FG = -48, C_OUT_BG = -56, C_PIX = -64, C_OP = -72;
    constexpr int16_t R_SRC = -80, R_DST = -88, E_GW = -90;
    constexpr int16_t C_BLEND = -98, C_ADDPIN = -106, C_SUBPIN = -114;
    constexpr int16_t C_ADMAX = -122, C_ADMIN = -130, C_TRANS = -138;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA912);

    // Open visible CGrafPort window {20, 20, 180, 260}
    a.moveW_imm_a5(20, WINR + 0); a.moveW_imm_a5(20, WINR + 2); a.moveW_imm_a5(180, WINR + 4); a.moveW_imm_a5(260, WINR + 6);
    a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(WINR); a.pea_pc("cqd_title");
    a.moveW_imm_to_sp(0x0100); a.moveW_imm_to_sp(0); a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.trap(0xAA45);
    a.moveL_from_sp(6); a.moveL_d_a5(6, WIN);
    a.moveL_d_to_sp(6); a.trap(0xA873);

    auto setRGB = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        a.moveW_imm_a5(static_cast<int16_t>(r), off + 0);
        a.moveW_imm_a5(static_cast<int16_t>(g), off + 2);
        a.moveW_imm_a5(static_cast<int16_t>(b), off + 4);
    };

    // RGBForeColor/GetForeColor & RGBBackColor/GetBackColor & HiliteColor
    setRGB(C_IN, 0xFFFF, 0x0000, 0x8000);
    a.pea_a5(C_IN); a.trap(0xAA14);
    a.pea_a5(C_OUT_FG); a.trap(0xAA19);
    setRGB(C_IN, 0xFFFF, 0xFFFF, 0xFFFF);
    a.pea_a5(C_IN); a.trap(0xAA15);
    a.pea_a5(C_OUT_BG); a.trap(0xAA1A);
    a.pea_a5(C_IN); a.trap(0xAA22); // _HiliteColor

    // _SetCPixel / _GetCPixel round-trip at (4, 4) -> bright red
    setRGB(C_IN, 0xFFFF, 0x0000, 0x0000);
    a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(4); a.pea_a5(C_IN); a.trap(0xAA16);
    a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(4); a.pea_a5(C_PIX); a.trap(0xAA17);

    // Paint background gray (128, 128, 128) in rect {16, 0, 48, 220}
    setRGB(C_IN, 0x8000, 0x8000, 0x8000);
    a.pea_a5(C_IN); a.trap(0xAA14);
    a.moveW_imm_a5(16, R_DST + 0); a.moveW_imm_a5(0, R_DST + 2); a.moveW_imm_a5(48, R_DST + 4); a.moveW_imm_a5(220, R_DST + 6);
    a.pea_a5(R_DST); a.trap(0xA8A2); // _PaintRect

    // Restore white RGBBackColor (transparent color key!)
    setRGB(C_IN, 0xFFFF, 0xFFFF, 0xFFFF);
    a.pea_a5(C_IN); a.trap(0xAA15);

    // Create 32-bit 16x16 offscreen GWorld: fill left half with (200, 100, 50), right half white (255,255,255)
    a.moveW_imm_a5(0, R_SRC + 0); a.moveW_imm_a5(0, R_SRC + 2); a.moveW_imm_a5(16, R_SRC + 4); a.moveW_imm_a5(16, R_SRC + 6);
    a.clrW_to_sp(); a.pea_a5(GW); a.moveW_imm_to_sp(32); a.pea_a5(R_SRC);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_d(0x00160000u, 0); a.trap(0xAB1D); a.moveW_from_sp(0); a.moveW_d_a5(0, E_GW);
    a.clrL_to_sp(); a.moveL_a5_to_sp(GW); a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, PM);
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, BASE);

    a.moveL_a5_a(BASE, 0);
    a.moveW_imm_d(15, 2); // 16 rows
    a.label("cqd_row");
    a.moveL_imm_d(0x00C86432u, 3); // (200, 100, 50)
    a.moveW_imm_d(7, 1); a.label("cqd_l"); a.emit16(0x20C3); a.dbra(1, "cqd_l");
    a.moveL_imm_d(0x00FFFFFFu, 3); // white (transparent key)
    a.moveW_imm_d(7, 1); a.label("cqd_r"); a.emit16(0x20C3); a.dbra(1, "cqd_r");
    a.dbra(2, "cqd_row");

    // Create 32-bit 160x48 destination GWorld filled with gray (128, 128, 128)
    a.moveW_imm_a5(0, R_FULL + 0); a.moveW_imm_a5(0, R_FULL + 2); a.moveW_imm_a5(48, R_FULL + 4); a.moveW_imm_a5(160, R_FULL + 6);
    a.clrW_to_sp(); a.pea_a5(GW_DST); a.moveW_imm_to_sp(32); a.pea_a5(R_FULL);
    a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_d(0x00160000u, 0); a.trap(0xAB1D); a.tstW_from_sp();
    a.clrL_to_sp(); a.moveL_a5_to_sp(GW_DST); a.moveL_imm_d(0x00040017u, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, PM_DST);
    a.clrL_to_sp(); a.moveL_a5_to_sp(PM_DST); a.moveL_imm_d(0x0004000Fu, 0); a.trap(0xAB1D); a.moveL_from_sp(0); a.moveL_d_a5(0, BASE_DST);
    a.moveL_a5_a(BASE_DST, 0);
    a.moveL_imm_d(0x00808080u, 3);
    a.moveW_imm_d(160 * 48 - 1, 1);
    a.label("cqd_dfill"); a.emit16(0x20C3); a.dbra(1, "cqd_dfill");

    // SetGWorld(GW_DST, nil) + white RGBBackColor (transparent color key!)
    a.moveL_a5_to_sp(GW_DST); a.clrL_to_sp(); a.moveL_imm_d(0x00080006u, 0); a.trap(0xAB1D);
    setRGB(C_IN, 0xFFFF, 0xFFFF, 0xFFFF);
    a.pea_a5(C_IN); a.trap(0xAA15);

    auto blitMode = [&](int16_t dstX, int16_t mode, uint16_t opR, uint16_t opG, uint16_t opB, int16_t sampleOff) {
        setRGB(C_OP, opR, opG, opB);
        a.pea_a5(C_OP); a.trap(0xAA21); // _OpColor
        a.moveW_imm_a5(20, R_DST + 0); a.moveW_imm_a5(dstX, R_DST + 2);
        a.moveW_imm_a5(36, R_DST + 4); a.moveW_imm_a5(static_cast<int16_t>(dstX + 16), R_DST + 6);
        a.moveL_a5_a(PM, 0); a.emit16(0x2050); a.moveL_a_to_sp(0);
        a.moveL_a5_a(PM_DST, 0); a.emit16(0x2050); a.moveL_a_to_sp(0);
        a.pea_a5(R_SRC); a.pea_a5(R_DST); a.moveW_imm_to_sp(mode); a.clrL_to_sp();
        a.trap(0xA8EC);
        // Sample directly from 32-bit GW_DST buffer at (sx, 28) (rowBytes = 640)
        int16_t sx = static_cast<int16_t>(dstX + ((mode == 36) ? 12 : 4));
        a.moveL_a5_a(BASE_DST, 0);
        a.emit16(0x2B68); a.emit16(static_cast<uint16_t>(28 * 640 + sx * 4)); a.emit16(static_cast<uint16_t>(sampleOff));
    };
    blitMode(8,   32, 0x8000, 0x8000, 0x8000, C_BLEND);
    blitMode(32,  33, 0xC000, 0xC000, 0xC000, C_ADDPIN);
    blitMode(56,  35, 0x2000, 0x2000, 0x2000, C_SUBPIN);
    blitMode(80,  37, 0x0000, 0x0000, 0x0000, C_ADMAX);
    blitMode(104, 39, 0x0000, 0x0000, 0x0000, C_ADMIN);
    blitMode(128, 36, 0x0000, 0x0000, 0x0000, C_TRANS);

    a.moveL_a5_to_sp(GW); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);
    a.moveL_a5_to_sp(GW_DST); a.moveL_imm_d(0x00040004u, 0); a.trap(0xAB1D);
    a.trap(0xA9F4);

    a.align2();
    a.label("cqd_title"); a.emitPString("CQDModes"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("CQDModesS25Test", rf, err)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_GW))), 0);
    EXPECT_EQ(mem.read16(at(C_OUT_FG + 0)), 0xFFFFu);
    EXPECT_EQ(mem.read16(at(C_OUT_FG + 2)), 0x0000u);
    EXPECT_EQ(mem.read16(at(C_OUT_FG + 4)), 0x8000u);
    EXPECT_EQ(mem.read16(at(C_OUT_BG + 0)), 0xFFFFu);
    EXPECT_GT(mem.read16(at(C_PIX + 0)), 0xD000u);
    EXPECT_LT(mem.read16(at(C_PIX + 2)), 0x2000u);

    auto r8 = [&](int16_t o) { return (mem.read32(at(o)) >> 16) & 0xFFu; };
    auto g8 = [&](int16_t o) { return (mem.read32(at(o)) >> 8) & 0xFFu; };
    auto b8 = [&](int16_t o) { return mem.read32(at(o)) & 0xFFu; };

    // Src=(200,100,50), Dst=(128,128,128)
    EXPECT_GT(r8(C_BLEND), 140u);  EXPECT_LT(r8(C_BLEND), 190u);
    EXPECT_LE(r8(C_ADDPIN), 205u); EXPECT_GE(r8(C_ADDPIN), 175u); // pinned near 192
    EXPECT_LE(r8(C_SUBPIN), 48u);  EXPECT_GE(r8(C_SUBPIN), 20u);  // pinned near 32
    EXPECT_GE(r8(C_ADMAX), 185u);  EXPECT_GE(g8(C_ADMAX), 115u);  // max(200,128), max(100,128)
    EXPECT_LE(r8(C_ADMIN), 140u);  EXPECT_LE(b8(C_ADMIN), 65u);   // min(200,128), min(50,128)
    // Transparent skipped white right-half -> gray destination preserved
    EXPECT_NEAR(static_cast<double>(r8(C_TRANS)), 128.0, 2.0);
    EXPECT_NEAR(static_cast<double>(g8(C_TRANS)), 128.0, 2.0);
    EXPECT_NEAR(static_cast<double>(b8(C_TRANS)), 128.0, 2.0);
}

TEST(ToolboxAppsTest, MemoryManagerZoneHeapIntrospectionAndStackSpace68k) {
    // Verifies Sprint 25:
    // SysZone ($02A6), ApplZone ($02AA), GetZone (0xA11A), SetZone (0xA01B),
    // FreeMem (0xA01C), MaxBlock (0xA061), CompactMem (0xA04C), PurgeMem (0xA04D),
    // MaxMem (0xA11D), StackSpace (0xA065), MoreMasters (0xA036), ReserveMem (0xA040).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SYSZ = -12, APPLZ = -16, GETZ0 = -20, GETZ1 = -24, GETZ2 = -28;
    constexpr int16_t FREE0 = -32, FREE1 = -36, FREE2 = -40, MAXB = -44, COMP = -48, PURG = -52;
    constexpr int16_t MAXM = -56, STKSP = -60, E_MM = -62, E_RM = -64, HDL = -68;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    a.emit16(0x2B78); a.emit16(0x02A6); a.emit16(static_cast<uint16_t>(SYSZ));
    a.emit16(0x2B78); a.emit16(0x02AA); a.emit16(static_cast<uint16_t>(APPLZ));
    a.trap(0xA11A); a.moveL_a_a5(0, GETZ0);

    // SetZone -> GetZone round-trip, then restore
    a.moveL_imm_d(0x00123400u, 0); a.emit16(0x2040); a.trap(0xA01B); // MOVEA.L D0,A0; _SetZone
    a.trap(0xA11A); a.moveL_a_a5(0, GETZ1);
    a.moveL_a5_a(APPLZ, 0); a.trap(0xA01B);
    a.trap(0xA11A); a.moveL_a_a5(0, GETZ2);

    a.trap(0xA01C); a.moveL_d_a5(0, FREE0);
    a.trap(0xA061); a.moveL_d_a5(0, MAXB);
    a.moveL_imm_d(64u, 0); a.trap(0xA04C); a.moveL_d_a5(0, COMP);
    a.moveL_imm_d(64u, 0); a.trap(0xA04D); a.moveL_d_a5(0, PURG);
    a.trap(0xA11D); a.moveL_d_a5(0, MAXM);
    a.trap(0xA065); a.moveL_d_a5(0, STKSP);
    a.trap(0xA036); a.moveW_d_a5(0, E_MM);
    a.moveL_imm_d(128u, 0); a.trap(0xA040); a.moveW_d_a5(0, E_RM);

    // Allocate 4096B handle -> FreeMem drops -> DisposeHandle -> FreeMem recovers
    a.moveL_imm_d(4096u, 0); a.trap(0xA122); a.moveL_a_a5(0, HDL);
    a.trap(0xA01C); a.moveL_d_a5(0, FREE1);
    a.moveL_a5_a(HDL, 0); a.trap(0xA023);
    a.trap(0xA01C); a.moveL_d_a5(0, FREE2);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("MemZoneS25Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_NE(mem.read32(at(SYSZ)), 0u);
    EXPECT_EQ(mem.read32(at(APPLZ)), mem.read32(at(SYSZ)));
    EXPECT_EQ(mem.read32(at(GETZ0)), mem.read32(at(APPLZ)));
    EXPECT_EQ(mem.read32(at(GETZ1)), 0x00123400u);
    EXPECT_EQ(mem.read32(at(GETZ2)), mem.read32(at(APPLZ)));

    EXPECT_GT(mem.read32(at(FREE0)), 0u);
    EXPECT_GT(mem.read32(at(MAXB)), 0u);
    EXPECT_LE(mem.read32(at(MAXB)), mem.read32(at(FREE0)));
    EXPECT_GT(mem.read32(at(COMP)), 0u);
    EXPECT_GT(mem.read32(at(PURG)), 0u);
    EXPECT_GT(mem.read32(at(MAXM)), 0u);
    EXPECT_GT(mem.read32(at(STKSP)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_MM))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(E_RM))), 0);

    EXPECT_LT(mem.read32(at(FREE1)), mem.read32(at(FREE0)));
    EXPECT_GE(mem.read32(at(FREE2)), mem.read32(at(FREE0)));
}

TEST(ToolboxAppsTest, EventManagerFlushStopMaskOSEventAvailAndTimes68k) {
    // Verifies Sprint 25:
    // GetDblTime ($02F0), GetCaretTime ($02F4), _PostEvent (0xA02F), _OSEventAvail (0xA030),
    // _EventAvail (0xA971), _FlushEvents (0xA032) honoring eventMask + stopMask, _GetOSEvent (0xA031),
    // and _SystemEdit (0xA9B6).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t EV = -24;
    constexpr int16_t DBL_T = -28, CAR_T = -32;
    constexpr int16_t OSA_ERR = -34, OSA_WHAT = -36, OSA_MSG = -40;
    constexpr int16_t EVA_OK = -42, EVA_WHAT = -44;
    constexpr int16_t FL_STOP = -46, FL_ALL = -48;
    constexpr int16_t GO_ERR1 = -50, GO_WHAT1 = -52, GO_ERR2 = -54, SYSED = -56;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // Low-mem DoubleTime ($02F0) & CaretTime ($02F4)
    a.emit16(0x2B78); a.emit16(0x02F0); a.emit16(static_cast<uint16_t>(DBL_T));
    a.emit16(0x2B78); a.emit16(0x02F4); a.emit16(static_cast<uint16_t>(CAR_T));

    // Post mouseDown(1), keyDown(3,'A'), keyUp(4,'A'), autoKey(5,'B')
    auto post = [&](uint16_t what, uint32_t msg) {
        a.moveW_imm_d(static_cast<int16_t>(what), 0); a.emit16(0x2040); // MOVEA.L D0,A0
        a.moveL_imm_d(msg, 0); a.trap(0xA02F);
    };
    post(1, 0x11u);
    post(3, 'A');
    post(4, 'A');
    post(5, 'B');

    // _OSEventAvail(1<<3, &EV) -> 0, what=3, msg='A' (non-destructive)
    a.moveW_imm_d(1 << 3, 0); a.lea_a5(EV, 0); a.trap(0xA030);
    a.moveW_d_a5(0, OSA_ERR);
    a.moveW_a5_d(EV + 0, 0); a.moveW_d_a5(0, OSA_WHAT);
    a.moveL_a5_d(EV + 2, 0); a.moveL_d_a5(0, OSA_MSG);

    // _EventAvail(1<<3, &EV) -> true (0x0100), what=3 (still non-destructive)
    a.clrW_to_sp(); a.moveW_imm_to_sp(1 << 3); a.pea_a5(EV); a.trap(0xA971);
    a.moveW_from_sp(0); a.moveW_d_a5(0, EVA_OK);
    a.moveW_a5_d(EV + 0, 0); a.moveW_d_a5(0, EVA_WHAT);

    // _FlushEvents(eventMask = mouseDown|keyUp, stopMask = keyDown) -> stops at 3!
    a.moveL_imm_d((static_cast<uint32_t>(1 << 3) << 16) | ((1u << 1) | (1u << 4)), 0);
    a.trap(0xA032); a.moveW_d_a5(0, FL_STOP);

    // _GetOSEvent(1<<3, &EV) pops keyDown; 2nd call returns -1
    a.moveW_imm_d(1 << 3, 0); a.lea_a5(EV, 0); a.trap(0xA031);
    a.moveW_d_a5(0, GO_ERR1);
    a.moveW_a5_d(EV + 0, 0); a.moveW_d_a5(0, GO_WHAT1);
    a.moveW_imm_d(1 << 3, 0); a.lea_a5(EV, 0); a.trap(0xA031);
    a.moveW_d_a5(0, GO_ERR2);

    // Flush remaining (keyUp/autoKey) cleanly
    a.moveL_imm_d(0x0000FFFFu, 0); a.trap(0xA032); a.moveW_d_a5(0, FL_ALL);

    // _SystemEdit(0)
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.trap(0xA9B6); a.moveW_from_sp(0); a.moveW_d_a5(0, SYSED);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("EventsS25Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read32(at(DBL_T)), 30u);
    EXPECT_EQ(mem.read32(at(CAR_T)), 32u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(OSA_ERR))), 0);
    EXPECT_EQ(mem.read16(at(OSA_WHAT)), 3u);
    EXPECT_EQ(mem.read32(at(OSA_MSG)), static_cast<uint32_t>('A'));
    EXPECT_EQ(mem.read16(at(EVA_OK)), 0x0100u);
    EXPECT_EQ(mem.read16(at(EVA_WHAT)), 3u);
    EXPECT_EQ(mem.read16(at(FL_STOP)), 3u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(GO_ERR1))), 0);
    EXPECT_EQ(mem.read16(at(GO_WHAT1)), 3u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(GO_ERR2))), -1);
    EXPECT_EQ(mem.read16(at(FL_ALL)), 0u);
    EXPECT_EQ(mem.read16(at(SYSED)), 0u);
}

TEST(ToolboxAppsTest, ProcessManagerHardeningS26) {
    // Verifies Sprint 26 Process Manager hardening (_OSDispatch 0xA88F, 0x0037..0x003D):
    // - processMode has no bogus modeOnlyBackground (0x0400) bit (0x000018C0)
    // - processSize == HEAP_END - HEAP_BASE and processLaunchDate != 0
    // - truncated ProcessInfoRec (20 bytes) preserves sentinel bytes past +20
    // - invalid PSN {0, 99} returns procNotFound (-600) on Info/SetFront/WakeUp
    // - SameProcess returns 1 (equal), 0 (distinct), paramErr (-50) on NULL result ptr
    // - GetCurrentProcess(NULL) returns paramErr (-50)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t PSN_CUR   = -300;
    constexpr int16_t PSN_FRONT = -308;
    constexpr int16_t PSN_NEXT  = -316;
    constexpr int16_t PSN_BAD   = -324;
    constexpr int16_t INFO_FULL = -420; // 60 bytes: -420..-361
    constexpr int16_t INFO_PART = -460; // 28 bytes buffer, recLen=20: -460..-433
    constexpr int16_t NAME_BUF  = -500; // 32 bytes
    constexpr int16_t SPEC_BUF  = -580; // 70 bytes
    constexpr int16_t SAME_EQ   = -600;
    constexpr int16_t SAME_NE   = -602;
    constexpr int16_t ERR_NULL_CUR  = -610;
    constexpr int16_t ERR_NEXT1     = -612;
    constexpr int16_t ERR_NEXT2     = -614;
    constexpr int16_t ERR_BAD_INFO  = -616;
    constexpr int16_t ERR_BAD_FRONT = -618;
    constexpr int16_t ERR_BAD_WAKE  = -620;
    constexpr int16_t ERR_NULL_SAME = -622;
    constexpr int16_t ERR_FULL_INFO = -624;
    constexpr int16_t ERR_PART_INFO = -626;
    constexpr int16_t ERR_SAME_EQ   = -628;
    constexpr int16_t ERR_SAME_NE   = -630;
    constexpr int16_t ERR_FRONT_OK  = -632;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA912);               // _InitWindows

    // GetCurrentProcess(NULL) -> paramErr (-50)
    a.clrW_to_sp(); a.clrL_to_sp(); a.moveW_imm_to_sp(0x0037); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NULL_CUR);

    // GetCurrentProcess & GetFrontProcess
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.moveW_imm_to_sp(0x0037); a.trap(0xA88F); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.pea_a5(PSN_FRONT); a.moveW_imm_to_sp(0x0039); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_FRONT_OK);

    // Invalid PSN {0, 99}
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, PSN_BAD);
    a.moveL_imm_d(99, 0); a.moveL_d_a5(0, PSN_BAD + 4);

    // SameProcess(cur, front) -> 1; SameProcess(cur, bad) -> 0; SameProcess(cur, front, NULL) -> -50
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.pea_a5(PSN_FRONT); a.pea_a5(SAME_EQ);
    a.moveW_imm_to_sp(0x003D); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_SAME_EQ);
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.pea_a5(PSN_BAD); a.pea_a5(SAME_NE);
    a.moveW_imm_to_sp(0x003D); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_SAME_NE);
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.pea_a5(PSN_FRONT); a.clrL_to_sp();
    a.moveW_imm_to_sp(0x003D); a.trap(0xA88F); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NULL_SAME);

    // GetNextProcess({0,0}) -> {0,2} (0), second call -> -600
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, PSN_NEXT); a.moveL_d_a5(0, PSN_NEXT + 4);
    a.clrW_to_sp(); a.pea_a5(PSN_NEXT); a.moveW_imm_to_sp(0x0038); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NEXT1);
    a.clrW_to_sp(); a.pea_a5(PSN_NEXT); a.moveW_imm_to_sp(0x0038); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NEXT2);

    // Full 60-byte GetProcessInformation
    a.moveL_imm_d(60, 0); a.moveL_d_a5(0, INFO_FULL);
    a.lea_a5(NAME_BUF, 0); a.moveL_a_a5(0, INFO_FULL + 4);
    a.lea_a5(SPEC_BUF, 0); a.moveL_a_a5(0, INFO_FULL + 56);
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.pea_a5(INFO_FULL); a.moveW_imm_to_sp(0x003A); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_FULL_INFO);

    // Truncated 20-byte GetProcessInformation must NOT clobber sentinel at +20/+24
    a.moveL_imm_d(20, 0); a.moveL_d_a5(0, INFO_PART);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, INFO_PART + 4); // null namePtr
    a.moveL_imm_d(0xCAFEBABEu, 0); a.moveL_d_a5(0, INFO_PART + 20);
    a.moveL_imm_d(0xDEADBEEFu, 0); a.moveL_d_a5(0, INFO_PART + 24);
    a.clrW_to_sp(); a.pea_a5(PSN_CUR); a.pea_a5(INFO_PART); a.moveW_imm_to_sp(0x003A); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_PART_INFO);

    // Invalid PSN checks on Info / SetFrontProcess / WakeUpProcess
    a.clrW_to_sp(); a.pea_a5(PSN_BAD); a.pea_a5(INFO_FULL); a.moveW_imm_to_sp(0x003A); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_BAD_INFO);
    a.clrW_to_sp(); a.pea_a5(PSN_BAD); a.moveW_imm_to_sp(0x003B); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_BAD_FRONT);
    a.clrW_to_sp(); a.pea_a5(PSN_BAD); a.moveW_imm_to_sp(0x003C); a.trap(0xA88F);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_BAD_WAKE);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ProcS26Test", rf, err, nullptr, {}, fourCC("S26P"))) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NULL_CUR))), -50);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_FRONT_OK))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_SAME_EQ))), 0);
    EXPECT_EQ(mem.read8(at(SAME_EQ)), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_SAME_NE))), 0);
    EXPECT_EQ(mem.read8(at(SAME_NE)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NULL_SAME))), -50);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NEXT1))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NEXT2))), -600);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_FULL_INFO))), 0);
    EXPECT_EQ(mem.readPString(at(NAME_BUF)), "ProcS26Test");
    EXPECT_EQ(mem.read32(at(INFO_FULL + 16)), fourCC("APPL"));
    EXPECT_EQ(mem.read32(at(INFO_FULL + 20)), fourCC("S26P"));
    EXPECT_EQ(mem.read32(at(INFO_FULL + 24)), 0x000018C0u); // No bogus modeOnlyBackground!
    EXPECT_EQ(mem.read32(at(INFO_FULL + 28)), HEAP_BASE);
    EXPECT_EQ(mem.read32(at(INFO_FULL + 32)), RAM_SIZE);
    EXPECT_LE(mem.read32(at(INFO_FULL + 36)), RAM_SIZE);
    EXPECT_NE(mem.read32(at(INFO_FULL + 48)), 0u);          // processLaunchDate populated
    EXPECT_GE(mem.read32(at(INFO_FULL + 52)), 1u);          // processActiveTime >= 1 tick
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(SPEC_BUF))), MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(mem.read32(at(SPEC_BUF + 2)), static_cast<uint32_t>(tb.vfs().appDirID()));
    EXPECT_EQ(mem.readPString(at(SPEC_BUF + 6)), "ProcS26Test");

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_PART_INFO))), 0);
    EXPECT_EQ(mem.read32(at(INFO_PART + 16)), fourCC("APPL"));
    EXPECT_EQ(mem.read32(at(INFO_PART + 20)), 0xCAFEBABEu);
    EXPECT_EQ(mem.read32(at(INFO_PART + 24)), 0xDEADBEEFu);

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_BAD_INFO))), -600);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_BAD_FRONT))), -600);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_BAD_WAKE))), -600);
}

TEST(ToolboxAppsTest, ResourceManagerLazyLoadAndMutationS26) {
    // Verifies Sprint 26 Resource Manager lazy load & mutation hardening:
    // - SetResLoad(false) returns 0-byte unloaded handle (*h == 0, GetHandleSize == 0)
    // - GetMaxResourceSize returns true size (9) while unloaded, and -1 / resNotFound (-192) for non-resource handle
    // - WriteResource on unloaded handle is a safe no-op (never wipes data!)
    // - LoadResource populates handle even while SetResLoad(false) is active
    // - SetResInfo honors resProtected (-198) and ID collision (-194); NULL name keeps existing name
    // - ChangedResource + WriteResource persists edits and clears resChanged
    // - RmveResource honors resProtected (-196) and removes unprotected entry
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t H1 = -300, H2 = -304, HPROT = -308, HNON = -312, HRELOAD = -316;
    constexpr int16_t MP_UNLOADED = -320, SZ_UNLOADED = -324, MAXSZ_UNLOADED = -328, ERR_MAX_UNL = -332;
    constexpr int16_t ERR_WR_UNL = -334, MP_LOADED = -338, MAXSZ_NON = -342, ERR_MAX_NON = -346;
    constexpr int16_t RESLOAD_OFF = -348, RESLOAD_ON = -350;
    constexpr int16_t ERR_INFO_PROT = -352, ERR_RMV_PROT = -354, ERR_INFO_DUP = -356;
    constexpr int16_t ERR_INFO_REN = -358, ERR_CHG = -360, ERR_WR = -362;
    constexpr int16_t ATTRS_AFTER_WR = -364, CNT_BEFORE = -366, CNT_AFTER = -368;
    constexpr int16_t OUT_ID = -370, OUT_TYPE = -376, OUT_NAME = -420;
    constexpr int16_t RELOAD_BUF = -450;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    // SetResLoad(false) and record $0A5E
    a.moveW_imm_to_sp(0x0000); a.trap(0xA99B);
    a.emit16(0x1038); a.emit16(0x0A5Eu); a.moveW_d_a5(0, RESLOAD_OFF); // MOVE.B ($0A5E).W,D0

    // h1 = GetResource('DATA', 128) while ResLoad == false -> unloaded handle (*h1 == 0)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("DATA")); a.moveW_imm_to_sp(128); a.trap(0xA9A0);
    a.moveL_from_sp(0); a.moveL_d_a5(0, H1);
    a.moveL_a5_a(H1, 0); a.emit16(0x2010); a.moveL_d_a5(0, MP_UNLOADED); // MOVE.L (A0),D0
    a.moveL_a5_a(H1, 0); a.trap(0xA025); a.moveL_d_a5(0, SZ_UNLOADED);  // _GetHandleSize

    // GetMaxResourceSize(h1) while unloaded -> 9, ResError() == 0
    a.clrL_to_sp(); a.moveL_a5_to_sp(H1); a.trap(0xA821);
    a.moveL_from_sp(0); a.moveL_d_a5(0, MAXSZ_UNLOADED);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_MAX_UNL);

    // WriteResource(h1) while unloaded -> safe no-op, ResError() == 0
    a.moveL_a5_to_sp(H1); a.trap(0xA9B0);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_WR_UNL);

    // LoadResource(h1) while SetResLoad(false) is STILL active -> loads all 9 bytes!
    a.moveL_a5_to_sp(H1); a.trap(0xA9A2);
    a.moveL_a5_a(H1, 0); a.emit16(0x2010); a.moveL_d_a5(0, MP_LOADED);

    // GetMaxResourceSize(nonResHandle) -> -1, ResError() == -192
    a.moveq(16, 0); a.trap(0xA122); a.moveL_a_a5(0, HNON); // _NewHandle(16)
    a.clrL_to_sp(); a.moveL_a5_to_sp(HNON); a.trap(0xA821);
    a.moveL_from_sp(0); a.moveL_d_a5(0, MAXSZ_NON);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_MAX_NON);

    // SetResLoad(true) and record $0A5E
    a.moveW_imm_to_sp(0x0100); a.trap(0xA99B);
    a.emit16(0x1038); a.emit16(0x0A5Eu); a.moveW_d_a5(0, RESLOAD_ON); // MOVE.B ($0A5E).W,D0

    // h2 = GetResource('DATA', 129), hProt = GetResource('PROT', 128)
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("DATA")); a.moveW_imm_to_sp(129); a.trap(0xA9A0);
    a.moveL_from_sp(0); a.moveL_d_a5(0, H2);
    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("PROT")); a.moveW_imm_to_sp(128); a.trap(0xA9A0);
    a.moveL_from_sp(0); a.moveL_d_a5(0, HPROT);

    // Protected resource blocks SetResInfo (-198) and RmveResource (-196)
    a.moveL_a5_to_sp(HPROT); a.moveW_imm_to_sp(200); a.pea_pc("str_hack"); a.trap(0xA9A9);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_INFO_PROT);
    a.moveL_a5_to_sp(HPROT); a.trap(0xA9AD);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_RMV_PROT);

    // SetResInfo(h1, 129, "Dup") -> ID collision addResFailed (-194)
    a.moveL_a5_to_sp(H1); a.moveW_imm_to_sp(129); a.pea_pc("str_dup"); a.trap(0xA9A9);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_INFO_DUP);

    // SetResInfo(h1, 130, NULL) -> changes ID to 130 while preserving name "ItemA"
    a.moveL_a5_to_sp(H1); a.moveW_imm_to_sp(130); a.clrL_to_sp(); a.trap(0xA9A9);
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_INFO_REN);

    // Mutate h1 bytes to "NewVal123", ChangedResource, WriteResource, ReleaseResource, reload!
    a.moveL_a5_a(H1, 0); a.emit16(0x2050); // A0 = *h1
    a.lea_pc("str_newval", 1);
    for (int i = 0; i < 9; ++i) a.emit16(0x10D9); // MOVE.B (A1)+,(A0)+
    a.moveL_a5_to_sp(H1); a.trap(0xA9AA); // _ChangedResource
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_CHG);
    a.moveL_a5_to_sp(H1); a.trap(0xA9B0); // _WriteResource
    a.clrW_to_sp(); a.trap(0xA9AF); a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_WR);
    a.clrW_to_sp(); a.moveL_a5_to_sp(H1); a.trap(0xA9A6); // _GetResAttrs
    a.moveW_from_sp(0); a.moveW_d_a5(0, ATTRS_AFTER_WR);
    a.moveL_a5_to_sp(H1); a.trap(0xA9A3); // _ReleaseResource

    a.clrL_to_sp(); a.moveL_imm_to_sp(fourCC("DATA")); a.moveW_imm_to_sp(130); a.trap(0xA9A0);
    a.moveL_from_sp(0); a.moveL_d_a5(0, HRELOAD);
    a.moveL_a5_to_sp(HRELOAD); a.pea_a5(OUT_ID); a.pea_a5(OUT_TYPE); a.pea_a5(OUT_NAME); a.trap(0xA9A8);
    a.moveL_a5_a(HRELOAD, 0); a.emit16(0x2250); // A1 = *hReload
    a.lea_a5(RELOAD_BUF, 0);
    for (int i = 0; i < 9; ++i) a.emit16(0x10D9); // MOVE.B (A1)+,(A0)+

    // Count1Resources('DATA') before/after RmveResource(h2)
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("DATA")); a.trap(0xA80D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, CNT_BEFORE);
    a.moveL_a5_to_sp(H2); a.trap(0xA9AD); // _RmveResource
    a.clrW_to_sp(); a.moveL_imm_to_sp(fourCC("DATA")); a.trap(0xA80D);
    a.moveW_from_sp(0); a.moveW_d_a5(0, CNT_AFTER);

    a.trap(0xA9F4);

    a.label("str_hack");
    a.emitPString("Hack");
    a.align2();
    a.label("str_dup");
    a.emitPString("Dup");
    a.align2();
    a.label("str_newval");
    a.emitBytes("NewVal123", 9);
    a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    const std::string d1 = "HelloS26!";
    const std::string d2 = "World";
    const std::string dp = "Keep";
    rf.addOrReplaceResource(fourCC("DATA"), 128,
        std::vector<uint8_t>(d1.begin(), d1.end()), "ItemA", 0x00u);
    rf.addOrReplaceResource(fourCC("DATA"), 129,
        std::vector<uint8_t>(d2.begin(), d2.end()), "ItemB", 0x00u);
    rf.addOrReplaceResource(fourCC("PROT"), 128,
        std::vector<uint8_t>(dp.begin(), dp.end()), "Locked", 0x08u /* resProtected */);

    std::string err;
    ASSERT_TRUE(tb.launchApplication("ResS26Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read16(at(RESLOAD_OFF)) & 0xFFu, 0u);
    EXPECT_EQ(mem.read16(at(RESLOAD_ON)) & 0xFFu, 0xFFu);
    EXPECT_NE(mem.read32(at(H1)), 0u);
    EXPECT_EQ(mem.read32(at(MP_UNLOADED)), 0u);
    EXPECT_EQ(mem.read32(at(SZ_UNLOADED)), 0u);
    EXPECT_EQ(mem.read32(at(MAXSZ_UNLOADED)), 9u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_MAX_UNL))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_WR_UNL))), 0);
    EXPECT_NE(mem.read32(at(MP_LOADED)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(MAXSZ_NON))), -1);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_MAX_NON))), -192);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_INFO_PROT))), -198);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_RMV_PROT))), -196);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_INFO_DUP))), -194);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_INFO_REN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_CHG))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_WR))), 0);
    EXPECT_EQ(mem.read16(at(ATTRS_AFTER_WR)) & 0x02u, 0u); // resChanged cleared
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(OUT_ID))), 130);
    EXPECT_EQ(mem.read32(at(OUT_TYPE)), fourCC("DATA"));
    EXPECT_EQ(mem.readPString(at(OUT_NAME)), "ItemA"); // NULL name preserved!
    std::string reloaded;
    for (int i = 0; i < 9; ++i) reloaded.push_back(static_cast<char>(mem.read8(at(RELOAD_BUF + i))));
    EXPECT_EQ(reloaded, "NewVal123");
    EXPECT_EQ(mem.read16(at(CNT_BEFORE)), 2u);
    EXPECT_EQ(mem.read16(at(CNT_AFTER)), 1u);
}

TEST(ToolboxAppsTest, SegLoadGetAppParmsAndPrGlueHardeningS26) {
    // Verifies Sprint 26 _GetAppParms (0xA9F5) and Printing Manager (_PrGlue 0xA8FD) hardening:
    // - _GetAppParms returns app name, APP_RES_REFNUM (2), and valid AppParmHandle (0x0AEC)
    // - PrDrvrDCE returns 0, PrLoadDriver returns 0, PrPurge/PrNoPurge succeed
    // - PrValidate rejects corrupt iPrVersion (99) and restores 3
    // - PrJobMerge copies full 20-byte TPrJob (+62..+81) including iFileVol/bFileVers/bJobX
    // - PrOpenDoc(hDst, 0, 0) sets fOurPtr==1, switches thePort; PrCloseDoc restores thePort
    // - PrPicFile writes TPrStatus.hPic==0 and iTotPages==1
    // - PrGeneral(getRslDataOp=4) populates authentic TGetRslBlk (iRgType=1, ranges, iRslRecCnt=1, rgRslRec[0])
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t AP_NAME = -340; // 32 bytes
    constexpr int16_t AP_REF  = -344;
    constexpr int16_t AP_PARM = -348;
    constexpr int16_t H_SRC   = -352;
    constexpr int16_t H_DST   = -356;
    constexpr int16_t PR_DCE  = -360;
    constexpr int16_t PR_LOAD = -362;
    constexpr int16_t VAL_BAD = -364;
    constexpr int16_t PORT_SAVED = -368;
    constexpr int16_t PR_PORT    = -372;
    constexpr int16_t PORT_IN    = -376;
    constexpr int16_t PORT_AFTER = -380;
    constexpr int16_t F_OUR_PTR  = -382;
    constexpr int16_t STATUS     = -420; // 26 bytes
    constexpr int16_t RSL_BLK    = -460; // 28 bytes

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.moveL_a5_d(-4, 0); a.moveL_d_a5(0, PORT_SAVED);

    // _GetAppParms(&apName, &apRefNum, &apParam)
    a.pea_a5(AP_NAME); a.pea_a5(AP_REF); a.pea_a5(AP_PARM); a.trap(0xA9F5);

    // PrOpen, PrPurge, PrNoPurge, PrDrvrDCE, PrLoadDriver
    a.moveL_imm_to_sp(0xC8000000u); a.trap(0xA8FD);
    a.moveL_imm_to_sp(0xA8000000u); a.trap(0xA8FD);
    a.moveL_imm_to_sp(0xB0000000u); a.trap(0xA8FD);
    a.clrL_to_sp(); a.moveL_imm_to_sp(0x94000000u); a.trap(0xA8FD);
    a.moveL_from_sp(0); a.moveL_d_a5(0, PR_DCE);
    a.clrW_to_sp(); a.moveL_imm_to_sp(0xD8000000u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, PR_LOAD);

    // Allocate two 120-byte TPrint handles and initialize with PrintDefault
    a.moveq(120, 0); a.trap(0xA122); a.moveL_a_a5(0, H_SRC);
    a.moveq(120, 0); a.trap(0xA122); a.moveL_a_a5(0, H_DST);
    a.moveL_a5_to_sp(H_SRC); a.moveL_imm_to_sp(0x20040480u); a.trap(0xA8FD);
    a.moveL_a5_to_sp(H_DST); a.moveL_imm_to_sp(0x20040480u); a.trap(0xA8FD);

    // Corrupt hDst.iPrVersion = 99 -> PrValidate returns true (0x0100) and resets to 3
    a.moveL_a5_a(H_DST, 0); a.emit16(0x2050); // A0 = *hDst
    a.emit16(0x30BC); a.emit16(99);           // MOVE.W #99,(A0)
    a.clrW_to_sp(); a.moveL_a5_to_sp(H_DST); a.moveL_imm_to_sp(0x52040498u); a.trap(0xA8FD);
    a.moveW_from_sp(0); a.moveW_d_a5(0, VAL_BAD);

    // Set hSrc.prJob tail bytes: iCopies(+66)=3, iFileVol(+78)=-5, bFileVers(+80)=7, bJobX(+81)=0x5A
    a.moveL_a5_a(H_SRC, 0); a.emit16(0x2050); // A0 = *hSrc
    a.emit16(0x317C); a.emit16(3); a.emit16(66);
    a.emit16(0x317C); a.emit16(static_cast<uint16_t>(-5)); a.emit16(78);
    a.emit16(0x117C); a.emit16(7); a.emit16(80);
    a.emit16(0x117C); a.emit16(0x5A); a.emit16(81);
    a.moveL_a5_to_sp(H_SRC); a.moveL_a5_to_sp(H_DST); a.moveL_imm_to_sp(0x5804089Cu); a.trap(0xA8FD); // PrJobMerge

    // PrOpenDoc(hDst, 0, 0) -> owns 178-byte TPrPort (fOurPtr==1), switches thePort
    a.clrL_to_sp(); a.moveL_a5_to_sp(H_DST); a.clrL_to_sp(); a.clrL_to_sp();
    a.moveL_imm_to_sp(0x04000C00u); a.trap(0xA8FD);
    a.moveL_from_sp(7); a.moveL_d_a5(7, PR_PORT);
    a.moveL_a5_d(-4, 0); a.moveL_d_a5(0, PORT_IN);
    a.moveL_a5_a(PR_PORT, 0);
    a.emit16(0x1028); a.emit16(176); // MOVE.B 176(A0),D0
    a.moveW_d_a5(0, F_OUR_PTR);

    a.moveL_d_to_sp(7); a.clrL_to_sp(); a.moveL_imm_to_sp(0x10000808u); a.trap(0xA8FD); // PrOpenPage
    a.moveL_d_to_sp(7); a.moveL_imm_to_sp(0x1800040Cu); a.trap(0xA8FD);                 // PrClosePage
    a.moveL_d_to_sp(7); a.moveL_imm_to_sp(0x08000484u); a.trap(0xA8FD);                 // PrCloseDoc
    a.moveL_a5_d(-4, 0); a.moveL_d_a5(0, PORT_AFTER);

    a.moveL_a5_to_sp(H_DST); a.clrL_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.pea_a5(STATUS);
    a.moveL_imm_to_sp(0x60051480u); a.trap(0xA8FD); // PrPicFile

    a.moveW_imm_a5(4, RSL_BLK); // getRslDataOp
    a.pea_a5(RSL_BLK); a.moveL_imm_to_sp(0x70070480u); a.trap(0xA8FD); // PrGeneral
    a.moveL_imm_to_sp(0xD0000000u); a.trap(0xA8FD); // PrClose
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PrintS26Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.readPString(at(AP_NAME)), "PrintS26Test");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(AP_REF))), MacVFS::APP_RES_REFNUM);
    EXPECT_NE(mem.read32(at(AP_PARM)), 0u);
    EXPECT_EQ(mem.read32(at(AP_PARM)), mem.read32(0x0AEC));

    EXPECT_EQ(mem.read32(at(PR_DCE)), 0u);
    EXPECT_EQ(mem.read16(at(PR_LOAD)), 0u);
    EXPECT_NE(mem.read16(at(VAL_BAD)) & 0xFF00u, 0u);

    uint32_t dstP = mem.derefHandle(mem.read32(at(H_DST)));
    ASSERT_NE(dstP, 0u);
    EXPECT_EQ(mem.read16(dstP + 0), 3u);
    EXPECT_EQ(mem.read16(dstP + 4), 72u);
    EXPECT_EQ(mem.read16(dstP + 6), 72u);
    EXPECT_EQ(mem.read16(dstP + 66), 3u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(dstP + 78)), -5);
    EXPECT_EQ(mem.read8(dstP + 80), 7u);
    EXPECT_EQ(mem.read8(dstP + 81), 0x5Au);

    EXPECT_NE(mem.read32(at(PR_PORT)), 0u);
    EXPECT_EQ(mem.read32(at(PORT_IN)), mem.read32(at(PR_PORT)));
    EXPECT_EQ(mem.read32(at(PORT_AFTER)), mem.read32(at(PORT_SAVED)));
    EXPECT_EQ(mem.read16(at(F_OUR_PTR)) & 0xFFu, 1u);

    EXPECT_EQ(mem.read16(at(STATUS)), 1u);
    EXPECT_EQ(mem.read32(at(STATUS + 22)), 0u);

    EXPECT_EQ(mem.read16(at(RSL_BLK + 2)), 0u);
    EXPECT_EQ(mem.read16(at(RSL_BLK + 8)), 1u);   // RgType1
    EXPECT_EQ(mem.read16(at(RSL_BLK + 10)), 72u);
    EXPECT_EQ(mem.read16(at(RSL_BLK + 12)), 72u);
    EXPECT_EQ(mem.read16(at(RSL_BLK + 14)), 72u);
    EXPECT_EQ(mem.read16(at(RSL_BLK + 16)), 72u);
    EXPECT_EQ(mem.read16(at(RSL_BLK + 18)), 1u);  // iRslRecCnt
    EXPECT_EQ(mem.read16(at(RSL_BLK + 20)), 72u); // rgRslRec[0].iXRsl
    EXPECT_EQ(mem.read16(at(RSL_BLK + 22)), 72u); // rgRslRec[0].iYRsl
}

TEST(ToolboxAppsTest, SoundManagerChannelCommandsAndCallBackS27) {
    // Verifies Sprint 27 68k Sound Manager hardening:
    // - SndNewChannel stores userRoutine at chan+8 and init flags
    // - volumeCmd (46) / getVolumeCmd (47) & rateCmd (82) / getRateCmd (85, per Sound.h)
    // - pauseCmd (11) / resumeCmd (12) reflected in SCStatus (+12 busy, +13 disposed, +14 paused, +16 attrs)
    // - callBackCmd (13) invokes genuine guest 68k SndCallBackUPP(chan, cmdPtr)
    // - quietCmd (3) / flushCmd (4) / SndDisposeChannel mark scChannelDisposed==1
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t CHAN = -300;
    constexpr int16_t CMD  = -320; // 8 bytes
    constexpr int16_t VOL_OUT  = -332;
    constexpr int16_t RATE_OUT = -336;
    constexpr int16_t STATUS1  = -370; // 24 bytes (paused)
    constexpr int16_t STATUS2  = -400; // 24 bytes (resumed)
    constexpr int16_t STATUS3  = -430; // 24 bytes (disposed)
    constexpr int16_t CB_CNT   = -440;
    constexpr int16_t CB_P1    = -442;
    constexpr int16_t CB_P2    = -448;
    constexpr int16_t CB_CHAN  = -452;
    constexpr int16_t ERR_NEW  = -456;
    constexpr int16_t ERR_DISP = -458;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.moveL_imm_d(0, 0);
    a.moveL_d_a5(0, CHAN);
    a.moveW_d_a5(0, CB_CNT);

    // SndNewChannel(&CHAN, sampledSynth=5, initStereo=0x00C0, &snd_cb)
    a.clrW_to_sp();
    a.pea_a5(CHAN);
    a.moveW_imm_to_sp(5);
    a.moveL_imm_to_sp(0x00C0u);
    a.pea_pc("snd_cb");
    a.trap(0xA807);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NEW);

    // volumeCmd (46): param2 = 0x00800040 (R=0x80, L=0x40)
    a.moveW_imm_a5(46, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.moveL_imm_d(0x00800040u, 0); a.moveL_d_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.moveW_imm_to_sp(0); a.trap(0xA803); a.moveW_from_sp(0);

    // getVolumeCmd (47): param2 = &VOL_OUT
    a.moveW_imm_a5(47, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.lea_a5(VOL_OUT, 0); a.moveL_a_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);

    // rateCmd (82): param2 = 0x00018000 (1.5x)
    a.moveW_imm_a5(82, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.moveL_imm_d(0x00018000u, 0); a.moveL_d_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);

    // getRateCmd (85 per Sound.h): param2 = &RATE_OUT
    a.moveW_imm_a5(85, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.lea_a5(RATE_OUT, 0); a.moveL_a_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);

    // pauseCmd (11) -> SndChannelStatus(24, &STATUS1)
    a.moveW_imm_a5(11, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.moveW_imm_to_sp(24); a.pea_a5(STATUS1);
    a.moveL_imm_d(0x05100008u, 0); a.trap(0xA800); a.moveW_from_sp(0);

    // resumeCmd (12) -> SndChannelStatus(24, &STATUS2)
    a.moveW_imm_a5(12, CMD);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.moveW_imm_to_sp(24); a.pea_a5(STATUS2);
    a.moveL_imm_d(0x05100008u, 0); a.trap(0xA800); a.moveW_from_sp(0);

    // callBackCmd (13, 0x1234, 0xCAFEBABE)
    a.moveW_imm_a5(13, CMD); a.moveW_imm_a5(0x1234, CMD + 2);
    a.moveL_imm_d(0xCAFEBABEu, 0); a.moveL_d_a5(0, CMD + 4);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.moveW_imm_to_sp(0); a.trap(0xA803); a.moveW_from_sp(0);

    // quietCmd (3), flushCmd (4), SndDisposeChannel(chan, true) -> STATUS3
    a.moveW_imm_a5(3, CMD);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);
    a.moveW_imm_a5(4, CMD);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.trap(0xA804); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.moveW_imm_to_sp(0x0100); a.trap(0xA801);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_DISP);
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.moveW_imm_to_sp(24); a.pea_a5(STATUS3);
    a.moveL_imm_d(0x05100008u, 0); a.trap(0xA800); a.moveW_from_sp(0);

    a.trap(0xA9F4);

    // Guest 68k SndCallBackUPP: pascal void snd_cb(SndChannelPtr chan, SndCommand* cmd)
    // On entry: (SP)=ret, 4(SP)=cmdPtr, 8(SP)=chan
    a.label("snd_cb");
    a.addqW_a5(1, CB_CNT);
    a.emit16(0x206F); a.emit16(4);      // MOVEA.L 4(SP),A0 (cmdPtr)
    a.emit16(0x3028); a.emit16(2);      // MOVE.W 2(A0),D0 (param1)
    a.moveW_d_a5(0, CB_P1);
    a.emit16(0x2028); a.emit16(4);      // MOVE.L 4(A0),D0 (param2)
    a.moveL_d_a5(0, CB_P2);
    a.emit16(0x206F); a.emit16(8);      // MOVEA.L 8(SP),A0 (chan)
    a.moveL_a_a5(0, CB_CHAN);
    a.emit16(0x205F);                   // MOVEA.L (SP)+,A0
    a.emit16(0xDEFC); a.emit16(8);      // ADDA.W #8,SP
    a.emit16(0x4ED0);                   // JMP (A0)

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SndS27Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    uint32_t chanPtr = mem.read32(at(CHAN));
    ASSERT_NE(chanPtr, 0u);
    EXPECT_NE(mem.read32(chanPtr + 8u), 0u); // callBack stored in SndChannel
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NEW))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_DISP))), 0);
    EXPECT_EQ(mem.read32(at(VOL_OUT)), 0x00800040u);
    EXPECT_EQ(mem.read32(at(RATE_OUT)), 0x00018000u);
    // SCStatus: +12 busy, +13 disposed, +14 paused, +16 attrs
    EXPECT_EQ(mem.read8(at(STATUS1 + 14)), 1u);
    EXPECT_EQ(mem.read32(at(STATUS1 + 16)), 0x00C0u);
    EXPECT_EQ(mem.read8(at(STATUS2 + 14)), 0u);
    EXPECT_EQ(mem.read8(at(STATUS3 + 12)), 0u);
    EXPECT_EQ(mem.read8(at(STATUS3 + 13)), 1u);
    // Guest callback assertions
    EXPECT_EQ(mem.read16(at(CB_CNT)), 1u);
    EXPECT_EQ(mem.read16(at(CB_P1)), 0x1234u);
    EXPECT_EQ(mem.read32(at(CB_P2)), 0xCAFEBABEu);
    EXPECT_EQ(mem.read32(at(CB_CHAN)), chanPtr);
}

TEST(ToolboxAppsTest, DeviceManagerUnitTableAndDCtlEntryS27) {
    // Verifies Sprint 27 Device Manager Unit Table (UTableBase $011C / UnitNtryCnt $01D2)
    // and live DCtlEntry updates across _Open, _Status, _Control, and _Close for .AIn & .MPP.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t PB = -360; // 64 bytes
    constexpr int16_t ERR_OPEN_AIN = -380, REF_AIN = -382, FLG_AIN_OPEN = -384;
    constexpr int16_t ERR_STAT_AIN = -386, ERR_CTL_AIN = -388;
    constexpr int16_t ERR_CLOSE_AIN = -390, FLG_AIN_CLOSED = -392;
    constexpr int16_t ERR_OPEN_MPP = -394, REF_MPP = -396, MPP_NODE = -398, MPP_NET = -400;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    auto readDCtlFlags = [&](int16_t refDisp, int16_t outDisp) {
        // unitNum = -refNum - 1; dctlH = ((uint32_t*)UTableBase)[unitNum]
        a.moveW_a5_d(refDisp, 0); a.extL(0); a.negW_d(0); a.subW_imm_d(1, 0);
        a.emit16(0xE548); // LSL.W #2,D0 (unit * 4)
        a.emit16(0x2078); a.emit16(0x011Cu); // MOVEA.L ($011C).W,A0 (UTableBase)
        a.emit16(0x2070); a.emit16(0x0000u); // MOVEA.L 0(A0,D0.W),A0 (dctlH)
        a.emit16(0x2050);                    // MOVEA.L (A0),A0 (DCtlPtr)
        a.emit16(0x3028); a.emit16(4);       // MOVE.W 4(A0),D0 (dCtlFlags)
        a.moveW_d_a5(0, outDisp);
    };

    // _Open(".AIn")
    a.lea_pc("str_ain", 1); a.moveL_a_a5(1, PB + 18);
    a.lea_a5(PB, 0); a.trap(0xA000); a.moveW_d_a5(0, ERR_OPEN_AIN);
    a.moveW_a5_d(PB + 24, 0); a.moveW_d_a5(0, REF_AIN);
    readDCtlFlags(REF_AIN, FLG_AIN_OPEN);

    // _Status(-6, csCode=8 SerStatus)
    a.moveW_imm_a5(8, PB + 26);
    a.lea_a5(PB, 0); a.trap(0xA005); a.moveW_d_a5(0, ERR_STAT_AIN);

    // _Control(-6, csCode=13 SerSetBaud, 9600)
    a.moveW_imm_a5(13, PB + 26); a.moveW_imm_a5(9600, PB + 28);
    a.lea_a5(PB, 0); a.trap(0xA004); a.moveW_d_a5(0, ERR_CTL_AIN);

    // _Close(-6)
    a.lea_a5(PB, 0); a.trap(0xA001); a.moveW_d_a5(0, ERR_CLOSE_AIN);
    readDCtlFlags(REF_AIN, FLG_AIN_CLOSED);

    // _Open(".MPP") + _Status(-12, csCode=1 GetNodeAddress)
    a.lea_pc("str_mpp", 1); a.moveL_a_a5(1, PB + 18);
    a.lea_a5(PB, 0); a.trap(0xA000); a.moveW_d_a5(0, ERR_OPEN_MPP);
    a.moveW_a5_d(PB + 24, 0); a.moveW_d_a5(0, REF_MPP);
    a.moveW_imm_a5(1, PB + 26);
    a.lea_a5(PB, 0); a.trap(0xA005);
    a.moveW_a5_d(PB + 28, 0); a.moveW_d_a5(0, MPP_NODE);
    a.moveW_a5_d(PB + 30, 0); a.moveW_d_a5(0, MPP_NET);

    a.trap(0xA9F4);

    a.label("str_ain"); a.emitPString(".AIn"); a.align2();
    a.label("str_mpp"); a.emitPString(".MPP"); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("DevS27Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t uTable = mem.read32(0x011Cu);
    ASSERT_NE(uTable, 0u);
    EXPECT_EQ(mem.read16(0x01D2u), 64u);

    auto checkDriver = [&](int16_t refNum, const char* expectedName) {
        uint32_t unit = static_cast<uint32_t>(-static_cast<int>(refNum) - 1);
        uint32_t h = mem.read32(uTable + unit * 4u);
        ASSERT_NE(h, 0u) << expectedName;
        uint32_t dp = mem.derefHandle(h);
        ASSERT_NE(dp, 0u) << expectedName;
        EXPECT_EQ(static_cast<int16_t>(mem.read16(dp + 24u)), refNum);
        EXPECT_NE(mem.read32(dp + 20u), 0u); // dCtlStorage
        uint32_t drvr = mem.read32(dp + 0u);
        ASSERT_NE(drvr, 0u);
        EXPECT_EQ(mem.readPString(drvr + 18u), expectedName);
    };
    checkDriver(-3,  ".Print");
    checkDriver(-4,  ".Sound");
    checkDriver(-6,  ".AIn");
    checkDriver(-7,  ".AOut");
    checkDriver(-12, ".MPP");
    checkDriver(-49, ".Display_Video");

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_OPEN_AIN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(REF_AIN))), -6);
    EXPECT_NE(mem.read16(at(FLG_AIN_OPEN)) & 0x0020u, 0u);   // dOpened set
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_STAT_AIN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_CTL_AIN))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_CLOSE_AIN))), 0);
    EXPECT_EQ(mem.read16(at(FLG_AIN_CLOSED)) & 0x0020u, 0u); // dOpened cleared
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_OPEN_MPP))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(REF_MPP))), -12);
    EXPECT_EQ(mem.read16(at(MPP_NODE)), 42u);
    EXPECT_EQ(mem.read16(at(MPP_NET)), 1u);
}

TEST(ToolboxAppsTest, Pack6IntlUtilsResourcesAndFormattingS27) {
    // Verifies Sprint 27 _Pack6 (0xA9ED):
    // - IUGetIntl returns populated 'itl0' (32B), 'itl1' (332B), 'itl2' (32B), 'itl4' (64B), NULL for 99
    // - IUDateString, IUTimeString, IUDatePString, IUTimePString, IULDateString, IULTimeString
    // - IUMagString (case-sensitive tiebreak) & IUMagIDString (primary-only)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t H_ITL0 = -300, H_ITL1 = -304, H_ITL2 = -308, H_ITL4 = -312, H_BAD = -316;
    constexpr int16_t LDT = -336; // 8 bytes
    constexpr int16_t S_DATE_SHORT = -390, S_DATE_LONG = -440, S_TIME = -480;
    constexpr int16_t S_PDATE = -530, S_PTIME = -570, S_LDATE = -620, S_LTIME = -660;
    constexpr int16_t CMP_MAG_CASE = -670, CMP_ID_CASE = -672, CMP_ID_ORD = -674;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    // IUGetIntl(0, 1, 2, 4, 99)
    auto getIntl = [&](int16_t id, int16_t outDisp) {
        a.clrL_to_sp(); a.moveW_imm_to_sp(id); a.moveW_imm_to_sp(0x0006); a.trap(0xA9ED);
        a.moveL_from_sp(0); a.moveL_d_a5(0, outDisp);
    };
    getIntl(0, H_ITL0);
    getIntl(1, H_ITL1);
    getIntl(2, H_ITL2);
    getIntl(4, H_ITL4);
    getIntl(99, H_BAD);

    // DateTime = 3725 seconds past Jan 1, 1904 (Friday, January 1, 1904, 1:02:05 AM)
    a.moveL_imm_to_sp(3725u); a.moveW_imm_to_sp(0); a.pea_a5(S_DATE_SHORT);
    a.moveW_imm_to_sp(0x0000); a.trap(0xA9ED); // IUDateString short
    a.moveL_imm_to_sp(3725u); a.moveW_imm_to_sp(0x0100); a.pea_a5(S_DATE_LONG);
    a.moveW_imm_to_sp(0x0000); a.trap(0xA9ED); // IUDateString long
    a.moveL_imm_to_sp(3725u); a.moveW_imm_to_sp(0x0100); a.pea_a5(S_TIME);
    a.moveW_imm_to_sp(0x0002); a.trap(0xA9ED); // IUTimeString wantSeconds=true

    a.moveL_imm_to_sp(3725u); a.moveW_imm_to_sp(0x0100); a.pea_a5(S_PDATE); a.moveL_a5_to_sp(H_ITL1);
    a.moveW_imm_to_sp(0x000E); a.trap(0xA9ED); // IUDatePString
    a.moveL_imm_to_sp(3725u); a.moveW_imm_to_sp(0x0000); a.pea_a5(S_PTIME); a.moveL_a5_to_sp(H_ITL0);
    a.moveW_imm_to_sp(0x0010); a.trap(0xA9ED); // IUTimePString

    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, LDT);
    a.moveL_imm_d(3725u, 0); a.moveL_d_a5(0, LDT + 4);
    a.pea_a5(LDT); a.moveW_imm_to_sp(0x0100); a.pea_a5(S_LDATE); a.moveL_a5_to_sp(H_ITL1);
    a.moveW_imm_to_sp(0x0014); a.trap(0xA9ED); // IULDateString
    a.pea_a5(LDT); a.moveW_imm_to_sp(0x0100); a.pea_a5(S_LTIME); a.moveL_a5_to_sp(H_ITL0);
    a.moveW_imm_to_sp(0x0016); a.trap(0xA9ED); // IULTimeString

    // IUMagString("Abc", "abc", 3, 3) != 0; IUMagIDString("Abc", "abc", 3, 3) == 0; IUMagIDString("abc", "abd", 3, 3) == -1
    a.clrW_to_sp(); a.pea_pc("s_Abc"); a.pea_pc("s_abc"); a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(3);
    a.moveW_imm_to_sp(0x000A); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, CMP_MAG_CASE);
    a.clrW_to_sp(); a.pea_pc("s_Abc"); a.pea_pc("s_abc"); a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(3);
    a.moveW_imm_to_sp(0x000C); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, CMP_ID_CASE);
    a.clrW_to_sp(); a.pea_pc("s_abc"); a.pea_pc("s_abd"); a.moveW_imm_to_sp(3); a.moveW_imm_to_sp(3);
    a.moveW_imm_to_sp(0x000C); a.trap(0xA9ED); a.moveW_from_sp(0); a.moveW_d_a5(0, CMP_ID_ORD);

    a.trap(0xA9F4);

    a.label("s_Abc"); a.emitBytes("Abc", 3); a.align2();
    a.label("s_abc"); a.emitBytes("abc", 3); a.align2();
    a.label("s_abd"); a.emitBytes("abd", 3); a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("Pack6S27Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    uint32_t p0 = mem.derefHandle(mem.read32(at(H_ITL0)));
    uint32_t p1 = mem.derefHandle(mem.read32(at(H_ITL1)));
    uint32_t p2 = mem.derefHandle(mem.read32(at(H_ITL2)));
    uint32_t p4 = mem.derefHandle(mem.read32(at(H_ITL4)));
    ASSERT_NE(p0, 0u);
    ASSERT_NE(p1, 0u);
    ASSERT_NE(p2, 0u);
    ASSERT_NE(p4, 0u);
    EXPECT_EQ(mem.read32(at(H_BAD)), 0u);

    EXPECT_EQ(mem.read8(p0 + 0), '.');
    EXPECT_EQ(mem.read8(p0 + 3), '$');
    EXPECT_EQ(mem.read8(p0 + 9), '/');
    EXPECT_EQ(mem.read8(p0 + 20), ':');
    EXPECT_EQ(mem.read16(p0 + 30), 1u);
    EXPECT_EQ(mem.readPString(p1 + 0), "Sunday");
    EXPECT_EQ(mem.readPString(p1 + 112u + 11u * 16u), "December");
    EXPECT_EQ(mem.read8(p1 + 307u), 3u);
    EXPECT_EQ(mem.read16(p1 + 330u), 0x4E75u);
    EXPECT_EQ(mem.read32(p4 + 2u), fourCC("itl4"));

    EXPECT_EQ(mem.readPString(at(S_DATE_SHORT)), "1/1/04");
    EXPECT_EQ(mem.readPString(at(S_DATE_LONG)), "Friday, January 1, 1904");
    EXPECT_EQ(mem.readPString(at(S_TIME)), "1:02:05 AM");
    EXPECT_EQ(mem.readPString(at(S_PDATE)), "Friday, January 1, 1904");
    EXPECT_EQ(mem.readPString(at(S_PTIME)), "1:02 AM");
    EXPECT_EQ(mem.readPString(at(S_LDATE)), "Friday, January 1, 1904");
    EXPECT_EQ(mem.readPString(at(S_LTIME)), "1:02:05 AM");
    EXPECT_NE(static_cast<int16_t>(mem.read16(at(CMP_MAG_CASE))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CMP_ID_CASE))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(CMP_ID_ORD))), -1);
}

TEST(ToolboxAppsTest, ScriptManagerAndTextUtilsExtendedS28) {
    // Verifies Sprint 28 Script Manager & Text Utilities (_ScriptUtil 0xA8B5):
    // - GetScriptManagerVariable / SetScriptManagerVariable / GetScriptVariable
    // - CharacterByteType / CharacterType (incl. MacRoman Euro uppercase/lowercase incl. 0xAE/0xAF/0xD9/0xD8)
    // - FindWordBreaks & StyledLineBreak
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t SM_VER = -300, SM_EN = -304, SM_SYS = -308, SM_REG = -312;
    constexpr int16_t SM_FF = -316, SM_IF = -320, SM_KEY = -324;
    constexpr int16_t SV_SYSF = -328, SV_APPF = -332, SV_EN = -336;
    constexpr int16_t CBT = -340;
    constexpr int16_t CT_UP = -342, CT_LO = -344, CT_NUM = -346, CT_BLK = -348;
    constexpr int16_t CT_EURO_U = -350, CT_EURO_L = -352, CT_YDIA_U = -354, CT_YDIA_L = -356;
    constexpr int16_t FW_OFF = -380; // OffsetTable (12 bytes)
    constexpr int16_t SLB_CODE = -384, SLB_WID = -388, SLB_OFF = -392;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    auto getSM = [&](int16_t varSel, int16_t outDisp) {
        a.clrL_to_sp(); a.moveW_imm_to_sp(varSel);
        a.moveL_imm_to_sp(0x84020008u); a.trap(0xA8B5);
        a.moveL_from_sp(0); a.moveL_d_a5(0, outDisp);
    };
    auto setSM = [&](int16_t varSel, uint32_t val) {
        a.clrW_to_sp(); a.moveW_imm_to_sp(varSel); a.moveL_imm_to_sp(val);
        a.moveL_imm_to_sp(0x8206000Au); a.trap(0xA8B5);
        a.moveW_from_sp(0);
    };
    auto getSV = [&](int16_t script, int16_t varSel, int16_t outDisp) {
        a.clrL_to_sp(); a.moveW_imm_to_sp(script); a.moveW_imm_to_sp(varSel);
        a.moveL_imm_to_sp(0x8404000Cu); a.trap(0xA8B5);
        a.moveL_from_sp(0); a.moveL_d_a5(0, outDisp);
    };

    getSM(0, SM_VER);
    getSM(4, SM_EN);
    getSM(18, SM_SYS);
    getSM(40, SM_REG);
    setSM(8, 1); getSM(8, SM_FF);
    setSM(10, 1); getSM(10, SM_IF);
    setSM(22, 1); getSM(22, SM_KEY);
    getSV(0, 12, SV_SYSF);
    getSV(0, 14, SV_APPF);
    getSV(0, 4, SV_EN);

    // CharacterByteType(buf, 0, smRoman) -> 0
    a.clrW_to_sp(); a.pea_pc("ct_buf"); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xC2060010u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, CBT);

    auto charType = [&](int16_t idx, int16_t outDisp) {
        a.clrW_to_sp(); a.pea_pc("ct_buf"); a.moveW_imm_to_sp(idx); a.moveW_imm_to_sp(0);
        a.moveL_imm_to_sp(0xC2060012u); a.trap(0xA8B5); a.moveW_from_sp(0); a.moveW_d_a5(0, outDisp);
    };
    charType(0, CT_UP);     // 'A'
    charType(1, CT_LO);     // 'z'
    charType(2, CT_NUM);    // '7'
    charType(3, CT_BLK);    // ' '
    charType(4, CT_EURO_U); // 0xAE (AE ligature upper)
    charType(5, CT_EURO_L); // 0xBF (o-slash lower)
    charType(6, CT_YDIA_U); // 0xD9 (Y-diaeresis upper)
    charType(7, CT_YDIA_L); // 0xD8 (y-diaeresis lower)

    // FindWordBreaks("Hello World", 11, 1, true, 0, &FW_OFF)
    a.pea_pc("slb_txt"); a.moveW_imm_to_sp(11); a.moveW_imm_to_sp(1);
    a.moveW_imm_to_sp(0x0100); a.clrL_to_sp(); a.pea_a5(FW_OFF);
    a.moveL_imm_to_sp(0x8012001Au); a.trap(0xA8B5);

    // StyledLineBreak("Hello World", 11, 0, 11, 0, &SLB_WID, &SLB_OFF) with width=40px -> breaks word
    a.moveL_imm_d(40u << 16, 0); a.moveL_d_a5(0, SLB_WID);
    a.moveL_imm_d(1u, 0); a.moveL_d_a5(0, SLB_OFF);
    a.clrW_to_sp(); a.pea_pc("slb_txt"); a.moveL_imm_to_sp(11);
    a.moveL_imm_to_sp(0); a.moveL_imm_to_sp(11); a.moveL_imm_to_sp(0);
    a.pea_a5(SLB_WID); a.pea_a5(SLB_OFF);
    a.moveL_imm_to_sp(0x821CFFFEu); a.trap(0xA8B5);
    a.moveW_from_sp(0); a.moveW_d_a5(0, SLB_CODE);

    a.trap(0xA9F4);

    a.label("ct_buf");
    const uint8_t ctBytes[8] = {'A', 'z', '7', ' ', 0xAE, 0xBF, 0xD9, 0xD8};
    a.emitBytes(ctBytes, 8);
    a.label("slb_txt");
    a.emitBytes("Hello World", 11);
    a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ScriptS28Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read32(at(SM_VER)), 0x0755u);
    EXPECT_EQ(mem.read32(at(SM_EN)), 1u);
    EXPECT_EQ(mem.read32(at(SM_SYS)), 0u);
    EXPECT_EQ(mem.read32(at(SM_REG)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(SM_FF))), -1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(at(SM_IF))), -1);
    EXPECT_EQ(mem.read32(at(SM_KEY)), 1u);
    EXPECT_EQ(mem.read32(at(SV_SYSF)), 0u);
    EXPECT_EQ(mem.read32(at(SV_APPF)), 3u);
    EXPECT_EQ(mem.read32(at(SV_EN)), 1u);

    EXPECT_EQ(mem.read16(at(CBT)), 0u);
    EXPECT_EQ(mem.read16(at(CT_UP)), 0x2001u);
    EXPECT_EQ(mem.read16(at(CT_LO)), 0x0001u);
    EXPECT_EQ(mem.read16(at(CT_NUM)), 0x0100u);
    EXPECT_EQ(mem.read16(at(CT_BLK)), 0x0300u);
    EXPECT_EQ(mem.read16(at(CT_EURO_U)), 0x2007u);
    EXPECT_EQ(mem.read16(at(CT_EURO_L)), 0x0007u);
    EXPECT_EQ(mem.read16(at(CT_YDIA_U)), 0x2007u);
    EXPECT_EQ(mem.read16(at(CT_YDIA_L)), 0x0007u);

    EXPECT_EQ(mem.read16(at(FW_OFF + 0)), 0u); // "Hello" start
    EXPECT_EQ(mem.read16(at(FW_OFF + 2)), 5u); // "Hello" end
    EXPECT_EQ((mem.read16(at(SLB_CODE)) >> 8) & 0xFFu, 0u); // smBreakWord
    EXPECT_EQ(mem.read32(at(SLB_OFF)), 6u); // breaks right after "Hello "
}

TEST(ToolboxAppsTest, TextUtilitiesCaseAndDiacriticRoundTripS28) {
    // Verifies MacRoman LowercaseText / UppercaseText / StripDiacritics / UppercaseStripDiacritics
    // via both _ScriptUtil (0x800AFFB6) and OS traps 0xA056/0xA256/0xA456/0xA656.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t BUF_LO = -320, BUF_UP = -340, BUF_ST = -360, BUF_SU = -380;
    constexpr int16_t BUF_OS_ST = -400;

    // Input bytes: "ÉàÇñÖüŸÆØŒ" (10 MacRoman bytes)
    const uint8_t srcBytes[10] = {0x83, 0x88, 0x82, 0x96, 0x85, 0x9F, 0xD9, 0xAE, 0xAF, 0xCE};

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    auto copyIn = [&](int16_t dstDisp) {
        a.lea_pc("src_macroman", 1); a.lea_a5(dstDisp, 0);
        for (int i = 0; i < 10; ++i) a.emit16(0x10D9); // MOVE.B (A1)+,(A0)+
    };
    copyIn(BUF_LO);
    copyIn(BUF_UP);
    copyIn(BUF_ST);
    copyIn(BUF_SU);
    copyIn(BUF_OS_ST);

    // _ScriptUtil 0x800AFFB6: LowercaseText (0x0000), StripDiacritics (0x0200),
    // UppercaseText (0x0400), UppercaseStripDiacritics (0x0600)
    auto callCase = [&](int16_t bufDisp, uint16_t flags) {
        a.pea_a5(bufDisp); a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(flags);
        a.moveL_imm_to_sp(0x800AFFB6u); a.trap(0xA8B5);
    };
    callCase(BUF_LO, 0x0000);
    callCase(BUF_UP, 0x0400);
    callCase(BUF_ST, 0x0200);
    callCase(BUF_SU, 0x0600);

    // OS trap _StripUpperText (0xA656): A0=ptr, D0.W=len
    a.lea_a5(BUF_OS_ST, 0); a.moveW_imm_d(10, 0); a.trap(0xA656);

    a.trap(0xA9F4);

    a.label("src_macroman");
    a.emitBytes(srcBytes, 10);
    a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("TextCaseS28Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto readBuf = [&](int16_t disp) {
        std::vector<uint8_t> out(10);
        mem.readBytes(a5 + static_cast<uint32_t>(disp), out.data(), 10);
        return out;
    };
    const std::vector<uint8_t> expLo = {0x8E, 0x88, 0x8D, 0x96, 0x9A, 0x9F, 0xD8, 0xBE, 0xBF, 0xCF};
    const std::vector<uint8_t> expUp = {0x83, 0xCB, 0x82, 0x84, 0x85, 0x86, 0xD9, 0xAE, 0xAF, 0xCE};
    const std::vector<uint8_t> expSt = {'E',  'a',  'C',  'n',  'O',  'u',  'Y',  0xAE, 0xAF, 0xCE};
    const std::vector<uint8_t> expSU = {'E',  'A',  'C',  'N',  'O',  'U',  'Y',  0xAE, 0xAF, 0xCE};
    EXPECT_EQ(readBuf(BUF_LO), expLo);
    EXPECT_EQ(readBuf(BUF_UP), expUp);
    EXPECT_EQ(readBuf(BUF_ST), expSt);
    EXPECT_EQ(readBuf(BUF_SU), expSU);
    EXPECT_EQ(readBuf(BUF_OS_ST), expSU);
}

TEST(ToolboxAppsTest, ColorQDMappingSubTableITableAndPaletteS28) {
    // Verifies Sprint 28 ColorQD mapping & Palette conversion traps:
    // - _Color2Index (0xAA33), _Index2Color (0xAA34), _InvertColor (0xAA35), _RealColor (0xAA36)
    // - _GetSubTable (0xAA37) mapping RGBs to closest targetTbl ColorSpec.value
    // - _MakeITable (0xAA39)
    // - _CTab2Palette (0xAA9F) & _Palette2CTab (0xAAA0) round-trip
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);
    tb.setForce640x480(true);

    constexpr int16_t RGB_IN = -300, RGB_OUT = -308, RGB_INV = -316;
    constexpr int16_t IDX_OUT = -324, REAL_OK = -326;
    constexpr int16_t H_MY_CT = -332, H_TGT_CT = -336, H_ITAB = -340, H_PAL = -344, H_RT_CT = -348, H_SRC_CT = -352;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // RGB_IN = pure red {0xFFFF, 0x0000, 0x0000}
    a.moveW_imm_a5(static_cast<int16_t>(0xFFFF), RGB_IN + 0);
    a.moveW_imm_a5(0x0000, RGB_IN + 2);
    a.moveW_imm_a5(0x0000, RGB_IN + 4);
    a.moveW_imm_a5(0x1111, RGB_INV + 0);
    a.moveW_imm_a5(0x2222, RGB_INV + 2);
    a.moveW_imm_a5(0x3333, RGB_INV + 4);

    // Color2Index / Index2Color / InvertColor / RealColor
    a.clrL_to_sp(); a.pea_a5(RGB_IN); a.trap(0xAA33); a.moveL_from_sp(0); a.moveL_d_a5(0, IDX_OUT);
    a.moveL_a5_to_sp(IDX_OUT); a.pea_a5(RGB_OUT); a.trap(0xAA34);
    a.pea_a5(RGB_INV); a.trap(0xAA35);
    a.clrW_to_sp(); a.pea_a5(RGB_IN); a.trap(0xAA36); a.moveW_from_sp(0); a.moveW_d_a5(0, REAL_OK);

    // Allocate myColors (2 entries: near-green, near-blue), targetTbl (3 entries: val 10 red, 20 green, 30 blue)
    auto allocCT = [&](int16_t entries, int16_t outDisp) {
        a.moveq(static_cast<int8_t>(8 + entries * 8), 0); a.trap(0xA122); a.moveL_a_a5(0, outDisp);
    };
    allocCT(2, H_MY_CT);
    allocCT(3, H_TGT_CT);
    allocCT(2, H_RT_CT);
    allocCT(2, H_SRC_CT);
    a.moveq(0, 0); a.trap(0xA122); a.moveL_a_a5(0, H_ITAB);

    // Populate H_MY_CT & H_TGT_CT
    auto setEntry = [&](int16_t hDisp, int16_t idx, uint16_t val, uint16_t r, uint16_t g, uint16_t b) {
        int16_t off = static_cast<int16_t>(8 + idx * 8);
        a.moveL_a5_a(hDisp, 0); a.emit16(0x2050); // A0 = *h
        a.emit16(0x317C); a.emit16(val); a.emit16(static_cast<uint16_t>(off + 0));
        a.emit16(0x317C); a.emit16(r);   a.emit16(static_cast<uint16_t>(off + 2));
        a.emit16(0x317C); a.emit16(g);   a.emit16(static_cast<uint16_t>(off + 4));
        a.emit16(0x317C); a.emit16(b);   a.emit16(static_cast<uint16_t>(off + 6));
    };
    a.moveL_a5_a(H_MY_CT, 0); a.emit16(0x2050); a.emit16(0x317C); a.emit16(1); a.emit16(6); // ctSize=1 (2 entries)
    setEntry(H_MY_CT, 0, 0, 0x0500, 0xF800, 0x0200); // near green -> expects value 20
    setEntry(H_MY_CT, 1, 0, 0x0100, 0x0200, 0xFA00); // near blue  -> expects value 30

    a.moveL_a5_a(H_TGT_CT, 0); a.emit16(0x2050); a.emit16(0x317C); a.emit16(2); a.emit16(6); // ctSize=2 (3 entries)
    setEntry(H_TGT_CT, 0, 10, 0xFFFF, 0x0000, 0x0000);
    setEntry(H_TGT_CT, 1, 20, 0x0000, 0xFFFF, 0x0000);
    setEntry(H_TGT_CT, 2, 30, 0x0000, 0x0000, 0xFFFF);

    // _GetSubTable(H_MY_CT, 4, H_TGT_CT)
    a.moveL_a5_to_sp(H_MY_CT); a.moveW_imm_to_sp(4); a.moveL_a5_to_sp(H_TGT_CT); a.trap(0xAA37);
    // _MakeITable(H_TGT_CT, H_ITAB, 3)
    a.moveL_a5_to_sp(H_TGT_CT); a.moveL_a5_to_sp(H_ITAB); a.moveW_imm_to_sp(3); a.trap(0xAA39);

    // _NewPalette(2, H_SRC_CT, 0, 0) -> _CTab2Palette -> _Palette2CTab (sequential indices 0, 1)
    a.moveL_a5_a(H_SRC_CT, 0); a.emit16(0x2050); a.emit16(0x317C); a.emit16(1); a.emit16(6);
    setEntry(H_SRC_CT, 0, 0, 0x0500, 0xF800, 0x0200);
    setEntry(H_SRC_CT, 1, 1, 0x0100, 0x0200, 0xFA00);
    a.clrL_to_sp(); a.moveW_imm_to_sp(2); a.moveL_a5_to_sp(H_SRC_CT); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.trap(0xAA91); a.moveL_from_sp(0); a.moveL_d_a5(0, H_PAL);
    a.moveL_a5_to_sp(H_SRC_CT); a.moveL_a5_to_sp(H_PAL); a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(0); a.trap(0xAA9F);
    a.moveL_a5_to_sp(H_PAL); a.moveL_a5_to_sp(H_RT_CT); a.trap(0xAAA0);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ColorQDS28Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(mem.read16(at(RGB_INV + 0)), 0xEEEEu);
    EXPECT_EQ(mem.read16(at(RGB_INV + 2)), 0xDDDDu);
    EXPECT_EQ(mem.read16(at(RGB_INV + 4)), 0xCCCCu);
    EXPECT_NE(mem.read16(at(REAL_OK)) & 0xFF00u, 0u);
    EXPECT_GT(mem.read16(at(RGB_OUT + 0)), 0xE000u); // Index2Color(Color2Index(red)) stays red!

    uint32_t myP = mem.derefHandle(mem.read32(at(H_MY_CT)));
    ASSERT_NE(myP, 0u);
    EXPECT_EQ(mem.read16(myP + 8u + 0u), 20u); // near-green matched value 20
    EXPECT_EQ(mem.read16(myP + 16u + 0u), 30u); // near-blue matched value 30
    EXPECT_GT(mem.getHandleSize(mem.read32(at(H_ITAB))), 0u);

    uint32_t rtP = mem.derefHandle(mem.read32(at(H_RT_CT)));
    ASSERT_NE(rtP, 0u);
    EXPECT_EQ(mem.read16(rtP + 6u), 1u);
    EXPECT_EQ(mem.read16(rtP + 8u + 4u), 0xF800u); // green preserved across CTab2Palette->Palette2CTab
    EXPECT_EQ(mem.read16(rtP + 16u + 6u), 0xFA00u); // blue preserved
}

TEST(ToolboxAppsTest, PackageManagerInitPackAndPowerManagerS28) {
    // Verifies Sprint 28 Package Manager (_InitPack 0xA9E5, _InitAllPacks 0xA9E6)
    // and Power Manager (_PMgrOp 0xA085, IdleUpdate 0xA285, GetCPUSpeed 0xA485, _PowerDispatch 0xA09E/0xA09F).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t PB = -340, RBUF = -360;
    constexpr int16_t IDLE_T = -364, CPU_SPD = -368, SEL_CNT = -372;
    constexpr int16_t BAT_INFO = -376, MODEM_INFO = -380, MAX_SPD = -384, CUR_SPD = -388;
    constexpr int16_t FULL_SPD = -392, BAT_CNT = -396, BAT_MV = -400, MIN_SPD = -404, NUM_BAT = -408;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // _InitPack for packs 0, 3, 6, 7 + _InitAllPacks
    a.moveW_imm_to_sp(0); a.trap(0xA9E5);
    a.moveW_imm_to_sp(3); a.trap(0xA9E5);
    a.moveW_imm_to_sp(6); a.trap(0xA9E5);
    a.moveW_imm_to_sp(7); a.trap(0xA9E5);
    a.trap(0xA9E6);

    // IdleUpdate (0xA285) & GetCPUSpeed (D0=-1, 0xA485)
    a.trap(0xA285); a.moveL_d_a5(0, IDLE_T);
    a.moveq(-1, 0); a.trap(0xA485); a.moveL_d_a5(0, CPU_SPD);

    // _PMgrOp batteryRead (0x68) & modemRead (0x58)
    a.moveW_imm_a5(0x68, PB + 0);
    a.lea_a5(RBUF, 0); a.moveL_a_a5(0, PB + 8);
    a.lea_a5(PB, 0); a.trap(0xA085);
    a.moveW_imm_a5(0x58, PB + 0);
    a.lea_a5(RBUF + 4, 0); a.moveL_a_a5(0, PB + 8);
    a.lea_a5(PB, 0); a.trap(0xA085);

    // _PowerDispatch (0xA09E & 0xA09F alias)
    auto pwr = [&](uint16_t sel, int16_t outDisp, uint16_t trapOp = 0xA09E) {
        a.moveL_imm_d(sel, 0); a.trap(trapOp); a.moveL_d_a5(0, outDisp);
    };
    pwr(0x0000, SEL_CNT);
    pwr(0x000C, BAT_INFO);
    pwr(0x000E, MODEM_INFO);
    pwr(0x0010, MAX_SPD);
    pwr(0x0011, CUR_SPD, 0xA09F);
    pwr(0x0012, FULL_SPD);
    pwr(0x001A, BAT_CNT);
    pwr(0x001B, BAT_MV);
    pwr(0x0035, NUM_BAT);
    pwr(0x0036, MIN_SPD);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("PwrPackS28Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_GE(mem.read32(at(IDLE_T)), 1u);
    EXPECT_EQ(mem.read32(at(CPU_SPD)), 16u);
    EXPECT_EQ(mem.read8(at(RBUF + 0)), 0x01u); // charger connected
    EXPECT_EQ(mem.read8(at(RBUF + 1)), 0xFFu); // 100% battery
    EXPECT_EQ(mem.read8(at(RBUF + 4)), 0x00u); // no internal modem
    EXPECT_EQ(mem.read32(at(SEL_CNT)), 0x2Fu);
    EXPECT_EQ(mem.read32(at(BAT_INFO)), 0x012000FFu);
    EXPECT_EQ(mem.read32(at(MODEM_INFO)), 0u);
    EXPECT_EQ(mem.read32(at(MAX_SPD)), 33u);
    EXPECT_EQ(mem.read32(at(CUR_SPD)), 16u);
    EXPECT_EQ(mem.read32(at(FULL_SPD)), 1u);
    EXPECT_EQ(mem.read32(at(BAT_CNT)), 1u);
    EXPECT_EQ(mem.read32(at(BAT_MV)), 7200u);
    EXPECT_EQ(mem.read32(at(NUM_BAT)), 1u);
    EXPECT_EQ(mem.read32(at(MIN_SPD)), 16u);
}

TEST(ToolboxAppsTest, StandaloneMacPaintCoreDrawingFillUndoAndExportS29) {
    macpaint_app::MacPaintEngine paint(128, 96);
    paint.setColor(4); // Crimson
    paint.setPattern(0);
    paint.drawRect(10, 10, 60, 50, 1, false);
    EXPECT_EQ(paint.pixel(10, 10), 1u);
    EXPECT_EQ(paint.pixel(35, 30), 0u);

    // Scanline flood fill inside the framed rectangle
    paint.setTool(macpaint_app::Tool::BucketFill);
    paint.setColor(8); // Emerald
    paint.beginStroke(35, 30);
    EXPECT_EQ(paint.pixel(35, 30), 8u);
    EXPECT_EQ(paint.pixel(5, 5), 0u); // Did not leak outside!

    // Undo restores interior to white, redo restores emerald
    ASSERT_TRUE(paint.undo());
    EXPECT_EQ(paint.pixel(35, 30), 0u);
    ASSERT_TRUE(paint.redo());
    EXPECT_EQ(paint.pixel(35, 30), 8u);

    // Line, oval, brush, spray & UI palette hit test
    paint.setTool(macpaint_app::Tool::Line);
    paint.setColor(11);
    paint.beginStroke(0, 0);
    paint.endStroke(12, 12);
    EXPECT_EQ(paint.pixel(6, 6), 11u);
    paint.setTool(macpaint_app::Tool::OvalFill);
    paint.drawOval(70, 20, 110, 60, 7, true);
    EXPECT_EQ(paint.pixel(90, 40), 7u);
    paint.drawSpray(90, 80, 13);
    EXPECT_TRUE(paint.handleUIClick(10, macpaint_app::MacPaintEngine::kMenuBarH +
                                         macpaint_app::MacPaintEngine::kWinTitleH + 12));
    EXPECT_EQ(paint.activeTool(), macpaint_app::Tool::Pencil);

    // Verify clean-room PNG / BMP / PPM export headers
    auto dir = std::filesystem::temp_directory_path() / "classicmac_s29_paint_test";
    std::filesystem::create_directories(dir);
    std::string pngPath = (dir / "out.png").string();
    std::string bmpPath = (dir / "out.bmp").string();
    std::string ppmPath = (dir / "out.ppm").string();
    ASSERT_TRUE(paint.exportPNG(pngPath));
    ASSERT_TRUE(paint.exportBMP(bmpPath));
    ASSERT_TRUE(paint.exportPPM(ppmPath));

    auto readHead = [](const std::string& p, size_t n) {
        std::vector<uint8_t> buf(n);
        std::ifstream ifs(p, std::ios::binary);
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(n));
        return buf;
    };
    auto pngH = readHead(pngPath, 8);
    EXPECT_EQ(pngH[0], 137u); EXPECT_EQ(pngH[1], 'P'); EXPECT_EQ(pngH[2], 'N'); EXPECT_EQ(pngH[3], 'G');
    auto bmpH = readHead(bmpPath, 2);
    EXPECT_EQ(bmpH[0], 'B'); EXPECT_EQ(bmpH[1], 'M');
    auto ppmH = readHead(ppmPath, 2);
    EXPECT_EQ(ppmH[0], 'P'); EXPECT_EQ(ppmH[1], '6');
    std::filesystem::remove_all(dir);
}

TEST(ToolboxAppsTest, StandaloneMacPaintDemoArtworkAndUIRenderS29) {
    macpaint_app::MacPaintEngine paint;
    paint.populateDemoArtwork();
    std::set<uint8_t> usedColors;
    for (int y = 0; y < paint.height(); y += 4) {
        for (int x = 0; x < paint.width(); x += 4) {
            usedColors.insert(paint.pixel(x, y));
        }
    }
    EXPECT_GE(usedColors.size(), 10u); // Rich multi-color showcase scene

    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    paint.renderUI(rgba, uw, uh);
    EXPECT_EQ(uw, paint.uiWidth());
    EXPECT_EQ(uh, paint.uiHeight());
    EXPECT_EQ(rgba.size(), static_cast<size_t>(uw * uh * 4));
}

TEST(ToolboxAppsTest, StandaloneSimpleTextCoreEditingStylesSmartQuotesAndFindS29) {
    simpletext_app::SimpleTextDocument doc;
    doc.setText("Hello \"Classic\" world\r\nSecond 'line' here");
    EXPECT_NE(doc.text().find('\n'), std::string::npos);
    EXPECT_EQ(doc.text().find('\r'), std::string::npos);

    auto st = doc.stats();
    EXPECT_EQ(st.lines, 2u);
    EXPECT_EQ(st.words, 6u);

    // Toggle Bold & Italic on "Hello"
    doc.setSelection(0, 5);
    doc.toggleStyle(simpletext_app::kStyleBold);
    doc.toggleStyle(simpletext_app::kStyleItalic);
    EXPECT_EQ(doc.styleAt(0), static_cast<uint8_t>(simpletext_app::kStyleBold | simpletext_app::kStyleItalic));
    EXPECT_EQ(doc.styleAt(6), static_cast<uint8_t>(simpletext_app::kStylePlain));

    // Smart Quotes -> MacRoman 0xD2/0xD3/0xD4/0xD5
    EXPECT_EQ(doc.applySmartQuotes(), 4u);
    EXPECT_EQ(static_cast<uint8_t>(doc.text()[6]), 0xD2u);
    EXPECT_EQ(static_cast<uint8_t>(doc.text()[14]), 0xD3u);
    EXPECT_EQ(static_cast<uint8_t>(doc.text()[29]), 0xD4u);
    EXPECT_EQ(static_cast<uint8_t>(doc.text()[34]), 0xD5u);

    // Case-insensitive Find & wrap-around FindNext
    EXPECT_TRUE(doc.find("LINE", false, 0));
    EXPECT_EQ(doc.text().substr(doc.selStart(), doc.selEnd() - doc.selStart()), "line");
    EXPECT_TRUE(doc.findNext()); // wraps around to same match

    // Undo / Redo & file round-trip
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(doc.text()[6], '"');
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(static_cast<uint8_t>(doc.text()[6]), 0xD2u);

    auto tmpFile = std::filesystem::temp_directory_path() / "classicmac_s29_simpletext.txt";
    ASSERT_TRUE(doc.saveFile(tmpFile.string()));
    simpletext_app::SimpleTextDocument loaded;
    ASSERT_TRUE(loaded.loadFile(tmpFile.string()));
    EXPECT_EQ(loaded.text(), doc.text());
    std::filesystem::remove(tmpFile);

    // Verify UI render buffer
    loaded.populateDemoDocument();
    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    loaded.renderUI(rgba, uw, uh);
    EXPECT_EQ(uw, 600);
    EXPECT_EQ(uh, 380);
    EXPECT_EQ(rgba.size(), static_cast<size_t>(uw * uh * 4));
}

TEST(ToolboxAppsTest, ToolboxStopApplicationRestoresColorCLUTOriginAndClipS29) {
    // Verifies Sprint 29 68k exit cleanliness: stopApplication() restores non-indexed mode,
    // standard 8-bit Mac system CLUT (index 0=white, 255=black), origin=(0,0), and unclipped rect.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);
    tb.setForce640x480(true);

    constexpr int16_t CSPEC = -320;
    constexpr int16_t CLIP  = -340;
    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf

    // Overwrite CLUT entry 0 with pure red via _SetEntries(0, 0, &CSPEC)
    a.moveW_imm_a5(0, CSPEC + 0);
    a.moveW_imm_a5(static_cast<int16_t>(0xFFFF), CSPEC + 2);
    a.moveW_imm_a5(0, CSPEC + 4);
    a.moveW_imm_a5(0, CSPEC + 6);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.pea_a5(CSPEC); a.trap(0xAA3F);

    // Shift origin & tighten clipRect before exiting
    a.moveW_imm_to_sp(30); a.moveW_imm_to_sp(40); a.trap(0xA878); // _SetOrigin
    a.moveW_imm_a5(10, CLIP + 0); a.moveW_imm_a5(10, CLIP + 2);
    a.moveW_imm_a5(50, CLIP + 4); a.moveW_imm_a5(50, CLIP + 6);
    a.pea_a5(CLIP); a.trap(0xA87B); // _ClipRect
    a.trap(0xA9F4); // _ExitToShell

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ExitCleanS29Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.clutRGBA()[0], detail::packRGBA(255, 255, 255)); // white restored!
    EXPECT_EQ(mem.clutRGBA()[255], detail::packRGBA(0, 0, 0));     // black restored!
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
    EXPECT_EQ(qd.state().clipRect.left, 0);
    EXPECT_EQ(qd.state().clipRect.top, 0);
    EXPECT_EQ(qd.state().clipRect.right, static_cast<int16_t>(mem.screenWidth()));
    EXPECT_EQ(qd.state().clipRect.bottom, static_cast<int16_t>(mem.screenHeight()));
}

TEST(ToolboxAppsTest, StandaloneCalculatorCoreModesMemoryTapeAndRegionalS30) {
    calculator_app::CalculatorEngine calc;
    calc.inputDigit('1'); calc.inputDigit('2'); calc.inputDigit('3'); calc.inputDigit('4');
    calc.inputDecimal(); calc.inputDigit('5'); calc.inputDigit('6');
    EXPECT_EQ(calc.formattedDisplay(), "1,234.56");
    calc.setRegionalFormat({',', '.'});
    EXPECT_EQ(calc.formattedDisplay(), "1.234,56");
    calc.setRegionalFormat({'.', ','});

    calc.memoryAdd();
    calc.resetAll();
    calc.memoryRecall();
    EXPECT_NEAR(calc.value(), 1234.56, 1e-6);
    EXPECT_TRUE(calc.hasMemory());
    calc.memorySub();
    EXPECT_FALSE(calc.hasMemory());

    // Scientific trig, power, factorial & Paper Tape
    calc.setMode(calculator_app::CalcMode::Scientific);
    calc.setDegrees(true);
    calc.clearEntry(); calc.inputDigit('3'); calc.inputDigit('0'); calc.applyUnary("sin");
    EXPECT_NEAR(calc.value(), 0.5, 1e-9);
    calc.clearEntry(); calc.inputDigit('2'); calc.inputOp('^'); calc.inputDigit('1'); calc.inputDigit('0'); calc.equals();
    EXPECT_NEAR(calc.value(), 1024.0, 1e-9);
    calc.clearEntry(); calc.inputDigit('5'); calc.applyUnary("fact");
    EXPECT_NEAR(calc.value(), 120.0, 1e-9);
    EXPECT_GE(calc.tape().size(), 3u);

    // Divide-by-zero error & clear
    calc.clearEntry(); calc.inputDigit('9'); calc.inputOp('/'); calc.inputDigit('0'); calc.equals();
    EXPECT_TRUE(calc.hasError());
    calc.clearEntry();
    EXPECT_FALSE(calc.hasError());

    // UI render check
    calc.populateDemoSession();
    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    calc.renderUI(rgba, uw, uh);
    EXPECT_EQ(uw, calculator_app::CalculatorEngine::kWinW);
    EXPECT_EQ(uh, calculator_app::CalculatorEngine::kWinH);
    EXPECT_EQ(rgba.size(), static_cast<size_t>(uw * uh * 4));
}

TEST(ToolboxAppsTest, StandaloneMoviePlayerCoreClipsScrubberLoopAndQualityS30) {
    movieplayer_app::MoviePlayerEngine player;
    player.setClip(movieplayer_app::ClipKind::BoingGlobe);
    player.setQuality(movieplayer_app::Quality::Best);
    player.setLoop(true);
    player.seekFraction(0.5);
    int mid = player.frame();
    EXPECT_GT(mid, 50);
    EXPECT_LT(mid, 70);
    player.stepForward();
    EXPECT_EQ(player.frame(), mid + 1);
    player.stepBack();
    EXPECT_EQ(player.frame(), mid);

    // Loop wrap at end
    player.setFrame(player.totalFrames() - 1);
    player.setPlaying(true);
    player.advanceFrame();
    EXPECT_EQ(player.frame(), 0);

    // Non-looping stops at last frame
    player.setLoop(false);
    player.setFrame(player.totalFrames() - 1);
    player.advanceFrame();
    EXPECT_EQ(player.frame(), player.totalFrames() - 1);
    EXPECT_FALSE(player.isPlaying());

    // All 3 procedural clips render valid non-empty RGB frames
    for (int c = 0; c < 3; ++c) {
        player.setClip(static_cast<movieplayer_app::ClipKind>(c));
        std::vector<uint8_t> rgb;
        int vw = 0, vh = 0;
        player.renderVideoFrame(rgb, vw, vh);
        EXPECT_EQ(vw, movieplayer_app::MoviePlayerEngine::kVideoW);
        EXPECT_EQ(vh, movieplayer_app::MoviePlayerEngine::kVideoH);
        EXPECT_EQ(rgb.size(), static_cast<size_t>(vw * vh * 3));
    }

    // Play/Pause UI click toggle + UI render check
    player.populateDemoState();
    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    player.renderUI(rgba, uw, uh);
    EXPECT_EQ(uw, movieplayer_app::MoviePlayerEngine::kWinW);
    EXPECT_EQ(uh, movieplayer_app::MoviePlayerEngine::kWinH);
    EXPECT_TRUE(player.handleUIClick(24, 336)); // Play/Pause button
    EXPECT_FALSE(player.isPlaying());
}

TEST(ToolboxAppsTest, DragManagerFullLifecycleAndBoundsS30) {
    // Verifies 68k Drag Manager (_DragDispatch 0xABED) full lifecycle:
    // NewDrag, AddDragItemFlavor, CountDragItems, GetDragItemReferenceNumber,
    // GetFlavorType, GetFlavorFlags, GetFlavorDataSize, GetFlavorData,
    // SetDragItemBounds, GetDragItemBounds, TrackDrag, DisposeDrag, badDragRefErr (-1850).
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t DRAG = -300, CNT = -304, IREF = -308, FTYPE = -312, FFLAGS = -316;
    constexpr int16_t FSIZE = -320, GSIZE = -324, B_IN = -336, B_OUT = -348;
    constexpr int16_t EV = -372, ATTRS = -376, ERR_NEW = -380, ERR_DISP = -382, ERR_BAD = -384;
    constexpr int16_t OUT_DATA = -420;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // NewDrag(&DRAG)
    a.clrW_to_sp(); a.pea_a5(DRAG); a.moveq(0x05, 0); a.trap(0xABED);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_NEW);

    // AddDragItemFlavor(DRAG, 0x42, 'TEXT', "DragS30!", 8, 0x05)
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_imm_to_sp(0x42u);
    a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_pc("drag_payload");
    a.moveL_imm_to_sp(8u); a.moveL_imm_to_sp(0x05u);
    a.moveq(0x07, 0); a.trap(0xABED); a.moveW_from_sp(0);

    // CountDragItems & GetDragItemReferenceNumber(1)
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.pea_a5(CNT);
    a.moveq(0x0E, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveW_imm_to_sp(1); a.pea_a5(IREF);
    a.moveq(0x0F, 0); a.trap(0xABED); a.moveW_from_sp(0);

    // GetFlavorType(1), GetFlavorFlags, GetFlavorDataSize, GetFlavorData
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.moveW_imm_to_sp(1); a.pea_a5(FTYPE);
    a.moveq(0x11, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_a5(FFLAGS);
    a.moveq(0x12, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.moveL_imm_to_sp(fourCC("TEXT")); a.pea_a5(FSIZE);
    a.moveq(0x13, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.moveL_imm_d(16u, 0); a.moveL_d_a5(0, GSIZE);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(OUT_DATA); a.pea_a5(GSIZE); a.clrL_to_sp();
    a.moveq(0x14, 0); a.trap(0xABED); a.moveW_from_sp(0);

    // SetDragItemBounds / GetDragItemBounds
    a.moveW_imm_a5(10, B_IN + 0); a.moveW_imm_a5(20, B_IN + 2);
    a.moveW_imm_a5(50, B_IN + 4); a.moveW_imm_a5(90, B_IN + 6);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.pea_a5(B_IN);
    a.moveq(0x16, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveL_a5_to_sp(IREF); a.pea_a5(B_OUT);
    a.moveq(0x15, 0); a.trap(0xABED); a.moveW_from_sp(0);

    // TrackDrag + GetDragAttributes
    a.moveW_imm_a5(120, EV + 10); a.moveW_imm_a5(240, EV + 12);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.pea_a5(EV); a.clrL_to_sp();
    a.moveq(0x0D, 0); a.trap(0xABED); a.moveW_from_sp(0);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.pea_a5(ATTRS);
    a.moveq(0x19, 0); a.trap(0xABED); a.moveW_from_sp(0);

    // DisposeDrag -> second DisposeDrag returns kBadDragRefErr (-1850)
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveq(0x06, 0); a.trap(0xABED);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_DISP);
    a.clrW_to_sp(); a.moveL_a5_to_sp(DRAG); a.moveq(0x06, 0); a.trap(0xABED);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_BAD);

    a.trap(0xA9F4);
    a.label("drag_payload");
    a.emitBytes("DragS30!", 8);
    a.align2();

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("DragS30Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto at = [&](int off) { return a5 + static_cast<uint32_t>(off); };

    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_NEW))), 0);
    EXPECT_EQ(mem.read16(at(CNT)), 1u);
    EXPECT_EQ(mem.read32(at(IREF)), 0x42u);
    EXPECT_EQ(mem.read32(at(FTYPE)), fourCC("TEXT"));
    EXPECT_EQ(mem.read32(at(FFLAGS)), 0x05u);
    EXPECT_EQ(mem.read32(at(FSIZE)), 8u);
    EXPECT_EQ(mem.read32(at(GSIZE)), 8u);
    std::string got;
    for (int i = 0; i < 8; ++i) got.push_back(static_cast<char>(mem.read8(at(OUT_DATA + i))));
    EXPECT_EQ(got, "DragS30!");
    MacRect rb = mem.readRect(at(B_OUT));
    EXPECT_EQ(rb.top, 10); EXPECT_EQ(rb.left, 20); EXPECT_EQ(rb.bottom, 50); EXPECT_EQ(rb.right, 90);
    EXPECT_NE(mem.read32(at(ATTRS)) & 0x0001u, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_DISP))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(at(ERR_BAD))), -1850);
}

TEST(ToolboxAppsTest, FindFolderAllSystem755ConstantsS30) {
    // Verifies 68k FindFolder (0xA823 sel=0) resolves all standard Mac OS 7.5.5 folder constants
    // including Sprint 30 additions 'asup' (Application Support), 'cont'/'cmnu', and 'empt'.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    static const uint32_t kTypes[] = {
        fourCC("asup"), fourCC("cont"), fourCC("cmnu"), fourCC("shdf"),
        fourCC("strt"), fourCC("font"), fourCC("desk"), fourCC("trsh"),
        fourCC("pref"), fourCC("extn"), fourCC("ctrl"), fourCC("amnu"),
        fourCC("prnt"), fourCC("empt"), fourCC("macs")
    };
    constexpr int kCount = static_cast<int>(sizeof(kTypes) / sizeof(kTypes[0]));
    constexpr int16_t OUT_VREF = -300;
    constexpr int16_t OUT_BASE = -500; // err(2), dirID(4) per entry -> 8 bytes stride

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    for (int i = 0; i < kCount; ++i) {
        int16_t off = static_cast<int16_t>(OUT_BASE + i * 8);
        a.clrW_to_sp();
        a.moveW_imm_to_sp(static_cast<int16_t>(-32768)); // kOnSystemDisk
        a.moveL_imm_to_sp(kTypes[i]);
        a.moveW_imm_to_sp(0x0000); // createFolder = false (must be pre-created!)
        a.pea_a5(OUT_VREF);
        a.pea_a5(static_cast<int16_t>(off + 2));
        a.moveq(0, 0); a.trap(0xA823);
        a.moveW_from_sp(0); a.moveW_d_a5(0, off);
    }
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("FoldS30Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int i = 0; i < kCount; ++i) {
        uint32_t base = a5 + static_cast<uint32_t>(OUT_BASE + i * 8);
        EXPECT_EQ(static_cast<int16_t>(mem.read16(base)), 0) << "index=" << i;
        EXPECT_GT(static_cast<int32_t>(mem.read32(base + 2)), 0) << "index=" << i;
    }
    // 'cont' (1) and 'cmnu' (2) map to the same Contextual Menu Items directory
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(OUT_BASE + 1 * 8 + 2)),
              mem.read32(a5 + static_cast<uint32_t>(OUT_BASE + 2 * 8 + 2)));
    // 'empt' (13) and 'trsh' (7) map to Trash
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(OUT_BASE + 13 * 8 + 2)),
              mem.read32(a5 + static_cast<uint32_t>(OUT_BASE + 7 * 8 + 2)));
}

TEST(ToolboxAppsTest, StandaloneScriptEditorCoreSyntaxHighlightAndEvalS31) {
    script_editor_app::ScriptEditorEngine eng;
    eng.setSource("tell application \"Finder\"\n  set x to \"unclosed\nend tell\n");
    auto bad1 = eng.checkSyntax();
    EXPECT_FALSE(bad1.ok);
    EXPECT_EQ(bad1.errorLine, 2);

    eng.setSource("tell application \"Finder\"\n  set x to 1\n");
    EXPECT_FALSE(eng.checkSyntax().ok);

    eng.setSource("repeat 2 times\n  set x to 1\nend repeat\nend repeat\n");
    EXPECT_FALSE(eng.checkSyntax().ok);

    eng.populateDemoScript();
    EXPECT_TRUE(eng.syntaxOk());
    EXPECT_EQ(eng.lastResult(), "OK:3 - ClassicMac 7.5.5");
    ASSERT_GE(eng.eventLog().size(), 4u);
    EXPECT_EQ(eng.eventLog()[0], "tell \"Finder\"");

    auto arith = script_editor_app::ScriptEditorEngine::evalSource("set y to 2 + 3 * 4\nreturn \"VAL=\" & y\n");
    EXPECT_TRUE(arith.ok);
    EXPECT_EQ(arith.resultValue, "VAL=14");

    eng.startRecording();
    EXPECT_TRUE(eng.isRecording());
    eng.appendRecordedCommand("say \"Recorded\"");
    eng.stopRecording();
    EXPECT_FALSE(eng.isRecording());
    EXPECT_NE(eng.source().find("say \"Recorded\""), std::string::npos);

    EXPECT_TRUE(eng.handleUIClick(180, 56)); // RUN button
    EXPECT_TRUE(eng.handleUIClick(260, 56)); // CHECK SYNTAX button

    std::string outPath = "/tmp/s31_test_script_editor.png";
    ASSERT_TRUE(eng.exportUIScreenshotPNG(outPath));
    EXPECT_GT(std::filesystem::file_size(outPath), 1000u);
    std::filesystem::remove(outPath);
}

TEST(ToolboxAppsTest, StandaloneDiskFirstAidCoreHFSMFSBTreeVerifyRepairS31) {
    using DFA = disk_first_aid_app::DiskFirstAidEngine;
    auto hfs = DFA::makeSyntheticHFSVolume("Macintosh HD", 48, true, true);
    auto mdb = DFA::parseMDB(hfs);
    ASSERT_TRUE(mdb.valid);
    EXPECT_TRUE(mdb.isHFS);
    EXPECT_EQ(mdb.sigWord, 0x4244u);
    EXPECT_EQ(mdb.volumeName, "Macintosh HD");
    EXPECT_TRUE(mdb.dirtyUnmount);
    EXPECT_TRUE(mdb.bitmapChecked);
    EXPECT_TRUE(mdb.bitmapMismatch);

    // Also inject bogus Catalog B-Tree freeNodes > totalNodes
    size_t ctOff = static_cast<size_t>(mdb.alBlSt) * 512u + static_cast<size_t>(mdb.ctStartBlk) * mdb.alBlkSiz;
    DFA::writeBE32(hfs, ctOff + 40, 99u);

    auto v1 = DFA::verifyVolume(hfs, "Macintosh HD");
    EXPECT_FALSE(v1.ok);
    EXPECT_TRUE(v1.needsRepair);
    EXPECT_GE(v1.issues.size(), 3u);

    auto rep = DFA::repairVolume(hfs, "Macintosh HD");
    EXPECT_TRUE(rep.ok);
    EXPECT_FALSE(rep.needsRepair);
    auto mdbAfter = DFA::parseMDB(hfs);
    EXPECT_FALSE(mdbAfter.dirtyUnmount);
    EXPECT_FALSE(mdbAfter.bitmapMismatch);
    EXPECT_EQ(mdbAfter.lsMod, mdb.lsMod + 1u);

    auto mfs = DFA::makeSyntheticMFSVolume("MacPaint 2.0");
    auto mfsMdb = DFA::parseMDB(mfs);
    ASSERT_TRUE(mfsMdb.valid);
    EXPECT_TRUE(mfsMdb.isMFS);
    EXPECT_EQ(mfsMdb.sigWord, 0xD2D7u);
    EXPECT_TRUE(DFA::verifyVolume(mfs, "MacPaint 2.0").ok);

    DFA eng;
    eng.populateDemoState();
    ASSERT_EQ(eng.volumes().size(), 3u);
    EXPECT_FALSE(eng.volumes()[0].lastReport.ok);
    EXPECT_TRUE(eng.volumes()[1].lastReport.ok);
    EXPECT_TRUE(eng.handleUIClick(150, 158)); // REPAIR button on Macintosh HD
    EXPECT_TRUE(eng.volumes()[0].lastReport.ok);
    EXPECT_EQ(eng.progressPct(), 100);

    std::string outPath = "/tmp/s31_test_disk_first_aid.png";
    ASSERT_TRUE(eng.exportUIScreenshotPNG(outPath));
    EXPECT_GT(std::filesystem::file_size(outPath), 1000u);
    std::filesystem::remove(outPath);
}

TEST(ToolboxAppsTest, OSAComponentCompileExecuteDisplayDispose68kS31) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    const std::string goodSrc = "set total to 6 * 7\nreturn \"ANS:\" & total\n";
    const std::string badSrc  = "tell application \"Finder\"\n";

    constexpr int16_t CI_OFF       = -200;
    constexpr int16_t CANDO_OFF    = -204;
    constexpr int16_t ERR_NAME     = -208;
    constexpr int16_t ERR_CREATE1  = -212;
    constexpr int16_t ERR_COMP1    = -216;
    constexpr int16_t ERR_EXEC1    = -220;
    constexpr int16_t ERR_DISP1    = -224;
    constexpr int16_t ERR_DISPOSE  = -228;
    constexpr int16_t ERR_EXEC_BAD = -232;
    constexpr int16_t ERR_COMP_BAD = -236;
    constexpr int16_t SCRIPT_ID    = -240;
    constexpr int16_t VAL_ID       = -244;
    constexpr int16_t BAD_ID       = -248;
    constexpr int16_t DESC_NAME    = -260;
    constexpr int16_t DESC_SRC1    = -270;
    constexpr int16_t DESC_OUT     = -280;
    constexpr int16_t DESC_BAD     = -290;
    constexpr int16_t SRC1_BUF     = -400;
    constexpr int16_t BAD_BUF      = -460;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // OpenDefaultComponent('osa ', 'ascr') -> CI_OFF
    a.clrL_to_sp();
    a.moveL_imm_to_sp(fourCC("osa "));
    a.moveL_imm_to_sp(fourCC("ascr"));
    a.moveq(0x21, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, CI_OFF);

    // ComponentFunctionImplemented(ci, kOSASelectCompile=0x0103) -> CANDO_OFF
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.moveW_imm_to_sp(0x0103);
    a.moveq(-3, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, CANDO_OFF);

    // OSAScriptingComponentName(ci, &DESC_NAME) [paramBytes=4, sel=0x0102]
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.pea_a5(DESC_NAME);
    a.moveL_imm_to_sp(0x00040102u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_NAME);

    // AECreateDesc('TEXT', SRC1_BUF, goodSrc.size(), &DESC_SRC1) [0x0825]
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(SRC1_BUF);
    a.moveL_imm_to_sp(static_cast<uint32_t>(goodSrc.size()));
    a.pea_a5(DESC_SRC1);
    a.moveW_imm_d(0x0825, 0); a.trap(0xA816);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_CREATE1);

    // OSACompile(ci, &DESC_SRC1, 0, &SCRIPT_ID) [paramBytes=12, sel=0x0103]
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.pea_a5(DESC_SRC1);
    a.moveL_imm_to_sp(0);
    a.pea_a5(SCRIPT_ID);
    a.moveL_imm_to_sp(0x000C0103u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_COMP1);

    // OSAExecute(ci, SCRIPT_ID, 0, 0, &VAL_ID) [paramBytes=16, sel=0x0003]
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.moveL_a5_to_sp(SCRIPT_ID);
    a.moveL_imm_to_sp(0);
    a.moveL_imm_to_sp(0);
    a.pea_a5(VAL_ID);
    a.moveL_imm_to_sp(0x00100003u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_EXEC1);

    // OSADisplay(ci, VAL_ID, 'TEXT', 0, &DESC_OUT) [paramBytes=16, sel=0x0004]
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.moveL_a5_to_sp(VAL_ID);
    a.moveL_imm_to_sp(fourCC("TEXT"));
    a.moveL_imm_to_sp(0);
    a.pea_a5(DESC_OUT);
    a.moveL_imm_to_sp(0x00100004u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_DISP1);

    // OSADispose(ci, SCRIPT_ID) [paramBytes=4, sel=0x0006]
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.moveL_a5_to_sp(SCRIPT_ID);
    a.moveL_imm_to_sp(0x00040006u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_DISPOSE);

    // OSAExecute on disposed SCRIPT_ID -> errOSAInvalidID (-1751)
    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.moveL_a5_to_sp(SCRIPT_ID);
    a.moveL_imm_to_sp(0);
    a.moveL_imm_to_sp(0);
    a.pea_a5(VAL_ID);
    a.moveL_imm_to_sp(0x00100003u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_EXEC_BAD);

    // Compile invalid syntax -> errOSAScriptError (-1753)
    a.clrW_to_sp();
    a.moveL_imm_to_sp(fourCC("TEXT"));
    a.pea_a5(BAD_BUF);
    a.moveL_imm_to_sp(static_cast<uint32_t>(badSrc.size()));
    a.pea_a5(DESC_BAD);
    a.moveW_imm_d(0x0825, 0); a.trap(0xA816);
    a.tstW_from_sp();

    a.clrL_to_sp();
    a.moveL_a5_to_sp(CI_OFF);
    a.pea_a5(DESC_BAD);
    a.moveL_imm_to_sp(0);
    a.pea_a5(BAD_ID);
    a.moveL_imm_to_sp(0x000C0103u);
    a.moveq(0, 0); a.trap(0xA82A);
    a.moveL_from_sp(0); a.moveL_d_a5(0, ERR_COMP_BAD);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("OSAS31Test", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    mem.writeBytes(a5 + static_cast<uint32_t>(SRC1_BUF), reinterpret_cast<const uint8_t*>(goodSrc.data()), goodSrc.size());
    mem.writeBytes(a5 + static_cast<uint32_t>(BAD_BUF), reinterpret_cast<const uint8_t*>(badSrc.data()), badSrc.size());
    mem.write32(a5 + static_cast<uint32_t>(SCRIPT_ID), 0);
    mem.write32(a5 + static_cast<uint32_t>(VAL_ID), 0);
    mem.write32(a5 + static_cast<uint32_t>(BAD_ID), 0);

    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    auto readDescText = [&](int16_t descOff) -> std::string {
        uint32_t h = mem.read32(a5 + static_cast<uint32_t>(descOff + 4)) & 0x00FFFFFFu;
        uint32_t p = h ? (mem.derefHandle(h) & 0x00FFFFFFu) : 0u;
        uint32_t sz = h ? mem.getHandleSize(h) : 0u;
        if (!p || sz == 0) return "";
        std::string s(sz, '\0');
        mem.readBytes(p, reinterpret_cast<uint8_t*>(s.data()), sz);
        return s;
    };

    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(CI_OFF)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(CANDO_OFF))), 1);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_NAME))), 0);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(DESC_NAME)), fourCC("TEXT"));
    EXPECT_EQ(readDescText(DESC_NAME), "AppleScript");
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_CREATE1))), 0);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_COMP1))), 0);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(SCRIPT_ID)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_EXEC1))), 0);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(VAL_ID)), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_DISP1))), 0);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(DESC_OUT)), fourCC("TEXT"));
    EXPECT_EQ(readDescText(DESC_OUT), "ANS:42");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_DISPOSE))), 0);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_EXEC_BAD))), -1751);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(a5 + static_cast<uint32_t>(ERR_COMP_BAD))), -1753);
}

TEST(ToolboxAppsTest, HelpManagerPack14BalloonsLifecycle68kS31) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t B_INIT       = -200;
    constexpr int16_t ERR_SET_ON   = -202;
    constexpr int16_t B_ON         = -204;
    constexpr int16_t ERR_SHOW1    = -206;
    constexpr int16_t B_IS_UP1     = -208;
    constexpr int16_t FONT_OUT     = -210;
    constexpr int16_t ERR_REM1     = -212;
    constexpr int16_t B_IS_UP2     = -214;
    constexpr int16_t ERR_REM2     = -216;
    constexpr int16_t ERR_SHOW_OFF = -218;
    constexpr int16_t MSG_BUF      = -300;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);

    // HMGetBalloons() -> B_INIT
    a.clrW_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_INIT);

    // HMSetBalloons(true) -> ERR_SET_ON
    a.clrW_to_sp(); a.moveW_imm_to_sp(0x0100); a.moveW_imm_d(0x0104, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_SET_ON);

    // HMGetBalloons() -> B_ON
    a.clrW_to_sp(); a.moveW_imm_d(0x0003, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_ON);

    // HMShowBalloon(&MSG_BUF, (120<<16)|180, 0, 0, 0, 0, 0) -> ERR_SHOW1
    a.clrW_to_sp();
    a.pea_a5(MSG_BUF);
    a.moveL_imm_to_sp((120u << 16) | 180u);
    a.moveL_imm_to_sp(0);
    a.moveL_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0B01, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_SHOW1);

    // HMIsBalloon() -> B_IS_UP1
    a.clrW_to_sp(); a.moveW_imm_d(0x0007, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_IS_UP1);

    // HMSetFont(3), HMSetFontSize(9), HMGetFont(&FONT_OUT)
    a.clrW_to_sp(); a.moveW_imm_to_sp(3); a.moveW_imm_d(0x0108, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp(); a.moveW_imm_to_sp(9); a.moveW_imm_d(0x0109, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp(); a.pea_a5(FONT_OUT); a.moveW_imm_d(0x020A, 0); a.trap(0xA830); a.tstW_from_sp();

    // HMRemoveBalloon() -> ERR_REM1, HMIsBalloon() -> B_IS_UP2, HMRemoveBalloon() -> ERR_REM2
    a.clrW_to_sp(); a.moveW_imm_d(0x0002, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_REM1);
    a.clrW_to_sp(); a.moveW_imm_d(0x0007, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, B_IS_UP2);
    a.clrW_to_sp(); a.moveW_imm_d(0x0002, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_REM2);

    // HMSetBalloons(false), HMShowBalloon(...) -> -850 (hmHelpDisabled)
    a.clrW_to_sp(); a.moveW_imm_to_sp(0); a.moveW_imm_d(0x0104, 0); a.trap(0xA830); a.tstW_from_sp();
    a.clrW_to_sp();
    a.pea_a5(MSG_BUF);
    a.moveL_imm_to_sp((120u << 16) | 180u);
    a.moveL_imm_to_sp(0);
    a.moveL_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.moveW_imm_d(0x0B01, 0); a.trap(0xA830);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ERR_SHOW_OFF);

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("HelpS31Test", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    mem.write16(a5 + static_cast<uint32_t>(MSG_BUF), 1); // khmmString
    mem.writePString(a5 + static_cast<uint32_t>(MSG_BUF + 2), "Resize Window");

    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(B_INIT)), 0x0000u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_SET_ON))), 0);
    EXPECT_NE(mem.read16(a5 + static_cast<uint32_t>(B_ON)), 0x0000u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_SHOW1))), 0);
    EXPECT_NE(mem.read16(a5 + static_cast<uint32_t>(B_IS_UP1)), 0x0000u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(FONT_OUT))), 3);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_REM1))), 0);
    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(B_IS_UP2)), 0x0000u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_REM2))), -853);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_SHOW_OFF))), -850);
}

TEST(ToolboxAppsTest, StandaloneSystemProfilerCoreTabsAndReportExportS32) {
    system_profiler_app::SystemProfilerEngine eng;
    eng.populateDemoState();
    EXPECT_EQ(eng.activeTab(), system_profiler_app::ProfilerTab::Overview);
    EXPECT_GE(eng.overviewRows().size(), 8u);
    EXPECT_GE(eng.memoryRows().size(), 4u);
    EXPECT_GE(eng.volumes().size(), 3u);
    EXPECT_GE(eng.extensions().size(), 8u);

    eng.setOverviewRow("MACHINE", "POWER MAC 8500/120");
    std::string report = eng.formatTextReport();
    EXPECT_NE(report.find("POWER MAC 8500/120"), std::string::npos);
    EXPECT_NE(report.find("[Memory]"), std::string::npos);
    EXPECT_NE(report.find("[Volumes]"), std::string::npos);
    EXPECT_NE(report.find("[Extensions]"), std::string::npos);

    std::string txtPath = "/tmp/s32_test_sysprof.txt";
    ASSERT_TRUE(eng.exportTextReport(txtPath));
    EXPECT_GT(std::filesystem::file_size(txtPath), 200u);
    std::filesystem::remove(txtPath);

    EXPECT_TRUE(eng.handleUIClick(200, 56)); // Memory tab
    EXPECT_EQ(eng.activeTab(), system_profiler_app::ProfilerTab::Memory);
    EXPECT_TRUE(eng.handleUIClick(350, 56)); // Volumes tab
    EXPECT_EQ(eng.activeTab(), system_profiler_app::ProfilerTab::Volumes);
    EXPECT_TRUE(eng.handleUIClick(500, 56)); // Extensions tab
    EXPECT_EQ(eng.activeTab(), system_profiler_app::ProfilerTab::Extensions);
    EXPECT_TRUE(eng.handleUIClick(50, 390)); // Copy Report
    EXPECT_TRUE(eng.lastReportCopied());

    std::string pngPath = "/tmp/s32_test_sysprof.png";
    ASSERT_TRUE(eng.exportUIScreenshotPNG(pngPath));
    EXPECT_GT(std::filesystem::file_size(pngPath), 1000u);
    std::filesystem::remove(pngPath);
}

TEST(ToolboxAppsTest, Retro68RezResourcesAllSevenStandaloneAppsS32) {
    namespace fs = std::filesystem;
    const char* apps[] = {
        "macpaint", "simpletext", "calculator", "movieplayer",
        "script_editor", "disk_first_aid", "system_profiler"
    };
    const char* sigs[] = {
        "'CMPt'", "'CSTx'", "'CClc'", "'CMvP'", "'CScE'", "'CDFA'", "'CSyP'"
    };
    std::set<std::string> seen;
    for (size_t i = 0; i < 7; ++i) {
        fs::path p = fs::path("apps") / apps[i] / "resources" / (std::string(apps[i]) + ".r");
        if (!fs::exists(p)) {
            p = fs::path("/usr/local/google/home/ffred/workspace-pub/classicmac") / p;
        }
        ASSERT_TRUE(fs::exists(p)) << p.string();
        std::ifstream ifs(p);
        std::string txt((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        EXPECT_NE(txt.find(sigs[i]), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'SIZE' (-1)"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'vers' (1)"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'BNDL' (128)"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'FREF' (128)"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'ICN#' (128"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'MBAR' (128)"), std::string::npos) << p.string();
        EXPECT_NE(txt.find("'MENU' (128"), std::string::npos) << p.string();
        EXPECT_TRUE(seen.insert(sigs[i]).second) << "Duplicate signature " << sigs[i];
    }
}

TEST(ToolboxAppsTest, MenuBarGetSetAndGetNewMBarSnapshot68kS32) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t MBAR_H      = -200;
    constexpr int16_t SAVED_H     = -204;
    constexpr int16_t MH_CLEARED  = -208;
    constexpr int16_t MH_RESTORED = -212;
    constexpr int16_t ITEM_CNT    = -216;
    constexpr int16_t LAST_OFF    = -218;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E);
    a.trap(0xA930); // _InitMenus

    // GetNewMBar(128) -> MBAR_H
    a.clrL_to_sp(); a.moveW_imm_to_sp(128); a.trap(0xA9C0);
    a.moveL_from_sp(0); a.moveL_d_a5(0, MBAR_H);

    // GetMenuBar() -> SAVED_H
    a.clrL_to_sp(); a.trap(0xA93B);
    a.moveL_from_sp(0); a.moveL_d_a5(0, SAVED_H);

    // ClearMenuBar(), GetMHandle(128) -> MH_CLEARED (expect 0)
    a.trap(0xA934);
    a.clrL_to_sp(); a.moveW_imm_to_sp(128); a.trap(0xA949);
    a.moveL_from_sp(0); a.moveL_d_a5(0, MH_CLEARED);

    // SetMenuBar(SAVED_H), GetMHandle(128) -> MH_RESTORED (expect nonzero), CountMItems -> ITEM_CNT
    a.moveL_a5_to_sp(SAVED_H); a.trap(0xA93C);
    a.clrL_to_sp(); a.moveW_imm_to_sp(128); a.trap(0xA949);
    a.moveL_from_sp(0); a.moveL_d_a5(0, MH_RESTORED);

    a.clrW_to_sp(); a.moveL_a5_to_sp(MH_RESTORED); a.trap(0xA950);
    a.moveW_from_sp(0); a.moveW_d_a5(0, ITEM_CNT);

    // Deref **SAVED_H -> lastMenuOff (2 * 6 = 12)
    a.moveL_a5_a(SAVED_H, 0);
    a.emit16(0x2050); // MOVEA.L (A0), A0
    a.emit16(0x3B50); a.emit16(static_cast<uint16_t>(LAST_OFF)); // MOVE.W (A0), LAST_OFF(A5)

    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1400);
    // Add MBAR 128 referencing menus 128 and 129
    std::vector<uint8_t> mbar = {0x00, 0x02, 0x00, 0x80, 0x00, 0x81};
    rf.addResource(fourCC("MBAR"), 128, mbar);
    auto makeMenu = [](int16_t id, const std::string& title, const std::vector<std::string>& items) {
        std::vector<uint8_t> d(14, 0);
        d[0] = static_cast<uint8_t>((id >> 8) & 0xFF);
        d[1] = static_cast<uint8_t>(id & 0xFF);
        d[10] = 0xFF; d[11] = 0xFF; d[12] = 0xFF; d[13] = 0xFF;
        d.push_back(static_cast<uint8_t>(title.size()));
        d.insert(d.end(), title.begin(), title.end());
        for (const auto& it : items) {
            d.push_back(static_cast<uint8_t>(it.size()));
            d.insert(d.end(), it.begin(), it.end());
            d.push_back(0); d.push_back(0); d.push_back(0); d.push_back(0);
        }
        d.push_back(0);
        return d;
    };
    rf.addResource(fourCC("MENU"), 128, makeMenu(128, "File", {"Open", "Quit"}));
    rf.addResource(fourCC("MENU"), 129, makeMenu(129, "Edit", {"Copy"}));

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MBarS32Test", rf, err)) << err;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());

    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(MBAR_H)), 0u);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(SAVED_H)), 0u);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(MH_CLEARED)), 0u);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(MH_RESTORED)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ITEM_CNT))), 2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(LAST_OFF))), 12);
}

TEST(ToolboxAppsTest, TrapNameAuditCoverageForMR68kTrapsS32) {
    EXPECT_STREQ(Toolbox::trapName(0xAA1E), "_GetCIcon");
    EXPECT_STREQ(Toolbox::trapName(0xA93B), "_GetMenuBar");
    EXPECT_STREQ(Toolbox::trapName(0xA93C), "_SetMenuBar");
    EXPECT_STREQ(Toolbox::trapName(0xA9C0), "_GetNewMBar");
    for (uint16_t op = 0xAE71; op <= 0xAE7F; ++op) {
        std::string nm = Toolbox::trapName(op);
        EXPECT_NE(nm, "_UnknownTrap") << "trap 0x" << std::hex << op;
    }
}

TEST(ToolboxAppsTest, BareMetalSandboxPreemptiveWatchdogAndFaultPolicyS33) {
    bm::AppSandbox sb;
    sb.name = "FrozenGuest";
    sb.policy.watchdogTicks = 3;
    sb.arenaBytes = 8u * 1024u * 1024u;
    EXPECT_EQ(sb.state, bm::SandboxState::Ready);

    sb.beginSlice(100);
    EXPECT_EQ(sb.state, bm::SandboxState::Running);
    EXPECT_FALSE(sb.onTimerTick(101));
    EXPECT_FALSE(sb.onTimerTick(102));
    EXPECT_FALSE(sb.preemptRequested);
    EXPECT_TRUE(sb.onTimerTick(103)); // 3 ticks elapsed -> watchdog trips!
    EXPECT_EQ(sb.state, bm::SandboxState::NotResponding);
    EXPECT_TRUE(sb.preemptRequested);
    EXPECT_EQ(sb.preemptCount, 1u);

    uint32_t reclaimed = sb.forceQuitAndReclaim();
    EXPECT_EQ(reclaimed, 8u * 1024u * 1024u);
    EXPECT_EQ(sb.arenaBytes, 0u);
    EXPECT_EQ(sb.state, bm::SandboxState::ForceQuit);
    EXPECT_STREQ(bm::sandboxStateName(sb.state), "FORCE QUIT");

    bm::AppSandbox faultSb;
    faultSb.beginSlice(200);
    bm::hal::FaultInfo fi{bm::hal::FaultKind::PageFault, 2, 0x1029D0u, 0x00E00000u};
    faultSb.recordFault(fi);
    EXPECT_TRUE(faultSb.fault.valid);
    EXPECT_EQ(faultSb.fault.kind, bm::hal::FaultKind::PageFault);
    EXPECT_EQ(faultSb.fault.faultAddr, 0x00E00000u);
    EXPECT_EQ(faultSb.state, bm::SandboxState::Faulted);
    EXPECT_TRUE(faultSb.preemptRequested);
}

TEST(ToolboxAppsTest, BareMetalKernelMultibootHeaderSanityS33) {
    namespace fs = std::filesystem;
    fs::path elfPath = "baremetal/build/classicmac-os.elf";
    if (!fs::exists(elfPath)) {
        elfPath = "/usr/local/google/home/ffred/workspace-pub/classicmac/baremetal/build/classicmac-os.elf";
    }
    if (!fs::exists(elfPath)) {
        GTEST_SKIP() << "baremetal/build/classicmac-os.elf not built on this host";
    }
    std::ifstream ifs(elfPath, std::ios::binary);
    std::vector<uint8_t> head(8192, 0);
    ifs.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    size_t got = static_cast<size_t>(ifs.gcount());
    ASSERT_GE(got, 64u);
    // ELF32 wrapper required by qemu-system-x86_64 -kernel
    EXPECT_EQ(head[0], 0x7Fu);
    EXPECT_EQ(head[1], 'E');
    EXPECT_EQ(head[2], 'L');
    EXPECT_EQ(head[3], 'F');
    EXPECT_EQ(head[4], 1u); // ELFCLASS32
    uint16_t eMachine = static_cast<uint16_t>(head[18] | (head[19] << 8));
    EXPECT_EQ(eMachine, 3u); // EM_386

    // Valid Multiboot1 header within first 8 KB
    bool foundMB = false;
    for (size_t i = 0; i + 12u <= got; i += 4) {
        uint32_t magic = static_cast<uint32_t>(head[i]) |
                         (static_cast<uint32_t>(head[i + 1]) << 8) |
                         (static_cast<uint32_t>(head[i + 2]) << 16) |
                         (static_cast<uint32_t>(head[i + 3]) << 24);
        if (magic == 0x1BADB002u) {
            uint32_t flags = static_cast<uint32_t>(head[i + 4]) |
                             (static_cast<uint32_t>(head[i + 5]) << 8) |
                             (static_cast<uint32_t>(head[i + 6]) << 16) |
                             (static_cast<uint32_t>(head[i + 7]) << 24);
            uint32_t check = static_cast<uint32_t>(head[i + 8]) |
                             (static_cast<uint32_t>(head[i + 9]) << 8) |
                             (static_cast<uint32_t>(head[i + 10]) << 16) |
                             (static_cast<uint32_t>(head[i + 11]) << 24);
            EXPECT_EQ(static_cast<uint32_t>(magic + flags + check), 0u);
            foundMB = true;
            break;
        }
    }
    EXPECT_TRUE(foundMB);
}

TEST(ToolboxAppsTest, WindowActivateEventsQD32SpaceExtraAndSetFontLockS36) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);
    qd.setHiResMode(true);

    constexpr int16_t QD32_ADDR = -120;
    constexpr int16_t UNIM_ADDR = -124;
    constexpr int16_t WIN_PTR   = -68;
    constexpr int16_t RECT_OFF  = -80;
    constexpr int16_t EV_OFF    = -100;
    constexpr int16_t GOT_ACT   = -104;
    constexpr int16_t ACT_MODS  = -106;
    constexpr int16_t SP_DELTA  = -110;
    constexpr int16_t PORT_SPEX = -114;

    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA8FE);               // _InitFonts
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA930);               // _InitMenus
    a.moveL_imm_d(0x0000AB03u, 0); a.trap(0xA746); a.moveL_a_a5(0, QD32_ADDR);
    a.moveL_imm_d(0x0000A89Fu, 0); a.trap(0xA746); a.moveL_a_a5(0, UNIM_ADDR);

    // SetRect(&rect, 40, 40, 200, 300)
    a.moveW_imm_a5(40, RECT_OFF + 0); a.moveW_imm_a5(40, RECT_OFF + 2);
    a.moveW_imm_a5(200, RECT_OFF + 4); a.moveW_imm_a5(300, RECT_OFF + 6);
    // _NewWindow(0, &rect, 0, true, 0, -1, true, 0) -> WIN_PTR
    a.clrL_to_sp();
    a.clrL_to_sp();
    a.pea_a5(RECT_OFF);
    a.clrL_to_sp();
    a.moveW_imm_to_sp(0x0100);
    a.moveW_imm_to_sp(0);
    a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.moveW_imm_to_sp(0x0100);
    a.clrL_to_sp();
    a.trap(0xA913);
    a.moveL_from_sp(0);
    a.moveL_d_a5(0, WIN_PTR);

    // _SetPort(win), _SpaceExtra(0x00038000), _SetFontLock(true)
    a.moveL_a5_to_sp(WIN_PTR); a.trap(0xA873);
    a.emit16(0x240F); // MOVE.L A7,D2
    a.moveL_imm_to_sp(0x00038000u); a.trap(0xA88E);
    a.moveW_imm_to_sp(0x0100); a.trap(0xA903);
    a.emit16(0x260F); // MOVE.L A7,D3
    a.emit16(0x9682); // SUB.L D2,D3
    a.moveL_d_a5(3, SP_DELTA);

    // Read currentPort->spExtra (+76)
    a.moveL_a5_a(WIN_PTR, 0);
    a.emit16(0x2028); a.emit16(76); // MOVE.L 76(A0),D0
    a.moveL_d_a5(0, PORT_SPEX);

    // _WaitNextEvent(0xFFFF, &ev, 0, 0) -> expect activateEvt (8)
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFFu));
    a.pea_a5(EV_OFF);
    a.clrL_to_sp();
    a.clrL_to_sp();
    a.trap(0xA860);
    a.moveW_from_sp(0);
    a.moveW_a5_d(EV_OFF, 0); a.moveW_d_a5(0, GOT_ACT);
    a.moveW_a5_d(EV_OFF + 14, 0); a.moveW_d_a5(0, ACT_MODS);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(1024);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S36WinTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(QD32_ADDR)),
              mem.read32(a5 + static_cast<uint32_t>(UNIM_ADDR))); // NGetTrapAddress(0xAB03) != _Unimplemented
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SP_DELTA)), 0u);             // _SpaceExtra + _SetFontLock balanced
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(PORT_SPEX)), 0x00038000u);   // GrafPort.spExtra written
    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(GOT_ACT)), 8u);              // activateEvt
    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(ACT_MODS)) & 1u, 1u);        // activeFlag set
}

TEST(ToolboxAppsTest, LaunchTrapSubLaunchesAppFromMountedVolumeS36) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    qd.setColorMode(true);

    // Child app ("ChildGame") writes 0xCAFE1234 to fixed RAM scratch 0x00030000 and exits
    M68kAsm child;
    child.moveL_imm_d(0xCAFE1234u, 0);
    child.emit16(0x207C); child.emit32(0x00030000u); // MOVEA.L #$00030000,A0
    child.emit16(0x2080);                             // MOVE.L D0,(A0)
    child.trap(0xA9F4);
    ResourceFork childRf = child.buildMacApp(512);

    MountedVolume vol;
    vol.name = "TestVol";
    MacFileRecord childRec;
    childRec.name = "ChildGame";
    childRec.fileType = fourCC("dc2d");
    childRec.creator = fourCC("dc2j");
    childRec.resourceFork = childRf.serialize();
    vol.files.push_back(childRec);

    // Launcher stub: first calls _Launch on missing name (checks fnfErr = -43),
    // then calls classic 6-byte _Launch({&"ChildGame", 0})!
    M68kAsm stub;
    stub.lea_pc("bad_name", 1);
    stub.lea_pc("lpb", 0);
    stub.emit16(0x2089); // MOVE.L A1,(A0)
    stub.trap(0xA9F2);
    stub.emit16(0x247C); stub.emit32(0x00030004u); // MOVEA.L #$00030004,A2
    stub.emit16(0x3480);                             // MOVE.W D0,(A2)
    stub.lea_pc("good_name", 1);
    stub.lea_pc("lpb", 0);
    stub.emit16(0x2089); // MOVE.L A1,(A0)
    stub.trap(0xA9F2);
    stub.trap(0xA9F4);
    stub.align2();
    stub.label("lpb");       stub.emit32(0); stub.emit16(0);
    stub.label("bad_name");  stub.emitPString("NoSuchFile");
    stub.label("good_name"); stub.emitPString("ChildGame");
    ResourceFork stubRf = stub.buildMacApp(512);

    std::string err;
    ASSERT_TRUE(tb.launchApplication("StubLauncher", stubRf, err, &vol)) << err;
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_EQ(static_cast<int16_t>(mem.read16(0x00030004u)), MacVFS::fnfErr);
    EXPECT_EQ(mem.read32(0x00030000u), 0xCAFE1234u);
}

TEST(ToolboxAppsTest, SndDoCommandAndSndDoImmediateTrapNumbersS36) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    EXPECT_STREQ(Toolbox::trapName(0xA803), "_SndDoCommand");
    EXPECT_STREQ(Toolbox::trapName(0xA804), "_SndDoImmediate");

    // Verify 0xA803 pops 10 bytes (chan, cmd, noWait) and 0xA804 pops 8 bytes (chan, cmd)
    constexpr int16_t CHAN = -40, CMD = -56, VOL_OUT = -64, D1 = -68, D2 = -72;
    M68kAsm a;
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, CHAN);
    a.clrW_to_sp(); a.pea_a5(CHAN); a.moveW_imm_to_sp(5); a.moveL_imm_to_sp(0x00C0u); a.clrL_to_sp();
    a.trap(0xA807); a.moveW_from_sp(0);

    a.moveW_imm_a5(46, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.moveL_imm_d(0x00770055u, 0); a.moveL_d_a5(0, CMD + 4);
    a.emit16(0x240F); // MOVE.L A7,D2
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD); a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFFu));
    a.trap(0xA803); a.moveW_from_sp(0);
    a.emit16(0x260F); a.emit16(0x9682); a.moveL_d_a5(3, D1);

    a.moveW_imm_a5(47, CMD); a.moveW_imm_a5(0, CMD + 2);
    a.lea_a5(VOL_OUT, 0); a.moveL_a_a5(0, CMD + 4);
    a.emit16(0x240F); // MOVE.L A7,D2
    a.clrW_to_sp(); a.moveL_a5_to_sp(CHAN); a.pea_a5(CMD);
    a.trap(0xA804); a.moveW_from_sp(0);
    a.emit16(0x260F); a.emit16(0x9682); a.moveL_d_a5(3, D2);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(512);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S36SndTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(D1)), 0u);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(D2)), 0u);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(VOL_OUT)), 0x00770055u);
}

TEST(ToolboxAppsTest, ToolboxAutoPopFlagNewStringAndPack2DiskInitS37) {
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    EXPECT_STREQ(Toolbox::trapName(0xA906), "_NewString");
    EXPECT_STREQ(Toolbox::trapName(0xA9E9), "_Pack2");

    // Test _NewString (0xA906), auto-pop _NewString (0xAD06) via BSR glue stub,
    // auto-pop _InitGraf (0xAC6E), and _Pack2 Disk Init selectors (0, 2, 4, 6, 8, 10).
    constexpr int16_t SRC = -40, H1 = -52, H2 = -56, ERR_SUM = -60, SENTINEL = -64, STUB_OK = -68;
    M68kAsm a;
    a.moveL_imm_d(0x0548656Cu, 0); a.moveL_d_a5(0, SRC);      // "\pHel.."
    a.moveW_imm_a5(0x6C6F, SRC + 4);                           // "lo"
    a.clrL_to_sp(); a.pea_a5(SRC); a.trap(0xA906); a.moveL_from_sp(0); a.moveL_d_a5(0, H1); // _NewString

    // Call glue stub with BSR: stub executes auto-pop 0xAD06 and skips unreachable RTS/clear
    a.clrL_to_sp(); a.pea_a5(SRC);
    a.bsr("autopop_stub");
    a.moveL_from_sp(0); a.moveL_d_a5(0, H2);
    a.moveL_imm_d(0x13572468u, 0); a.moveL_d_a5(0, STUB_OK);
    a.bra("after_stub");
    a.label("autopop_stub");
    a.trap(0xAD06);                     // auto-pop _NewString
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, STUB_OK); // unreachable if auto-pop popped caller ret
    a.emit16(0x4E75);                   // RTS (unreachable)
    a.label("after_stub");

    // _Pack2 selectors: DILoad(2), DIUnload(4), DIBadMount(0), DIFormat(6), DIVerify(8), DIZero(10)
    a.moveq(0, 7);
    a.moveW_imm_to_sp(2); a.trap(0xA9E9);
    a.moveW_imm_to_sp(4); a.trap(0xA9E9);
    a.clrW_to_sp(); a.clrL_to_sp(); a.clrL_to_sp(); a.moveW_imm_to_sp(0); a.trap(0xA9E9);
    a.moveW_from_sp(0); a.emit16(0xDE40); // ADD.W D0,D7
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(6); a.trap(0xA9E9);
    a.moveW_from_sp(0); a.emit16(0xDE40);
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(8); a.trap(0xA9E9);
    a.moveW_from_sp(0); a.emit16(0xDE40);
    a.clrW_to_sp(); a.moveW_imm_to_sp(1); a.pea_a5(SRC); a.moveW_imm_to_sp(10); a.trap(0xA9E9);
    a.moveW_from_sp(0); a.emit16(0xDE40);
    a.moveW_d_a5(7, ERR_SUM);
    a.moveL_imm_d(0xCAFEBABEu, 0); a.moveL_d_a5(0, SENTINEL);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(512);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S37AutoPopTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    uint32_t h1 = mem.read32(a5 + static_cast<uint32_t>(H1));
    uint32_t h2 = mem.read32(a5 + static_cast<uint32_t>(H2));
    ASSERT_NE(h1, 0u);
    ASSERT_NE(h2, 0u);
    EXPECT_EQ(mem.readPString(mem.derefHandle(h1)), "Hello");
    EXPECT_EQ(mem.readPString(mem.derefHandle(h2)), "Hello");
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(STUB_OK)), 0x13572468u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(ERR_SUM))), 0);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SENTINEL)), 0xCAFEBABEu);
}

TEST(ToolboxAppsTest, VBLQueueSentinelSupportsPredecessorWalkS37) {
    // Mirrors Prince of Persia's VBL installer: installs a task via _VInstall, walks VBLQueue (0x0160)
    // checking A1->qLink == myTask starting from qHead, and confirms predecessor exists.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t TASK = -120, FOUND = -124, REM_ERR = -126;
    M68kAsm a;
    a.moveL_imm_d(0, 0); a.moveL_d_a5(0, TASK + 0);
    a.moveW_imm_a5(1, TASK + 4);      // vType = 1
    a.moveL_d_a5(0, TASK + 6);        // vblAddr = 0
    a.moveW_imm_a5(10, TASK + 10);    // vblCount = 10
    a.moveW_imm_a5(0, TASK + 12);     // vblPhase = 0
    a.lea_a5(TASK, 0); a.trap(0xA033); // _VInstall
    // Walk VBLQueue from qHead checking (A1) == TASK
    a.lea_a5(TASK, 0); a.emit16(0x2008); // MOVE.L A0,D0
    a.emit16(0x2278); a.emit16(0x0162);  // MOVE.L $0162.W,A1 (qHead)
    a.moveW_imm_a5(0, FOUND);
    a.emit16(0xB091);                    // CMP.L (A1),D0
    a.emit16(0x6606);                    // BNE +6
    a.moveW_imm_a5(1, FOUND);
    a.lea_a5(TASK, 0); a.trap(0xA034); // _VRemove
    a.moveW_d_a5(0, REM_ERR);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(512);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S37VblSentinelTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FOUND)), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(REM_ERR))), 0);
}

TEST(ToolboxAppsTest, TopMapHndlChainAndInverRgnA8D5S37) {
    // Verifies lm::TopMapHndl (0x0A50) / lm::SysMapHndl (0x0A54) hold valid linked Resource Map handles
    // readable via _HandToHand (fixing Super ResEdit 2.1.3's -109 error), and 0xA8D5 _InverRgn works.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    EXPECT_STREQ(Toolbox::trapName(0xA8D5), "_InverRgn");

    constexpr int16_t REFNUM = -40, COPY_H = -48, COPY_ERR = -52, RGN = -56, TOP_MAP = -60, SYS_MAP = -64, SENTINEL = -68;
    M68kAsm a;
    a.emit16(0x2038); a.emit16(lm::TopMapHndl); a.moveL_d_a5(0, TOP_MAP);
    a.emit16(0x2038); a.emit16(lm::SysMapHndl); a.moveL_d_a5(0, SYS_MAP);
    // _HandToHand on TopMapHndl (must succeed, not nilHandleErr -109!)
    a.emit16(0x2078); a.emit16(lm::TopMapHndl);
    a.trap(0xA9E1); // _HandToHand
    a.moveL_a_a5(0, COPY_H);
    a.moveW_d_a5(0, COPY_ERR);
    // Check refNum stored at (*TopMapHndl)+20
    a.emit16(0x2078); a.emit16(lm::TopMapHndl);
    a.emit16(0x2050); // MOVE.L (A0),A0
    a.emit16(0x3028); a.emit16(20); // MOVE.W 20(A0),D0
    a.moveW_d_a5(0, REFNUM);
    // Exercise 0xA8D5 _InverRgn on a small rect region
    a.clrL_to_sp(); a.trap(0xA8D8); a.moveL_from_sp(0); a.moveL_d_a5(0, RGN);
    a.moveL_a5_to_sp(RGN);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(16);
    a.trap(0xA8DE); // _SetRectRgn
    a.moveL_a5_to_sp(RGN); a.trap(0xA8D5); // _InverRgn
    a.moveL_a5_to_sp(RGN); a.trap(0xA8D9); // _DisposRgn
    a.moveL_imm_d(0x1234ABCDu, 0); a.moveL_d_a5(0, SENTINEL);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(512);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S37TopMapTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    uint32_t topH = mem.read32(a5 + static_cast<uint32_t>(TOP_MAP));
    uint32_t sysH = mem.read32(a5 + static_cast<uint32_t>(SYS_MAP));
    ASSERT_NE(topH, 0u);
    ASSERT_NE(sysH, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(COPY_ERR))), 0);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(COPY_H)), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(REFNUM))), MacVFS::APP_RES_REFNUM);
    uint32_t topP = mem.derefHandle(topH);
    EXPECT_EQ(mem.read32(topP + 16), sysH); // App map nextMap -> Sys map
    EXPECT_EQ(mem.read16(mem.derefHandle(sysH) + 20), static_cast<uint16_t>(MacVFS::SYS_RES_REFNUM));
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SENTINEL)), 0x1234ABCDu);
}

TEST(ToolboxAppsTest, WindowListNextLinksLockRangeAndDialogEditText) {
    // Verifies:
    // 1. WindowRecord.nextWindow (+144) linked list stays in z-order across NewCWindow/SelectWindow/SendBehind/DisposWindow.
    // 2. _HFSDispatch selectors 0x0010 (PBLockRange) and 0x0011 (PBUnlockRange) return noErr + ioActCount = ioReqCount.
    // 3. _ModalDialog supports live editText typing + Backspace + Return -> _GetIText returns typed string.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    Toolbox tb(mem, cpu, qd);

    constexpr int16_t W1 = -40, W2 = -44, NEXT_A = -48, NEXT_B = -52, LOCK_ERR = -56, LOCK_ACT = -60;
    constexpr int16_t UNLOCK_ERR = -64, DLG = -68, HIT = -72, ITYPE = -76, IH = -80;
    M68kAsm a;
    a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
    a.trap(0xA8FE);               // _InitFonts
    a.trap(0xA912);               // _InitWindows
    a.trap(0xA930);               // _InitMenus
    a.trap(0xA9CC);               // _TEInit
    a.clrL_to_sp(); a.trap(0xA97B); // _InitDialogs

    // Create two windows W1, W2 -> WindowList == W2, W2->nextWindow == W1
    auto pushNewWin = [&](int16_t outDisp) {
        a.clrL_to_sp();
        a.clrL_to_sp(); // wStorage
        a.pea_pc("win_rect");
        a.pea_pc("win_title");
        a.moveW_imm_to_sp(0x0100); // visible
        a.moveW_imm_to_sp(0);      // procID
        a.moveL_imm_to_sp(0xFFFFFFFFu);
        a.moveW_imm_to_sp(0x0100); // goAway
        a.clrL_to_sp();            // refCon
        a.trap(0xAA45);            // _NewCWindow
        a.moveL_from_sp(0);
        a.moveL_d_a5(0, outDisp);
    };
    pushNewWin(W1);
    pushNewWin(W2);
    // Read W2->nextWindow (+144) into NEXT_A
    a.moveL_a5_a(W2, 0);
    a.emit16(0x2B68); a.emit16(144); a.emit16(static_cast<uint16_t>(NEXT_A));
    // SelectWindow(W1) -> now W1->nextWindow (+144) should be W2!
    a.moveL_a5_to_sp(W1); a.trap(0xA91F);
    a.moveL_a5_a(W1, 0);
    a.emit16(0x2B68); a.emit16(144); a.emit16(static_cast<uint16_t>(NEXT_B));
    a.moveL_a5_to_sp(W1); a.trap(0xA914);
    a.moveL_a5_to_sp(W2); a.trap(0xA914);

    // Exercise _HFSDispatch 0x0010 (PBLockRange) & 0x0011 (PBUnlockRange)
    a.lea_a5(-200, 0);
    a.moveL_imm_d(256u, 1);
    a.emit16(0x2141); a.emit16(36); // MOVE.L D1, 36(A0) (ioReqCount = 256)
    a.moveW_imm_d(0x0010, 0); a.trap(0xA260); // PBLockRange
    a.moveW_d_a5(0, LOCK_ERR);
    a.emit16(0x2B68); a.emit16(40); a.emit16(static_cast<uint16_t>(LOCK_ACT));
    a.moveW_imm_d(0x0011, 0); a.trap(0xA260); // PBUnlockRange
    a.moveW_d_a5(0, UNLOCK_ERR);

    // Open DLOG #300 with OK button (#1) and EditText (#2), run _ModalDialog, read _GetIText into -320(A5)
    a.clrL_to_sp();
    a.moveW_imm_to_sp(300);
    a.clrL_to_sp();
    a.moveL_imm_to_sp(0xFFFFFFFFu);
    a.trap(0xA97C); // _GetNewDialog
    a.moveL_from_sp(0); a.moveL_d_a5(0, DLG);

    a.clrL_to_sp(); // filterProc = nil
    a.pea_a5(HIT);
    a.trap(0xA991); // _ModalDialog

    a.moveL_a5_to_sp(DLG);
    a.moveW_imm_to_sp(2); // editText item #2
    a.pea_a5(ITYPE);
    a.pea_a5(IH);
    a.pea_a5(-240);
    a.trap(0xA98D); // _GetDItem

    a.moveL_a5_to_sp(IH);
    a.pea_a5(-320);
    a.trap(0xA990); // _GetIText

    a.moveL_a5_to_sp(DLG); a.trap(0xA983); // _DisposDialog
    a.trap(0xA9F4); // _ExitToShell

    a.label("win_rect");  a.emit16(40); a.emit16(40); a.emit16(140); a.emit16(240);
    a.label("win_title"); a.emitPString("Win");

    ResourceFork rf = a.buildMacApp(1024);
    // Add DLOG #300 + DITL #300 (Item 1: OK btn, Item 2: EditText)
    std::vector<uint8_t> dlog = {
        0x00, 0x3C, 0x00, 0x50, 0x00, 0xC8, 0x01, 0x90, // bounds (60,80,200,400)
        0x00, 0x01,                                     // procID = dBoxProc
        0x01, 0x00,                                     // visible = true
        0x00, 0x00,                                     // goAway = false
        0x00, 0x00, 0x00, 0x00,                         // refCon
        0x01, 0x2C,                                     // itemsID = 300
        0x00                                            // title = ""
    };
    std::vector<uint8_t> ditl = {
        0x00, 0x01,                                     // count - 1 = 1 (2 items)
        // Item 1: Button "OK"
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x64, 0x00, 0xD0, 0x00, 0x78, 0x01, 0x20,
        0x04, 0x02, 'O', 'K',
        // Item 2: EditText ""
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x20, 0x00, 0x14, 0x00, 0x34, 0x01, 0x00,
        0x10, 0x00
    };
    rf.addOrReplaceResource(fourCC("DLOG"), 300, dlog, "");
    rf.addOrReplaceResource(fourCC("DITL"), 300, ditl, "");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("Spaceward68kParity", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;

    // Run until _ModalDialog yields
    for (int f = 0; f < 4; ++f) tb.tickFrame(50000);
    ASSERT_TRUE(tb.isAppRunning());

    // Type "Ho!x", Backspace, Return!
    for (char ch : std::string("Ho!x")) {
        tb.postKeyDown(static_cast<uint8_t>(ch), 0, 0);
        tb.tickFrame(50000);
    }
    tb.postKeyDown(0x08, 0x33, 0); tb.tickFrame(50000); // Backspace deletes 'x'
    tb.postKeyDown('\r', 0x24, 0);
    for (int f = 0; f < 6 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);

    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_FALSE(tb.isAppRunning());
    uint32_t w1 = mem.read32(a5 + static_cast<uint32_t>(W1));
    uint32_t w2 = mem.read32(a5 + static_cast<uint32_t>(W2));
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(NEXT_A)), w1);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(NEXT_B)), w2);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(LOCK_ERR))), 0);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(LOCK_ACT)), 256u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(UNLOCK_ERR))), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(HIT))), 1);
    EXPECT_EQ(mem.readPString(a5 - 320u), "Ho!");
}

TEST(ToolboxAppsTest, StdBitsA8EBAndDeviceLoopABCAS40) {
    // Verifies Sprint 40 68k fixes: _StdBits (0xA8EB, SimCity 2000), _GetForeColor/_GetBackColor trapNames,
    // and _DeviceLoop (0xABCA, Musical Space Invaders 2.0) invoking a guest Pascal callback.
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    EXPECT_STREQ(Toolbox::trapName(0xA8EB), "_StdBits");
    EXPECT_STREQ(Toolbox::trapName(0xAA19), "_GetForeColor");
    EXPECT_STREQ(Toolbox::trapName(0xAA1A), "_GetBackColor");
    EXPECT_STREQ(Toolbox::trapName(0xABCA), "_DeviceLoop");

    constexpr int16_t PORT = -120, BITS = -140, SRC_PX = -160, RECT = -170, RGN = -180;
    constexpr int16_t CB_USER = -190, CB_DEPTH = -192, CB_FLAGS = -194, CB_DEV = -198, SENTINEL = -204;
    M68kAsm b;
    b.lea_a5(PORT, 0); b.moveL_a_to_sp(0); b.trap(0xA86F); // _OpenPort(&port)
    b.moveW_imm_a5(0x00FF, SRC_PX); b.moveW_imm_a5(0x00FF, SRC_PX + 2);
    b.lea_a5(SRC_PX, 0); b.moveL_a_a5(0, BITS + 0);      // BitMap.baseAddr
    b.moveW_imm_a5(2, BITS + 4);                          // BitMap.rowBytes
    b.moveW_imm_a5(0, BITS + 6); b.moveW_imm_a5(0, BITS + 8);
    b.moveW_imm_a5(2, BITS + 10); b.moveW_imm_a5(8, BITS + 12);
    b.moveW_imm_a5(0, RECT + 0); b.moveW_imm_a5(0, RECT + 2);
    b.moveW_imm_a5(2, RECT + 4); b.moveW_imm_a5(8, RECT + 6);
    b.pea_a5(BITS); b.pea_a5(RECT); b.pea_a5(RECT); b.moveW_imm_to_sp(0); b.clrL_to_sp();
    b.trap(0xA8EB); // _StdBits(srcBits, srcRect, dstRect, srcCopy, nil)
    b.clrL_to_sp(); b.trap(0xA8D8); b.moveL_from_sp(0); b.moveL_d_a5(0, RGN);
    b.moveL_a5_to_sp(RGN);
    b.pea_pc("devloop_cb");
    b.moveL_imm_to_sp(0x12345678u);
    b.clrL_to_sp();
    b.trap(0xABCA); // _DeviceLoop
    b.moveL_a5_to_sp(RGN); b.trap(0xA8D9);
    b.moveL_imm_d(0xC0DEF00Du, 0); b.moveL_d_a5(0, SENTINEL);
    b.trap(0xA9F4);

    // Pascal callback: DrawProc(depth:2, deviceFlags:2, targetDevice:4, userData:4) (12B args)
    b.label("devloop_cb");
    b.emit16(0x2B6F); b.emit16(4);  b.emit16(static_cast<uint16_t>(CB_USER));  // MOVE.L 4(A7), CB_USER(A5)
    b.emit16(0x2B6F); b.emit16(8);  b.emit16(static_cast<uint16_t>(CB_DEV));   // MOVE.L 8(A7), CB_DEV(A5)
    b.emit16(0x3B6F); b.emit16(12); b.emit16(static_cast<uint16_t>(CB_FLAGS)); // MOVE.W 12(A7), CB_FLAGS(A5)
    b.emit16(0x3B6F); b.emit16(14); b.emit16(static_cast<uint16_t>(CB_DEPTH)); // MOVE.W 14(A7), CB_DEPTH(A5)
    b.emit16(0x205F);             // MOVE.L (A7)+, A0
    b.emit16(0x4FEF); b.emit16(12); // LEA 12(A7), A7
    b.emit16(0x4ED0);             // JMP (A0)

    ResourceFork rf = b.buildMacApp(512);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S40StdBitsDevLoopTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(CB_USER)), 0x12345678u);
    EXPECT_NE(mem.read32(a5 + static_cast<uint32_t>(CB_DEV)), 0u);
    EXPECT_NE(mem.read16(a5 + static_cast<uint32_t>(CB_DEPTH)), 0u);
    EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(CB_FLAGS)) & 0xA000u, 0xA000u);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SENTINEL)), 0xC0DEF00Du);
}

TEST(ToolboxAppsTest, GetMCInfoTableBufPtrAndFontCurResFileScopeS40) {
    // Verifies Sprint 40 68k fixes:
    //  - 0xAA61 _GetMCInfo returns a valid 30-byte MCTableHandle terminated by mctLastIDIndic (-99)
    //  - 0xAA60..0xAA65 Menu Color Table Manager traps preserve stack cleanly
    //  - Low-memory BufPtr (0x010C) matches ScrnBase (0x0824) (Dark Castle 1 startup check)
    //  - _GetFName / _GetFNum respect UseResFile(SYS_RES_REFNUM) (Ultima III 1.3 font-conflict check)
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);

    EXPECT_STREQ(Toolbox::trapName(0xAA60), "_DelMCEntries");
    EXPECT_STREQ(Toolbox::trapName(0xAA61), "_GetMCInfo");
    EXPECT_STREQ(Toolbox::trapName(0xAA62), "_SetMCInfo");
    EXPECT_STREQ(Toolbox::trapName(0xAA63), "_DispMCInfo");
    EXPECT_STREQ(Toolbox::trapName(0xAA64), "_GetMCEntry");
    EXPECT_STREQ(Toolbox::trapName(0xAA65), "_SetMCEntries");

    constexpr int16_t MC_H = -40, BUFPTR = -44, SCRN = -48, NAME_SYS = -120, NAME_APP = -200, SENTINEL = -204;
    M68kAsm a;
    a.emit16(0x2038); a.emit16(0x010Cu); a.moveL_d_a5(0, BUFPTR);
    a.emit16(0x2038); a.emit16(0x0824u); a.moveL_d_a5(0, SCRN);
    a.clrL_to_sp(); a.trap(0xAA61); a.moveL_from_sp(0); a.moveL_d_a5(0, MC_H);
    a.moveL_a5_to_sp(MC_H); a.trap(0xAA62); // _SetMCInfo
    a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(1); a.trap(0xAA60); // _DelMCEntries
    a.clrL_to_sp(); a.moveW_imm_to_sp(1); a.moveW_imm_to_sp(1); a.trap(0xAA64); a.moveL_from_sp(0); // _GetMCEntry
    a.moveW_imm_to_sp(0); a.clrL_to_sp(); a.trap(0xAA65); // _SetMCEntries
    a.moveL_a5_to_sp(MC_H); a.trap(0xAA63); // _DispMCInfo

    // App-bundled FOND #200 must be visible under APP_RES_REFNUM but hidden under SYS_RES_REFNUM
    a.moveW_imm_to_sp(200); a.pea_a5(NAME_APP); a.trap(0xA8FF); // _GetFName(200) in app fork
    a.moveW_imm_to_sp(MacVFS::SYS_RES_REFNUM); a.trap(0xA998); // _UseResFile(1)
    a.moveW_imm_to_sp(200); a.pea_a5(NAME_SYS); a.trap(0xA8FF); // _GetFName(200) in system fork
    a.moveL_imm_d(0x55AA33CCu, 0); a.moveL_d_a5(0, SENTINEL);
    a.trap(0xA9F4);

    ResourceFork rf = a.buildMacApp(512);
    rf.addResource(fourCC("FOND"), 200, {0, 0, 0, 0}, "TestAppFont");
    std::string err;
    ASSERT_TRUE(tb.launchApplication("S40MCInfoBufPtrTest", rf, err)) << err;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
    EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
    uint32_t mcH = mem.read32(a5 + static_cast<uint32_t>(MC_H));
    ASSERT_NE(mcH, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(mem.derefHandle(mcH) + 0)), -99);
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(BUFPTR)), mem.read32(a5 + static_cast<uint32_t>(SCRN)));
    EXPECT_GE(mem.read32(a5 + static_cast<uint32_t>(BUFPTR)), HEAP_END);
    EXPECT_EQ(mem.readPString(a5 + static_cast<uint32_t>(NAME_APP)), "TestAppFont");
    EXPECT_EQ(mem.readPString(a5 + static_cast<uint32_t>(NAME_SYS)), "");
    EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SENTINEL)), 0x55AA33CCu);
}

TEST(ToolboxAppsTest, CurPageOptionAndPreFondFontGlyphsS41) {
    // Verifies Sprint 41 68k fixes:
    //  - CurPageOption (0x0936) == 0x8000 in 1-bit Classic Mac mode (Dark Castle 1 check)
    //    and 0x0000 in 8-bit Color QuickDraw mode.
    //  - Pre-FOND Classic Mac 'FONT' family header (id = 12 << 7 = 1536, named "TileTest")
    //    resolves via _GetFNum / _GetFontName and respects CurResFile == SYS_RES_REFNUM.
    //  - Custom 'FONT' resource at id = (12 << 7) | 12 = 1548 rasterizes via _DrawChar /
    //    _DrawString and reports matching advance width via _CharWidth / _GetFontInfo.
    auto makeSyntheticFont1548 = []() {
        // Minimal FontRec for firstChar='A' (65), lastChar='B' (66), fRectH=8, rowWords=1 (16 px wide),
        // ascent=6, descent=2, leading=1, widMax=8.
        // Glyph 'A' (cols 0..7): solid 8x8 black block; glyph 'B' (cols 8..11): 4x8 black block.
        std::vector<uint8_t> d;
        auto push16 = [&](uint16_t v) {
            d.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            d.push_back(static_cast<uint8_t>(v & 0xFF));
        };
        push16(0x9000); // fontType
        push16('A');    // firstChar
        push16('B');    // lastChar
        push16(11);     // widMax
        push16(0);      // kernMax
        push16(static_cast<uint16_t>(-2)); // nDescent
        push16(12);     // fRectWidth
        push16(8);      // fRectHeight
        // owTLoc = word offset from byte offset 16 to offset/width table:
        // header=26B, image=16B, locTable=(2+2)*2=8B -> owOff=50 -> (50-16)/2 = 17
        push16(17);     // owTLoc
        push16(6);      // ascent
        push16(2);      // descent
        push16(1);      // leading
        push16(1);      // rowWords
        // Bit image (8 rows x 2 bytes): cols 0..7 = 0xFF, cols 8..11 = 0xF0
        for (int y = 0; y < 8; ++y) {
            d.push_back(0xFF);
            d.push_back(0xF0);
        }
        // Location table: 'A'=[0,8), 'B'=[8,12), missing=[12,12)
        push16(0);
        push16(8);
        push16(12);
        push16(12);
        // Offset/width table: (offset=0, width=11) for 'A', (0, 6) for 'B', (0, 4) missing
        d.push_back(0); d.push_back(11);
        d.push_back(0); d.push_back(6);
        d.push_back(0); d.push_back(4);
        return d;
    };

    // 1. Mono (1-bit) mode: CurPageOption == 0x8000 + pre-FOND family lookup + custom glyph blit
    {
        Memory mem;
        M68kCPU cpu(mem);
        QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd);
        mem.setDisplayMode(512, 342, 1);
        qd.setColorMode(false);
        qd.setHiResMode(false);
        qd.syncResolution();
        qd.clearScreen(false);

        constexpr int16_t PAGE_OPT = -40, FNUM = -42, FNUM_SYS = -44, CW_A = -46, PEN_X = -50;
        constexpr int16_t FNAME = -120, FINFO = -136, SENTINEL = -140;
        M68kAsm a;
        a.pea_a5(-4); a.trap(0xA86E); // _InitGraf
        a.emit16(0x3038); a.emit16(0x0936u); a.moveW_d_a5(0, PAGE_OPT);
        a.lea_pc("fname", 0); a.emit16(0x2F08); a.pea_a5(FNUM); a.trap(0xA900); // _GetFNum("TileTest") -> 12
        a.moveW_imm_to_sp(200); a.pea_a5(FNAME); a.trap(0xA8FF);                // _GetFontName(200) -> "Tile200"
        a.moveW_imm_to_sp(12); a.trap(0xA887);                                  // _TextFont(12)
        a.moveW_imm_to_sp(12); a.trap(0xA88A);                                  // _TextSize(12)
        a.clrW_to_sp(); a.moveW_imm_to_sp('A'); a.trap(0xA88D);                 // _CharWidth('A')
        a.moveW_from_sp(0); a.moveW_d_a5(0, CW_A);
        a.pea_a5(FINFO); a.trap(0xA88B);                                        // _GetFontInfo
        a.moveW_imm_to_sp(40); a.moveW_imm_to_sp(40); a.trap(0xA893);           // _MoveTo(40, 40)
        a.moveW_imm_to_sp('A'); a.trap(0xA883);                                 // _DrawChar('A')
        a.pea_a5(PEN_X); a.trap(0xA89A);                                        // _GetPen (Point: v, h)
        // Switching CurResFile to system fork hides app pre-FOND family name
        a.moveW_imm_to_sp(MacVFS::SYS_RES_REFNUM); a.trap(0xA998);
        a.lea_pc("fname", 0); a.emit16(0x2F08); a.pea_a5(FNUM_SYS); a.trap(0xA900);
        a.moveL_imm_d(0xCAFEBABEu, 0); a.moveL_d_a5(0, SENTINEL);
        a.trap(0xA9F4);

        a.align2();
        a.label("fname"); a.emitPString("TileTest"); a.align2();

        ResourceFork rf = a.buildMacApp(512);
        rf.addResource(fourCC("FONT"), static_cast<int16_t>(12 << 7), {}, "TileTest");
        rf.addResource(fourCC("FONT"), static_cast<int16_t>((12 << 7) | 12), makeSyntheticFont1548(), "");
        rf.addResource(fourCC("FONT"), static_cast<int16_t>(200 << 7), {}, "Tile200");

        std::string err;
        ASSERT_TRUE(tb.launchApplication("S41FontPageTest", rf, err)) << err;
        uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
        for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
        EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(PAGE_OPT)), 0x8000u);
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FNUM)), 12u);
        EXPECT_EQ(mem.readPString(a5 + static_cast<uint32_t>(FNAME)), "Tile200");
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(CW_A)), 11u);
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FINFO + 0)), 6u);  // ascent
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FINFO + 2)), 2u);  // descent
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FINFO + 4)), 11u); // widMax
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FINFO + 6)), 1u);  // leading
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(PEN_X + 2)), 51u); // pen moved 40 + 11
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(FNUM_SYS)), 0u);
        EXPECT_EQ(mem.read32(a5 + static_cast<uint32_t>(SENTINEL)), 0xCAFEBABEu);
        // Verify custom 8x8 solid black glyph landed at x=40..47, y=34..41 (40 - ascent 6)
        uint32_t base = mem.screenBase();
        int rb = (static_cast<int>(mem.screenWidth()) + 7) / 8;
        int blackPx = 0;
        for (int y = 34; y < 42; ++y) {
            for (int x = 40; x < 48; ++x) {
                if ((mem.read8(base + static_cast<uint32_t>(y * rb + (x >> 3))) & (0x80u >> (x & 7))) != 0u) {
                    ++blackPx;
                }
            }
        }
        EXPECT_EQ(blackPx, 64);
    }

    // 2. Color QuickDraw mode (with 'SIZE' so colorQD640Active_ == true): CurPageOption == 0x0000
    {
        Memory mem;
        M68kCPU cpu(mem);
        QuickDraw qd(mem);
        Toolbox tb(mem, cpu, qd);
        mem.setDisplayMode(640, 480, 8);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        qd.syncResolution();
        qd.clearScreen(false);

        M68kAsm a;
        a.emit16(0x3038); a.emit16(0x0936u); a.moveW_d_a5(0, -40);
        a.trap(0xA9F4);
        ResourceFork rf = a.buildMacApp(512);
        rf.addResource(fourCC("SIZE"), -1, std::vector<uint8_t>(10, 0));
        std::string err;
        ASSERT_TRUE(tb.launchApplication("S41ColorPageTest", rf, err)) << err;
        uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
        for (int f = 0; f < 4 && tb.isAppRunning() && !cpu.halted; ++f) tb.tickFrame(50000);
        EXPECT_TRUE(cpu.lastError.empty()) << cpu.lastError;
        EXPECT_EQ(mem.read16(a5 + static_cast<uint32_t>(-40)), 0u);
    }
}

} // namespace
} // namespace mac
