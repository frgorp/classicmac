#include "m68k_asm.h"
#include "memory.h"
#include <cstring>

namespace mac {

void M68kAsm::emit16(uint16_t w) {
    code_.push_back(static_cast<uint8_t>((w >> 8) & 0xFF));
    code_.push_back(static_cast<uint8_t>(w & 0xFF));
}

void M68kAsm::emit32(uint32_t l) {
    emit16(static_cast<uint16_t>((l >> 16) & 0xFFFF));
    emit16(static_cast<uint16_t>(l & 0xFFFF));
}

void M68kAsm::emitBytes(const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    code_.insert(code_.end(), p, p + len);
}

void M68kAsm::emitPString(const std::string& s) {
    uint8_t len = static_cast<uint8_t>(s.size() > 255 ? 255 : s.size());
    code_.push_back(len);
    emitBytes(s.data(), len);
    align2();
}

void M68kAsm::align2() {
    if (code_.size() & 1) code_.push_back(0);
}

void M68kAsm::label(const std::string& name) {
    align2();
    labels_[name] = pos();
}

void M68kAsm::emitBranch16(uint16_t opWord, const std::string& target) {
    emit16(opWord);
    uint32_t p = pos();
    emit16(0);
    fixups_.push_back({p, p, target});
}

void M68kAsm::pea_pc(const std::string& target) { emitBranch16(0x487A, target); }
void M68kAsm::lea_pc(const std::string& target, int areg) { emitBranch16(0x41FA | ((areg & 7) << 9), target); }
void M68kAsm::bra(const std::string& target) { emitBranch16(0x6000, target); }
void M68kAsm::bsr(const std::string& target) { emitBranch16(0x6100, target); }
void M68kAsm::beq(const std::string& target) { emitBranch16(0x6700, target); }
void M68kAsm::bne(const std::string& target) { emitBranch16(0x6600, target); }
void M68kAsm::blt(const std::string& target) { emitBranch16(0x6D00, target); }
void M68kAsm::bgt(const std::string& target) { emitBranch16(0x6E00, target); }
void M68kAsm::bge(const std::string& target) { emitBranch16(0x6C00, target); }
void M68kAsm::ble(const std::string& target) { emitBranch16(0x6F00, target); }
void M68kAsm::dbra(int dreg, const std::string& target) { emitBranch16(0x51C8 | (dreg & 7), target); }

ResourceFork M68kAsm::buildMacApp(uint32_t globalsBelowA5, bool includeHiResHeader) {
    // Resolve all PC-relative branches & data references
    for (const auto& f : fixups_) {
        auto it = labels_.find(f.target);
        if (it != labels_.end()) {
            int16_t disp = static_cast<int16_t>(static_cast<int32_t>(it->second) - static_cast<int32_t>(f.basePos));
            code_[f.patchPos]     = static_cast<uint8_t>((disp >> 8) & 0xFF);
            code_[f.patchPos + 1] = static_cast<uint8_t>(disp & 0xFF);
        }
    }

    // Build authentic Macintosh CODE 0 resource (header + 1 jump table entry pointing to CODE 1 offset 0)
    std::vector<uint8_t> code0;
    auto push32 = [&](uint32_t v) {
        code0.push_back((v >> 24) & 0xFF); code0.push_back((v >> 16) & 0xFF);
        code0.push_back((v >> 8) & 0xFF);  code0.push_back(v & 0xFF);
    };
    auto push16 = [&](uint16_t v) {
        code0.push_back((v >> 8) & 0xFF); code0.push_back(v & 0xFF);
    };

    push32(40);              // aboveA5 (32 bytes QD/app header + 8 bytes JT)
    push32(globalsBelowA5);  // belowA5
    push32(8);               // jtSize (1 entry = 8 bytes)
    push32(32);              // jtOffset (standard 32 bytes above A5)
    // Jump table entry 0: offset=0, MOVE.W #1,-(SP), _LoadSeg
    push16(0x0000);
    push16(0x3F3C);
    push16(0x0001);
    push16(0xA9F0);

    // Build authentic CODE 1 resource (4-byte segment header + 68000 machine code)
    std::vector<uint8_t> code1;
    code1.push_back(0); code1.push_back(0); // first JT entry offset = 0
    code1.push_back(0); code1.push_back(1); // 1 JT entry in this segment
    code1.insert(code1.end(), code_.begin(), code_.end());

    ResourceFork rf;
    rf.addResource(fourCC("CODE"), 0, code0, "JumpTable");
    rf.addResource(fourCC("CODE"), 1, code1, "Main");
    if (includeHiResHeader) {
        HiResHeader hres;
        hres.version = 1;
        hres.flags = HiResHeader::FLAG_SUPPORTS_HIRES | HiResHeader::FLAG_SCALABLE;
        hres.preferredWidth = HIRES_SCREEN_WIDTH;
        hres.preferredHeight = HIRES_SCREEN_HEIGHT;
        hres.minWidth = SCREEN_WIDTH;
        hres.minHeight = SCREEN_HEIGHT;
        rf.addResource(fourCC("HRES"), 0, hres.serialize(), "HiResCap");
    }
    return rf;
}

// Common A5-relative variable layout for our built-in 68k apps:
//   -4(A5)    .. -206(A5): QuickDraw globals (thePort at -4(A5))
//   -220(A5)  : WindowPtr
//   -240(A5)  : EventRecord (16 bytes: +0 what, +2 msg, +6 when, +10 where, +14 mods)
//   -256(A5)  : Temp Rect (8 bytes)
//   -264(A5)  : Hit WindowPtr (4 bytes)
//   -280(A5)  : App variables / counters
//   -340(A5)  : String buffer (64 bytes)

static void emitStandardMacInit(M68kAsm& a, const std::string& titleLabel,
                                int16_t top, int16_t left, int16_t bottom, int16_t right,
                                int16_t procID = 0, bool fillScreen = false) {
    // InitGraf(&qd.thePort) where qd.thePort is at -4(A5)
    a.pea_a5(-4);
    a.trap(0xA86E); // _InitGraf
    a.trap(0xA8FE); // _InitFonts
    a.trap(0xA912); // _InitWindows
    a.trap(0xA930); // _InitMenus
    a.trap(0xA9CC); // _TEInit
    a.clrL_to_sp();
    a.trap(0xA97B); // _InitDialogs(nil)
    a.trap(0xA850); // _InitCursor

    // Set up File menu with Quit/Q so menu bar looks authentic
    a.clrL_to_sp();
    a.moveW_imm_to_sp(128);
    a.pea_pc("str_apple");
    a.trap(0xA931); // _NewMenu
    a.moveL_from_sp(0);
    a.moveL_d_to_sp(0);
    a.pea_pc("str_about_item");
    a.trap(0xA933); // _AppendMenu
    a.moveL_d_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.trap(0xA935); // _InsertMenu

    a.clrL_to_sp();
    a.moveW_imm_to_sp(129);
    a.pea_pc("str_file");
    a.trap(0xA931); // _NewMenu
    a.moveL_from_sp(0);
    a.moveL_d_to_sp(0);
    a.pea_pc("str_quit_item");
    a.trap(0xA933); // _AppendMenu
    a.moveL_d_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.trap(0xA935); // _InsertMenu
    a.trap(0xA937); // _DrawMenuBar

    // SetRect(&tmpRect, left, top, right, bottom) — or auto-fit qd.screenBits.bounds for Hi-Res apps!
    if (fillScreen) {
        // qd.screenBits.bounds is at -120(A5): +0 top, +2 left, +4 bottom (-116), +6 right (-114)
        a.moveW_a5_d(-114, 0); // D0 = screenW (512 or 1024)
        a.addW_imm_d(-20, 0);  // D0 = right (492 or 1004)
        a.moveW_a5_d(-116, 1); // D1 = screenH (342 or 684)
        a.addW_imm_d(-14, 1);  // D1 = bottom (328 or 670)
        a.pea_a5(-256);
        a.moveW_imm_to_sp(left);
        a.moveW_imm_to_sp(top);
        a.moveW_d_to_sp(0);
        a.moveW_d_to_sp(1);
        a.trap(0xA8A7); // _SetRect
    } else {
        a.pea_a5(-256);
        a.moveW_imm_to_sp(left);
        a.moveW_imm_to_sp(top);
        a.moveW_imm_to_sp(right);
        a.moveW_imm_to_sp(bottom);
        a.trap(0xA8A7); // _SetRect
    }

    // NewWindow(nil, &tmpRect, title, true, 0, -1, true, 0)
    a.clrL_to_sp();              // return WindowPtr
    a.clrL_to_sp();              // wStorage = nil
    a.pea_a5(-256);              // boundsRect
    a.pea_pc(titleLabel);        // title
    a.moveW_imm_to_sp(0x0100);   // visible = true
    a.moveW_imm_to_sp(procID);   // procID (0=documentProc, 4=noGrowDocProc)
    a.moveL_imm_to_sp(0xFFFFFFFFu); // behind = -1 (front)
    a.moveW_imm_to_sp(0x0100);   // goAwayFlag = true
    a.clrL_to_sp();              // refCon = 0
    a.trap(0xA913);              // _NewWindow
    a.moveL_from_sp(0);
    a.moveL_d_a5(0, -220);       // store WindowPtr at -220(A5)

    // SetPort(win)
    a.moveL_a5_to_sp(-220);
    a.trap(0xA873); // _SetPort
}

static void emitStandardMenuData(M68kAsm& a) {
    a.label("str_apple");      a.emitPString(std::string(1, static_cast<char>(0x14)));
    a.label("str_about_item"); a.emitPString("About 68000 App...");
    a.label("str_file");       a.emitPString("File");
    a.label("str_quit_item");  a.emitPString("Quit/Q");
}

// Emits standard mouseDown / keyDown check: exits to shell on Close box, Menu click, or 'q'/'Q'/Esc!
static void emitCommonEventExitChecks(M68kAsm& a, const std::string& onClickLabel, const std::string& nextLoopLabel) {
    // Check what = -240(A5)
    a.moveW_a5_d(-240, 0);
    a.cmpW_imm_d(1, 0); // mouseDown?
    a.beq("ev_mousedown");
    a.cmpW_imm_d(3, 0); // keyDown?
    a.beq("ev_keydown");
    a.bra(nextLoopLabel);

    a.label("ev_keydown");
    a.moveL_a5_d(-238, 0); // EventRecord.message (+2)
    a.andW_imm_d(0x00FF, 0);
    a.cmpW_imm_d('q', 0); a.beq("do_exit");
    a.cmpW_imm_d('Q', 0); a.beq("do_exit");
    a.cmpW_imm_d(27, 0);  a.beq("do_exit"); // ESC
    a.bra(nextLoopLabel);

    a.label("ev_mousedown");
    // part = FindWindow(event.where, &hitWin)
    a.clrW_to_sp();
    a.moveL_a5_to_sp(-230); // EventRecord.where (+10)
    a.pea_a5(-264);
    a.trap(0xA92C); // _FindWindow
    a.moveW_from_sp(0);
    a.cmpW_imm_d(6, 0); // inGoAway?
    a.beq("do_exit");
    a.cmpW_imm_d(1, 0); // inMenuBar?
    a.beq("do_exit");
    a.cmpW_imm_d(3, 0); // inContent?
    a.beq(onClickLabel);
    a.bra(nextLoopLabel);

    a.label("do_exit");
    a.trap(0xA9F4); // _ExitToShell
}

ResourceFork Builtin68kApps::buildBounceDemo() {
    M68kAsm a;
    // Bounce (68k): 100% genuine 68000 machine code bouncing balls with QuickDraw A-line traps!
    emitStandardMacInit(a, "str_title", 48, 56, 312, 456); // 400 x 264 content area

    // Initialize Ball 1: x=-280, y=-282, vx=-284, vy=-286
    // Initialize Ball 2: x=-288, y=-290, vx=-292, vy=-294
    // LastTick at -298 (long)
    a.moveW_imm_a5(80, -280);  a.moveW_imm_a5(70, -282);
    a.moveW_imm_a5(4, -284);   a.moveW_imm_a5(3, -286);
    a.moveW_imm_a5(280, -288); a.moveW_imm_a5(160, -290);
    a.moveW_imm_a5(-3, -292);  a.moveW_imm_a5(4, -294);
    a.moveW_imm_a5(0, -300);   // frame counter

    // Draw initial header text
    a.label("main_loop");
    // GetNextEvent(0xFFFF, &event)
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(-240);
    a.trap(0xA970); // _GetNextEvent
    a.tstW_from_sp();
    a.beq("animate");

    emitCommonEventExitChecks(a, "on_click", "animate");

    a.label("on_click");
    // Reverse ball 1 velocity and beep!
    a.negW_a5(-284);
    a.negW_a5(-294);
    a.moveW_imm_to_sp(2);
    a.trap(0xA9C8); // _SysBeep
    a.bra("animate");

    a.label("animate");
    // Throttle animation to TickCount changes so it moves smoothly at 60 FPS!
    a.clrL_to_sp();
    a.trap(0xA975); // _TickCount
    a.moveL_from_sp(0);
    a.moveL_a5_d(-298, 1);
    a.cmpW_d_d(1, 0);
    a.beq("main_loop");
    a.moveL_d_a5(0, -298);

    // Erase arena rect (10, 32, 390, 250)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(10); a.moveW_imm_to_sp(32);
    a.moveW_imm_to_sp(390); a.moveW_imm_to_sp(250);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256);
    a.trap(0xA8A3); // _EraseRect
    a.pea_a5(-256);
    a.trap(0xA8A1); // _FrameRect

    // Draw banner string at top of window
    a.moveW_imm_to_sp(12); a.moveW_imm_to_sp(20);
    a.trap(0xA893); // _MoveTo
    a.pea_pc("str_banner");
    a.trap(0xA884); // _DrawString

    // Update Ball 1 X
    a.moveW_a5_d(-280, 0);
    a.moveW_a5_d(-284, 1);
    a.addW_d_d(1, 0);
    a.cmpW_imm_d(14, 0); a.bgt("b1x_hi");
    a.negW_a5(-284); a.moveW_imm_d(14, 0);
    a.label("b1x_hi");
    a.cmpW_imm_d(356, 0); a.blt("b1x_ok");
    a.negW_a5(-284); a.moveW_imm_d(356, 0);
    a.label("b1x_ok");
    a.moveW_d_a5(0, -280);

    // Update Ball 1 Y
    a.moveW_a5_d(-282, 2);
    a.moveW_a5_d(-286, 1);
    a.addW_d_d(1, 2);
    a.cmpW_imm_d(36, 2); a.bgt("b1y_hi");
    a.negW_a5(-286); a.moveW_imm_d(36, 2);
    a.label("b1y_hi");
    a.cmpW_imm_d(216, 2); a.blt("b1y_ok");
    a.negW_a5(-286); a.moveW_imm_d(216, 2);
    a.label("b1y_ok");
    a.moveW_d_a5(2, -282);

    // Draw Ball 1 (30x30 filled red/black oval with white inner ring!)
    a.moveL_imm_to_sp(205); a.trap(0xA862); // _ForeColor(redColor)
    a.moveW_d_d(0, 3); a.addW_imm_d(30, 3);
    a.moveW_d_d(2, 4); a.addW_imm_d(30, 4);
    a.pea_a5(-256);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(2);
    a.moveW_d_to_sp(3); a.moveW_d_to_sp(4);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256);
    a.trap(0xA8B8); // _PaintOval
    // Inset & erase inner highlight
    a.pea_a5(-256); a.moveW_imm_to_sp(6); a.moveW_imm_to_sp(6);
    a.trap(0xA8A9); // _InsetRect
    a.pea_a5(-256);
    a.trap(0xA8B9); // _EraseOval
    a.moveL_imm_to_sp(33); a.trap(0xA862); // _ForeColor(blackColor)

    // Update Ball 2 X
    a.moveW_a5_d(-288, 0);
    a.moveW_a5_d(-292, 1);
    a.addW_d_d(1, 0);
    a.cmpW_imm_d(14, 0); a.bgt("b2x_hi");
    a.negW_a5(-292); a.moveW_imm_d(14, 0);
    a.label("b2x_hi");
    a.cmpW_imm_d(362, 0); a.blt("b2x_ok");
    a.negW_a5(-292); a.moveW_imm_d(362, 0);
    a.label("b2x_ok");
    a.moveW_d_a5(0, -288);

    // Update Ball 2 Y
    a.moveW_a5_d(-290, 2);
    a.moveW_a5_d(-294, 1);
    a.addW_d_d(1, 2);
    a.cmpW_imm_d(36, 2); a.bgt("b2y_hi");
    a.negW_a5(-294); a.moveW_imm_d(36, 2);
    a.label("b2y_hi");
    a.cmpW_imm_d(222, 2); a.blt("b2y_ok");
    a.negW_a5(-294); a.moveW_imm_d(222, 2);
    a.label("b2y_ok");
    a.moveW_d_a5(2, -290);

    // Draw Ball 2 (24x24 blue/gray pattern filled + framed oval!)
    a.moveL_imm_to_sp(409); a.trap(0xA862); // _ForeColor(blueColor)
    a.moveW_d_d(0, 3); a.addW_imm_d(24, 3);
    a.moveW_d_d(2, 4); a.addW_imm_d(24, 4);
    a.pea_a5(-256);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(2);
    a.moveW_d_to_sp(3); a.moveW_d_to_sp(4);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256);
    a.pea_a5(-28);  // qd.gray pattern (at thePort - 24 = -28(A5))!
    a.trap(0xA8BB); // _FillOval
    a.pea_a5(-256);
    a.trap(0xA8B7); // _FrameOval

    // Connect centers with a crisp green/black QuickDraw line!
    a.moveL_imm_to_sp(341); a.trap(0xA862); // _ForeColor(greenColor)
    a.moveW_a5_d(-280, 0); a.addW_imm_d(15, 0);
    a.moveW_a5_d(-282, 1); a.addW_imm_d(15, 1);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(1);
    a.trap(0xA893); // _MoveTo
    a.moveW_a5_d(-288, 0); a.addW_imm_d(12, 0);
    a.moveW_a5_d(-290, 1); a.addW_imm_d(12, 1);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(1);
    a.trap(0xA891); // _LineTo
    a.moveL_imm_to_sp(33); a.trap(0xA862); // _ForeColor(blackColor)

    a.bra("main_loop");

    a.label("str_title");  a.emitPString("Bounce (68000 Native)");
    a.label("str_banner"); a.emitPString("68000 CPU Live Demo - Click to reverse, Close or Q to quit");
    emitStandardMenuData(a);

    return a.buildMacApp();
}

ResourceFork Builtin68kApps::buildQuickDrawDemo() {
    M68kAsm a;
    emitStandardMacInit(a, "str_title", 44, 46, 316, 466); // 420 x 272 content area

    a.label("draw_scene");
    // Erase full content
    a.pea_a5(-256);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(420); a.moveW_imm_to_sp(272);
    a.trap(0xA8A7);
    a.pea_a5(-256);
    a.trap(0xA8A3); // _EraseRect

    // Title
    a.moveW_imm_to_sp(0); a.trap(0xA887); // TextFont(Chicago)
    a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(22); a.trap(0xA893);
    a.pea_pc("str_h1"); a.trap(0xA884);

    // 1. Nested Rounded Rectangles (left panel - blue in Color Mac!)
    a.moveL_imm_to_sp(409); a.trap(0xA862); // _ForeColor(blueColor)
    a.moveW_imm_d(14, 4); // inset step counter (D4 = left/top)
    a.moveq(7, 5);        // 8 concentric round rects
    a.label("rr_loop");
    a.moveW_d_d(4, 0);
    a.moveW_d_d(4, 1); a.addW_imm_d(28, 1);
    a.moveW_imm_d(206, 2); a.subW_d_d(4, 2);
    a.moveW_imm_d(180, 3); a.subW_d_d(4, 3);
    a.pea_a5(-256);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(1);
    a.moveW_d_to_sp(2); a.moveW_d_to_sp(3);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256); a.moveW_imm_to_sp(24); a.moveW_imm_to_sp(24);
    a.trap(0xA8B0); // _FrameRoundRect
    a.addW_imm_d(9, 4);
    a.dbra(5, "rr_loop");

    // 2. Classic Sunburst Lines (right panel: box 220..404, 36..170 - red/magenta in Color Mac!)
    a.moveL_imm_to_sp(33); a.trap(0xA862); // _ForeColor(blackColor)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(220); a.moveW_imm_to_sp(36);
    a.moveW_imm_to_sp(404); a.moveW_imm_to_sp(170);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8A1); // _FrameRect

    a.moveL_imm_to_sp(205); a.trap(0xA862); // _ForeColor(redColor)
    a.moveW_imm_d(220, 4); // x from 220 to 404 step 12
    a.label("ray_top");
    a.moveW_imm_to_sp(312); a.moveW_imm_to_sp(103); a.trap(0xA893); // center
    a.moveW_d_to_sp(4); a.moveW_imm_to_sp(36); a.trap(0xA891);
    a.moveW_imm_to_sp(312); a.moveW_imm_to_sp(103); a.trap(0xA893);
    a.moveW_d_to_sp(4); a.moveW_imm_to_sp(170); a.trap(0xA891);
    a.addW_imm_d(12, 4);
    a.cmpW_imm_d(405, 4);
    a.blt("ray_top");

    // 3. Pattern Swatches (White, LtGray/Cyan, Gray/Green, DkGray/Purple, Black/Red) at bottom!
    const int16_t patOffs[5] = {-12, -36, -28, -44, -20};
    const uint32_t swatchCols[5] = {33, 273, 341, 137, 409};
    for (int i = 0; i < 5; ++i) {
        int16_t x = static_cast<int16_t>(16 + i * 78);
        a.pea_a5(-256);
        a.moveW_imm_to_sp(x); a.moveW_imm_to_sp(190);
        a.moveW_imm_to_sp(static_cast<int16_t>(x + 68)); a.moveW_imm_to_sp(230);
        a.trap(0xA8A7);
        a.moveL_imm_to_sp(swatchCols[i]); a.trap(0xA862); // _ForeColor
        a.pea_a5(-256);
        a.pea_a5(patOffs[i]);
        a.trap(0xA8A5); // _FillRect
        a.moveL_imm_to_sp(33); a.trap(0xA862); // _ForeColor(blackColor)
        a.pea_a5(-256);
        a.trap(0xA8A1); // _FrameRect
    }

    // Footer in Geneva & Monaco
    a.moveW_imm_to_sp(3); a.trap(0xA887); // Geneva
    a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(248); a.trap(0xA893);
    a.pea_pc("str_foot1"); a.trap(0xA884);
    a.moveW_imm_to_sp(4); a.trap(0xA887); // Monaco
    a.moveW_imm_to_sp(16); a.moveW_imm_to_sp(262); a.trap(0xA893);
    a.pea_pc("str_foot2"); a.trap(0xA884);
    a.moveW_imm_to_sp(0); a.trap(0xA887); // Back to Chicago

    // Event loop
    a.label("ev_loop");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("ev_loop");

    emitCommonEventExitChecks(a, "invert_demo", "ev_loop");

    a.label("invert_demo");
    a.pea_a5(-256);
    a.moveW_imm_to_sp(221); a.moveW_imm_to_sp(37);
    a.moveW_imm_to_sp(403); a.moveW_imm_to_sp(169);
    a.trap(0xA8A7);
    a.pea_a5(-256);
    a.trap(0xA8A4); // _InvertRect
    a.bra("ev_loop");

    a.label("str_title"); a.emitPString("QuickDraw Showcase (68000)");
    a.label("str_h1");    a.emitPString("Motorola 68000 + Clean-Room HLE QuickDraw ROM");
    a.label("str_foot1"); a.emitPString("Geneva 9: Drawn via real 68k instructions & A-line traps ($A8xx)");
    a.label("str_foot2"); a.emitPString("Monaco 9: Click sunburst to invert! Close box or Q to exit.");
    emitStandardMenuData(a);

    return a.buildMacApp();
}

ResourceFork Builtin68kApps::buildMoireDemo() {
    M68kAsm a;
    emitStandardMacInit(a, "str_title", 48, 66, 316, 446); // 380 x 268

    a.moveW_imm_a5(0, -280); // phase
    a.moveL_imm_d(0, 0);
    a.moveL_d_a5(0, -298);   // lastTick

    a.label("loop");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("tick");

    emitCommonEventExitChecks(a, "reset_phase", "tick");

    a.label("reset_phase");
    a.moveW_imm_a5(0, -280);

    a.label("tick");
    a.clrL_to_sp();
    a.trap(0xA975); // _TickCount
    a.moveL_from_sp(0);
    a.moveL_a5_d(-298, 1);
    a.subW_d_d(1, 0);
    a.cmpW_imm_d(3, 0);
    a.blt("loop");

    a.clrL_to_sp(); a.trap(0xA975); a.moveL_from_sp(0);
    a.moveL_d_a5(0, -298);

    // Advance phase 0..80
    a.moveW_a5_d(-280, 6);
    a.addW_imm_d(3, 6);
    a.cmpW_imm_d(80, 6);
    a.blt("ph_ok");
    a.moveW_imm_d(0, 6);
    a.label("ph_ok");
    a.moveW_d_a5(6, -280);

    // Erase
    a.pea_a5(-256);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(380); a.moveW_imm_to_sp(268);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8A3);

    // Draw two sets of concentric circles (center 1 at (150+phase/2, 134), center 2 at (230-phase/2, 134))
    a.moveW_d_d(6, 7); // offset = phase
    a.moveW_imm_d(12, 4); // radius
    a.moveq(15, 5); // 16 rings
    a.label("ring_loop");
    // Circle 1 centered at (150 + D7, 134)
    a.moveW_imm_d(150, 0); a.addW_d_d(7, 0); a.subW_d_d(4, 0); // left
    a.moveW_imm_d(134, 1); a.subW_d_d(4, 1);                   // top
    a.moveW_imm_d(150, 2); a.addW_d_d(7, 2); a.addW_d_d(4, 2); // right
    a.moveW_imm_d(134, 3); a.addW_d_d(4, 3);                   // bottom
    a.pea_a5(-256);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(1);
    a.moveW_d_to_sp(2); a.moveW_d_to_sp(3);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8B7); // _FrameOval

    // Circle 2 centered at (230 - D7, 134)
    a.moveW_imm_d(230, 0); a.subW_d_d(7, 0); a.subW_d_d(4, 0);
    a.moveW_imm_d(134, 1); a.subW_d_d(4, 1);
    a.moveW_imm_d(230, 2); a.subW_d_d(7, 2); a.addW_d_d(4, 2);
    a.moveW_imm_d(134, 3); a.addW_d_d(4, 3);
    a.pea_a5(-256);
    a.moveW_d_to_sp(0); a.moveW_d_to_sp(1);
    a.moveW_d_to_sp(2); a.moveW_d_to_sp(3);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8B7); // _FrameOval

    a.addW_imm_d(7, 4);
    a.dbra(5, "ring_loop");

    a.bra("loop");

    a.label("str_title"); a.emitPString("Moire Art (68000 Native)");
    emitStandardMenuData(a);
    return a.buildMacApp(1024, /*includeHiResHeader=*/true);
}

ResourceFork Builtin68kApps::buildHelloMacDemo() {
    M68kAsm a;
    emitStandardMacInit(a, "str_title", 76, 86, 266, 426); // 340 x 190
    a.moveW_imm_a5(0, -280); // click count

    a.label("redraw");
    a.pea_a5(-256);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_imm_to_sp(340); a.moveW_imm_to_sp(190);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8A3); // _EraseRect

    // Greeting banner
    a.moveW_imm_to_sp(0); a.trap(0xA887); // Chicago
    a.moveW_imm_to_sp(24); a.moveW_imm_to_sp(34); a.trap(0xA893);
    a.pea_pc("str_hello"); a.trap(0xA884);

    a.moveW_imm_to_sp(3); a.trap(0xA887); // Geneva
    a.moveW_imm_to_sp(24); a.moveW_imm_to_sp(58); a.trap(0xA893);
    a.pea_pc("str_desc1"); a.trap(0xA884);
    a.moveW_imm_to_sp(24); a.moveW_imm_to_sp(74); a.trap(0xA893);
    a.pea_pc("str_desc2"); a.trap(0xA884);

    // Clickable classic Mac round-rect button
    a.pea_a5(-256);
    a.moveW_imm_to_sp(95); a.moveW_imm_to_sp(98);
    a.moveW_imm_to_sp(245); a.moveW_imm_to_sp(128);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.moveW_imm_to_sp(14); a.moveW_imm_to_sp(14);
    a.trap(0xA8B0); // _FrameRoundRect

    a.moveW_imm_to_sp(0); a.trap(0xA887); // Chicago
    a.moveW_imm_to_sp(122); a.moveW_imm_to_sp(117); a.trap(0xA893);
    a.pea_pc("str_btn"); a.trap(0xA884);

    // Click counter label + NumToString(_Pack7)
    a.moveW_imm_to_sp(24); a.moveW_imm_to_sp(162); a.trap(0xA893);
    a.pea_pc("str_clicks"); a.trap(0xA884);

    a.moveW_a5_d(-280, 0);
    a.extL(0);
    a.lea_a5(-340, 0); // A0 = str buffer
    a.moveW_imm_to_sp(0); // NumToString selector
    a.trap(0xA9EE); // _Pack7
    a.pea_a5(-340);
    a.trap(0xA884); // _DrawString

    a.label("loop");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(-240);
    a.trap(0xA970);
    a.tstW_from_sp();
    a.beq("loop");

    emitCommonEventExitChecks(a, "clicked", "loop");

    a.label("clicked");
    a.addqW_a5(1, -280);
    a.moveW_imm_to_sp(1);
    a.trap(0xA9C8); // _SysBeep
    a.bra("redraw");

    a.label("str_title");  a.emitPString("Hello Macintosh (68k)");
    a.label("str_hello");  a.emitPString("Hello from Motorola 68000!");
    a.label("str_desc1");  a.emitPString("This app is genuine 68000 machine code in a Mac CODE");
    a.label("str_desc2");  a.emitPString("resource running on the clean-room HLE Toolbox ROM.");
    a.label("str_btn");    a.emitPString("Click Me!");
    a.label("str_clicks"); a.emitPString("Total Clicks: ");
    emitStandardMenuData(a);
    return a.buildMacApp(1024, /*includeHiResHeader=*/true);
}

ResourceFork Builtin68kApps::buildWebBrowserApp() {
    M68kAsm a;
    // MacWeb (68000 Native): Genuine 68000 machine-code Mac browser invoking HLE Web Extension traps!
    // Embeds the hidden 'HRES' resource header and dynamically adapts to 512x342 OR 1024x684 via qd.screenBits.bounds!
    emitStandardMacInit(a, "str_title", 44, 20, 328, 492, 0, /*fillScreen=*/true);

    // Add Edit (130) and Go (131) menus with Reload/R!
    a.clrL_to_sp();
    a.moveW_imm_to_sp(130);
    a.pea_pc("str_edit_menu");
    a.trap(0xA931); // _NewMenu
    a.moveL_from_sp(0);
    a.moveL_d_to_sp(0);
    a.pea_pc("str_edit_items");
    a.trap(0xA933); // _AppendMenu
    a.moveL_d_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.trap(0xA935); // _InsertMenu

    a.clrL_to_sp();
    a.moveW_imm_to_sp(131);
    a.pea_pc("str_go_menu");
    a.trap(0xA931); // _NewMenu
    a.moveL_from_sp(0);
    a.moveL_d_to_sp(0);
    a.pea_pc("str_go_items");
    a.trap(0xA933); // _AppendMenu
    a.moveL_d_to_sp(0);
    a.moveW_imm_to_sp(0);
    a.trap(0xA935); // _InsertMenu
    a.trap(0xA937); // _DrawMenuBar

    // Compute dynamic content dimensions from qd.screenBits.bounds (-114(A5)=W, -116(A5)=H):
    //   -360(A5) = winW (screenW - 40: 472 or 984)
    //   -362(A5) = winH (screenH - 58: 284 or 626)
    //   -364(A5) = vpBottom (winH - 18: 266 or 608)
    //   -366(A5) = urlRight (winW - 4: 468 or 980)
    //   -368(A5) = vpRight  (winW - 1: 471 or 983)
    //   -370(A5) = stTop    (winH - 17: 267 or 609)
    //   -372(A5) = stTextY  (winH - 6:  278 or 620)
    a.moveW_a5_d(-114, 0); a.addW_imm_d(-40, 0); a.moveW_d_a5(0, -360); // winW
    a.moveW_a5_d(-116, 1); a.addW_imm_d(-58, 1); a.moveW_d_a5(1, -362); // winH
    a.moveW_d_d(1, 2);     a.addW_imm_d(-18, 2); a.moveW_d_a5(2, -364); // vpBottom
    a.moveW_d_d(0, 2);     a.addW_imm_d(-4,  2); a.moveW_d_a5(2, -366); // urlRight
    a.moveW_d_d(0, 2);     a.addW_imm_d(-1,  2); a.moveW_d_a5(2, -368); // vpRight
    a.moveW_d_d(1, 2);     a.addW_imm_d(-17, 2); a.moveW_d_a5(2, -370); // stTop
    a.moveW_d_d(1, 2);     a.addW_imm_d(-6,  2); a.moveW_d_a5(2, -372); // stTextY

    // Navigate to about:home initially
    a.pea_pc("str_home_url");
    a.trap(0xAE00); // _WebNavigate

    // Initialize lastTick at -298(A5)
    a.moveL_imm_d(0, 0);
    a.moveL_d_a5(0, -298);

    a.label("redraw");
    // Draw toolbar background (0, 0, winW, 42)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(0);
    a.moveW_a5_to_sp(-360); a.moveW_imm_to_sp(42);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256); a.trap(0xA8A3); // _EraseRect

    // Toolbar buttons (y=3..20)
    struct Btn { int16_t l, r; const char* lbl; };
    const Btn btns[9] = {
        {  4,  44, "str_b_back"},
        { 48,  94, "str_b_reload"},
        { 98, 140, "str_b_home"},
        {144, 206, "str_b_repo"},
        {210, 260, "str_b_js"},
        {264, 312, "str_b_tog"},
        {316, 384, "str_b_reader"},
        {392, 428, "str_b_up"},
        {432, 468, "str_b_dn"},
    };
    a.moveW_imm_to_sp(3); a.trap(0xA887); // TextFont(Geneva)
    for (const auto& b : btns) {
        a.pea_a5(-256);
        a.moveW_imm_to_sp(b.l); a.moveW_imm_to_sp(3);
        a.moveW_imm_to_sp(b.r); a.moveW_imm_to_sp(20);
        a.trap(0xA8A7);
        a.pea_a5(-256); a.moveW_imm_to_sp(6); a.moveW_imm_to_sp(6);
        a.trap(0xA8B0); // _FrameRoundRect
        a.moveW_imm_to_sp(static_cast<int16_t>(b.l + 6)); a.moveW_imm_to_sp(14);
        a.trap(0xA893); // _MoveTo
        a.pea_pc(b.lbl);
        a.trap(0xA884); // _DrawString
    }

    // Interactive Editable URL Box (4, 23, urlRight, 39) with focus ring, selection highlight & blinking caret!
    a.pea_a5(-256);
    a.moveW_imm_to_sp(4); a.moveW_imm_to_sp(23);
    a.moveW_a5_to_sp(-366); a.moveW_imm_to_sp(39);
    a.trap(0xA8A7); // _SetRect
    a.pea_a5(-256);
    a.trap(0xAE0B); // _WebDrawUrlBar(&rect)

    // Divider line
    a.moveW_imm_to_sp(0); a.moveW_imm_to_sp(42); a.trap(0xA893);
    a.moveW_a5_to_sp(-360); a.moveW_imm_to_sp(42); a.trap(0xA891);

    // Render litehtml + QuickJS page + interactive Mac scrollbar into viewport rect (2, 43, vpRight, vpBottom)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(43);
    a.moveW_a5_to_sp(-368); a.moveW_a5_to_sp(-364);
    a.trap(0xA8A7);
    a.pea_a5(-256);
    a.trap(0xAE01); // _WebRender(&viewport)

    // Status bar at bottom (0, stTop, winW, winH)
    a.pea_a5(-256);
    a.moveW_imm_to_sp(0); a.moveW_a5_to_sp(-370);
    a.moveW_a5_to_sp(-360); a.moveW_a5_to_sp(-362);
    a.trap(0xA8A7);
    a.pea_a5(-256); a.trap(0xA8A3);
    a.moveW_imm_to_sp(0); a.moveW_a5_to_sp(-370); a.trap(0xA893);
    a.moveW_a5_to_sp(-360); a.moveW_a5_to_sp(-370); a.trap(0xA891);
    a.pea_a5(-340);
    a.trap(0xAE06); // _WebGetStatus(&strBuf)
    a.moveW_imm_to_sp(6); a.moveW_a5_to_sp(-372); a.trap(0xA893);
    a.pea_a5(-340); a.trap(0xA884);

    // Draw classic bottom-right 16x16 resize grow box!
    a.moveL_a5_to_sp(-220);
    a.trap(0xA904); // _DrawGrowIcon

    // Main 68000 Event Loop
    a.label("ev_loop");
    a.clrW_to_sp();
    a.moveW_imm_to_sp(static_cast<int16_t>(0xFFFF));
    a.pea_a5(-240);
    a.trap(0xA970); // _GetNextEvent
    a.tstW_from_sp();
    a.beq("check_refresh");

    // Check event.what
    a.moveW_a5_d(-240, 0);
    a.cmpW_imm_d(1, 0); a.beq("ev_mousedown");
    a.cmpW_imm_d(3, 0); a.beq("ev_keydown");
    a.cmpW_imm_d(6, 0); a.beq("ev_update");
    a.bra("check_refresh");

    a.label("ev_update");
    a.moveL_a5_to_sp(-220);
    a.trap(0xA922); // _BeginUpdate
    a.moveL_a5_to_sp(-220);
    a.trap(0xA923); // _EndUpdate
    a.bra("redraw");

    a.label("ev_keydown");
    a.moveL_a5_d(-238, 0);
    a.andW_imm_d(0x00FF, 0);
    a.moveW_d_d(0, 2); // save ascii in D2
    // Check Cmd+L first to focus & select-all the URL bar from anywhere
    a.moveW_a5_d(-226, 3);
    a.andW_imm_d(0x0100, 3);
    a.beq("key_try_url");
    a.cmpW_imm_d('l', 0); a.beq("do_focus_url");
    a.cmpW_imm_d('L', 0); a.beq("do_focus_url");
    a.label("key_try_url");
    // If URL bar is focused, route ALL keystrokes (typing, Backspace, Return, Esc, Shift+Arrows, Cmd+A/C/X/V) to it!
    a.moveW_d_to_sp(2);      // ascii
    a.moveW_a5_to_sp(-226);  // modifiers
    a.trap(0xAE0D);          // _WebUrlKey(ascii, modifiers) -> D0 != 0 if consumed
    a.tstW_d(0);
    a.bne("redraw");
    a.moveW_d_d(2, 0); // restore ascii to D0
    // Cmd+A (Select All), Cmd+C (Copy), Cmd+V (Paste), Cmd+R (Reload), Cmd+Q (Quit) via EventRecord.modifiers (-226(A5)) bit 8 (0x0100)
    a.moveW_a5_d(-226, 3);
    a.andW_imm_d(0x0100, 3);
    a.beq("key_no_cmd");
    a.cmpW_imm_d('a', 0); a.beq("do_sel_all");
    a.cmpW_imm_d('A', 0); a.beq("do_sel_all");
    a.cmpW_imm_d('c', 0); a.beq("do_copy");
    a.cmpW_imm_d('C', 0); a.beq("do_copy");
    a.cmpW_imm_d('v', 0); a.beq("do_paste");
    a.cmpW_imm_d('V', 0); a.beq("do_paste");
    // Cmd+Shift+R -> Toggle Reader Mode; Cmd+R -> Reload!
    a.cmpW_imm_d('r', 0); a.beq("cmd_r_dispatch");
    a.cmpW_imm_d('R', 0); a.beq("cmd_r_dispatch");
    a.cmpW_imm_d('b', 0); a.beq("go_back");
    a.cmpW_imm_d('B', 0); a.beq("go_back");
    a.cmpW_imm_d('h', 0); a.beq("go_home");
    a.cmpW_imm_d('H', 0); a.beq("go_home");
    a.cmpW_imm_d('q', 0); a.beq("do_exit");
    a.cmpW_imm_d('Q', 0); a.beq("do_exit");
    a.label("key_no_cmd");
    // If an HTML <input>/<textarea> on the page is focused, forward keystroke directly via _WebKey!
    a.moveW_d_d(0, 2); // save ascii in D2
    a.moveW_d_to_sp(0);
    a.trap(0xAE07); // _WebKey(ascii) -> D0 = 1 if consumed
    a.tstW_d(0);
    a.bne("redraw");
    a.moveW_d_d(2, 0); // restore ascii to D0
    a.cmpW_imm_d('q', 0); a.beq("do_exit");
    a.cmpW_imm_d('Q', 0); a.beq("do_exit");
    a.cmpW_imm_d(27, 0);  a.beq("do_exit");
    a.cmpW_imm_d(31, 0);  a.beq("key_down");  // Down arrow
    a.cmpW_imm_d(30, 0);  a.beq("key_up");    // Up arrow
    a.cmpW_imm_d(12, 0);  a.beq("key_pgdn");  // Page Down
    a.cmpW_imm_d(' ', 0); a.beq("key_pgdn");  // Space
    a.cmpW_imm_d(11, 0);  a.beq("key_pgup");  // Page Up
    a.cmpW_imm_d(1, 0);   a.beq("key_home");  // Home
    a.cmpW_imm_d(4, 0);   a.beq("key_end");   // End
    a.cmpW_imm_d('m', 0); a.beq("go_repo");
    a.cmpW_imm_d('h', 0); a.beq("go_home");
    a.cmpW_imm_d('b', 0); a.beq("go_back");
    a.cmpW_imm_d('r', 0); a.beq("go_reload");
    a.cmpW_imm_d('R', 0); a.beq("go_reload");
    a.cmpW_imm_d('j', 0); a.beq("go_togjs");
    a.bra("ev_loop");

    a.label("ev_mousedown");
    a.clrW_to_sp();
    a.moveL_a5_to_sp(-230); // event.where
    a.pea_a5(-264);
    a.trap(0xA92C); // _FindWindow
    a.moveW_from_sp(0);
    a.cmpW_imm_d(6, 0); a.beq("do_exit");
    a.cmpW_imm_d(1, 0); a.beq("do_menu");
    a.cmpW_imm_d(4, 0); a.beq("do_drag");
    a.cmpW_imm_d(5, 0); a.beq("do_grow");
    a.cmpW_imm_d(3, 0); a.bne("ev_loop");

    // Convert global click to local coords in -230(A5)
    a.pea_a5(-230);
    a.trap(0xA871); // _GlobalToLocal
    a.moveW_a5_d(-230, 1); // D1 = local Y
    a.moveW_a5_d(-228, 0); // D0 = local X

    // Toolbar row? (Y < 22)
    a.cmpW_imm_d(22, 1);
    a.bge("check_url_click");
    a.moveW_imm_to_sp(0);
    a.trap(0xAE0C); // unfocus URL bar when clicking toolbar
    a.cmpW_imm_d(46, 0);  a.blt("go_back");
    a.cmpW_imm_d(96, 0);  a.blt("go_reload");
    a.cmpW_imm_d(142, 0); a.blt("go_home");
    a.cmpW_imm_d(208, 0); a.blt("go_repo");
    a.cmpW_imm_d(262, 0); a.blt("go_jstest");
    a.cmpW_imm_d(314, 0); a.blt("go_togjs");
    a.cmpW_imm_d(388, 0); a.blt("go_reader");
    a.cmpW_imm_d(430, 0); a.blt("key_up");
    a.bra("key_down");

    // URL Bar row? (22 <= Y <= 41)
    a.label("check_url_click");
    a.cmpW_imm_d(41, 1);
    a.bgt("unfocus_and_viewport");
    a.moveW_imm_to_sp(1);
    a.trap(0xAE0C); // _WebFocusUrlBar(1 = click focus / drag / word-select)
    a.bra("redraw");

    a.label("unfocus_and_viewport");
    a.moveW_imm_to_sp(0);
    a.trap(0xAE0C); // unfocus URL bar when clicking page viewport
    a.bra("check_viewport_click");

    a.label("do_menu");
    a.clrL_to_sp();
    a.moveL_a5_to_sp(-230); // startPt
    a.trap(0xA93D); // _MenuSelect -> (menuID << 16) | item
    a.moveL_from_sp(0); // D0.W = item, high word = menuID
    a.moveL_d_d(0, 1);
    a.swap(1);          // D1.W = menuID, D0.W = item
    a.moveW_imm_to_sp(0);
    a.trap(0xA938);     // _HiliteMenu(0)
    a.cmpW_imm_d(129, 1); a.beq("menu_file");
    a.cmpW_imm_d(130, 1); a.beq("menu_edit");
    a.cmpW_imm_d(131, 1); a.beq("menu_go");
    a.bra("ev_loop");

    a.label("menu_file");
    a.cmpW_imm_d(1, 0); a.beq("do_exit");
    a.bra("ev_loop");

    a.label("menu_edit");
    a.cmpW_imm_d(1, 0); a.beq("do_copy");
    a.cmpW_imm_d(2, 0); a.beq("do_sel_all");
    a.cmpW_imm_d(3, 0); a.beq("do_paste");
    a.bra("ev_loop");

    a.label("menu_go");
    a.cmpW_imm_d(1, 0); a.beq("go_back");
    a.cmpW_imm_d(2, 0); a.beq("go_fwd");
    a.cmpW_imm_d(3, 0); a.beq("go_reload");
    a.cmpW_imm_d(4, 0); a.beq("go_home");
    a.cmpW_imm_d(5, 0); a.beq("do_focus_url");
    a.cmpW_imm_d(6, 0); a.beq("go_reader");
    a.bra("ev_loop");

    a.label("check_viewport_click");
    // Forward click into litehtml viewport + built-in scrollbar (2, 43, vpRight, vpBottom)!
    a.pea_a5(-256);
    a.moveW_imm_to_sp(2); a.moveW_imm_to_sp(43);
    a.moveW_a5_to_sp(-368); a.moveW_a5_to_sp(-364);
    a.trap(0xA8A7);
    a.moveL_a5_to_sp(-230);
    a.pea_a5(-256);
    a.trap(0xAE02); // _WebClick(localPt, &viewport)
    a.bra("redraw");

    a.label("do_drag");
    a.moveL_a5_to_sp(-264);       // hitWin
    a.moveL_a5_to_sp(-230);       // event.where
    a.pea_a5(-120);               // &qd.screenBits.bounds
    a.trap(0xA925);               // _DragWindow
    a.bra("redraw");

    a.label("do_grow");
    // bBox = {minH=120, minW=240, maxH=screenH, maxW=screenW}
    a.pea_a5(-256);
    a.moveW_imm_to_sp(240);       // left = minW
    a.moveW_imm_to_sp(120);       // top  = minH
    a.moveW_a5_to_sp(-114);       // right = screenW
    a.moveW_a5_to_sp(-116);       // bottom = screenH
    a.trap(0xA8A7);               // _SetRect
    a.clrL_to_sp();               // LongInt result
    a.moveL_a5_to_sp(-264);       // hitWin
    a.moveL_a5_to_sp(-230);       // event.where (startPt)
    a.pea_a5(-256);               // &bBox
    a.trap(0xA92B);               // _GrowWindow -> (newH << 16) | newW
    a.moveL_from_sp(0);           // D0 = newSize
    a.tstL_d(0);
    a.beq("ev_loop");
    a.moveL_d_d(0, 1);
    a.swap(1);                    // D0.W = newW, D1.W = newH
    a.moveL_a5_to_sp(-220);       // win
    a.moveW_d_to_sp(0);           // w = newW
    a.moveW_d_to_sp(1);           // h = newH
    a.moveW_imm_to_sp(0x0100);    // fUpdate = true
    a.trap(0xA91D);               // _SizeWindow
    // Update layout dimensions for the new window size!
    a.moveW_d_a5(0, -360);        // winW
    a.moveW_d_a5(1, -362);        // winH
    a.moveW_d_d(1, 2); a.addW_imm_d(-18, 2); a.moveW_d_a5(2, -364); // vpBottom
    a.moveW_d_d(0, 2); a.addW_imm_d(-4,  2); a.moveW_d_a5(2, -366); // urlRight
    a.moveW_d_d(0, 2); a.addW_imm_d(-1,  2); a.moveW_d_a5(2, -368); // vpRight
    a.moveW_d_d(1, 2); a.addW_imm_d(-17, 2); a.moveW_d_a5(2, -370); // stTop
    a.moveW_d_d(1, 2); a.addW_imm_d(-6,  2); a.moveW_d_a5(2, -372); // stTextY
    a.bra("redraw");

    a.label("cmd_r_dispatch");
    a.moveW_a5_d(-226, 3);
    a.andW_imm_d(0x0200, 3); // Shift bit?
    a.bne("go_reader");
    a.bra("go_reload");

    a.label("do_focus_url"); a.moveW_imm_to_sp(2); a.trap(0xAE0C); a.bra("redraw");
    a.label("do_sel_all"); a.trap(0xAE09); a.bra("redraw");
    a.label("do_copy");    a.trap(0xAE0A); a.bra("ev_loop");
    a.label("do_paste");   a.trap(0xAE0E); a.bra("redraw");
    a.label("go_back");   a.pea_pc("str_cmd_back");   a.trap(0xAE00); a.bra("redraw");
    a.label("go_fwd");    a.pea_pc("str_cmd_fwd");    a.trap(0xAE00); a.bra("redraw");
    a.label("go_reload"); a.pea_pc("str_cmd_reload"); a.trap(0xAE00); a.bra("redraw");
    a.label("go_home");   a.pea_pc("str_home_url");   a.trap(0xAE00); a.bra("redraw");
    a.label("go_repo");   a.pea_pc("str_repo_url"); a.trap(0xAE00); a.bra("redraw");
    a.label("go_jstest"); a.pea_pc("str_js_url");   a.trap(0xAE00); a.bra("redraw");
    a.label("go_togjs");  a.trap(0xAE05);           a.bra("redraw");
    a.label("go_reader"); a.trap(0xAE0F);           a.bra("redraw");
    a.label("key_up");    a.moveW_imm_to_sp(-36);   a.trap(0xAE03); a.bra("redraw");
    a.label("key_down");  a.moveW_imm_to_sp(36);    a.trap(0xAE03); a.bra("redraw");
    a.label("key_pgup");  a.moveW_imm_to_sp(-180);  a.trap(0xAE03); a.bra("redraw");
    a.label("key_pgdn");  a.moveW_imm_to_sp(180);   a.trap(0xAE03); a.bra("redraw");
    a.label("key_home");  a.moveW_imm_to_sp(-30000); a.trap(0xAE03); a.bra("redraw");
    a.label("key_end");   a.moveW_imm_to_sp(30000);  a.trap(0xAE03); a.bra("redraw");

    // Auto-refresh immediately on nullEvent whenever async page/CSS/images/video/selection updated!
    a.label("check_refresh");
    a.trap(0xAE08); // _WebPoll -> D0 = 1 if async update arrived
    a.tstW_d(0);
    a.bne("redraw");
    a.bra("ev_loop");

    a.label("do_exit");
    a.trap(0xA9F4); // _ExitToShell

    a.label("str_title");    a.emitPString("MacWeb (68000 Native App - litehtml + QuickJS)");
    a.label("str_home_url"); a.emitPString("about:home");
    a.label("str_repo_url"); a.emitPString("https://www.macintoshrepository.org/");
    a.label("str_js_url");   a.emitPString("about:jstest");
    a.label("str_cmd_back");   a.emitPString("@back");
    a.label("str_cmd_fwd");    a.emitPString("@forward");
    a.label("str_cmd_reload"); a.emitPString("@reload");
    a.label("str_edit_menu");  a.emitPString("Edit");
    a.label("str_edit_items"); a.emitPString("Copy/C;Select All/A;Paste/V");
    a.label("str_go_menu");    a.emitPString("Go");
    a.label("str_go_items");   a.emitPString("Back/B;Forward;Reload/R;Home/H;Open Location.../L;Reader Mode");
    a.label("str_b_back");     a.emitPString("<Back");
    a.label("str_b_reload");   a.emitPString("Reload");
    a.label("str_b_home");   a.emitPString("Home");
    a.label("str_b_repo");   a.emitPString("MacRepo");
    a.label("str_b_js");     a.emitPString("JSTest");
    a.label("str_b_tog");    a.emitPString("JS+/-");
    a.label("str_b_reader"); a.emitPString("Reader");
    a.label("str_b_up");     a.emitPString("Up");
    a.label("str_b_dn");     a.emitPString("Dn");
    emitStandardMenuData(a);
    return a.buildMacApp(1024, /*includeHiResHeader=*/true);
}

} // namespace mac
