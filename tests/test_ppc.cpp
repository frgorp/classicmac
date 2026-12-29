#include "ppc.h"
#include "pef_loader.h"
#include "ppc_toolbox.h"
#include "ppc_demo_apps.h"
#include "disk_loader.h"
#include "sdl_app.h"
#include "../apps/ppc_sdk/classicmac_ppc_sdk.h"
#include "../apps/ppc_sdk/qd_demo_ppc.cpp"
#include "../tools/macpkg/macpkg.h"
#include <filesystem>
#include "web_engine.h"
#include "memory.h"
#include "quickdraw.h"
#include "resource_mgr.h"

#include <gtest/gtest.h>
#include <array>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace mac {
namespace {

// =========================================================================
// Mini PowerPC 32-bit Assembler Helpers (for crisp, readable unit tests)
// =========================================================================
namespace ppc_asm {
    inline uint32_t addi(uint32_t d, uint32_t a, int16_t imm)   { return (14u << 26) | (d << 21) | (a << 16) | uint16_t(imm); }
    inline uint32_t li(uint32_t d, int16_t imm)                 { return addi(d, 0, imm); }
    inline uint32_t addis(uint32_t d, uint32_t a, int16_t imm)  { return (15u << 26) | (d << 21) | (a << 16) | uint16_t(imm); }
    inline uint32_t lis(uint32_t d, int16_t imm)                { return addis(d, 0, imm); }
    inline uint32_t addic(uint32_t d, uint32_t a, int16_t imm, bool rc = false) { return ((rc ? 13u : 12u) << 26) | (d << 21) | (a << 16) | uint16_t(imm); }
    inline uint32_t subfic(uint32_t d, uint32_t a, int16_t imm) { return (8u << 26) | (d << 21) | (a << 16) | uint16_t(imm); }
    inline uint32_t mulli(uint32_t d, uint32_t a, int16_t imm)  { return (7u << 26) | (d << 21) | (a << 16) | uint16_t(imm); }
    inline uint32_t ori(uint32_t a, uint32_t s, uint16_t imm)   { return (24u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t oris(uint32_t a, uint32_t s, uint16_t imm)  { return (25u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t xori(uint32_t a, uint32_t s, uint16_t imm)  { return (26u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t xoris(uint32_t a, uint32_t s, uint16_t imm) { return (27u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t andi_(uint32_t a, uint32_t s, uint16_t imm) { return (28u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t andis_(uint32_t a, uint32_t s, uint16_t imm){ return (29u << 26) | (s << 21) | (a << 16) | imm; }
    inline uint32_t nop()                                       { return 0x60000000u; }

    inline uint32_t cmpwi(uint32_t crf, uint32_t a, int16_t imm)  { return (11u << 26) | (crf << 23) | (a << 16) | uint16_t(imm); }
    inline uint32_t cmplwi(uint32_t crf, uint32_t a, uint16_t imm){ return (10u << 26) | (crf << 23) | (a << 16) | imm; }

    inline uint32_t b(int32_t off, bool lk = false, bool aa = false) {
        return (18u << 26) | (static_cast<uint32_t>(off) & 0x03FFFFFCu) | (aa ? 2u : 0u) | (lk ? 1u : 0u);
    }
    inline uint32_t bc(uint32_t bo, uint32_t bi, int16_t bd, bool lk = false, bool aa = false) {
        return (16u << 26) | (bo << 21) | (bi << 16) | (uint16_t(bd) & 0xFFFCu) | (aa ? 2u : 0u) | (lk ? 1u : 0u);
    }
    inline uint32_t bdnz(int16_t bd)   { return bc(16, 0, bd); }
    inline uint32_t beq(int16_t bd)    { return bc(12, 2, bd); }
    inline uint32_t bne(int16_t bd)    { return bc(4,  2, bd); }
    inline uint32_t blt(int16_t bd)    { return bc(12, 0, bd); }
    inline uint32_t bgt(int16_t bd)    { return bc(12, 1, bd); }
    inline uint32_t blr()              { return 0x4E800020u; }
    inline uint32_t bctr()             { return 0x4E800420u; }
    inline uint32_t bctrl()            { return 0x4E800421u; }
    inline uint32_t sc(uint32_t id = 0){ return 0x44000002u | ((id & 0x00FFFFFFu) << 2); }

    inline uint32_t rlwinm(uint32_t a, uint32_t s, uint32_t sh, uint32_t mb, uint32_t me, bool rc = false) {
        return (21u << 26) | (s << 21) | (a << 16) | (sh << 11) | (mb << 6) | (me << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t rlwimi(uint32_t a, uint32_t s, uint32_t sh, uint32_t mb, uint32_t me, bool rc = false) {
        return (20u << 26) | (s << 21) | (a << 16) | (sh << 11) | (mb << 6) | (me << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t rlwnm(uint32_t a, uint32_t s, uint32_t b, uint32_t mb, uint32_t me, bool rc = false) {
        return (23u << 26) | (s << 21) | (a << 16) | (b << 11) | (mb << 6) | (me << 1) | (rc ? 1u : 0u);
    }

    inline uint32_t op31(uint32_t d, uint32_t a, uint32_t b, uint32_t xo, bool rc = false) {
        return (31u << 26) | (d << 21) | (a << 16) | (b << 11) | (xo << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t op19(uint32_t d, uint32_t a, uint32_t b, uint32_t xo, bool rc = false) {
        return (19u << 26) | (d << 21) | (a << 16) | (b << 11) | (xo << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t add(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false)  { return op31(d, a, b, 266u | (oe ? 512u : 0u), rc); }
    inline uint32_t addc(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 10u  | (oe ? 512u : 0u), rc); }
    inline uint32_t adde(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 138u | (oe ? 512u : 0u), rc); }
    inline uint32_t addze(uint32_t d, uint32_t a, bool oe = false, bool rc = false)            { return op31(d, a, 0, 202u | (oe ? 512u : 0u), rc); }
    inline uint32_t addme(uint32_t d, uint32_t a, bool oe = false, bool rc = false)            { return op31(d, a, 0, 234u | (oe ? 512u : 0u), rc); }
    inline uint32_t subf(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 40u  | (oe ? 512u : 0u), rc); }
    inline uint32_t subfc(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false){ return op31(d, a, b, 8u   | (oe ? 512u : 0u), rc); }
    inline uint32_t subfe(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false){ return op31(d, a, b, 136u | (oe ? 512u : 0u), rc); }
    inline uint32_t neg(uint32_t d, uint32_t a, bool oe = false, bool rc = false)              { return op31(d, a, 0, 104u | (oe ? 512u : 0u), rc); }
    inline uint32_t mullw(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false){ return op31(d, a, b, 235u | (oe ? 512u : 0u), rc); }
    inline uint32_t mulhw(uint32_t d, uint32_t a, uint32_t b, bool rc = false)                 { return op31(d, a, b, 75u, rc); }
    inline uint32_t mulhwu(uint32_t d, uint32_t a, uint32_t b, bool rc = false)                { return op31(d, a, b, 11u, rc); }
    inline uint32_t divw(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 491u | (oe ? 512u : 0u), rc); }
    inline uint32_t divwu(uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false){ return op31(d, a, b, 459u | (oe ? 512u : 0u), rc); }

    inline uint32_t and_(uint32_t a, uint32_t s, uint32_t b, bool rc = false)  { return op31(s, a, b, 28u, rc); }
    inline uint32_t andc(uint32_t a, uint32_t s, uint32_t b, bool rc = false)  { return op31(s, a, b, 60u, rc); }
    inline uint32_t or_(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 444u, rc); }
    inline uint32_t mr(uint32_t a, uint32_t s)                                 { return or_(a, s, s); }
    inline uint32_t orc(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 412u, rc); }
    inline uint32_t xor_(uint32_t a, uint32_t s, uint32_t b, bool rc = false)  { return op31(s, a, b, 316u, rc); }
    inline uint32_t nand(uint32_t a, uint32_t s, uint32_t b, bool rc = false)  { return op31(s, a, b, 476u, rc); }
    inline uint32_t nor(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 124u, rc); }
    inline uint32_t eqv(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 284u, rc); }
    inline uint32_t extsb(uint32_t a, uint32_t s, bool rc = false)             { return op31(s, a, 0, 954u, rc); }
    inline uint32_t extsh(uint32_t a, uint32_t s, bool rc = false)             { return op31(s, a, 0, 922u, rc); }
    inline uint32_t cntlzw(uint32_t a, uint32_t s, bool rc = false)            { return op31(s, a, 0, 26u, rc); }
    inline uint32_t slw(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 24u, rc); }
    inline uint32_t srw(uint32_t a, uint32_t s, uint32_t b, bool rc = false)   { return op31(s, a, b, 536u, rc); }
    inline uint32_t sraw(uint32_t a, uint32_t s, uint32_t b, bool rc = false)  { return op31(s, a, b, 792u, rc); }
    inline uint32_t srawi(uint32_t a, uint32_t s, uint32_t sh, bool rc = false){ return op31(s, a, sh, 824u, rc); }

    inline uint32_t mtspr(uint32_t spr, uint32_t s) { return op31(s, spr & 31u, (spr >> 5) & 31u, 467u); }
    inline uint32_t mfspr(uint32_t d, uint32_t spr) { return op31(d, spr & 31u, (spr >> 5) & 31u, 339u); }
    inline uint32_t mftb(uint32_t d, uint32_t tb)   { return op31(d, tb & 31u,  (tb >> 5) & 31u,  371u); }
    inline uint32_t mtlr(uint32_t s)                { return mtspr(8, s); }
    inline uint32_t mflr(uint32_t d)                { return mfspr(d, 8); }
    inline uint32_t mtctr(uint32_t s)               { return mtspr(9, s); }
    inline uint32_t mfctr(uint32_t d)               { return mfspr(d, 9); }
    inline uint32_t mfcr(uint32_t d)                { return op31(d, 0, 0, 19u); }
    inline uint32_t mtcrf(uint32_t crm, uint32_t s) { return (31u << 26) | (s << 21) | ((crm & 0xFFu) << 12) | (144u << 1); }

    inline uint32_t dform(uint32_t op, uint32_t d, uint32_t a, int16_t disp) {
        return (op << 26) | (d << 21) | (a << 16) | uint16_t(disp);
    }
    inline uint32_t lwz(uint32_t d, int16_t disp, uint32_t a)  { return dform(32, d, a, disp); }
    inline uint32_t lwzu(uint32_t d, int16_t disp, uint32_t a) { return dform(33, d, a, disp); }
    inline uint32_t lbz(uint32_t d, int16_t disp, uint32_t a)  { return dform(34, d, a, disp); }
    inline uint32_t lbzu(uint32_t d, int16_t disp, uint32_t a) { return dform(35, d, a, disp); }
    inline uint32_t stw(uint32_t s, int16_t disp, uint32_t a)  { return dform(36, s, a, disp); }
    inline uint32_t stwu(uint32_t s, int16_t disp, uint32_t a) { return dform(37, s, a, disp); }
    inline uint32_t stb(uint32_t s, int16_t disp, uint32_t a)  { return dform(38, s, a, disp); }
    inline uint32_t stbu(uint32_t s, int16_t disp, uint32_t a) { return dform(39, s, a, disp); }
    inline uint32_t lhz(uint32_t d, int16_t disp, uint32_t a)  { return dform(40, d, a, disp); }
    inline uint32_t lha(uint32_t d, int16_t disp, uint32_t a)  { return dform(42, d, a, disp); }
    inline uint32_t sth(uint32_t s, int16_t disp, uint32_t a)  { return dform(44, s, a, disp); }
    inline uint32_t lmw(uint32_t d, int16_t disp, uint32_t a)  { return dform(46, d, a, disp); }
    inline uint32_t stmw(uint32_t s, int16_t disp, uint32_t a) { return dform(47, s, a, disp); }
    inline uint32_t lfs(uint32_t d, int16_t disp, uint32_t a)  { return dform(48, d, a, disp); }
    inline uint32_t lfd(uint32_t d, int16_t disp, uint32_t a)  { return dform(50, d, a, disp); }
    inline uint32_t lfdu(uint32_t d, int16_t disp, uint32_t a) { return dform(51, d, a, disp); }
    inline uint32_t stfs(uint32_t s, int16_t disp, uint32_t a) { return dform(52, s, a, disp); }
    inline uint32_t stfd(uint32_t s, int16_t disp, uint32_t a) { return dform(54, s, a, disp); }

    inline uint32_t fpA(uint32_t op, uint32_t d, uint32_t a, uint32_t b, uint32_t c, uint32_t xo5, bool rc = false) {
        return (op << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (xo5 << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t fpX(uint32_t d, uint32_t a, uint32_t b, uint32_t xo10, bool rc = false) {
        return (63u << 26) | (d << 21) | (a << 16) | (b << 11) | (xo10 << 1) | (rc ? 1u : 0u);
    }
    inline uint32_t fadd(uint32_t d, uint32_t a, uint32_t b)  { return fpA(63, d, a, b, 0, 21); }
    inline uint32_t fsub(uint32_t d, uint32_t a, uint32_t b)  { return fpA(63, d, a, b, 0, 20); }
    inline uint32_t fmul(uint32_t d, uint32_t a, uint32_t c)  { return fpA(63, d, a, 0, c, 25); }
    inline uint32_t fdiv(uint32_t d, uint32_t a, uint32_t b)  { return fpA(63, d, a, b, 0, 18); }
    inline uint32_t fsqrt(uint32_t d, uint32_t b)             { return fpA(63, d, 0, b, 0, 22); }
    inline uint32_t fsel(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { return fpA(63, d, a, b, c, 23); }
    inline uint32_t fmadd(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { return fpA(63, d, a, b, c, 29); }
    inline uint32_t fmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { return fpA(63, d, a, b, c, 28); }
    inline uint32_t fnmadd(uint32_t d, uint32_t a, uint32_t c, uint32_t b){ return fpA(63, d, a, b, c, 31); }
    inline uint32_t fnmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b){ return fpA(63, d, a, b, c, 30); }
    inline uint32_t fadds(uint32_t d, uint32_t a, uint32_t b) { return fpA(59, d, a, b, 0, 21); }
    inline uint32_t fmadds(uint32_t d, uint32_t a, uint32_t c, uint32_t b){ return fpA(59, d, a, b, c, 29); }
    inline uint32_t fcmpu(uint32_t crf, uint32_t a, uint32_t b){ return fpX(crf << 2, a, b, 0); }
    inline uint32_t fctiwz(uint32_t d, uint32_t b)            { return fpX(d, 0, b, 15); }
    inline uint32_t fctiw(uint32_t d, uint32_t b)             { return fpX(d, 0, b, 14); }
    inline uint32_t frsp(uint32_t d, uint32_t b)              { return fpX(d, 0, b, 12); }
    inline uint32_t fneg(uint32_t d, uint32_t b)              { return fpX(d, 0, b, 40); }
    inline uint32_t fmr(uint32_t d, uint32_t b)               { return fpX(d, 0, b, 72); }
    inline uint32_t fabs_(uint32_t d, uint32_t b)             { return fpX(d, 0, b, 264); }
    inline uint32_t fnabs(uint32_t d, uint32_t b)             { return fpX(d, 0, b, 136); }
    inline uint32_t mffs(uint32_t d)                          { return fpX(d, 0, 0, 583); }
    inline uint32_t mtfsf(uint32_t fm, uint32_t b)            { return (63u << 26) | ((fm & 0xFFu) << 17) | (b << 11) | (711u << 1); }

    // Emit CFM TOC glue call: lwz r12, tocOff(r2); lwz r0, 0(r12); stw r2, 20(r1); mtctr r0; lwz r2, 4(r12); bctrl; lwz r2, 20(r1)
    inline void emitCallImport(std::vector<uint32_t>& code, int16_t tocOff) {
        code.push_back(lwz(12, tocOff, 2));
        code.push_back(lwz(0, 0, 12));
        code.push_back(stw(2, 20, 1));
        code.push_back(mtctr(0));
        code.push_back(lwz(2, 4, 12));
        code.push_back(bctrl());
        code.push_back(lwz(2, 20, 1));
    }
} // namespace ppc_asm

void emitProgram(Memory& mem, uint32_t base, const std::vector<uint32_t>& insns) {
    for (size_t i = 0; i < insns.size(); ++i) {
        mem.write32(base + static_cast<uint32_t>(i) * 4u, insns[i]);
    }
}

void pushBE16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x >> 8));
    v.push_back(static_cast<uint8_t>(x & 0xFF));
}
void pushBE32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>(x & 0xFF));
}

// =========================================================================
// 1. PowerPC CPU Instruction Family Unit Tests
// =========================================================================
TEST(PPCCPUTest, IntegerArithmeticCarryOverflowMulDiv) {
    Memory mem;
    PPCCPU cpu(mem);
    uint32_t base = 0x050000;
    using namespace ppc_asm;

    // 64-bit addition via addc + adde: (0x00000001_FFFFFFFF + 0x00000002_00000005 = 0x00000004_00000004)
    // Plus subf, subfc, subfe, neg, mulli, mullw, mulhw, mulhwu, divw, divwu, div-by-0 safety
    std::vector<uint32_t> prog = {
        li(3, 1),                      // hi1 = 1
        li(4, -1),                     // lo1 = 0xFFFFFFFF
        li(5, 2),                      // hi2 = 2
        li(6, 5),                      // lo2 = 5
        addc(7, 4, 6),                 // lo = 4, CA = 1
        adde(8, 3, 5),                 // hi = 1 + 2 + 1 = 4, CA = 0
        subf(9, 6, 8),                 // r9 = r8 - r6 = 4 - 5 = -1
        subfic(10, 6, 10),             // r10 = 10 - 5 = 5, CA = 1
        neg(11, 10),                   // r11 = -5
        mulli(12, 10, 7),              // r12 = 35
        lis(13, 0x4000),               // r13 = 0x40000000
        li(14, 4),
        mulhw(15, 13, 14),             // signed high32(0x40000000 * 4 = 0x1_00000000) = 1
        lis(16, static_cast<int16_t>(0x8000)), // r16 = 0x80000000
        mulhwu(17, 16, 14),            // unsigned high32(0x80000000 * 4 = 0x2_00000000) = 2
        li(18, -100),
        li(19, 7),
        divw(20, 18, 19),              // -100 / 7 = -14
        li(21, 100),
        divwu(22, 21, 19),             // 100 / 7 = 14
        li(23, 0),
        divw(24, 21, 23, true, true),  // div-by-0 with OE=1 -> sets OV/SO, no crash!
        li(25, -1),
        divw(26, 16, 25, true, true),  // INT32_MIN / -1 with OE=1 -> sets OV/SO, no crash!
        blr()
    };
    emitProgram(mem, base, prog);
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000);

    EXPECT_FALSE(cpu.halted);
    EXPECT_EQ(cpu.gpr[7], 4u);
    EXPECT_EQ(cpu.gpr[8], 4u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[9]), -1);
    EXPECT_EQ(cpu.gpr[10], 5u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[11]), -5);
    EXPECT_EQ(cpu.gpr[12], 35u);
    EXPECT_EQ(cpu.gpr[15], 1u);
    EXPECT_EQ(cpu.gpr[17], 2u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[20]), -14);
    EXPECT_EQ(cpu.gpr[22], 14u);
    EXPECT_NE(cpu.xer & ppc_xer::OV, 0u);
    EXPECT_NE(cpu.xer & ppc_xer::SO, 0u);
}

TEST(PPCCPUTest, LogicalRotateMaskAndShiftCarry) {
    Memory mem;
    PPCCPU cpu(mem);
    uint32_t base = 0x050000;
    using namespace ppc_asm;

    std::vector<uint32_t> prog = {
        lis(3, 0x1234),
        ori(3, 3, 0x5678),             // r3 = 0x12345678
        // Extract byte 1 (0x34) using rlwinm r4, r3, 16, 24, 31
        rlwinm(4, 3, 16, 24, 31),      // r4 = 0x34
        // Wrap-around mask (MB=28, ME=3 -> 0xF000000F)
        rlwinm(5, 3, 0, 28, 3),        // r5 = 0x10000008
        // rlwimi: insert low byte of r3 (0x78) into bits 8..15 of r6 (0xAABBCCDD)
        lis(6, static_cast<int16_t>(0xAABB)),
        ori(6, 6, 0xCCDD),
        rlwimi(6, 3, 16, 8, 15),       // r6 = 0xAA78CCDD
        // srawi + addze trick: signed divide -7 by 2 -> -3!
        li(7, -7),
        srawi(8, 7, 1),                // r8 = -4, CA = 1 (because -7 is negative and lost a 1 bit!)
        addze(9, 8),                   // r9 = -4 + 1 = -3!
        // srawi of -8 by 1 -> -4, CA = 0 (no 1 bits shifted out!)
        li(10, -8),
        srawi(11, 10, 1),              // r11 = -4, CA = 0
        addze(12, 11),                 // r12 = -4
        // cntlzw, extsb, extsh, slw >= 32 -> 0
        li(13, 0x00F0),
        cntlzw(14, 13),                // 24 leading zeros
        extsb(15, 13),                 // 0xFFFFFFF0 = -16
        li(16, 32),
        slw(17, 13, 16),               // shift by 32 -> 0
        andc(18, 3, 13),               // 0x12345678 & ~0xF0 = 0x12345608
        nor(19, 13, 13),               // ~0xF0 = 0xFFFFFF0F
        blr()
    };
    emitProgram(mem, base, prog);
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000);

    EXPECT_EQ(cpu.gpr[4], 0x34u);
    EXPECT_EQ(cpu.gpr[5], 0x10000008u);
    EXPECT_EQ(cpu.gpr[6], 0xAA78CCDDu);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[8]), -4);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[9]), -3);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[12]), -4);
    EXPECT_EQ(cpu.gpr[14], 24u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[15]), -16);
    EXPECT_EQ(cpu.gpr[17], 0u);
    EXPECT_EQ(cpu.gpr[18], 0x12345608u);
    EXPECT_EQ(cpu.gpr[19], 0xFFFFFF0Fu);
}

TEST(PPCCPUTest, LoadsStoresByteReversedMultipleStringAtomicAndDcbz) {
    Memory mem;
    PPCCPU cpu(mem);
    uint32_t base = 0x050000;
    uint32_t buf  = 0x060000;
    using namespace ppc_asm;

    // Pre-fill 32 bytes at buf+0x80 with 0xFF to test dcbz
    for (uint32_t i = 0; i < 32; ++i) mem.write8(buf + 0x80 + i, 0xFF);

    std::vector<uint32_t> prog = {
        lis(3, static_cast<int16_t>(buf >> 16)), // r3 = 0x060000
        lis(4, 0x1234),
        ori(4, 4, 0x5678),             // r4 = 0x12345678
        li(5, 0),
        // stwbrx stores 0x12345678 little-endian (78 56 34 12), lwbrx reads it back as 0x12345678
        op31(4, 3, 5, 662),            // stwbrx r4, r3, r5
        lwz(6, 0, 3),                  // r6 = 0x78563412 (big-endian read of LE bytes)
        op31(7, 3, 5, 534),            // lwbrx r7, r3, r5 -> 0x12345678
        // stmw / lmw (save/restore r28..r31)
        li(28, 11), li(29, 22), li(30, 33), li(31, 44),
        stmw(28, 16, 3),
        li(28, 0), li(29, 0), li(30, 0), li(31, 0),
        lmw(28, 16, 3),
        // lwarx / stwcx. atomic compare-exchange (success case)
        li(8, 32),
        li(9, 0x777),
        op31(10, 3, 8, 20),            // lwarx r10, r3, r8
        op31(9,  3, 8, 150, true),     // stwcx. r9, r3, r8 -> CR0.EQ = 1, stores 0x777
        mfcr(11),
        // Second stwcx. without lwarx -> must fail (CR0.EQ = 0) and NOT overwrite!
        li(12, 0x999),
        op31(12, 3, 8, 150, true),
        mfcr(13),
        lwz(14, 32, 3),                // should still be 0x777!
        // lswi / stswi (6 bytes from buf+0 -> r20, r21)
        op31(20, 3, 6, 597),           // lswi r20, r3, 6
        // dcbz zeroes 32-byte cache line at buf+0x80
        li(15, 0x84),                  // unaligned inside cache line 0x80..0x9F
        op31(0, 3, 15, 1014),          // dcbz r3, r15
        // mftb reads non-zero instruction counter
        mftb(22, 268),
        blr()
    };
    emitProgram(mem, base, prog);
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000);

    EXPECT_EQ(cpu.gpr[6], 0x78563412u);
    EXPECT_EQ(cpu.gpr[7], 0x12345678u);
    EXPECT_EQ(cpu.gpr[28], 11u);
    EXPECT_EQ(cpu.gpr[29], 22u);
    EXPECT_EQ(cpu.gpr[30], 33u);
    EXPECT_EQ(cpu.gpr[31], 44u);
    EXPECT_NE((cpu.gpr[11] >> 28) & 0x2u, 0u); // First stwcx. succeeded (EQ=1)
    EXPECT_EQ((cpu.gpr[13] >> 28) & 0x2u, 0u); // Second stwcx. failed (EQ=0)
    EXPECT_EQ(cpu.gpr[14], 0x777u);
    EXPECT_EQ(cpu.gpr[20], 0x78563412u);       // First 4 bytes loaded by lswi
    EXPECT_EQ(cpu.gpr[21], 0x00000000u);       // Next 2 bytes (zeros) + cleared low 2 bytes
    for (uint32_t i = 0; i < 32; ++i) EXPECT_EQ(mem.read8(buf + 0x80 + i), 0u);
    EXPECT_GT(cpu.gpr[22], 0u);
}

TEST(PPCCPUTest, FloatingPointIEEE754AndConversions) {
    Memory mem;
    PPCCPU cpu(mem);
    uint32_t base = 0x050000;
    uint32_t data = 0x060000;
    using namespace ppc_asm;

    auto putDbl = [&](uint32_t addr, double d) {
        uint64_t b; std::memcpy(&b, &d, 8);
        mem.write32(addr, static_cast<uint32_t>(b >> 32));
        mem.write32(addr + 4, static_cast<uint32_t>(b));
    };
    auto putFlt = [&](uint32_t addr, float f) {
        uint32_t b; std::memcpy(&b, &f, 4);
        mem.write32(addr, b);
    };

    putDbl(data + 0,  3.5);
    putDbl(data + 8,  2.0);
    putDbl(data + 16, 1.25);
    putFlt(data + 24, -4.5f);

    std::vector<uint32_t> prog = {
        lis(3, static_cast<int16_t>(data >> 16)),
        lfd(1, 0, 3),                  // f1 = 3.5
        lfd(2, 8, 3),                  // f2 = 2.0
        lfd(3, 16, 3),                 // f3 = 1.25
        lfs(4, 24, 3),                 // f4 = -4.5
        fmadd(5, 1, 2, 3),             // f5 = 3.5 * 2.0 + 1.25 = 8.25
        fnmadd(6, 1, 2, 3),            // f6 = -(3.5 * 2.0 + 1.25) = -8.25
        fsqrt(7, 5),                   // f7 = sqrt(8.25)
        fabs_(8, 4),                   // f8 = 4.5
        fsel(9, 4, 1, 2),              // f4 < 0 -> selects f2 (2.0)
        fsel(10, 1, 1, 2),             // f1 >= 0 -> selects f1 (3.5)
        fctiwz(11, 5),                 // int(8.25) = 8 in low 32 bits of f11
        li(4, 32),
        op31(11, 3, 4, 983),           // stfiwx f11, r3, r4 -> stores 8 at data+32
        fcmpu(2, 1, 2),                // CR2: 3.5 > 2.0 -> FG (0x4)
        stfd(5, 40, 3),
        blr()
    };
    emitProgram(mem, base, prog);
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000);

    EXPECT_DOUBLE_EQ(cpu.fpr[5], 8.25);
    EXPECT_DOUBLE_EQ(cpu.fpr[6], -8.25);
    EXPECT_NEAR(cpu.fpr[7], std::sqrt(8.25), 1e-12);
    EXPECT_DOUBLE_EQ(cpu.fpr[8], 4.5);
    EXPECT_DOUBLE_EQ(cpu.fpr[9], 2.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[10], 3.5);
    EXPECT_EQ(mem.read32(data + 32), 8u);
    EXPECT_EQ(cpu.getCRField(2), 0x4u);
    uint64_t storedBits = (uint64_t(mem.read32(data + 40)) << 32) | mem.read32(data + 44);
    double storedVal = 0; std::memcpy(&storedVal, &storedBits, 8);
    EXPECT_DOUBLE_EQ(storedVal, 8.25);
}

TEST(PPCCPUTest, DisassemblerAndTraceRingBuffer) {
    Memory mem;
    PPCCPU cpu(mem);
    cpu.traceEnabled = true;
    uint32_t base = 0x050000;
    using namespace ppc_asm;

    emitProgram(mem, base, {li(3, 42), addi(3, 3, 8), blr()});
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 100);

    EXPECT_EQ(cpu.gpr[3], 50u);
    std::string trace = cpu.formatRecentTrace(4);
    EXPECT_NE(trace.find("li r3, 42"), std::string::npos);
    EXPECT_NE(trace.find("addi r3, r3, 8"), std::string::npos);
    EXPECT_NE(trace.find("blr"), std::string::npos);
}

// =========================================================================
// 2. Apple PEF ('Joy!peff'), 'cfrg', PIData & Relocations Tests
// =========================================================================
TEST(PEFLoaderTest, DecodeAllFivePatternDataOpcodes) {
    std::vector<uint8_t> packed;
    // Op 0 (Zero): 4 zero bytes -> (0<<5)|4
    packed.push_back(0x04);
    // Op 1 (BlockCopy): 3 bytes {0xAA, 0xBB, 0xCC} -> (1<<5)|3
    packed.push_back(0x23);
    packed.push_back(0xAA); packed.push_back(0xBB); packed.push_back(0xCC);
    // Op 2 (RepeatedBlock): blockSize=2, repeatCount=3 (encoded as 2!) -> {0x11, 0x22} x3
    packed.push_back(0x42);
    packed.push_back(0x02);
    packed.push_back(0x11); packed.push_back(0x22);
    // Op 3 (InterleaveRepeatBlockWithBlockCopy): commonSize=1, customSize=2, repeatCount=2
    // common={0xFF}, custom1={0x01,0x02}, custom2={0x03,0x04}
    // -> FF 01 02 FF 03 04 FF (7 bytes)
    packed.push_back(0x61);
    packed.push_back(0x02);
    packed.push_back(0x02);
    packed.push_back(0xFF);
    packed.push_back(0x01); packed.push_back(0x02);
    packed.push_back(0x03); packed.push_back(0x04);
    // Op 4 (InterleaveRepeatBlockWithZero): commonSize=2, customSize=1, repeatCount=2
    // custom1={0x5A}, custom2={0xA5}
    // -> 00 00 5A 00 00 A5 00 00 (8 bytes)
    packed.push_back(0x82);
    packed.push_back(0x01);
    packed.push_back(0x02);
    packed.push_back(0x5A);
    packed.push_back(0xA5);

    std::vector<uint8_t> expected = {
        0, 0, 0, 0,
        0xAA, 0xBB, 0xCC,
        0x11, 0x22, 0x11, 0x22, 0x11, 0x22,
        0xFF, 0x01, 0x02, 0xFF, 0x03, 0x04, 0xFF,
        0, 0, 0x5A, 0, 0, 0xA5, 0, 0
    };

    std::vector<uint8_t> out(expected.size(), 0xEE);
    std::string err;
    ASSERT_TRUE(PEFLoader::decodePatternData(packed.data(), packed.size(), out.data(), out.size(), err)) << err;
    EXPECT_EQ(out, expected);
}

// Helper to synthesize a real Apple PEF ('Joy!peff') binary with Code + Data + Loader + Relocations!
struct SyntheticPEFSpec {
    std::vector<uint32_t> codeInsns;
    std::vector<uint8_t>  dataBytes;   // Raw section 1 (unpacked data)
    uint32_t mainOffsetInData = 0;     // Offset of main TVector {codeOff, tocOff} inside section 1
    struct ImportSpec { std::string lib; std::string sym; uint8_t cls; };
    std::vector<ImportSpec> imports;
    std::vector<uint16_t> dataRelocs;  // 16-bit PEF relocation instructions for section 1
};

std::vector<uint8_t> buildSyntheticPEF(const SyntheticPEFSpec& spec) {
    // 3 sections: [0]=Code, [1]=UnpackedData, [2]=Loader
    std::vector<uint8_t> codeRaw;
    for (uint32_t w : spec.codeInsns) pushBE32(codeRaw, w);

    // Group imports by library (preserving order)
    struct LibGroup { std::string name; uint32_t first; uint32_t count; uint32_t nameOff; };
    std::vector<LibGroup> libs;
    std::vector<uint32_t> symNameOffs;
    std::string strTbl;
    auto addStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s);
        strTbl.push_back('\0');
        return off;
    };

    for (size_t i = 0; i < spec.imports.size(); ++i) {
        if (libs.empty() || libs.back().name != spec.imports[i].lib) {
            libs.push_back({spec.imports[i].lib, static_cast<uint32_t>(i), 1u, addStr(spec.imports[i].lib)});
        } else {
            ++libs.back().count;
        }
        symNameOffs.push_back(addStr(spec.imports[i].sym));
    }

    // Build Loader section
    uint32_t relocHdrCount = spec.dataRelocs.empty() ? 0u : 1u;
    uint32_t relocInstrOff = 56u + static_cast<uint32_t>(libs.size()) * 24u
                             + static_cast<uint32_t>(spec.imports.size()) * 4u
                             + relocHdrCount * 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(spec.dataRelocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushBE32(ldr, 1u);                         // mainSection = 1 (data section)
    pushBE32(ldr, spec.mainOffsetInData);      // mainOffset
    pushBE32(ldr, 0xFFFFFFFFu);                // initSection = -1
    pushBE32(ldr, 0u);
    pushBE32(ldr, 0xFFFFFFFFu);                // termSection = -1
    pushBE32(ldr, 0u);
    pushBE32(ldr, static_cast<uint32_t>(libs.size()));
    pushBE32(ldr, static_cast<uint32_t>(spec.imports.size()));
    pushBE32(ldr, relocHdrCount);
    pushBE32(ldr, relocInstrOff);
    pushBE32(ldr, loaderStrOff);
    pushBE32(ldr, 0u); pushBE32(ldr, 0u); pushBE32(ldr, 0u); // exports

    for (const auto& lg : libs) {
        pushBE32(ldr, lg.nameOff);
        pushBE32(ldr, 0u); pushBE32(ldr, 0u);
        pushBE32(ldr, lg.count);
        pushBE32(ldr, lg.first);
        ldr.push_back(0); ldr.push_back(0); pushBE16(ldr, 0);
    }
    for (size_t i = 0; i < spec.imports.size(); ++i) {
        pushBE32(ldr, (static_cast<uint32_t>(spec.imports[i].cls) << 24) | (symNameOffs[i] & 0x00FFFFFFu));
    }
    if (relocHdrCount) {
        pushBE16(ldr, 1u); // sectionIndex = 1
        pushBE16(ldr, 0u);
        pushBE32(ldr, static_cast<uint32_t>(spec.dataRelocs.size()));
        pushBE32(ldr, 0u); // firstRelocOffset
    }
    for (uint16_t r : spec.dataRelocs) pushBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    // Assemble Container Header (40 B) + 3 Section Headers (84 B) = 124 B -> pad to 128 B
    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(spec.dataBytes.size()) + 15u) & ~15u);

    std::vector<uint8_t> pef;
    pushBE32(pef, PEFLoader::PEF_TAG1);
    pushBE32(pef, PEFLoader::PEF_TAG2);
    pushBE32(pef, PEFLoader::ARCH_PWPC);
    pushBE32(pef, 1u); // formatVersion
    pushBE32(pef, 0u); pushBE32(pef, 0u); pushBE32(pef, 0u); pushBE32(pef, 0u);
    pushBE16(pef, 3u); // sectionCount
    pushBE16(pef, 2u); // instSectionCount
    pushBE32(pef, 0u);

    auto pushSecHdr = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushBE32(pef, 0xFFFFFFFFu); // nameOffset = -1
        pushBE32(pef, 0u);          // defaultAddress
        pushBE32(pef, sz);          // totalSize
        pushBE32(pef, sz);          // unpackedSize
        pushBE32(pef, sz);          // packedSize
        pushBE32(pef, off);         // containerOffset
        pef.push_back(kind);
        pef.push_back(1);           // shareKind
        pef.push_back(4);           // alignment = 16 bytes
        pef.push_back(0);
    };
    pushSecHdr(static_cast<uint32_t>(codeRaw.size()), codeOff, kPEFCodeSection);
    pushSecHdr(static_cast<uint32_t>(spec.dataBytes.size()), dataOff, kPEFUnpackedDataSection);
    pushSecHdr(static_cast<uint32_t>(ldr.size()), ldrOff, kPEFLoaderSection);

    pef.resize(codeOff, 0);
    pef.insert(pef.end(), codeRaw.begin(), codeRaw.end());
    pef.resize(dataOff, 0);
    pef.insert(pef.end(), spec.dataBytes.begin(), spec.dataBytes.end());
    pef.resize(ldrOff, 0);
    pef.insert(pef.end(), ldr.begin(), ldr.end());
    return pef;
}

std::vector<uint8_t> buildCfrgResource(uint32_t pefOffset, uint32_t pefLen, const std::string& name) {
    std::vector<uint8_t> cfrg;
    // 32-byte header: version=1, memberCount=1
    pushBE32(cfrg, 0); pushBE32(cfrg, 0); pushBE32(cfrg, 1);
    pushBE32(cfrg, 0); pushBE32(cfrg, 0); pushBE32(cfrg, 0); pushBE32(cfrg, 0);
    pushBE32(cfrg, 1); // memberCount = 1

    uint16_t memberSize = static_cast<uint16_t>((43u + name.size() + 3u) & ~3u);
    pushBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushBE32(cfrg, 0); // full
    pushBE32(cfrg, 0); pushBE32(cfrg, 0);
    pushBE32(cfrg, 65536); // stack size
    pushBE16(cfrg, 0);
    cfrg.push_back(1); // usage = application
    cfrg.push_back(1); // where = data fork
    pushBE32(cfrg, pefOffset);
    pushBE32(cfrg, pefLen);
    pushBE32(cfrg, 0);
    pushBE16(cfrg, 0); pushBE16(cfrg, 0);
    pushBE16(cfrg, memberSize);
    cfrg.push_back(static_cast<uint8_t>(name.size()));
    cfrg.insert(cfrg.end(), name.begin(), name.end());
    while (cfrg.size() < 32u + memberSize) cfrg.push_back(0);
    return cfrg;
}

TEST(PEFLoaderTest, CfrgParseAndPEFRelocationAndImportExecution) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // Build a real PEF app that imports:
    //   [0] MathLib::sqrt
    //   [1] StdCLib::sprintf
    //   [2] InterfaceLib::Gestalt
    // Data section (TOC = section1 + 0):
    //   +0:  main TVector {codeOff=0, tocOff=0}  (relocated via DSC2 = 0x4600!)
    //   +8:  import[0] TVector ptr (sqrt)        (relocated via SYMR count=3 = 0x4A02!)
    //   +12: import[1] TVector ptr (sprintf)
    //   +16: import[2] TVector ptr (Gestalt)
    //   +20: double 81.0 (8 bytes)
    //   +28: fmt "sysa=%d root=%.1f" (null-terminated)
    //   +64: output string buffer (64 bytes)
    //   +128: Gestalt out word (4 bytes)
    SyntheticPEFSpec spec;
    spec.imports = {
        {"MathLib",      "sqrt",    kPEFTVectorSymbol},
        {"StdCLib",      "sprintf", kPEFTVectorSymbol},
        {"InterfaceLib", "Gestalt", kPEFTVectorSymbol}
    };
    spec.dataBytes.resize(160, 0);
    double val81 = 81.0;
    uint64_t b81; std::memcpy(&b81, &val81, 8);
    for (int i = 0; i < 8; ++i) spec.dataBytes[20 + i] = static_cast<uint8_t>((b81 >> (56 - i * 8)) & 0xFF);
    const char* fmt = "sysa=%d root=%.1f";
    std::memcpy(&spec.dataBytes[28], fmt, std::strlen(fmt) + 1);

    // Relocations on section 1:
    //   0x4600: DSC2 (RelocTVector8, run=1) at +0 (adds sectionC to +0, sectionD to +4, advances +8)
    //   0x4A02: SYMR (RelocImportRun, run=3) at +8,+12,+16
    spec.dataRelocs = {0x4600u, 0x4A02u};

    // Code: prologue -> call Gestalt('sysa', &data[128]) -> call sqrt(81.0) -> call sprintf(&data[64], fmt, sysa, f1) -> return
    spec.codeInsns = {
        mflr(0),
        stw(0, 8, 1),
        stwu(1, -64, 1),
        // Gestalt('sysa', r2 + 128)
        lis(3, 0x7379),                // 'sy'
        ori(3, 3, 0x7361),             // 'sa'
        addi(4, 2, 128),
    };
    emitCallImport(spec.codeInsns, 16); // Gestalt
    // sqrt(81.0)
    spec.codeInsns.push_back(lfd(1, 20, 2));
    emitCallImport(spec.codeInsns, 8);  // sqrt -> f1 = 9.0
    // sprintf(r2 + 64, r2 + 28, *(r2 + 128), f1)
    spec.codeInsns.push_back(addi(3, 2, 64));
    spec.codeInsns.push_back(addi(4, 2, 28));
    spec.codeInsns.push_back(lwz(5, 128, 2));
    emitCallImport(spec.codeInsns, 12); // sprintf -> r3 = length
    spec.codeInsns.push_back(addi(1, 1, 64));
    spec.codeInsns.push_back(lwz(0, 8, 1));
    spec.codeInsns.push_back(mtlr(0));
    spec.codeInsns.push_back(blr());

    std::vector<uint8_t> pef = buildSyntheticPEF(spec);

    // Wrap with 16-byte leading padding + 'cfrg' resource ID 0 to test Fat/cfrg offset loading!
    std::vector<uint8_t> dataFork(16, 0xCC);
    dataFork.insert(dataFork.end(), pef.begin(), pef.end());
    ResourceFork rsrc;
    rsrc.addResource(fourCC("cfrg"), 0, buildCfrgResource(16u, static_cast<uint32_t>(pef.size()), "TestPPCApp"));

    std::string err;
    ASSERT_TRUE(tb.launchApplication("TestPPCApp", dataFork, rsrc, err)) << err;
    tb.tickFrame(100000);

    EXPECT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();
    EXPECT_FALSE(tb.isAppRunning()); // main() returned cleanly!
    uint32_t dataBase = tb.loadedFragment().sections[1].loadedAddr;
    EXPECT_EQ(mem.read32(dataBase + 128u), 2u); // gestaltPowerPC == 2
    EXPECT_EQ(tb.readCString(dataBase + 64u), "sysa=2 root=9.0");
}

TEST(PEFLoaderTest, LoadAndExecuteELF32PowerPC) {
    Memory mem;
    PPCCPU cpu(mem);
    using namespace ppc_asm;

    // Build a minimal big-endian 32-bit PowerPC ELF executable (e_machine = 20 EM_PPC)
    // Entry computes sum(1..100) = 5050 in r3 and returns via blr!
    std::vector<uint32_t> code = {
        li(3, 0),
        li(4, 1),
        li(5, 100),
        mtctr(5),
        // loop:
        add(3, 3, 4),
        addi(4, 4, 1),
        bdnz(-8),
        blr()
    };
    std::vector<uint8_t> codeBytes;
    for (uint32_t w : code) pushBE32(codeBytes, w);

    uint32_t ehdrSize = 52u;
    uint32_t phdrSize = 32u;
    uint32_t codeOff  = 128u;
    uint32_t vaddr    = 0x10000000u; // Non-RAM Linux default address -> tests automatic rebasing!

    std::vector<uint8_t> elf(codeOff, 0);
    elf[0] = 0x7F; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
    elf[4] = 1; // ELFCLASS32
    elf[5] = 2; // ELFDATA2MSB
    elf[6] = 1; // EV_CURRENT
    // e_type = ET_EXEC (2), e_machine = EM_PPC (20), e_version = 1
    elf[17] = 2;
    elf[19] = 20;
    elf[23] = 1;
    // e_entry = vaddr, e_phoff = 52, e_ehsize = 52, e_phentsize = 32, e_phnum = 1
    auto put32At = [&](size_t o, uint32_t v) {
        elf[o] = uint8_t(v >> 24); elf[o+1] = uint8_t(v >> 16);
        elf[o+2] = uint8_t(v >> 8); elf[o+3] = uint8_t(v);
    };
    auto put16At = [&](size_t o, uint16_t v) {
        elf[o] = uint8_t(v >> 8); elf[o+1] = uint8_t(v);
    };
    put32At(24, vaddr);
    put32At(28, ehdrSize);
    put16At(40, static_cast<uint16_t>(ehdrSize));
    put16At(42, static_cast<uint16_t>(phdrSize));
    put16At(44, 1u);

    // Program Header (PT_LOAD = 1) at offset 52
    put32At(52 + 0,  1u);                                    // p_type = PT_LOAD
    put32At(52 + 4,  codeOff);                               // p_offset
    put32At(52 + 8,  vaddr);                                 // p_vaddr
    put32At(52 + 12, vaddr);                                 // p_paddr
    put32At(52 + 16, static_cast<uint32_t>(codeBytes.size())); // p_filesz
    put32At(52 + 20, static_cast<uint32_t>(codeBytes.size())); // p_memsz
    put32At(52 + 24, 5u);                                    // PF_R | PF_X
    put32At(52 + 28, 16u);                                   // p_align
    elf.insert(elf.end(), codeBytes.begin(), codeBytes.end());

    ASSERT_TRUE(PEFLoader::isELF32PPC(elf.data(), elf.size()));
    LoadedFragment frag;
    std::string err;
    ASSERT_TRUE(PEFLoader::loadELF32(elf.data(), elf.size(), mem, frag, err)) << err;
    EXPECT_TRUE(frag.isELF);
    EXPECT_NE(frag.entryCodeAddr, 0u);

    cpu.pc = frag.entryCodeAddr;
    cpu.gpr[1] = frag.stackTop;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 10000u);
    EXPECT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(cpu.gpr[3], 5050u);
}

// =========================================================================
// 3. StdCLib, MathLib, Mixed Mode & End-to-End QuickDraw PPC App Tests
// =========================================================================
TEST(PPCToolboxTest, StdCLibQSortBSearchAndStdioVFS) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // Build PPC comparator: int cmp(const int* a, const int* b) { return *a - *b; }
    uint32_t cmpCode = 0x050000;
    emitProgram(mem, cmpCode, {
        lwz(5, 0, 3),
        lwz(6, 0, 4),
        subf(3, 6, 5), // r3 = *a - *b
        blr()
    });
    uint32_t cmpTvec = 0x050100;
    mem.write32(cmpTvec + 0, cmpCode);
    mem.write32(cmpTvec + 4, 0);

    uint32_t arr = mem.newPtr(64, true);
    int32_t vals[6] = {42, -5, 19, 0, 100, 7};
    for (int i = 0; i < 6; ++i) mem.write32(arr + i * 4, static_cast<uint32_t>(vals[i]));

    // Invoke qsort via registered import stub
    uint32_t qsortTvec = 0, bsearchTvec = 0, fopenTvec = 0, fwriteTvec = 0, fseekTvec = 0, freadTvec = 0, fcloseTvec = 0;
    tb.registerImportStub("StdCLib", "qsort",   nullptr, &qsortTvec);
    tb.registerImportStub("StdCLib", "bsearch", nullptr, &bsearchTvec);
    tb.registerImportStub("StdCLib", "fopen",   nullptr, &fopenTvec);
    tb.registerImportStub("StdCLib", "fwrite",  nullptr, &fwriteTvec);
    tb.registerImportStub("StdCLib", "fseek",   nullptr, &fseekTvec);
    tb.registerImportStub("StdCLib", "fread",   nullptr, &freadTvec);
    tb.registerImportStub("StdCLib", "fclose",  nullptr, &fcloseTvec);

    uint32_t qArgs[4] = {arr, 6, 4, cmpTvec};
    cpu.callTVector(qsortTvec, qArgs, 4);

    int32_t expected[6] = {-5, 0, 7, 19, 42, 100};
    for (int i = 0; i < 6; ++i) {
        EXPECT_EQ(static_cast<int32_t>(mem.read32(arr + i * 4)), expected[i]);
    }

    // bsearch for 19
    uint32_t keyAddr = mem.newPtr(8, true);
    mem.write32(keyAddr, 19u);
    uint32_t bArgs[5] = {keyAddr, arr, 6, 4, cmpTvec};
    uint32_t found = cpu.callTVector(bsearchTvec, bArgs, 5);
    EXPECT_EQ(found, arr + 3u * 4u);

    // VFS-backed fopen / fwrite / fseek / fread / fclose roundtrip
    uint32_t pathAddr = mem.newPtr(32, true);
    uint32_t modeAddr = mem.newPtr(8, true);
    uint32_t msgAddr  = mem.newPtr(32, true);
    uint32_t rdBuf    = mem.newPtr(32, true);
    tb.writeCString(pathAddr, "ppc_prefs.dat");
    tb.writeCString(modeAddr, "w+");
    tb.writeCString(msgAddr,  "PowerPC750!");

    uint32_t openArgs[2] = {pathAddr, modeAddr};
    uint32_t fp = cpu.callTVector(fopenTvec, openArgs, 2);
    ASSERT_NE(fp, 0u);
    uint32_t wrArgs[4] = {msgAddr, 1, 11, fp};
    EXPECT_EQ(cpu.callTVector(fwriteTvec, wrArgs, 4), 11u);
    uint32_t skArgs[3] = {fp, 0, 0}; // SEEK_SET
    EXPECT_EQ(cpu.callTVector(fseekTvec, skArgs, 3), 0u);
    uint32_t rdArgs[4] = {rdBuf, 1, 11, fp};
    EXPECT_EQ(cpu.callTVector(freadTvec, rdArgs, 4), 11u);
    EXPECT_EQ(tb.readCString(rdBuf), "PowerPC750!");
    uint32_t clArgs[1] = {fp};
    EXPECT_EQ(cpu.callTVector(fcloseTvec, clArgs, 1), 0u);
}

TEST(PPCToolboxTest, MathLibAndAppleDecimalFormatting) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);

    auto invokeMath1 = [&](const char* sym, double x) -> double {
        uint32_t tvec = 0;
        tb.registerImportStub("MathLib", sym, nullptr, &tvec);
        cpu.fpr[1] = x;
        cpu.callTVector(tvec, nullptr, 0);
        return cpu.fpr[1];
    };
    auto invokeMath2 = [&](const char* sym, double x, double y) -> double {
        uint32_t tvec = 0;
        tb.registerImportStub("MathLib", sym, nullptr, &tvec);
        cpu.fpr[1] = x;
        cpu.fpr[2] = y;
        cpu.callTVector(tvec, nullptr, 0);
        return cpu.fpr[1];
    };

    EXPECT_NEAR(invokeMath1("sin", 1.5707963267948966), 1.0, 1e-12);
    EXPECT_NEAR(invokeMath1("cos", 0.0), 1.0, 1e-12);
    EXPECT_NEAR(invokeMath1("tan", 0.7853981633974483), 1.0, 1e-12);
    EXPECT_NEAR(invokeMath1("sqrt", 144.0), 12.0, 1e-12);
    EXPECT_NEAR(invokeMath2("pow", 2.0, 10.0), 1024.0, 1e-12);
    EXPECT_NEAR(invokeMath2("atan2", 1.0, 1.0), 0.7853981633974483, 1e-12);
    EXPECT_NEAR(invokeMath1("log10", 1000.0), 3.0, 1e-12);
    EXPECT_NEAR(invokeMath1("floor", 3.9), 3.0, 1e-12);
    EXPECT_NEAR(invokeMath1("ceil", 3.1), 4.0, 1e-12);
    EXPECT_NEAR(invokeMath2("fmod", 10.5, 3.0), 1.5, 1e-12);

    // Apple fp.h num2dec + dec2str (used by Speedometer 4.02!)
    uint32_t num2decTvec = 0, dec2strTvec = 0;
    tb.registerImportStub("MathLib", "num2dec", nullptr, &num2decTvec);
    tb.registerImportStub("MathLib", "dec2str", nullptr, &dec2strTvec);
    uint32_t formPtr = mem.newPtr(8, true);
    uint32_t decPtr  = mem.newPtr(48, true);
    uint32_t strPtr  = mem.newPtr(64, true);
    mem.write8(formPtr, 1u);  // FIXEDDECIMAL
    mem.write16(formPtr + 2u, 3u); // 3 fractional digits

    cpu.fpr[1] = 15.874;
    uint32_t n2dArgs[4] = {formPtr, 0, 0, decPtr}; // r3=form, r4..r5 skipped by f1, r6=decPtr
    cpu.callTVector(num2decTvec, n2dArgs, 4);
    uint32_t d2sArgs[3] = {formPtr, decPtr, strPtr};
    cpu.callTVector(dec2strTvec, d2sArgs, 3);
    EXPECT_EQ(tb.readCString(strPtr), "15.874");
}

TEST(PPCToolboxTest, MixedModeRoutineDescriptorAndModalFilterCallback) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // PPC callback: uint32_t addThree(uint32_t a, uint32_t b, uint32_t c) { return a + b + c; }
    uint32_t cbCode = 0x050200;
    emitProgram(mem, cbCode, {
        add(3, 3, 4),
        add(3, 3, 5),
        blr()
    });
    uint32_t cbTvec = 0x050300;
    mem.write32(cbTvec + 0, cbCode);
    mem.write32(cbTvec + 4, 0);

    uint32_t newRdTvec = 0, callUppTvec = 0, dispRdTvec = 0;
    tb.registerImportStub("InterfaceLib", "NewRoutineDescriptor",     nullptr, &newRdTvec);
    tb.registerImportStub("InterfaceLib", "CallUniversalProc",        nullptr, &callUppTvec);
    tb.registerImportStub("InterfaceLib", "DisposeRoutineDescriptor", nullptr, &dispRdTvec);

    uint32_t nrArgs[3] = {cbTvec, 0x00000FF0u, 1u}; // kPowerPCISA
    uint32_t upp = cpu.callTVector(newRdTvec, nrArgs, 3);
    ASSERT_NE(upp, 0u);
    EXPECT_EQ(mem.read16(upp), 0xAAFEu);

    uint32_t cuArgs[5] = {upp, 0x00000FF0u, 100u, 200u, 33u};
    EXPECT_EQ(cpu.callTVector(callUppTvec, cuArgs, 5), 333u);

    // ModalFilterUPP test: callback writes itemHit=7 into *itemHitPtr (r5) and returns true (1)
    uint32_t filtCode = 0x050400;
    emitProgram(mem, filtCode, {
        li(6, 7),
        sth(6, 0, 5),
        li(3, 1),
        blr()
    });
    uint32_t filtTvec = 0x050500;
    mem.write32(filtTvec, filtCode);
    uint32_t newFiltTvec = 0, modalDlgTvec = 0;
    tb.registerImportStub("InterfaceLib", "NewModalFilterUPP", nullptr, &newFiltTvec);
    tb.registerImportStub("InterfaceLib", "ModalDialog",       nullptr, &modalDlgTvec);

    uint32_t nfArgs[1] = {filtTvec};
    uint32_t filtUpp = cpu.callTVector(newFiltTvec, nfArgs, 1);
    uint32_t hitOut = mem.newPtr(4, true);
    uint32_t mdArgs[2] = {filtUpp, hitOut};
    cpu.callTVector(modalDlgTvec, mdArgs, 2);
    EXPECT_EQ(mem.read16(hitOut), 7u);

    uint32_t drArgs[1] = {upp};
    cpu.callTVector(dispRdTvec, drArgs, 1);
}

TEST(PPCToolboxTest, EndToEndSyntheticPPCMacAppDrawsColorQuickDraw) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // Synthetic PowerPC Mac OS app that creates a 640x480 8-bit Color window,
    // paints a red rectangle + blue oval + draws "Hello PowerPC!", then calls ExitToShell!
    SyntheticPEFSpec spec;
    spec.imports = {
        {"InterfaceLib", "InitGraf",     kPEFTVectorSymbol}, // TOC +8
        {"InterfaceLib", "InitWindows",  kPEFTVectorSymbol}, // TOC +12
        {"InterfaceLib", "NewCWindow",   kPEFTVectorSymbol}, // TOC +16
        {"InterfaceLib", "SetPort",      kPEFTVectorSymbol}, // TOC +20
        {"InterfaceLib", "RGBForeColor", kPEFTVectorSymbol}, // TOC +24
        {"InterfaceLib", "PaintRect",    kPEFTVectorSymbol}, // TOC +28
        {"InterfaceLib", "FrameOval",    kPEFTVectorSymbol}, // TOC +32
        {"InterfaceLib", "MoveTo",       kPEFTVectorSymbol}, // TOC +36
        {"InterfaceLib", "DrawString",   kPEFTVectorSymbol}, // TOC +40
        {"InterfaceLib", "ExitToShell",  kPEFTVectorSymbol}, // TOC +44
        {"InterfaceLib", "qd",           kPEFDataSymbol}     // TOC +48
    };
    spec.dataBytes.resize(256, 0);
    auto put16Data = [&](size_t off, uint16_t v) {
        spec.dataBytes[off] = static_cast<uint8_t>(v >> 8);
        spec.dataBytes[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    // +64: Window bounds {40, 40, 300, 440}
    put16Data(64, 40); put16Data(66, 40); put16Data(68, 300); put16Data(70, 440);
    // +72: Pascal title "\pPPC Demo"
    const char* title = "PPC Demo";
    spec.dataBytes[72] = static_cast<uint8_t>(std::strlen(title));
    std::memcpy(&spec.dataBytes[73], title, std::strlen(title));
    // +96: RGBColor red {0xFFFF, 0x0000, 0x0000}
    put16Data(96, 0xFFFF); put16Data(98, 0x0000); put16Data(100, 0x0000);
    // +104: Draw rect {20, 20, 120, 200}
    put16Data(104, 20); put16Data(106, 20); put16Data(108, 120); put16Data(110, 200);
    // +112: Pascal string "\pHello PowerPC!"
    const char* msg = "Hello PowerPC!";
    spec.dataBytes[112] = static_cast<uint8_t>(std::strlen(msg));
    std::memcpy(&spec.dataBytes[113], msg, std::strlen(msg));

    // Relocations: +0 = DSC2 (main TVector), +8..+48 = SYMR (11 imports: 0x4A0A)
    spec.dataRelocs = {0x4600u, 0x4A0Au};

    spec.codeInsns = {
        mflr(0), stw(0, 8, 1), stwu(1, -64, 1),
        // InitGraf(&qd.thePort) -> lwz r3, 48(r2); addi r3, r3, 202
        lwz(3, 48, 2),
        addi(3, 3, 202),
    };
    emitCallImport(spec.codeInsns, 8);  // InitGraf
    emitCallImport(spec.codeInsns, 12); // InitWindows
    // NewCWindow(0, &bounds, title, true, 0, -1, true, 0)
    spec.codeInsns.push_back(li(3, 0));
    spec.codeInsns.push_back(addi(4, 2, 64));
    spec.codeInsns.push_back(addi(5, 2, 72));
    spec.codeInsns.push_back(li(6, 1));
    spec.codeInsns.push_back(li(7, 0));
    spec.codeInsns.push_back(li(8, -1));
    spec.codeInsns.push_back(li(9, 1));
    spec.codeInsns.push_back(li(10, 0));
    emitCallImport(spec.codeInsns, 16); // NewCWindow -> r3 = winPtr
    emitCallImport(spec.codeInsns, 20); // SetPort(winPtr)
    spec.codeInsns.push_back(addi(3, 2, 96));
    emitCallImport(spec.codeInsns, 24); // RGBForeColor(&red)
    spec.codeInsns.push_back(addi(3, 2, 104));
    emitCallImport(spec.codeInsns, 28); // PaintRect(&rect)
    spec.codeInsns.push_back(addi(3, 2, 104));
    emitCallImport(spec.codeInsns, 32); // FrameOval(&rect)
    spec.codeInsns.push_back(li(3, 30));
    spec.codeInsns.push_back(li(4, 160));
    emitCallImport(spec.codeInsns, 36); // MoveTo(30, 160)
    spec.codeInsns.push_back(addi(3, 2, 112));
    emitCallImport(spec.codeInsns, 40); // DrawString("Hello PowerPC!")
    emitCallImport(spec.codeInsns, 44); // ExitToShell()
    spec.codeInsns.push_back(blr());

    std::vector<uint8_t> pef = buildSyntheticPEF(spec);
    ResourceFork rsrc;
    rsrc.addResource(fourCC("cfrg"), 0, buildCfrgResource(0u, static_cast<uint32_t>(pef.size()), "PPCDemo"));

    bool exitCalled = false;
    tb.onExitToShell = [&]() { exitCalled = true; };

    std::string err;
    ASSERT_TRUE(tb.launchApplication("PPCDemo", pef, rsrc, err)) << err;
    tb.tickFrame(100000);

    EXPECT_TRUE(exitCalled);
    EXPECT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();

    // Verify red pixels inside window rect (global x=60..240, y=60..160) in 8-bit COLOR_VRAM!
    // In standard Mac System CLUT, pure red (0xFF,0,0) is index 215 (0xEE,0,0) or 35 (0xFF,0,0)!
    uint8_t px = mem.vram()[100 * 640 + 100];
    uint32_t rgba = mem.clutRGBA()[px];
    uint8_t r = rgba & 0xFFu;
    uint8_t g = (rgba >> 8) & 0xFFu;
    uint8_t b = (rgba >> 16) & 0xFFu;
    EXPECT_GT(r, 200u);
    EXPECT_LT(g, 32u);
    EXPECT_LT(b, 32u);
}

TEST(PPCToolboxTest, SoundManagerDoubleBufferStreamingAndVolumeCommands) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    MacAudio audio;
    PPCToolbox tb(mem, cpu, qd);
    tb.setAudio(&audio);
    using namespace ppc_asm;

    uint32_t sndNewTvec = 0, sndDbTvec = 0, sndCmdTvec = 0, sndStatTvec = 0, sndDispTvec = 0, newRdTvec = 0;
    tb.registerImportStub("InterfaceLib", "SndNewChannel", nullptr, &sndNewTvec);
    tb.registerImportStub("InterfaceLib", "SndPlayDoubleBuffer", nullptr, &sndDbTvec);
    tb.registerImportStub("InterfaceLib", "SndDoCommand", nullptr, &sndCmdTvec);
    tb.registerImportStub("InterfaceLib", "SndChannelStatus", nullptr, &sndStatTvec);
    tb.registerImportStub("InterfaceLib", "SndDisposeChannel", nullptr, &sndDispTvec);
    tb.registerImportStub("InterfaceLib", "NewRoutineDescriptor", nullptr, &newRdTvec);

    // Emit a PPC doubleBack callback: void doubleBack(SndChannelPtr chan, SndDoubleBufferPtr db)
    // Increments call counter at r2+0, fills db+16 with 512 bytes alternating 0x20 / 0xE0 (square wave),
    // sets dbNumFrames=512, sets dbFlags = (count >= 4) ? (dbBufferReady | dbLastBuffer) : dbBufferReady.
    uint32_t cbCode = mem.newPtr(256, true);
    uint32_t cbData = mem.newPtr(64, true); // +0 = call count
    uint32_t cbTvec = mem.newPtr(16, true);
    mem.write32(cbTvec + 0, cbCode);
    mem.write32(cbTvec + 4, cbData);

    std::vector<uint32_t> cb = {
        lwz(5, 0, 2),          // r5 = callCount
        addi(5, 5, 1),
        stw(5, 0, 2),          // ++callCount
        li(6, 512),
        stw(6, 0, 4),          // db->dbNumFrames = 512
        addi(7, 4, 15),        // r7 = &db->dbSoundData[-1]
        mtctr(6),              // 512 samples
        li(8, 0),              // sample idx
        // loop (+32):
        andi_(9, 8, 16),       // toggle every 16 samples (~689 Hz at 22050 Hz)
        li(10, 0x20),
        cmpwi(0, 9, 0),
        beq(8),                // skip next insn if (idx & 16) == 0
        li(10, 0xE0),
        stbu(10, 1, 7),
        addi(8, 8, 1),
        bdnz(-28),             // loop back to andi_
        // Set flags: ready (1) or ready|last (5) when count >= 4
        li(11, 1),
        cmpwi(0, 5, 4),
        blt(8),
        li(11, 5),
        stw(11, 4, 4),         // db->dbFlags = r11
        blr()
    };
    emitProgram(mem, cbCode, cb);

    // Wrap callback in a PPC RoutineDescriptor UPP
    uint32_t rdArgs[3] = {cbTvec, 0u, 1u};
    uint32_t cbUpp = cpu.callTVector(newRdTvec, rdArgs, 3);
    ASSERT_NE(cbUpp, 0u);

    // Allocate SndChannelPtr slot + two SndDoubleBuffers (pre-filled with ready PCM) + header
    uint32_t chanOutPtr = mem.newPtr(16, true);
    uint32_t newChArgs[4] = {chanOutPtr, 5u, 0u, 0u};
    EXPECT_EQ(cpu.callTVector(sndNewTvec, newChArgs, 4), 0u);
    uint32_t chanPtr = mem.read32(chanOutPtr);
    ASSERT_NE(chanPtr, 0u);

    uint32_t db0 = mem.newPtr(16 + 512, true);
    uint32_t db1 = mem.newPtr(16 + 512, true);
    for (uint32_t db : {db0, db1}) {
        mem.write32(db + 0, 512u); // dbNumFrames
        mem.write32(db + 4, 1u);   // dbBufferReady
        for (uint32_t i = 0; i < 512u; ++i) {
            mem.write8(db + 16u + i, (i & 16u) ? 0xE0u : 0x20u);
        }
    }

    uint32_t hdr = mem.newPtr(32, true);
    mem.write16(hdr + 0, 1u);               // mono
    mem.write16(hdr + 2, 8u);               // 8-bit unsigned
    mem.write32(hdr + 8, 22050u << 16);     // 22050 Hz Fixed 16.16
    mem.write32(hdr + 12, db0);
    mem.write32(hdr + 16, db1);
    mem.write32(hdr + 20, cbUpp);

    // Adjust volume via SndDoCommand(volumeCmd = 46, 0x01000100)
    uint32_t volCmd = mem.newPtr(16, true);
    mem.write16(volCmd + 0, 46u);
    mem.write32(volCmd + 4, 0x01000100u);
    uint32_t cmdArgs[3] = {chanPtr, volCmd, 0u};
    EXPECT_EQ(cpu.callTVector(sndCmdTvec, cmdArgs, 3), 0u);

    // Start double-buffer streaming!
    uint32_t dbArgs[2] = {chanPtr, hdr};
    EXPECT_EQ(cpu.callTVector(sndDbTvec, dbArgs, 2), 0u);

    // SndChannelStatus should report busy == 1 while streaming
    uint32_t statPtr = mem.newPtr(32, true);
    uint32_t statArgs[3] = {chanPtr, 24u, statPtr};
    EXPECT_EQ(cpu.callTVector(sndStatTvec, statArgs, 3), 0u);
    EXPECT_EQ(mem.read8(statPtr + 12u), 1u); // SCStatus.scChannelBusy

    // Render 2048 stereo/mono 44.1 kHz samples and verify strong non-zero RMS waveform!
    std::vector<float> rendered(2048, 0.0f);
    audio.renderSamples(rendered.data(), static_cast<int>(rendered.size()));
    double sumSq = 0.0;
    for (float s : rendered) sumSq += static_cast<double>(s) * s;
    double rms = std::sqrt(sumSq / static_cast<double>(rendered.size()));
    EXPECT_GT(rms, 0.10);
    EXPECT_GE(mem.read32(cbData), 2u); // PPC doubleBack callback actively refilled buffers!

    // Cleanly dispose channel -> stops streaming
    uint32_t dispArgs[2] = {chanPtr, 1u};
    EXPECT_EQ(cpu.callTVector(sndDispTvec, dispArgs, 2), 0u);
    EXPECT_EQ(audio.queuedStreamFrames(-1), 0u);

    // Verify authentic Apple MACE 3:1 (Exp1to3) and 6:1 (Exp1to6) via PPCToolbox!
    uint32_t exp3Tvec = 0, exp6Tvec = 0;
    tb.registerImportStub("InterfaceLib", "Exp1to3", nullptr, &exp3Tvec);
    tb.registerImportStub("InterfaceLib", "Exp1to6", nullptr, &exp6Tvec);
    uint32_t maceIn  = mem.newPtr(64, true);
    uint32_t maceOut = mem.newPtr(256, true);
    uint32_t maceSt  = mem.newPtr(128, true);
    for (uint32_t i = 0; i < 16u; ++i) mem.write8(maceIn + i, static_cast<uint8_t>((i * 53u + 0x5Au) & 0xFFu));

    uint32_t e3Args[7] = {maceIn, maceOut, 8u, 0u, maceSt, 1u, 1u};
    cpu.callTVector(exp3Tvec, e3Args, 7);
    uint8_t mn3 = 255, mx3 = 0;
    for (uint32_t i = 0; i < 48u; ++i) {
        uint8_t v = mem.read8(maceOut + i);
        mn3 = std::min(mn3, v); mx3 = std::max(mx3, v);
    }
    EXPECT_GT(mx3 - mn3, 10); // Real non-silent decoded MACE 3:1 waveform!

    uint32_t e6Args[7] = {maceIn, maceOut, 8u, 0u, maceSt, 1u, 1u};
    cpu.callTVector(exp6Tvec, e6Args, 7);
    uint8_t mn6 = 255, mx6 = 0;
    for (uint32_t i = 0; i < 48u; ++i) {
        uint8_t v = mem.read8(maceOut + i);
        mn6 = std::min(mn6, v); mx6 = std::max(mx6, v);
    }
    EXPECT_GT(mx6 - mn6, 10); // Real non-silent decoded MACE 6:1 waveform!
}

TEST(PPCToolboxTest, MixedModePPCto68kBridgeVBLQueueAndExtendedTimeManager) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    uint32_t newRdTvec = 0, newFatTvec = 0, callUppTvec = 0;
    uint32_t vInstTvec = 0, vRemTvec = 0, insTmTvec = 0, primeTmTvec = 0, rmvTmTvec = 0;
    tb.registerImportStub("InterfaceLib", "NewRoutineDescriptor", nullptr, &newRdTvec);
    tb.registerImportStub("InterfaceLib", "NewFatRoutineDescriptor", nullptr, &newFatTvec);
    tb.registerImportStub("InterfaceLib", "CallUniversalProc", nullptr, &callUppTvec);
    tb.registerImportStub("InterfaceLib", "VInstall", nullptr, &vInstTvec);
    tb.registerImportStub("InterfaceLib", "VRemove", nullptr, &vRemTvec);
    tb.registerImportStub("InterfaceLib", "InsTime", nullptr, &insTmTvec);
    tb.registerImportStub("InterfaceLib", "PrimeTime", nullptr, &primeTmTvec);
    tb.registerImportStub("InterfaceLib", "RmvTime", nullptr, &rmvTmTvec);

    // 1. Mixed Mode PPC -> 68k bridge (both ISA==0 RoutineDescriptor AND raw 68k ProcPtr!)
    uint32_t lastProc68k = 0, lastProcInfo = 0, lastA0 = 0, lastA1 = 0;
    int bridgeCalls = 0;
    tb.setM68kCallBridge([&](uint32_t proc68k, uint32_t procInfo, const uint32_t* args, int nargs) -> uint32_t {
        ++bridgeCalls;
        lastProc68k = proc68k;
        lastProcInfo = procInfo;
        lastA0 = (nargs > 0) ? args[0] : 0u;
        lastA1 = (nargs > 1) ? args[1] : 0u;
        return lastA0 + lastA1 + 1000u;
    });

    uint32_t fake68kCode = mem.newPtr(32, true);
    uint32_t rd68Args[3] = {fake68kCode, 0x000003F1u, 0u}; // ISA = 0 (kM68kISA)
    uint32_t upp68k = cpu.callTVector(newRdTvec, rd68Args, 3);
    ASSERT_NE(upp68k, 0u);
    EXPECT_EQ(tb.resolveUPPToTVector(upp68k), 0u); // Must NOT execute as PPC!

    uint32_t call1Args[4] = {upp68k, 0x000003F1u, 0x2Bu, 0x7Fu};
    EXPECT_EQ(cpu.callTVector(callUppTvec, call1Args, 4), 0x2Bu + 0x7Fu + 1000u);
    EXPECT_EQ(bridgeCalls, 1);
    EXPECT_EQ(lastProc68k, fake68kCode);
    EXPECT_EQ(lastProcInfo, 0x000003F1u);

    // Raw 68k ProcPtr directly in RAM also routes to m68kCallBridge!
    uint32_t call2Args[4] = {fake68kCode, 0x000000F1u, 17u, 25u};
    EXPECT_EQ(cpu.callTVector(callUppTvec, call2Args, 4), 1042u);
    EXPECT_EQ(bridgeCalls, 2);

    // Fat RoutineDescriptor prefers PPC TVector when present (and supports reverse invokePPCRoutineDescriptor!)
    uint32_t ppcCbCode = mem.newPtr(64, true);
    uint32_t ppcCbData = mem.newPtr(64, true);
    uint32_t ppcCbTvec = mem.newPtr(16, true);
    mem.write32(ppcCbTvec + 0, ppcCbCode);
    mem.write32(ppcCbTvec + 4, ppcCbData);
    emitProgram(mem, ppcCbCode, {
        // VBL/Fat callback: increment counter at r2+0, reset task->vblCount (+10) to 1 if r3 != 0, return r3+7
        lwz(5, 0, 2),
        addi(5, 5, 1),
        stw(5, 0, 2),
        cmpwi(0, 3, 0),
        beq(12),
        li(6, 1),
        sth(6, 10, 3),
        addi(3, 3, 7),
        blr()
    });
    uint32_t fatArgs[4] = {fake68kCode, ppcCbTvec, 0x000000F1u, 1u};
    uint32_t fatUpp = cpu.callTVector(newFatTvec, fatArgs, 4);
    ASSERT_NE(fatUpp, 0u);
    uint32_t revOut = 0;
    uint32_t revArg = 0;
    EXPECT_TRUE(tb.invokePPCRoutineDescriptor(fatUpp, &revArg, 1u, revOut));
    EXPECT_EQ(revOut, 7u);
    EXPECT_EQ(mem.read32(ppcCbData), 1u);

    // 2. VInstall / VRemove 60 Hz VBL task queue!
    // Create a minimal running PPC app context so tickFrame() ticks VBLs
    uint32_t vblTask = mem.newPtr(32, true);
    mem.write32(vblTask + 6, fatUpp);
    mem.write16(vblTask + 10, 1u); // fire every tick
    uint32_t vInstArgs[1] = {vblTask};
    EXPECT_EQ(cpu.callTVector(vInstTvec, vInstArgs, 1), 0u);

    // Extended Time Manager (negative count = microseconds)
    uint32_t tmElem = mem.newPtr(32, true);
    uint32_t tm1[1] = {tmElem};
    uint32_t tm2[2] = {tmElem, static_cast<uint32_t>(-1000000)}; // -1,000,000 us
    cpu.callTVector(insTmTvec, tm1, 1);
    cpu.callTVector(primeTmTvec, tm2, 2);
    EXPECT_NE(mem.read16(tmElem + 4) & 0x8000u, 0u);
    cpu.callTVector(rmvTmTvec, tm1, 1);
    EXPECT_EQ(mem.read16(tmElem + 4) & 0x8000u, 0u);
    int32_t remUs = static_cast<int32_t>(mem.read32(tmElem + 10));
    EXPECT_GT(remUs, -1000000); // Counted up toward 0 by >= 1 us!
    EXPECT_LE(remUs, 0);

    // Clean VRemove
    EXPECT_EQ(cpu.callTVector(vRemTvec, vInstArgs, 1), 0u);

    // 3. setKeyMapBit directly updates lm::KeyMap without queuing spurious events (and protects KeyMap[0] from TEXTINPUT)
    tb.setKeyMapBit(0x7Eu, true);  // Up arrow
    tb.setKeyMapBit(0x31u, true);  // Space
    EXPECT_NE(mem.read8(lm::KeyMap + (0x7Eu >> 3)) & (1u << (0x7Eu & 7u)), 0u);
    EXPECT_NE(mem.read8(lm::KeyMap + (0x31u >> 3)) & (1u << (0x31u & 7u)), 0u);
    tb.postKeyDown('z', 0u, 0u); // SDL_TEXTINPUT passes macKeyCode=0 for 'z' -> must NOT set KeyMap[0] ('A')!
    EXPECT_EQ(mem.read8(lm::KeyMap + 0u) & 1u, 0u);
    tb.setKeyMapBit(0x7Eu, false);
    tb.setKeyMapBit(0x31u, false);
    EXPECT_EQ(mem.read8(lm::KeyMap + (0x7Eu >> 3)) & (1u << (0x7Eu & 7u)), 0u);
}

TEST(PPCCPUTest, Wolf3DHotFastPathOpsCarryMulExtAndHalfIndexed) {
    Memory mem;
    PPCCPU cpu(mem);
    using namespace ppc_asm;
    uint32_t base = 0x050000;
    uint32_t data = 0x060000;
    mem.write16(data + 4, 0xFF80u); // -128 signed halfword

    // Exercise addc/adde (64-bit add: 0x00000001_FFFF0000 + 0x00000002_00020000 = 0x00000004_00010000),
    // extsh, extsb, srawi, mullw, mulhw, lhax, lhzx, sthx
    std::vector<uint32_t> code = {
        lis(3, static_cast<int16_t>(0xFFFF)),             // r3 = 0xFFFF0000
        lis(4, 2),                                        // r4 = 0x00020000
        li(5, 1),                                         // r5 = hi1 = 1
        li(6, 2),                                         // r6 = hi2 = 2
        op31(7, 3, 4, 10),                                // addc r7, r3, r4 -> 0x00010000, CA=1
        op31(8, 5, 6, 138),                               // adde r8, r5, r6 -> 4, CA=0
        li(9, 4),                                         // idx = 4
        lis(10, static_cast<int16_t>(data >> 16)),        // base = data
        op31(11, 10, 9, 343),                             // lhax r11, r10, r9 -> -128 (0xFFFFFF80)
        op31(12, 10, 9, 279),                             // lhzx r12, r10, r9 -> 0x0000FF80
        op31(12, 13, 0, 922),                             // extsh r13, r12 -> 0xFFFFFF80
        op31(11, 14, 2, 824),                             // srawi r14, r11, 2 -> -32 (0xFFFFFFE0)
        li(15, 7),
        op31(16, 14, 15, 235),                            // mullw r16, r14, r15 -> -224
        li(17, 6),
        op31(16, 10, 17, 407),                            // sthx r16, r10, r17 -> mem[data+6] = -224
        blr()
    };
    emitProgram(mem, base, code);
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000);

    EXPECT_EQ(cpu.gpr[7], 0x00010000u);
    EXPECT_EQ(cpu.gpr[8], 4u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[11]), -128);
    EXPECT_EQ(cpu.gpr[12], 0xFF80u);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[13]), -128);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[14]), -32);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[16]), -224);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(data + 6)), -224);
}

TEST(PPCToolboxTest, GrowWindowFindWindowSizeWindowAndDrawGrowIcon) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // -------------------------------------------------------------------------
    // Part A: FindWindow(inGrow) discrimination across window procIDs & z-order
    // -------------------------------------------------------------------------
    {
        uint32_t newCWinTvec = 0, findWinTvec = 0, growWinTvec = 0, sizeWinTvec = 0, wneTvec = 0;
        tb.registerImportStub("InterfaceLib", "NewCWindow",    nullptr, &newCWinTvec);
        tb.registerImportStub("InterfaceLib", "FindWindow",    nullptr, &findWinTvec);
        tb.registerImportStub("InterfaceLib", "GrowWindow",    nullptr, &growWinTvec);
        tb.registerImportStub("InterfaceLib", "SizeWindow",    nullptr, &sizeWinTvec);
        tb.registerImportStub("InterfaceLib", "WaitNextEvent", nullptr, &wneTvec);

        uint32_t boundsAddr = mem.newPtr(16, true);
        uint32_t titleAddr  = mem.newPtr(32, true);
        uint32_t winOutAddr = mem.newPtr(8, true);
        uint32_t bBoxAddr   = mem.newPtr(16, true);
        uint32_t evtAddr    = mem.newPtr(32, true);
        mem.writePString(titleAddr, "Win");

        auto makeWin = [&](MacRect r, int16_t procID) -> uint32_t {
            mem.writeRect(boundsAddr, r);
            uint32_t a[8] = {0u, boundsAddr, titleAddr, 1u,
                             static_cast<uint32_t>(static_cast<uint16_t>(procID)),
                             0xFFFFFFFFu, 1u, 0u};
            return cpu.callTVector(newCWinTvec, a, 8);
        };
        auto findAt = [&](int16_t h, int16_t v, uint32_t& outW) -> int16_t {
            uint32_t pt = (static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16) |
                           static_cast<uint32_t>(static_cast<uint16_t>(h));
            uint32_t a[2] = {pt, winOutAddr};
            int16_t part = static_cast<int16_t>(cpu.callTVector(findWinTvec, a, 2) & 0xFFFFu);
            outW = mem.read32(winOutAddr);
            return part;
        };

        // 1. noGrowDocProc (procID=4) must NEVER return inGrow (5)
        uint32_t noGrowWin = makeWin({40, 40, 200, 240}, 4);
        ASSERT_NE(noGrowWin, 0u);
        uint32_t hit = 0;
        EXPECT_EQ(findAt(232, 192, hit), 3); // inContent, NOT inGrow
        EXPECT_EQ(hit, noGrowWin);

        // 2. Dialog dBoxProc (procID=1) must NEVER return inGrow (5) or inDrag (4)
        uint32_t dlgWin = makeWin({60, 60, 220, 260}, 1);
        ASSERT_NE(dlgWin, 0u);
        EXPECT_EQ(findAt(252, 212, hit), 3); // inContent
        EXPECT_EQ(hit, dlgWin);

        // 3. Growable documentProc (procID=0) returns inGrow (5) inside bottom-right 16x16 box
        uint32_t docWin = makeWin({40, 40, 240, 320}, 0);
        ASSERT_NE(docWin, 0u);
        EXPECT_EQ(findAt(312, 232, hit), 5); // inGrow!
        EXPECT_EQ(hit, docWin);
        EXPECT_EQ(findAt(304, 224, hit), 5); // top-left pixel of 16x16 grow box
        EXPECT_EQ(findAt(303, 232, hit), 3); // 1px left of grow box -> inContent
        EXPECT_EQ(findAt(312, 223, hit), 3); // 1px above grow box -> inContent

        // 4. Growable zoomDocProc (procID=8) in front returns inGrow (5); background docWin returns inContent (3)
        uint32_t zoomWin = makeWin({50, 340, 250, 560}, 8);
        ASSERT_NE(zoomWin, 0u);
        EXPECT_EQ(findAt(552, 242, hit), 5); // zoomWin is front -> inGrow
        EXPECT_EQ(hit, zoomWin);
        EXPECT_EQ(findAt(312, 232, hit), 3); // docWin is inactive behind zoomWin -> inContent
        EXPECT_EQ(hit, docWin);

        // 5. Synchronous GrowWindow bBox clamping & unchanged-size == 0 checks
        // zoomWin is 220x200 at (left=340, top=50); bBox = {minH=80, minW=100, maxH=260, maxW=280}
        mem.writeRect(bBoxAddr, {80, 100, 260, 280});
        uint32_t startPt = (static_cast<uint32_t>(242u) << 16) | 552u;

        // Unchanged position -> returns 0
        tb.postMouseUp(552, 242);
        uint32_t gArgs[3] = {zoomWin, startPt, bBoxAddr};
        EXPECT_EQ(cpu.callTVector(growWinTvec, gArgs, 3), 0u);

        // Drag far beyond maxW/maxH -> clamped to bBox max (280x260)
        tb.postMouseUp(900, 900);
        uint32_t maxRes = cpu.callTVector(growWinTvec, gArgs, 3);
        EXPECT_EQ(maxRes & 0xFFFFu, 280u);
        EXPECT_EQ((maxRes >> 16) & 0xFFFFu, 260u);

        // Drag far below minW/minH -> clamped to bBox min (100x80)
        tb.postMouseUp(100, 100);
        uint32_t minRes = cpu.callTVector(growWinTvec, gArgs, 3);
        EXPECT_EQ(minRes & 0xFFFFu, 100u);
        EXPECT_EQ((minRes >> 16) & 0xFFFFu, 80u);

        // SizeWindow with fUpdate=false does NOT queue an updateEvt after initial updates are drained
        uint32_t wneArgs[4] = {0xFFFFu, evtAddr, 0u, 0u};
        for (int i = 0; i < 8; ++i) cpu.callTVector(wneTvec, wneArgs, 4); // drain initial updateEvts
        uint32_t swNoUpd[4] = {zoomWin, 250u, 210u, 0u};
        cpu.callTVector(sizeWinTvec, swNoUpd, 4);
        EXPECT_EQ(cpu.callTVector(wneTvec, wneArgs, 4), 0u);
        EXPECT_EQ(mem.readRect(zoomWin + 16u).width(), 250);
        EXPECT_EQ(mem.readRect(zoomWin + 16u).height(), 210);
    }

    // -------------------------------------------------------------------------
    // Part B: End-to-End Interactive Cooperative Multi-Frame GrowWindow Drag,
    //         XOR Preview Outline & Clean Restoration, SizeWindow Regions,
    //         updateEvt Delivery, and DrawGrowIcon Pixel Rendering!
    // -------------------------------------------------------------------------
    tb.reset();
    mem.resetAppHeap();
    cpu.reset();
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);

    // Data section layout (relative to TOC r2):
    //   +0:   main TVector {codeOff=0, tocOff=0}
    //   +8..+64: 15 imports (TOC offsets +8, +12, ..., +64)
    //   +80:  window bounds {40, 40, 240, 320} (280x200)
    //   +88:  Pascal title "\pGrowApp"
    //   +104: bBox {80, 100, 360, 460} (minH=80, minW=100, maxH=360, maxW=460)
    //   +112: EventRecord (16 bytes: +112 what, +114 msg, +118 when, +122 where, +126 mods)
    //   +132: whichWin (4 bytes)
    //   +136: savedWinPtr (4 bytes)
    //   +140: lastGrowRes (4 bytes)
    //   +144: updateCount (4 bytes)
    //   +148: lastFindPart (4 bytes)
    SyntheticPEFSpec spec;
    spec.imports = {
        {"InterfaceLib", "InitGraf",      kPEFTVectorSymbol}, // +8
        {"InterfaceLib", "InitWindows",   kPEFTVectorSymbol}, // +12
        {"InterfaceLib", "NewCWindow",    kPEFTVectorSymbol}, // +16
        {"InterfaceLib", "SetPort",       kPEFTVectorSymbol}, // +20
        {"InterfaceLib", "WaitNextEvent", kPEFTVectorSymbol}, // +24
        {"InterfaceLib", "FindWindow",    kPEFTVectorSymbol}, // +28
        {"InterfaceLib", "GrowWindow",    kPEFTVectorSymbol}, // +32
        {"InterfaceLib", "SizeWindow",    kPEFTVectorSymbol}, // +36
        {"InterfaceLib", "BeginUpdate",   kPEFTVectorSymbol}, // +40
        {"InterfaceLib", "EraseRect",     kPEFTVectorSymbol}, // +44
        {"InterfaceLib", "DrawGrowIcon",  kPEFTVectorSymbol}, // +48
        {"InterfaceLib", "EndUpdate",     kPEFTVectorSymbol}, // +52
        {"InterfaceLib", "qd",            kPEFDataSymbol}     // +56
    };
    spec.dataBytes.resize(256, 0);
    auto put16Data = [&](size_t off, uint16_t v) {
        spec.dataBytes[off]     = static_cast<uint8_t>(v >> 8);
        spec.dataBytes[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    // +80: bounds {40, 40, 240, 320}
    put16Data(80, 40); put16Data(82, 40); put16Data(84, 240); put16Data(86, 320);
    // +88: "\pGrowApp"
    const char* title = "GrowApp";
    spec.dataBytes[88] = static_cast<uint8_t>(std::strlen(title));
    std::memcpy(&spec.dataBytes[89], title, std::strlen(title));
    // +104: bBox {80, 100, 360, 460}
    put16Data(104, 80); put16Data(106, 100); put16Data(108, 360); put16Data(110, 460);

    spec.dataRelocs = {0x4600u, 0x4A0Cu}; // +0 DSC2, +8..+56 SYMR count=13 (0x4A00 | 12)

    // Assemble PPC event loop with branch patching
    std::vector<uint32_t> code = {
        mflr(0), stw(0, 8, 1), stwu(1, -64, 1),
        // InitGraf(&qd.thePort)
        lwz(3, 56, 2), addi(3, 3, 202),
    };
    emitCallImport(code, 8);  // InitGraf
    emitCallImport(code, 12); // InitWindows
    // win = NewCWindow(0, r2+80, r2+88, true, 0, -1, true, 0)
    code.push_back(li(3, 0));
    code.push_back(addi(4, 2, 80));
    code.push_back(addi(5, 2, 88));
    code.push_back(li(6, 1));
    code.push_back(li(7, 0));
    code.push_back(li(8, -1));
    code.push_back(li(9, 1));
    code.push_back(li(10, 0));
    emitCallImport(code, 16); // NewCWindow -> r3 = winPtr
    code.push_back(stw(3, 136, 2)); // savedWinPtr = r3
    emitCallImport(code, 20); // SetPort(winPtr)

    // eventLoop:
    size_t loopIdx = code.size();
    code.push_back(li(3, -1));          // everyEvent (0xFFFF)
    code.push_back(addi(4, 2, 112));    // &evt
    code.push_back(li(5, 10));          // sleep = 10
    code.push_back(li(6, 0));           // mouseRgn = NULL
    emitCallImport(code, 24);           // WaitNextEvent -> r3 = bool
    code.push_back(cmpwi(0, 3, 0));
    size_t brLoopIfNull = code.size();
    code.push_back(nop());              // beq eventLoop

    // r20 = evt.what (uint16 at r2+112)
    code.push_back(lhz(20, 112, 2));
    // Check mouseDown (1)
    code.push_back(cmpwi(0, 20, 1));
    size_t brCheckUpdate = code.size();
    code.push_back(nop());              // bne checkUpdate

    // mouseDown: part = FindWindow(evt.where, &whichWin)
    code.push_back(lwz(3, 122, 2));
    code.push_back(addi(4, 2, 132));
    emitCallImport(code, 28);           // FindWindow
    code.push_back(stw(3, 148, 2));     // lastFindPart = part
    code.push_back(cmpwi(0, 3, 5));     // inGrow (5)?
    size_t brLoopAfterFind = code.size();
    code.push_back(nop());              // bne eventLoop

    // inGrow: growRes = GrowWindow(whichWin, evt.where, &bBox)
    code.push_back(lwz(3, 132, 2));
    code.push_back(lwz(4, 122, 2));
    code.push_back(addi(5, 2, 104));
    emitCallImport(code, 32);           // GrowWindow -> r3 = (newH<<16)|newW
    code.push_back(stw(3, 140, 2));     // lastGrowRes = r3
    code.push_back(cmpwi(0, 3, 0));
    size_t brLoopIfZeroGrow = code.size();
    code.push_back(nop());              // beq eventLoop

    // SizeWindow(whichWin, r3 & 0xFFFF, r3 >> 16, true)
    code.push_back(mr(21, 3));
    code.push_back(lwz(3, 132, 2));
    code.push_back(andi_(4, 21, 0xFFFFu));
    code.push_back(rlwinm(5, 21, 16, 16, 31));
    code.push_back(li(6, 1));           // fUpdate = true
    emitCallImport(code, 36);           // SizeWindow
    size_t brBackFromGrow = code.size();
    code.push_back(nop());              // b eventLoop

    // checkUpdate:
    size_t checkUpdateIdx = code.size();
    code.push_back(cmpwi(0, 20, 6));    // updateEvt (6)?
    size_t brLoopNotUpd = code.size();
    code.push_back(nop());              // bne eventLoop

    // BeginUpdate(win); SetPort(win); EraseRect(&win->portRect); DrawGrowIcon(win); EndUpdate(win); ++updateCount
    code.push_back(lwz(22, 114, 2));    // r22 = evt.message (winPtr)
    code.push_back(mr(3, 22));
    emitCallImport(code, 40);           // BeginUpdate
    code.push_back(mr(3, 22));
    emitCallImport(code, 20);           // SetPort
    code.push_back(addi(3, 22, 16));    // &win->portRect
    emitCallImport(code, 44);           // EraseRect
    code.push_back(mr(3, 22));
    emitCallImport(code, 48);           // DrawGrowIcon
    code.push_back(mr(3, 22));
    emitCallImport(code, 52);           // EndUpdate
    code.push_back(lwz(23, 144, 2));
    code.push_back(addi(23, 23, 1));
    code.push_back(stw(23, 144, 2));    // ++updateCount
    size_t brBackFromUpd = code.size();
    code.push_back(nop());              // b eventLoop

    // Patch branches
    auto relOff = [](size_t from, size_t to) -> int16_t {
        return static_cast<int16_t>((static_cast<int32_t>(to) - static_cast<int32_t>(from)) * 4);
    };
    code[brLoopIfNull]     = beq(relOff(brLoopIfNull, loopIdx));
    code[brCheckUpdate]    = bne(relOff(brCheckUpdate, checkUpdateIdx));
    code[brLoopAfterFind]  = bne(relOff(brLoopAfterFind, loopIdx));
    code[brLoopIfZeroGrow] = beq(relOff(brLoopIfZeroGrow, loopIdx));
    code[brBackFromGrow]   = b(relOff(brBackFromGrow, loopIdx));
    code[brLoopNotUpd]     = bne(relOff(brLoopNotUpd, loopIdx));
    code[brBackFromUpd]    = b(relOff(brBackFromUpd, loopIdx));

    spec.codeInsns = std::move(code);
    std::vector<uint8_t> pef = buildSyntheticPEF(spec);
    ResourceFork rsrc;
    rsrc.addResource(fourCC("cfrg"), 0, buildCfrgResource(0u, static_cast<uint32_t>(pef.size()), "GrowApp"));

    std::string err;
    ASSERT_TRUE(tb.launchApplication("GrowApp", pef, rsrc, err)) << err;
    uint32_t dataBase = tb.loadedFragment().sections[1].loadedAddr;

    // Frame 0: boot, create window, handle initial updateEvt + DrawGrowIcon
    tb.tickFrame(200000);
    ASSERT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();
    ASSERT_TRUE(tb.isAppRunning());
    uint32_t winPtr = mem.read32(dataBase + 136u);
    ASSERT_NE(winPtr, 0u);
    EXPECT_EQ(mem.read32(dataBase + 144u), 1u); // Initial updateEvt delivered

    // Snapshot VRAM outside the window (at x=419, y=100 where the resized right edge will appear)
    std::vector<uint8_t> vramBeforeDrag(mem.vram(), mem.vram() + 640u * 480u);

    // Frame 1: Mouse down in 16x16 bottom-right grow box (312, 232) -> cooperatively yields inside GrowWindow!
    tb.postMouseDown(312, 232);
    tb.tickFrame(200000);
    EXPECT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();
    EXPECT_EQ(mem.read32(dataBase + 148u), 5u); // FindWindow returned inGrow (5)!
    EXPECT_EQ(mem.read32(dataBase + 140u), 0u); // Still dragging (GrowWindow has not returned yet!)

    // Verify XOR outline was drawn while button is held
    int xorDiffsFrame1 = 0;
    for (size_t i = 0; i < vramBeforeDrag.size(); ++i) {
        if (mem.vram()[i] != vramBeforeDrag[i]) ++xorDiffsFrame1;
    }
    EXPECT_GT(xorDiffsFrame1, 100);

    // Frame 2: Drag +100px right, +80px down -> preview moves to 380x280 ({40, 40, 320, 420})!
    tb.postMouseMove(412, 312, true);
    tb.tickFrame(200000);
    EXPECT_EQ(mem.read32(dataBase + 140u), 0u); // Still holding mouse button
    // Verify pixels along the new right preview edge (x=419, y=40..319) have XOR marks
    int newEdgeXorCount = 0;
    for (int y = 40; y < 320; ++y) {
        if (mem.vram()[y * 640 + 419] != vramBeforeDrag[y * 640 + 419]) ++newEdgeXorCount;
    }
    EXPECT_GT(newEdgeXorCount, 50);

    // Frame 3: Release mouse at (412, 312) -> GrowWindow erases XOR outline & returns (280<<16)|380,
    // app calls SizeWindow(win, 380, 280, true) -> next frame delivers updateEvt & calls DrawGrowIcon!
    tb.postMouseUp(412, 312);
    tb.tickFrame(200000);
    tb.tickFrame(200000);
    EXPECT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();
    EXPECT_EQ(mem.read32(dataBase + 140u), (280u << 16) | 380u);

    // Verify SizeWindow updated portRect, PixMap bounds, visRgn, strucRgn, contRgn, and queued updateEvt!
    MacRect pr = mem.readRect(winPtr + 16u);
    EXPECT_EQ(pr.top, 0);
    EXPECT_EQ(pr.left, 0);
    EXPECT_EQ(pr.bottom, 280);
    EXPECT_EQ(pr.right, 380);

    uint32_t pm = mem.derefHandle(mem.read32(winPtr + 2u));
    ASSERT_NE(pm, 0u);
    MacRect pmBounds = mem.readRect(pm + 6u);
    EXPECT_EQ(pmBounds.top, -40);
    EXPECT_EQ(pmBounds.left, -40);
    EXPECT_EQ(pmBounds.bottom, 440);
    EXPECT_EQ(pmBounds.right, 600);

    auto readRgnBBox = [&](uint32_t rgnH) -> MacRect {
        uint32_t p = mem.derefHandle(rgnH);
        return p ? mem.readRect(p + 2u) : MacRect{};
    };
    MacRect visBBox   = readRgnBBox(mem.read32(winPtr + 24u));
    MacRect strucBBox = readRgnBBox(mem.read32(winPtr + 114u));
    MacRect contBBox  = readRgnBBox(mem.read32(winPtr + 118u));
    EXPECT_EQ(visBBox.width(), 380);
    EXPECT_EQ(visBBox.height(), 280);
    EXPECT_EQ(contBBox.top, 40);
    EXPECT_EQ(contBBox.left, 40);
    EXPECT_EQ(contBBox.bottom, 320);
    EXPECT_EQ(contBBox.right, 420);
    EXPECT_EQ(strucBBox.top, 21);
    EXPECT_EQ(strucBBox.left, 39);
    EXPECT_EQ(strucBBox.bottom, 321);
    EXPECT_EQ(strucBBox.right, 421);

    // Verify SizeWindow(fUpdate=true) delivered a second updateEvt and DrawGrowIcon rendered
    // the 16x16 grow box + scrollbar separator lines at the new corner (global x=404..419, y=304..319)!
    EXPECT_GE(mem.read32(dataBase + 144u), 2u);
    // Vertical scrollbar separator line at global x = 40 + 380 - 16 = 404, y = 100 -> black (index 255)
    EXPECT_EQ(mem.vram()[100 * 640 + 404], 255u);
    // Horizontal scrollbar separator line at global y = 40 + 280 - 16 = 304, x = 100 -> black (index 255)
    EXPECT_EQ(mem.vram()[304 * 640 + 100], 255u);
    // Inner overlapping grow-box square pixel at global (404+3, 304+3) = (407, 307) -> black (index 255)
    EXPECT_EQ(mem.vram()[307 * 640 + 407], 255u);
    // Interior of front square at global (404+7, 304+7) = (411, 311) -> white (index 0)
    EXPECT_EQ(mem.vram()[311 * 640 + 411], 0u);
    // Bottom-right corner of front square at global (404+12, 304+12) = (416, 316) -> black (index 255)
    EXPECT_EQ(mem.vram()[316 * 640 + 416], 255u);
}

TEST(PPCToolboxTest, InteractiveMenuSelectPopUpDragWindowZoomAndTrackControl) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    using namespace ppc_asm;

    // -------------------------------------------------------------------------
    // Part A: Multi-frame cooperative MenuSelect & PopUpMenuSelect + VRAM restore
    // -------------------------------------------------------------------------
    {
        // Synthetic PEF app: creates "File" menu (ID 128) with 5 items ("New/N;Open/O;-;(Disabled;Quit/Q"),
        // checks item 1, inserts into menu bar, waits for mouseDown in menu bar -> MenuSelect -> stores result!
        // Also creates popup menu (ID 200) and invokes PopUpMenuSelect on second click (inContent)!
        // Data layout relative to r2:
        //   +0:   main TVector
        //   +8..+52: 12 imports
        //   +64:  "\pFile"
        //   +80:  "\pNew/N;Open/O;-;(Disabled;Quit/Q"
        //   +128: "\pPop"
        //   +144: "\pAlpha;Beta;Gamma"
        //   +176: EventRecord (16B)
        //   +196: lastMenuRes (4B)
        //   +200: lastPopRes  (4B)
        //   +204: popMenuH    (4B)
        SyntheticPEFSpec spec;
        spec.imports = {
            {"InterfaceLib", "InitGraf",        kPEFTVectorSymbol}, // +8
            {"InterfaceLib", "InitWindows",     kPEFTVectorSymbol}, // +12
            {"InterfaceLib", "InitMenus",       kPEFTVectorSymbol}, // +16
            {"InterfaceLib", "NewMenu",         kPEFTVectorSymbol}, // +20
            {"InterfaceLib", "AppendMenu",      kPEFTVectorSymbol}, // +24
            {"InterfaceLib", "InsertMenu",      kPEFTVectorSymbol}, // +28
            {"InterfaceLib", "CheckItem",       kPEFTVectorSymbol}, // +32
            {"InterfaceLib", "DrawMenuBar",     kPEFTVectorSymbol}, // +36
            {"InterfaceLib", "WaitNextEvent",   kPEFTVectorSymbol}, // +40
            {"InterfaceLib", "MenuSelect",      kPEFTVectorSymbol}, // +44
            {"InterfaceLib", "PopUpMenuSelect", kPEFTVectorSymbol}, // +48
            {"InterfaceLib", "qd",              kPEFDataSymbol}     // +52
        };
        spec.dataBytes.resize(256, 0);
        auto putPStr = [&](size_t off, const char* s) {
            size_t n = std::strlen(s);
            spec.dataBytes[off] = static_cast<uint8_t>(n);
            std::memcpy(&spec.dataBytes[off + 1], s, n);
        };
        putPStr(64,  "File");
        putPStr(80,  "New/N;Open/O;-;(Disabled;Quit/Q");
        putPStr(128, "Pop");
        putPStr(144, "Alpha;Beta;Gamma");
        spec.dataRelocs = {0x4600u, 0x4A0Bu}; // 12 imports

        std::vector<uint32_t> code = {
            mflr(0), stw(0, 8, 1), stwu(1, -64, 1),
            lwz(3, 52, 2), addi(3, 3, 202),
        };
        emitCallImport(code, 8);  // InitGraf
        emitCallImport(code, 12); // InitWindows
        emitCallImport(code, 16); // InitMenus
        // m1 = NewMenu(128, "File")
        code.push_back(li(3, 128)); code.push_back(addi(4, 2, 64));
        emitCallImport(code, 20);
        code.push_back(mr(20, 3));
        // AppendMenu(m1, "New/N;Open/O;-;(Disabled;Quit/Q")
        code.push_back(mr(3, 20)); code.push_back(addi(4, 2, 80));
        emitCallImport(code, 24);
        // CheckItem(m1, 1, true)
        code.push_back(mr(3, 20)); code.push_back(li(4, 1)); code.push_back(li(5, 1));
        emitCallImport(code, 32);
        // InsertMenu(m1, 0)
        code.push_back(mr(3, 20)); code.push_back(li(4, 0));
        emitCallImport(code, 28);
        emitCallImport(code, 36); // DrawMenuBar

        // m2 = NewMenu(200, "Pop"); AppendMenu(m2, "Alpha;Beta;Gamma"); InsertMenu(m2, -1)
        code.push_back(li(3, 200)); code.push_back(addi(4, 2, 128));
        emitCallImport(code, 20);
        code.push_back(stw(3, 204, 2));
        code.push_back(addi(4, 2, 144));
        emitCallImport(code, 24);
        code.push_back(lwz(3, 204, 2)); code.push_back(li(4, -1));
        emitCallImport(code, 28);

        // loop:
        size_t loopIdx = code.size();
        code.push_back(li(3, -1)); code.push_back(addi(4, 2, 176));
        code.push_back(li(5, 10)); code.push_back(li(6, 0));
        emitCallImport(code, 40); // WaitNextEvent
        code.push_back(cmpwi(0, 3, 0));
        size_t brNull = code.size(); code.push_back(nop());
        code.push_back(lhz(21, 176, 2)); // evt.what
        code.push_back(cmpwi(0, 21, 1)); // mouseDown?
        size_t brNotDown = code.size(); code.push_back(nop());

        // Check evt.where.v (int16 at +186): < 20 -> MenuSelect, else PopUpMenuSelect
        code.push_back(lha(22, 186, 2));
        code.push_back(cmpwi(0, 22, 20));
        size_t brDoPopup = code.size(); code.push_back(nop()); // bge -> popup

        // MenuSelect(evt.where)
        code.push_back(lwz(3, 186, 2));
        emitCallImport(code, 44);
        code.push_back(stw(3, 196, 2));
        size_t brBack1 = code.size(); code.push_back(nop());

        // doPopup: PopUpMenuSelect(popMenuH, 100, 120, 1)
        size_t doPopupIdx = code.size();
        code.push_back(lwz(3, 204, 2));
        code.push_back(li(4, 100));
        code.push_back(li(5, 120));
        code.push_back(li(6, 1));
        emitCallImport(code, 48);
        code.push_back(stw(3, 200, 2));
        size_t brBack2 = code.size(); code.push_back(nop());

        auto rel = [](size_t f, size_t t) -> int16_t { return static_cast<int16_t>((int32_t(t) - int32_t(f)) * 4); };
        code[brNull]    = beq(rel(brNull, loopIdx));
        code[brNotDown] = bne(rel(brNotDown, loopIdx));
        code[brDoPopup] = bc(4, 0, rel(brDoPopup, doPopupIdx)); // bge (not LT)
        code[brBack1]   = b(rel(brBack1, loopIdx));
        code[brBack2]   = b(rel(brBack2, loopIdx));

        spec.codeInsns = std::move(code);
        std::vector<uint8_t> pef = buildSyntheticPEF(spec);
        ResourceFork rsrc;
        rsrc.addResource(fourCC("cfrg"), 0, buildCfrgResource(0u, static_cast<uint32_t>(pef.size()), "MenuApp"));
        std::string err;
        ASSERT_TRUE(tb.launchApplication("MenuApp", pef, rsrc, err)) << err;
        uint32_t dBase = tb.loadedFragment().sections[1].loadedAddr;

        tb.tickFrame(100000);
        // Snapshot desktop below menu bar before opening dropdown
        std::vector<uint8_t> vramClean(mem.vram() + 20u * 640u, mem.vram() + 180u * 640u);

        // Press on "File" menu title (x=20, y=10) -> MenuSelect opens dropdown & yields
        tb.postMouseDown(20, 10);
        tb.tickFrame(100000);
        EXPECT_EQ(mem.read32(dBase + 196u), 0u); // still tracking
        // Verify dropdown was painted onto VRAM below y=20 (white body + checkmark + Chicago text)!
        EXPECT_EQ(mem.vram()[46 * 640 + 12], 0u);    // white dropdown gutter on unchecked item 2 ("Open")
        EXPECT_EQ(mem.vram()[30 * 640 + 60], 0u);    // white dropdown body to the right of "New"
        EXPECT_EQ(mem.vram()[30 * 640 + 25], 0xFFu); // black Chicago glyph pixel in "New"

        // Drag down to item 2 ("Open", row 1: y = 20 + 2 + 16 + 8 = 46), then release!
        tb.postMouseMove(30, 46, true);
        tb.tickFrame(100000);
        tb.postMouseUp(30, 46);
        tb.tickFrame(100000);
        EXPECT_EQ(mem.read32(dBase + 196u), (128u << 16) | 2u); // File -> Open!
        // Verify framebuffer behind dropdown was restored 100% bit-for-bit!
        EXPECT_EQ(std::memcmp(mem.vram() + 20u * 640u, vramClean.data(), vramClean.size()), 0);

        // Click & release over disabled item 4 ("Disabled", row 3: y = 20 + 2 + 48 + 8 = 78) -> returns 0!
        tb.postMouseDown(20, 10);
        tb.tickFrame(100000);
        tb.postMouseUp(30, 78);
        tb.tickFrame(100000);
        EXPECT_EQ(mem.read32(dBase + 196u), 0u);

        // PopUpMenuSelect at (120, 100): drag to item 3 ("Gamma", row 2: y = 100 + 2 + 32 + 8 = 142) -> (200<<16)|3!
        tb.postMouseDown(130, 110);
        tb.tickFrame(100000);
        tb.postMouseMove(135, 142, true);
        tb.tickFrame(100000);
        tb.postMouseUp(135, 142);
        tb.tickFrame(100000);
        EXPECT_EQ(mem.read32(dBase + 200u), (200u << 16) | 3u);
        EXPECT_EQ(std::memcmp(mem.vram() + 20u * 640u, vramClean.data(), vramClean.size()), 0);
    }

    // -------------------------------------------------------------------------
    // Part B: DragWindow, ZoomWindow/TrackBox, FindControl/TrackControl (Thumb + actionProc!)
    // -------------------------------------------------------------------------
    tb.reset();
    mem.resetAppHeap();
    cpu.reset();
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);

    uint32_t newWinT = 0, findWinT = 0, dragWinT = 0, trackBoxT = 0, zoomWinT = 0;
    uint32_t newCtlT = 0, findCtlT = 0, trackCtlT = 0, getValT = 0, newRdT = 0;
    tb.registerImportStub("InterfaceLib", "NewCWindow",           nullptr, &newWinT);
    tb.registerImportStub("InterfaceLib", "FindWindow",           nullptr, &findWinT);
    tb.registerImportStub("InterfaceLib", "DragWindow",           nullptr, &dragWinT);
    tb.registerImportStub("InterfaceLib", "TrackBox",             nullptr, &trackBoxT);
    tb.registerImportStub("InterfaceLib", "ZoomWindow",           nullptr, &zoomWinT);
    tb.registerImportStub("InterfaceLib", "NewControl",           nullptr, &newCtlT);
    tb.registerImportStub("InterfaceLib", "FindControl",          nullptr, &findCtlT);
    tb.registerImportStub("InterfaceLib", "TrackControl",         nullptr, &trackCtlT);
    tb.registerImportStub("InterfaceLib", "GetControlValue",      nullptr, &getValT);
    tb.registerImportStub("InterfaceLib", "NewRoutineDescriptor", nullptr, &newRdT);

    uint32_t rPtr = mem.newPtr(16, true);
    uint32_t tPtr = mem.newPtr(32, true);
    uint32_t outW = mem.newPtr(8, true);
    uint32_t bndP = mem.newPtr(16, true);
    mem.writePString(tPtr, "ZoomWin");
    mem.writeRect(rPtr, {60, 50, 260, 350}); // 300x200 zoomDocProc (procID=8)
    uint32_t nwArgs[8] = {0u, rPtr, tPtr, 1u, 8u, 0xFFFFFFFFu, 1u, 0u};
    uint32_t win = cpu.callTVector(newWinT, nwArgs, 8);
    ASSERT_NE(win, 0u);

    // 1. DragWindow synchronous release moves window cleanly by (+40, +30) -> (90, 90)
    mem.writeRect(bndP, {20, 0, 476, 636});
    tb.postMouseUp(140, 80); // released at (140, 80), started at (100, 50) -> dh=+40, dv=+30
    uint32_t dwArgs[3] = {win, (50u << 16) | 100u, bndP};
    cpu.callTVector(dragWinT, dwArgs, 3);
    uint32_t contRgn = mem.read32(win + 118u);
    MacRect movedCont = mem.readRect(mem.derefHandle(contRgn) + 2u);
    EXPECT_EQ(movedCont.left, 90);
    EXPECT_EQ(movedCont.top, 90);

    // 2. FindWindow -> inZoomOut (8) -> TrackBox -> ZoomWindow(out) -> FindWindow -> inZoomIn (7) -> ZoomWindow(in)
    // Zoom box on win (content {90,90,290,390}) is at x=[370..383), y=[74..87)
    uint32_t zPt = (80u << 16) | 376u;
    uint32_t fwArgs[2] = {zPt, outW};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(findWinT, fwArgs, 2)), 8); // inZoomOut
    tb.postMouseUp(376, 80);
    uint32_t tbArgs[3] = {win, zPt, 8u};
    EXPECT_EQ(cpu.callTVector(trackBoxT, tbArgs, 3), 1u);
    uint32_t zwOutArgs[3] = {win, 8u, 1u};
    cpu.callTVector(zoomWinT, zwOutArgs, 3);
    EXPECT_GT(mem.readRect(win + 16u).width(), 500); // Zoomed out to stdState!
    MacRect zoomedCont = mem.readRect(mem.derefHandle(mem.read32(win + 118u)) + 2u);
    uint32_t zPt2 = (static_cast<uint32_t>(static_cast<uint16_t>(zoomedCont.top - 10)) << 16) |
                     static_cast<uint32_t>(static_cast<uint16_t>(zoomedCont.right - 14));
    uint32_t fw2Args[2] = {zPt2, outW};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(findWinT, fw2Args, 2)), 7); // inZoomIn!
    uint32_t zwInArgs[3] = {win, 7u, 1u};
    cpu.callTVector(zoomWinT, zwInArgs, 3);
    EXPECT_EQ(mem.readRect(win + 16u).width(), 300); // Restored back to userState!

    // 3. Vertical scrollbar control (procID=16): FindControl parts + TrackControl thumb drag + actionProc UPP!
    mem.writeRect(rPtr, {0, 284, 184, 300}); // local x=284..300, y=0..184
    uint32_t ncArgs[9] = {win, rPtr, tPtr, 1u, 0u, 0u, 100u, 16u, 0u};
    uint32_t sb = cpu.callTVector(newCtlT, ncArgs, 9);
    ASSERT_NE(sb, 0u);

    uint32_t outCtl = mem.newPtr(8, true);
    auto findCtl = [&](int16_t lx, int16_t ly) -> int16_t {
        uint32_t a[3] = {(static_cast<uint32_t>(static_cast<uint16_t>(ly)) << 16) |
                          static_cast<uint32_t>(static_cast<uint16_t>(lx)), win, outCtl};
        return static_cast<int16_t>(cpu.callTVector(findCtlT, a, 3) & 0xFFFFu);
    };
    EXPECT_EQ(findCtl(292, 8),   20);  // inUpButton
    EXPECT_EQ(findCtl(292, 176), 21);  // inDownButton
    EXPECT_EQ(findCtl(292, 24),  129); // inThumb (at value=0, top of track)
    EXPECT_EQ(findCtl(292, 120), 23);  // inPageDown

    // Drag thumb to bottom of scrollbar track (global y = win.top(90) + 155 = 245) -> value moves near 100!
    tb.postMouseUp(90 + 292, 90 + 155);
    uint32_t tcThumb[3] = {sb, (24u << 16) | 292u, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(trackCtlT, tcThumb, 3)), 129);
    uint32_t gvArgs[1] = {sb};
    int16_t newSbVal = static_cast<int16_t>(cpu.callTVector(getValT, gvArgs, 1));
    EXPECT_GT(newSbVal, 75);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(mem.derefHandle(sb) + 20u)), newSbVal);

    // Emit PPC ControlActionProc UPP: records (ctlH, partCode) into actData[0..1] and increments actData[2]!
    uint32_t actCode = mem.newPtr(64, true);
    uint32_t actData = mem.newPtr(32, true);
    uint32_t actTvec = mem.newPtr(16, true);
    mem.write32(actTvec + 0, actCode);
    mem.write32(actTvec + 4, actData);
    emitProgram(mem, actCode, {
        stw(3, 0, 2),
        stw(4, 4, 2),
        lwz(5, 8, 2),
        addi(5, 5, 1),
        stw(5, 8, 2),
        blr()
    });
    uint32_t rdArgs[3] = {actTvec, 0u, 1u};
    uint32_t actUPP = cpu.callTVector(newRdT, rdArgs, 3);
    tb.postMouseUp(90 + 292, 90 + 176); // release on down arrow
    uint32_t tcArrow[3] = {sb, (176u << 16) | 292u, actUPP};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(trackCtlT, tcArrow, 3)), 21); // inDownButton
    EXPECT_EQ(mem.read32(actData + 0), sb);
    EXPECT_EQ(mem.read32(actData + 4), 21u);
    EXPECT_EQ(mem.read32(actData + 8), 1u);
}

TEST(PPCToolboxTest, ComplexRegionsAppearanceLibAndSystemResourceFallbacks) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);

    auto stub = [&](const char* sym) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };

    // 1. Complex Regions via PPC CFM ABI: OpenRgn / FrameRect / CloseRgn / DiffRgn / PtInRgn / RectInRgn
    uint32_t newRgnT = stub("NewRgn"), openRgnT = stub("OpenRgn"), closeRgnT = stub("CloseRgn");
    uint32_t frameRectT = stub("FrameRect"), ptInRgnT = stub("PtInRgn"), rectInRgnT = stub("RectInRgn");
    uint32_t r1 = cpu.callTVector(newRgnT, nullptr, 0);
    uint32_t rectBuf = mem.newPtr(16, true);
    cpu.callTVector(openRgnT, nullptr, 0);
    mem.writeRect(rectBuf, {10, 10, 40, 40});
    uint32_t fr1[1] = {rectBuf}; cpu.callTVector(frameRectT, fr1, 1);
    mem.writeRect(rectBuf, {18, 18, 32, 32});
    cpu.callTVector(frameRectT, fr1, 1);
    uint32_t cr1[1] = {r1}; cpu.callTVector(closeRgnT, cr1, 1);

    uint32_t ptRim[2]  = {(12u << 16) | 12u, r1};
    uint32_t ptHole[2] = {(25u << 16) | 25u, r1};
    EXPECT_EQ(cpu.callTVector(ptInRgnT, ptRim, 2), 1u);
    EXPECT_EQ(cpu.callTVector(ptInRgnT, ptHole, 2), 0u);
    mem.writeRect(rectBuf, {20, 20, 30, 30}); // inside hole
    uint32_t rirHole[2] = {rectBuf, r1};
    EXPECT_EQ(cpu.callTVector(rectInRgnT, rirHole, 2), 0u);

    // 2. AppearanceLib Platinum symbols
    uint32_t regAppT = stub("RegisterAppearanceClient"), isAppT = stub("IsAppearanceClient");
    uint32_t metricT = stub("GetThemeMetric"), brushT = stub("GetThemeBrushAsColor");
    uint32_t winHdrT = stub("DrawThemeWindowHeader"), rootCtlT = stub("CreateRootControl");
    uint32_t newWinT = stub("NewCWindow"), collapseT = stub("CollapseWindow"), isColT = stub("IsWindowCollapsed");
    EXPECT_EQ(cpu.callTVector(isAppT, nullptr, 0), 0u);
    EXPECT_EQ(cpu.callTVector(regAppT, nullptr, 0), 0u);
    EXPECT_EQ(cpu.callTVector(isAppT, nullptr, 0), 1u);

    uint32_t outMet = mem.newPtr(16, true);
    uint32_t gmArgs[2] = {6u /*kThemeMetricPushButtonHeight*/, outMet};
    EXPECT_EQ(cpu.callTVector(metricT, gmArgs, 2), 0u);
    EXPECT_EQ(mem.read32(outMet), 20u);

    uint32_t gbArgs[4] = {1u, 8u, 1u, outMet};
    EXPECT_EQ(cpu.callTVector(brushT, gbArgs, 4), 0u);
    EXPECT_EQ(mem.read16(outMet), 0xDDDDu);

    mem.writeRect(rectBuf, {50, 50, 200, 300});
    uint32_t tPtr = mem.newPtr(16, true);
    mem.writePString(tPtr, "App");
    uint32_t nwArgs[8] = {0u, rectBuf, tPtr, 1u, 0u, 0xFFFFFFFFu, 1u, 0u};
    uint32_t win = cpu.callTVector(newWinT, nwArgs, 8);
    ASSERT_NE(win, 0u);
    uint32_t rcArgs[2] = {win, outMet};
    EXPECT_EQ(cpu.callTVector(rootCtlT, rcArgs, 2), 0u);
    EXPECT_NE(mem.read32(outMet), 0u);
    uint32_t colArgs[2] = {win, 1u};
    EXPECT_EQ(cpu.callTVector(collapseT, colArgs, 2), 0u);
    uint32_t iscArgs[1] = {win};
    EXPECT_EQ(cpu.callTVector(isColT, iscArgs, 1), 1u);
    mem.writeRect(rectBuf, {0, 0, 24, 200});
    uint32_t whArgs[2] = {rectBuf, 1u};
    EXPECT_EQ(cpu.callTVector(winHdrT, whArgs, 2), 0u);

    // 3. Built-in System Resource File (refNum = 1) Fallbacks: CURS 1..4, PAT# 0, ICON 0..2, clut 8
    uint32_t getResT = stub("GetResource"), getCurT = stub("GetCursor"), getIconT = stub("GetIcon");
    uint32_t getIndPatT = stub("GetIndPattern"), homeResT = stub("HomeResFile"), resErrT = stub("ResError");

    for (int16_t cid = 1; cid <= 4; ++cid) {
        uint32_t a[1] = {static_cast<uint32_t>(static_cast<uint16_t>(cid))};
        uint32_t ch = cpu.callTVector(getCurT, a, 1);
        ASSERT_NE(ch, 0u);
        EXPECT_EQ(mem.getHandleSize(ch), 68u);
        uint32_t hrArgs[1] = {ch};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(homeResT, hrArgs, 1)), 1); // System refNum = 1!
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(resErrT, nullptr, 0)), 0);
    }

    uint32_t patListArgs[2] = {fourCC("PAT#"), 0u};
    uint32_t patListH = cpu.callTVector(getResT, patListArgs, 2);
    ASSERT_NE(patListH, 0u);
    EXPECT_EQ(mem.read16(mem.derefHandle(patListH)), 38u);

    uint32_t patBuf = mem.newPtr(8, true);
    uint32_t gipArgs[3] = {patBuf, 0u, 1u};
    cpu.callTVector(getIndPatT, gipArgs, 3);
    EXPECT_EQ(mem.read8(patBuf), 0xFFu); // Authentic System 7.5.5 PAT# 0 index 1 = Solid Black!
    uint32_t gipArgs4[3] = {patBuf, 0u, 4u};
    cpu.callTVector(getIndPatT, gipArgs4, 3);
    EXPECT_EQ(mem.read8(patBuf), 0xAAu); // Index 4 = Classic 50% Gray!

    for (int16_t iid = 0; iid <= 2; ++iid) {
        uint32_t a[1] = {static_cast<uint32_t>(static_cast<uint16_t>(iid))};
        uint32_t ih = cpu.callTVector(getIconT, a, 1);
        ASSERT_NE(ih, 0u);
        EXPECT_EQ(mem.getHandleSize(ih), 128u);
        uint32_t nonZero = 0;
        for (uint32_t k = 0; k < 128u; ++k) if (mem.read8(mem.derefHandle(ih) + k) != 0u) ++nonZero;
        EXPECT_GT(nonZero, 20u); // Authentic non-blank Stop/Note/Caution bitmap!
    }

    uint32_t clutArgs[2] = {fourCC("clut"), 8u};
    uint32_t clutH = cpu.callTVector(getResT, clutArgs, 2);
    ASSERT_NE(clutH, 0u);
    EXPECT_EQ(mem.read16(mem.derefHandle(clutH) + 6u), 255u);
}

// =========================================================================
// 4. PowerPC Performance Benchmark Harness (MIPS across 5 workloads)
// =========================================================================
TEST(PPCPerfBenchmark, MeasureMIPSWorkloads) {
    using namespace ppc_asm;
    using Clock = std::chrono::steady_clock;

    auto bench = [](const char* name, Memory& mem, PPCCPU& cpu, uint32_t entry, uint32_t expectedMax) {
        cpu.pc = entry;
        cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
        cpu.halted = false;
        cpu.totalInstructions = 0;

        auto t0 = Clock::now();
        uint32_t insns = cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, expectedMax);
        auto t1 = Clock::now();
        double sec = std::chrono::duration<double>(t1 - t0).count();
        double mips = (insns / 1e6) / std::max(sec, 1e-9);
        double nsPerInsn = (sec * 1e9) / std::max<uint32_t>(insns, 1u);
        std::printf("[PPC BENCH] %-26s: %8u insns in %6.2f ms -> %6.1f MIPS (%.2f ns/insn)\n",
                    name, insns, sec * 1e3, mips, nsPerInsn);
        EXPECT_FALSE(cpu.halted) << cpu.lastError;
        EXPECT_GT(insns, 100000u);
        return mips;
    };

    // 1. Integer ALU loop (500,000 iters x 5 insns = 2.5M insns)
    {
        Memory mem; PPCCPU cpu(mem);
        uint32_t base = 0x050000;
        std::vector<uint32_t> code = {
            lis(3, 7), ori(3, 3, 41248), // 500,000
            mtctr(3),
            li(4, 1), li(5, 3), li(6, 7),
            // loop (pc+24):
            add(4, 4, 5),
            xor_(5, 5, 4),
            addi(6, 6, 13),
            rlwinm(4, 4, 3, 0, 31),
            bdnz(-16),
            blr()
        };
        emitProgram(mem, base, code);
        double mips = bench("Integer ALU Loop", mem, cpu, base, 5000000u);
        EXPECT_GT(mips, 50.0); // Sanity floor even in Debug; expects 300-600+ MIPS in -O3
    }

    // 2. 32-bit MemCopy (250,000 words = 1 MB copy, 3 insns/iter = 750K insns x4 passes = 3M)
    {
        Memory mem; PPCCPU cpu(mem);
        uint32_t base = 0x050000;
        uint32_t src  = 0x100000;
        uint32_t dst  = 0x200000;
        for (uint32_t i = 0; i < 65536; ++i) mem.write32(src + i * 4, i ^ 0xA5A55A5Au);
        std::vector<uint32_t> code = {
            li(7, 16), // 16 passes x 65536 words = 1,048,576 words (3.15M insns)
            // outer (+4):
            lis(3, static_cast<int16_t>((src - 4) >> 16)), ori(3, 3, static_cast<uint16_t>((src - 4) & 0xFFFF)),
            lis(4, static_cast<int16_t>((dst - 4) >> 16)), ori(4, 4, static_cast<uint16_t>((dst - 4) & 0xFFFF)),
            lis(5, 1), // 65536
            mtctr(5),
            // inner:
            lwzu(6, 4, 3),
            stwu(6, 4, 4),
            bdnz(-8),
            addi(7, 7, -1),
            cmpwi(0, 7, 0),
            bne(-44),
            blr()
        };
        emitProgram(mem, base, code);
        bench("32-bit MemCopy (4 MB)", mem, cpu, base, 5000000u);
        EXPECT_EQ(mem.read32(dst + 1234 * 4), 1234u ^ 0xA5A55A5Au);
    }

    // 3. 256-color Sprite Blit (transparent color-0 skip)
    {
        Memory mem; PPCCPU cpu(mem);
        uint32_t base = 0x050000;
        uint32_t src  = 0x100000;
        uint32_t dst  = 0x200000;
        for (uint32_t i = 0; i < 65536; ++i) mem.write8(src + i, static_cast<uint8_t>(i & 0xFF));
        std::vector<uint32_t> code = {
            li(8, 8), // 8 passes x 65536 px
            // outer:
            lis(3, static_cast<int16_t>((src - 1) >> 16)), ori(3, 3, static_cast<uint16_t>((src - 1) & 0xFFFF)),
            lis(4, static_cast<int16_t>(dst >> 16)),
            lis(5, 1), // 65536
            mtctr(5),
            li(7, 0),
            // inner:
            lbzu(6, 1, 3),
            cmpwi(0, 6, 0),
            beq(8),
            op31(6, 4, 7, 215), // stbx r6, r4, r7
            addi(7, 7, 1),
            bdnz(-20),
            addi(8, 8, -1),
            cmpwi(0, 8, 0),
            bne(-56),
            blr()
        };
        emitProgram(mem, base, code);
        bench("256-Color Sprite Blit", mem, cpu, base, 5000000u);
        EXPECT_EQ(mem.read8(dst + 5), 5u);
    }

    // 4. IEEE-754 Double-Precision Dot-Product (fmadd)
    {
        Memory mem; PPCCPU cpu(mem);
        uint32_t base = 0x050000;
        uint32_t vecA = 0x100000;
        uint32_t vecB = 0x140000;
        for (uint32_t i = 0; i < 16384; ++i) {
            double a = 1.0, b = 0.5;
            uint64_t ba, bb; std::memcpy(&ba, &a, 8); std::memcpy(&bb, &b, 8);
            mem.write32(vecA + i * 8, uint32_t(ba >> 32)); mem.write32(vecA + i * 8 + 4, uint32_t(ba));
            mem.write32(vecB + i * 8, uint32_t(bb >> 32)); mem.write32(vecB + i * 8 + 4, uint32_t(bb));
        }
        std::vector<uint32_t> code = {
            li(7, 32), // 32 passes x 16384 doubles
            // outer:
            lis(3, static_cast<int16_t>((vecA - 8) >> 16)), ori(3, 3, static_cast<uint16_t>((vecA - 8) & 0xFFFF)),
            lis(4, static_cast<int16_t>((vecB - 8) >> 16)), ori(4, 4, static_cast<uint16_t>((vecB - 8) & 0xFFFF)),
            li(5, 16384),
            mtctr(5),
            // inner:
            lfdu(1, 8, 3),
            lfdu(2, 8, 4),
            fmadd(0, 1, 2, 0),
            bdnz(-12),
            addi(7, 7, -1),
            cmpwi(0, 7, 0),
            bne(-48),
            blr()
        };
        emitProgram(mem, base, code);
        cpu.fpr[0] = 0.0;
        bench("IEEE-754 FP Dot-Product", mem, cpu, base, 5000000u);
        EXPECT_NEAR(cpu.fpr[0], 32.0 * 16384.0 * 0.5, 1e-6);
    }

    // 5. C Function Calls (bl + prologue + epilogue + blr)
    {
        Memory mem; PPCCPU cpu(mem);
        uint32_t base = 0x050000;
        std::vector<uint32_t> code = {
            mflr(20),          // +0: save caller return LR
            lis(5, 4),         // +4: 262,144 calls
            mtctr(5),          // +8
            li(3, 0),          // +12
            // loop (+16):
            b(16, true),       // +16: bl callee (+32)
            bdnz(-4),          // +20
            mtlr(20),          // +24: restore caller return LR
            blr(),             // +28
            // callee (+32):
            mflr(0),
            stw(0, 8, 1),
            stwu(1, -32, 1),
            addi(3, 3, 1),
            addi(1, 1, 32),
            lwz(0, 8, 1),
            mtlr(0),
            blr()
        };
        emitProgram(mem, base, code);
        bench("C Function Calls (bl/blr)", mem, cpu, base, 5000000u);
        EXPECT_EQ(cpu.gpr[3], 262144u);
    }
}

TEST(PPCToolboxTest, MacWebPPCNativeBrowserAutoRefreshDragGrowTextCopyAndColorCursor) {
    // 1. Build genuine 32-bit Big-Endian PowerPC PEF ('Joy!peff' pwpc) + 'cfrg' + 'HRES' + 'SIZE'
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildMacWebPPCApp(dataFork, rsrc));
    EXPECT_TRUE(PEFLoader::isPEF(dataFork.data(), dataFork.size()));
    CfrgMember cfrg{};
    EXPECT_TRUE(PEFLoader::findPowerPCApp(rsrc, cfrg));
    EXPECT_NE(rsrc.find(fourCC("HRES"), 0), nullptr);
    EXPECT_NE(rsrc.find(fourCC("SIZE"), -1), nullptr);

    // 2. Launch MacWeb (PPC) on a 1024x684 Hi-Res 24-bit Color QuickDraw display
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setHiResMode(true);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string hostClipboard;
    tb.onSetClipboard = [&](const std::string& s) { hostClipboard = s; };
    tb.onGetClipboard = [&]() -> std::string { return hostClipboard; };

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MacWeb (PPC)", dataFork, rsrc, err)) << err;
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
    // HRES preserves crisp 1024x684 RGB24 mode instead of downgrading to 640x480 8-bit!
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);
    EXPECT_FALSE(mem.indexedColorMode());

    // Initial startup frames: MacWeb (PPC) creates window, menus, navigates to about:home, renders!
    for (int i = 0; i < 4; ++i) tb.tickFrame(300000);
    EXPECT_EQ(web.currentUrl(), "about:home");
    EXPECT_GT(cpu.totalInstructions, 1000u);

    // 3. Auto-refresh WITHOUT clicking: load a fresh page with a distinctive banner & selectable text
    //    and schedule a setTimeout DOM mutation — verify tickFrame() repaints automatically!
    const char* html =
        "<html><body style='margin:0;padding:12px;background:#ffffff;color:#111111;'>"
        "<div id='banner' style='width:300px;height:36px;background:#cc2222;'>Banner</div>"
        "<h1 id='hdr'>PowerPC Macintosh</h1>"
        "<p>Hello from native PEF CFM MacWeb browser!</p>"
        "<script>setTimeout(function(){"
        "  document.getElementById('banner').style.background='#22aa44';"
        "}, 1);</script>"
        "</body></html>";
    web.loadHtml("http://ppc.test/demo", html, true);
    // Pump frames with zero mouse clicks -> tickFrame auto-refreshes via WebPoll/updateEvt!
    int greenBannerPixels = 0;
    for (int i = 0; i < 6; ++i) {
        tb.tickFrame(300000);
        const uint8_t* cfb = qd.colorFramebuffer();
        ASSERT_NE(cfb, nullptr);
        greenBannerPixels = 0;
        // Scan solid banner interior well to the right of "Banner" text (global x=120..260, y=98..130)
        for (int y = 98; y < 130; ++y) {
            for (int x = 120; x < 260; ++x) {
                size_t idx = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
                if (cfb[idx + 1] > 140 && cfb[idx + 0] < 80) ++greenBannerPixels;
            }
        }
        if (greenBannerPixels > 500) break;
    }
    EXPECT_GT(greenBannerPixels, 500);

    // 4. Live Window Drag Outline Frame (DragWindow): press title bar, move while held -> verify live XOR
    //    dotted outline at drop position BEFORE release, then release -> verify window actually moved!
    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    uint32_t contRgn = mem.read32(winPtr + 118u);
    MacRect origCont = mem.readRect(mem.derefHandle(contRgn) + 2u);
    EXPECT_EQ(origCont.left, 16);
    EXPECT_EQ(origCont.top, 42);

    // Press title bar at (120, 32) — 10px above content top=42
    tb.postMouseDown(120, 32);
    tb.tickFrame(300000);
    // Snapshot framebuffer right after moving to (180, 72) (dh=+60, dv=+40 -> drop top-left = (76, 82))
    mem.clearDisplayDirty();
    tb.postMouseMove(180, 72, true);
    tb.tickFrame(300000);
    EXPECT_TRUE(mem.displayDirty()); // Live XOR frame marks display dirty every drag motion frame!
    // Window itself hasn't jumped yet until release:
    MacRect midCont = mem.readRect(mem.derefHandle(contRgn) + 2u);
    EXPECT_EQ(midCont.left, 16);
    EXPECT_EQ(midCont.top, 42);

    // Release at (180, 72) -> window drops cleanly to (76, 82)!
    tb.postMouseUp(180, 72);
    tb.tickFrame(300000);
    MacRect droppedCont = mem.readRect(mem.derefHandle(contRgn) + 2u);
    EXPECT_EQ(droppedCont.left, 76);
    EXPECT_EQ(droppedCont.top, 82);

    // 5. Live Grow-Box Resize (GrowWindow + SizeWindow): drag bottom-right grow box by (-120, -80)
    int16_t origW = droppedCont.width();
    int16_t origH = droppedCont.height();
    int growX = droppedCont.right - 8;
    int growY = droppedCont.bottom - 8;
    tb.postMouseDown(growX, growY);
    tb.tickFrame(300000);
    tb.postMouseMove(growX - 120, growY - 80, true);
    tb.tickFrame(300000);
    tb.postMouseUp(growX - 120, growY - 80);
    tb.tickFrame(300000);
    MacRect grownCont = mem.readRect(mem.derefHandle(contRgn) + 2u);
    EXPECT_EQ(grownCont.width(),  origW - 120);
    EXPECT_EQ(grownCont.height(), origH - 80);

    // 6. Text Highlighting & Copy (Cmd+A -> soft blue highlight pixels -> Cmd+C -> host clipboard!)
    tb.postKeyDown('a', 0x00, 0x0100u); // Cmd+A (Select All via MenuKey -> Edit -> Select All!)
    tb.tickFrame(300000);
    tb.tickFrame(300000);
    EXPECT_TRUE(web.hasTextSelection());
    std::string sel = web.selectedText();
    EXPECT_NE(sel.find("PowerPC Macintosh"), std::string::npos);
    EXPECT_NE(sel.find("native PEF CFM MacWeb"), std::string::npos);

    // Verify soft Mac OS 7.5.5 blue selection highlight ({176, 210, 255}) was painted in viewport!
    const uint8_t* cfb = qd.colorFramebuffer();
    ASSERT_NE(cfb, nullptr);
    int blueHighlightPixels = 0;
    for (int y = grownCont.top + 45; y < grownCont.bottom - 20; ++y) {
        for (int x = grownCont.left + 4; x < grownCont.right - 20; ++x) {
            size_t idx = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
            if (cfb[idx + 0] == 176 && cfb[idx + 1] == 210 && cfb[idx + 2] == 255) {
                ++blueHighlightPixels;
            }
        }
    }
    EXPECT_GT(blueHighlightPixels, 50);

    // Press Cmd+C -> copies selected text to both host clipboard callback and PPC Scrap!
    tb.postKeyDown('c', 0x08, 0x0100u);
    tb.tickFrame(300000);
    EXPECT_NE(hostClipboard.find("PowerPC Macintosh"), std::string::npos);

    // 7. URL Bar Click + Typing + Return navigates cleanly!
    int urlX = grownCont.left + 60;
    int urlY = grownCont.top + 31;
    tb.postMouseMove(urlX, urlY, false);
    EXPECT_TRUE(tb.isOverSelectableText()); // I-Beam cursor over URL bar!
    tb.postMouseDown(urlX, urlY);
    tb.tickFrame(300000);
    tb.postMouseUp(urlX, urlY);
    tb.tickFrame(300000);
    // Erase existing URL ("http://ppc.test/demo", 20 chars) with Backspace and type "about:jstest\r"
    for (int i = 0; i < 24; ++i) {
        tb.postKeyDown(8, 0x33, 0);
        tb.tickFrame(100000);
    }
    const char* newUrl = "about:jstest";
    for (const char* p = newUrl; *p; ++p) {
        tb.postKeyDown(static_cast<uint8_t>(*p), 0, 0);
        tb.tickFrame(100000);
    }
    tb.postKeyDown(13, 0x24, 0); // Return
    tb.tickFrame(300000);
    EXPECT_EQ(web.currentUrl(), "about:jstest");

    // 8. Color Cursor ('crsr') decoding via SetCCursor
    uint32_t setCCurT = 0;
    tb.registerImportStub("InterfaceLib", "SetCCursor", nullptr, &setCCurT);
    // Build a minimal 4-bit 'crsr' handle: header(96) + PixMap(50) + data(128) + ColorTable(24)
    uint32_t ccH = mem.newHandle(320u, true);
    uint32_t ccP = mem.derefHandle(ccH);
    mem.write16(ccP + 0u, 0x8001u);  // crsrType = color cursor
    mem.write32(ccP + 2u, 96u);      // crsrMap offset
    mem.write32(ccP + 6u, 146u);     // crsrData offset
    mem.write16(ccP + 20u, 0x8000u); // crsr1Data row 0 bit 0
    mem.write16(ccP + 52u, 0x8000u); // crsrMask row 0 bit 0
    mem.write16(ccP + 84u, 2u);      // hotV
    mem.write16(ccP + 86u, 3u);      // hotH
    // PixMap at +96: rowBytes=8, pixelSize=4, pmTable offset = 274
    mem.write16(ccP + 96u + 4u, 0x8008u);
    mem.write16(ccP + 96u + 32u, 4u);
    mem.write32(ccP + 96u + 42u, 274u);
    // Pixel (0,0) = color index 1 (high nibble of byte 0 at +146)
    mem.write8(ccP + 146u, 0x10u);
    // ColorTable at +274: 2 entries (ctSize=1): index 0=black, index 1=bright red (0xFFFF, 0x1111, 0x2222)
    mem.write16(ccP + 274u + 6u, 1u);
    mem.write16(ccP + 274u + 8u + 8u + 0u, 1u);
    mem.write16(ccP + 274u + 8u + 8u + 2u, 0xFFFFu);
    mem.write16(ccP + 274u + 8u + 8u + 4u, 0x1111u);
    mem.write16(ccP + 274u + 8u + 8u + 6u, 0x2222u);
    uint32_t sccArgs[1] = {ccH};
    cpu.callTVector(setCCurT, sccArgs, 1);
    ASSERT_NE(tb.activeColorCursor(), nullptr);
    EXPECT_EQ(tb.activeColorCursor()->hotH, 3);
    EXPECT_EQ(tb.activeColorCursor()->hotV, 2);
    EXPECT_EQ(tb.activeColorCursor()->rgba[0], 0xFFFF1122u);

    // 9. Close box (GoAway) exits MacWeb (PPC) cleanly via ExitToShell!
    int closeX = grownCont.left + 12;
    int closeY = grownCont.top - 10;
    tb.postMouseDown(closeX, closeY);
    tb.tickFrame(300000);
    tb.postMouseUp(closeX, closeY);
    tb.tickFrame(300000);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 4 Tests: CQDProcs TVector Bottlenecks, OS 7.5.5 Managers,
//                 PPC Debugger/Breakpoints, MacWeb Reload & Mandelbrot (PPC)
// =========================================================================

TEST(PPCToolboxTest, PPCBottleneckCQDProcsCustomTVectorCallback) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;

    auto getStub = [&](const char* sym) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };

    uint32_t newCWinT      = getStub("NewCWindow");
    uint32_t setPortT      = getStub("SetPort");
    uint32_t setStdCProcsT = getStub("SetStdCProcs");
    uint32_t paintRectT    = getStub("PaintRect");
    uint32_t picCommentT   = getStub("PicComment");

    uint32_t bRect = mem.newPtr(8, true);
    mem.writeRect(bRect, {40, 40, 240, 340});
    uint32_t title = mem.newPtr(16, true);
    mem.writePString(title, "QDProcs");
    uint32_t winArgs[8] = {0, bRect, title, 1, 0, 0xFFFFFFFFu, 1, 0};
    uint32_t winPtr = cpu.callTVector(newCWinT, winArgs, 8);
    ASSERT_NE(winPtr, 0u);
    uint32_t spArgs[1] = {winPtr};
    cpu.callTVector(setPortT, spArgs, 1);

    // Allocate CQDProcs (56 bytes) and fill with standard CFM TVectors via SetStdCProcs
    uint32_t cProcs = mem.newPtr(56, true);
    uint32_t sscArgs[1] = {cProcs};
    cpu.callTVector(setStdCProcsT, sscArgs, 1);
    EXPECT_NE(mem.read32(cProcs + 8u), 0u); // rectProc populated

    // Emit two real PowerPC callback routines + CFM TVectors (TOC in r2 points to log buffer)
    uint32_t logBuf = mem.newPtr(64, true);
    uint32_t rectCode = 0x060000u;
    // rectProc(r3 = verb, r4 = rectPtr): log[0]+=1, log[4]=verb, log[8]=rectPtr; blr
    emitProgram(mem, rectCode, {
        lwz(5, 0, 2),
        addi(5, 5, 1),
        stw(5, 0, 2),
        stw(3, 4, 2),
        stw(4, 8, 2),
        blr()
    });
    uint32_t rectTV = mem.newPtr(8, true);
    mem.write32(rectTV + 0u, rectCode);
    mem.write32(rectTV + 4u, logBuf);

    uint32_t comCode = 0x060040u;
    // commentProc(r3 = kind, r4 = dataSize, r5 = dataHandle): log[16]=kind, log[20]=dataSize; blr
    emitProgram(mem, comCode, {
        stw(3, 16, 2),
        stw(4, 20, 2),
        blr()
    });
    uint32_t comTV = mem.newPtr(8, true);
    mem.write32(comTV + 0u, comCode);
    mem.write32(comTV + 4u, logBuf);

    // Override rectProc (slot 2 -> +8) and commentProc (slot 9 -> +36) with real Mixed Mode UPPs
    uint32_t rectUPP = tb.createRoutineDescriptor(rectTV, 0u);
    uint32_t comUPP  = tb.createRoutineDescriptor(comTV, 0u);
    mem.write32(cProcs + 8u, rectUPP);
    mem.write32(cProcs + 36u, comUPP);
    mem.write32(winPtr + 104u, cProcs);

    // PaintRect should invoke our custom PPC rectProc TVector with verb=1 (kQDGrafPaint)
    uint32_t prRect = mem.newPtr(8, true);
    mem.writeRect(prRect, {10, 20, 60, 100});
    uint32_t prArgs[1] = {prRect};
    cpu.callTVector(paintRectT, prArgs, 1);
    EXPECT_EQ(mem.read32(logBuf + 0u), 1u);
    EXPECT_EQ(mem.read32(logBuf + 4u), ColorQD::kQDGrafPaint);
    EXPECT_EQ(mem.read32(logBuf + 8u), prRect);

    // PicComment should invoke our custom PPC commentProc TVector with kind=150, dataSize=12
    uint32_t pcArgs[3] = {150u, 12u, 0u};
    cpu.callTVector(picCommentT, pcArgs, 3);
    EXPECT_EQ(mem.read32(logBuf + 16u), 150u);
    EXPECT_EQ(mem.read32(logBuf + 20u), 12u);
}

TEST(PPCToolboxTest, PPCListManagerTextEditAppleEventsProcessColorPickerAndDragManager) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;

    std::string hostClip;
    tb.onSetClipboard = [&](const std::string& s) { hostClip = s; };
    tb.onGetClipboard = [&]() { return hostClip; };

    auto stub = [&](const char* sym) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };

    // Create a host window for List Manager & TextEdit drawing
    uint32_t wRect = mem.newPtr(8, true);
    mem.writeRect(wRect, {40, 40, 360, 460});
    uint32_t wTitle = mem.newPtr(16, true);
    mem.writePString(wTitle, "OS755Mgrs");
    uint32_t nwArgs[8] = {0, wRect, wTitle, 1, 0, 0xFFFFFFFFu, 1, 0};
    uint32_t winPtr = cpu.callTVector(stub("NewCWindow"), nwArgs, 8);
    ASSERT_NE(winPtr, 0u);
    uint32_t spArgs[1] = {winPtr};
    cpu.callTVector(stub("SetPort"), spArgs, 1);

    // 1. Full List Manager
    uint32_t rView = mem.newPtr(8, true), dBounds = mem.newPtr(8, true);
    mem.writeRect(rView, {10, 10, 110, 160});
    mem.writeRect(dBounds, {0, 0, 0, 1}); // 0 rows, 1 col
    uint32_t cSize = (16u << 16) | 150u;  // 16px tall, 150px wide
    mem.write32(cpu.gpr[1] + 56u, 1u);    // arg 8 (hasVScroll = true)
    uint32_t lnArgs[8] = {rView, dBounds, cSize, 0, winPtr, 1, 0, 0};
    uint32_t listH = cpu.callTVector(stub("LNew"), lnArgs, 8);
    ASSERT_NE(listH, 0u);

    uint32_t addArgs[3] = {3u, 0u, listH};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("LAddRow"), addArgs, 3)), 0);

    const char* labels[3] = {"Alpha", "Beta", "Gamma"};
    uint32_t cellBuf = mem.newPtr(32, true);
    for (int r = 0; r < 3; ++r) {
        size_t len = std::strlen(labels[r]);
        mem.writeBytes(cellBuf, labels[r], static_cast<uint32_t>(len));
        uint32_t cellKey = (static_cast<uint32_t>(r) << 16) | 0u;
        uint32_t scArgs[4] = {cellBuf, static_cast<uint32_t>(len), cellKey, listH};
        cpu.callTVector(stub("LSetCell"), scArgs, 4);
    }
    // Read back row 1 ("Beta") via LGetCell
    uint32_t outBuf = mem.newPtr(32, true), outLen = mem.newPtr(2, true);
    mem.write16(outLen, 32u);
    uint32_t gcArgs[4] = {outBuf, outLen, (1u << 16) | 0u, listH};
    cpu.callTVector(stub("LGetCell"), gcArgs, 4);
    EXPECT_EQ(mem.read16(outLen), 4u);
    char gotCell[8] = {};
    mem.readBytes(outBuf, gotCell, 4u);
    EXPECT_STREQ(gotCell, "Beta");

    // Click row 1 (y = 10 + 16 + 8 = 34, x = 40) -> selects row 1
    uint32_t clickPt = (34u << 16) | 40u;
    uint32_t lcArgs[3] = {clickPt, 0u, listH};
    cpu.callTVector(stub("LClick"), lcArgs, 3);

    uint32_t selCellPtr = mem.newPtr(4, true);
    mem.writePoint(selCellPtr, {0, 0});
    uint32_t gsArgs[3] = {1u, selCellPtr, listH};
    EXPECT_EQ(cpu.callTVector(stub("LGetSelect"), gsArgs, 3), 1u);
    MacPoint selPt = mem.readPoint(selCellPtr);
    EXPECT_EQ(selPt.v, 1);
    EXPECT_EQ(selPt.h, 0);

    uint32_t delArgs[3] = {1u, 0u, listH};
    cpu.callTVector(stub("LDelRow"), delArgs, 3);
    uint32_t dispList[1] = {listH};
    cpu.callTVector(stub("LDispose"), dispList, 1);

    // 2. Full PowerPC TextEdit
    uint32_t teRect = mem.newPtr(8, true);
    mem.writeRect(teRect, {130, 10, 240, 300});
    uint32_t tnArgs[2] = {teRect, teRect};
    uint32_t teH = cpu.callTVector(stub("TENew"), tnArgs, 2);
    ASSERT_NE(teH, 0u);

    const char* initTxt = "Hello PowerPC World";
    uint32_t txtPtr = mem.newPtr(64, true);
    mem.writeBytes(txtPtr, initTxt, static_cast<uint32_t>(std::strlen(initTxt)));
    uint32_t stArgs[3] = {txtPtr, static_cast<uint32_t>(std::strlen(initTxt)), teH};
    cpu.callTVector(stub("TESetText"), stArgs, 3);

    uint32_t actArgs[1] = {teH};
    cpu.callTVector(stub("TEActivate"), actArgs, 1);
    // Select "PowerPC" [6..13), copy to scrap/host clipboard, replace with "Mac", paste back!
    uint32_t ssArgs[3] = {6u, 13u, teH};
    cpu.callTVector(stub("TESetSelect"), ssArgs, 3);
    cpu.callTVector(stub("TECopy"), actArgs, 1);
    EXPECT_EQ(hostClip, "PowerPC");

    uint32_t updArgs[2] = {teRect, teH};
    cpu.callTVector(stub("TEUpdate"), updArgs, 2);
    uint32_t kArgs[2] = {'!', teH};
    cpu.callTVector(stub("TEKey"), kArgs, 2);
    cpu.callTVector(stub("TEPaste"), actArgs, 1);

    uint32_t hText = cpu.callTVector(stub("TEGetText"), actArgs, 1);
    ASSERT_NE(hText, 0u);
    uint32_t hSz = mem.getHandleSize(hText);
    std::string finalTe(hSz, '\0');
    mem.readBytes(mem.derefHandle(hText), &finalTe[0], hSz);
    EXPECT_EQ(finalTe, "Hello !PowerPC World");
    cpu.callTVector(stub("TEDispose"), actArgs, 1);

    // 3. AppleEvents Core (AECreateAppleEvent + AEPutParamPtr + AEGetParamPtr + AEInstallEventHandler + AEProcessAppleEvent)
    uint32_t aeLog = mem.newPtr(32, true);
    uint32_t aeCode = 0x061000u;
    // handler(r3=theEvent, r4=reply, r5=refCon): aeLog[0]=1, aeLog[4]=refCon, return 0
    emitProgram(mem, aeCode, {
        li(6, 1),
        stw(6, 0, 2),
        stw(5, 4, 2),
        li(3, 0),
        blr()
    });
    uint32_t aeTV = mem.newPtr(8, true);
    mem.write32(aeTV + 0u, aeCode);
    mem.write32(aeTV + 4u, aeLog);

    uint32_t aeUPP = tb.createRoutineDescriptor(aeTV, 0u);
    uint32_t instAE[5] = {fourCC("aevt"), fourCC("oapp"), aeUPP, 0x12345678u, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEInstallEventHandler"), instAE, 5)), 0);

    uint32_t aeDesc = mem.newPtr(8, true);
    uint32_t crAE[6] = {fourCC("aevt"), fourCC("odoc"), 0u, 0u, 0u, aeDesc};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AECreateAppleEvent"), crAE, 6)), 0);
    const char* docName = "ReadMe";
    mem.writeBytes(cellBuf, docName, 6u);
    uint32_t putP[5] = {aeDesc, fourCC("----"), fourCC("TEXT"), cellBuf, 6u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEPutParamPtr"), putP, 5)), 0);

    uint32_t outType = mem.newPtr(4, true), outAct = mem.newPtr(4, true);
    uint32_t getP[7] = {aeDesc, fourCC("----"), fourCC("TEXT"), outType, outBuf, 32u, outAct};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEGetParamPtr"), getP, 7)), 0);
    EXPECT_EQ(mem.read32(outAct), 6u);
    char gotDoc[8] = {};
    mem.readBytes(outBuf, gotDoc, 6u);
    EXPECT_STREQ(gotDoc, "ReadMe");

    // Process high-level EventRecord for ('aevt', 'oapp') -> calls our PPC handler TVector!
    uint32_t evRec = mem.newPtr(16, true);
    mem.write16(evRec + 0u, 23u);
    mem.write32(evRec + 2u, fourCC("aevt"));
    mem.write16(evRec + 10u, static_cast<uint16_t>(fourCC("oapp") >> 16));
    mem.write16(evRec + 12u, static_cast<uint16_t>(fourCC("oapp") & 0xFFFFu));
    uint32_t procAE[1] = {evRec};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEProcessAppleEvent"), procAE, 1)), 0);
    EXPECT_EQ(mem.read32(aeLog + 0u), 1u);
    EXPECT_EQ(mem.read32(aeLog + 4u), 0x12345678u);
    uint32_t dispAE[1] = {aeDesc};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEDisposeDesc"), dispAE, 1)), 0);

    // 4. Process Manager
    uint32_t psnCur = mem.newPtr(8, true), psnFront = mem.newPtr(8, true), sameOut = mem.newPtr(4, true);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetCurrentProcess"), &psnCur, 1)), 0);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetFrontProcess"), &psnFront, 1)), 0);
    uint32_t spmArgs[3] = {psnCur, psnFront, sameOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("SameProcess"), spmArgs, 3)), 0);
    EXPECT_EQ(mem.read8(sameOut), 1u);

    uint32_t pInfo = mem.newPtr(64, true), pName = mem.newPtr(36, true);
    mem.write32(pInfo + 0u, 60u);
    mem.write32(pInfo + 4u, pName);
    uint32_t gpiArgs[2] = {psnCur, pInfo};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetProcessInformation"), gpiArgs, 2)), 0);
    EXPECT_EQ(mem.read32(pInfo + 16u), fourCC("APPL"));
    EXPECT_GT(mem.read32(pInfo + 36u), 0u); // processFreeMem > 0

    // 5. Color Picker (GetColor)
    uint32_t inRGB = mem.newPtr(6, true), outRGB = mem.newPtr(6, true);
    mem.write16(inRGB + 0u, 0xAAAAu); mem.write16(inRGB + 2u, 0x5555u); mem.write16(inRGB + 4u, 0xFFFFu);
    uint32_t gcPArgs[4] = {0u, wTitle, inRGB, outRGB};
    EXPECT_EQ(cpu.callTVector(stub("GetColor"), gcPArgs, 4), 1u);
    EXPECT_EQ(mem.read16(outRGB + 0u), 0xAAAAu);
    EXPECT_EQ(mem.read16(outRGB + 4u), 0xFFFFu);

    // 6. Drag Manager (NewDrag + AddDragItemFlavor + GetFlavorData + InstallTracking/ReceiveHandler + TrackDrag)
    uint32_t dragRefOut = mem.newPtr(4, true);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NewDrag"), &dragRefOut, 1)), 0);
    uint32_t dragRef = mem.read32(dragRefOut);
    ASSERT_NE(dragRef, 0u);

    const char* dragPayload = "DragPayload";
    mem.writeBytes(cellBuf, dragPayload, 11u);
    uint32_t addFl[6] = {dragRef, 101u, fourCC("TEXT"), cellBuf, 11u, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AddDragItemFlavor"), addFl, 6)), 0);

    uint32_t cntOut = mem.newPtr(2, true);
    uint32_t cntArgs[2] = {dragRef, cntOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("CountDragItems"), cntArgs, 2)), 0);
    EXPECT_EQ(mem.read16(cntOut), 1u);

    uint32_t flSzOut = mem.newPtr(4, true);
    uint32_t gfsArgs[4] = {dragRef, 101u, fourCC("TEXT"), flSzOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetFlavorDataSize"), gfsArgs, 4)), 0);
    EXPECT_EQ(mem.read32(flSzOut), 11u);

    uint32_t dragLog = mem.newPtr(32, true);
    uint32_t trkCode = 0x061100u;
    // track(r3=msg, r4=win, r5=refCon, r6=drag): dragLog[0] += 1; return 0
    emitProgram(mem, trkCode, {
        lwz(7, 0, 2), addi(7, 7, 1), stw(7, 0, 2), li(3, 0), blr()
    });
    uint32_t rcvCode = 0x061140u;
    // receive(r3=win, r4=refCon, r5=drag): dragLog[4] = drag; return 0
    emitProgram(mem, rcvCode, {
        stw(5, 4, 2), li(3, 0), blr()
    });
    uint32_t trkTV = mem.newPtr(8, true), rcvTV = mem.newPtr(8, true);
    mem.write32(trkTV + 0u, trkCode); mem.write32(trkTV + 4u, dragLog);
    mem.write32(rcvTV + 0u, rcvCode); mem.write32(rcvTV + 4u, dragLog);

    uint32_t trkUPP = tb.createRoutineDescriptor(trkTV, 0u);
    uint32_t rcvUPP = tb.createRoutineDescriptor(rcvTV, 0u);
    uint32_t itArgs[3] = {trkUPP, winPtr, 0u};
    uint32_t irArgs[3] = {rcvUPP, winPtr, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InstallTrackingHandler"), itArgs, 3)), 0);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InstallReceiveHandler"), irArgs, 3)), 0);

    uint32_t tdArgs[3] = {dragRef, evRec, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("TrackDrag"), tdArgs, 3)), 0);
    EXPECT_EQ(mem.read32(dragLog + 0u), 3u); // Enter + InWindow + Leave!
    EXPECT_EQ(mem.read32(dragLog + 4u), dragRef);

    uint32_t ddArgs[1] = {dragRef};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DisposeDrag"), ddArgs, 1)), 0);
}

TEST(PPCToolboxTest, PPCCPUBreakpointsStepOverDisassemblyAndMacWebReload) {
    using namespace ppc_asm;
    // 1. PowerPC CPU Breakpoints, Step Over (across bl), and Disassembler
    {
        Memory mem;
        PPCCPU cpu(mem);
        const uint32_t base = 0x050000u;
        // +0:  mflr r20
        // +4:  li r3, 10
        // +8:  bl +20 (callee at +28)
        // +12: addi r3, r3, 5   <-- breakpoint target & stepOver landing site!
        // +16: mtlr r20
        // +20: blr
        // +24: nop
        // +28: addi r3, r3, 32  (callee)
        // +32: blr
        emitProgram(mem, base, {
            mflr(20),
            li(3, 10),
            b(20, true),
            addi(3, 3, 5),
            mtlr(20),
            blr(),
            nop(),
            addi(3, 3, 32),
            blr()
        });
        cpu.pc = base;
        cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;

        // Disassembler check
        EXPECT_NE(PPCCPU::disassemble(mem.read32(base + 4u), base + 4u).find("li"), std::string::npos);
        EXPECT_NE(PPCCPU::disassemble(mem.read32(base + 8u), base + 8u).find("bl"), std::string::npos);
        EXPECT_NE(PPCCPU::disassemble(mem.read32(base + 20u), base + 20u).find("blr"), std::string::npos);

        // Step 2 instructions (mflr r20; li r3, 10) -> now parked on `bl +20`
        EXPECT_TRUE(cpu.step());
        EXPECT_TRUE(cpu.step());
        EXPECT_EQ(cpu.pc, base + 8u);
        EXPECT_EQ(cpu.gpr[3], 10u);
        EXPECT_TRUE(cpu.isCallInstruction(mem.read32(cpu.pc)));

        // Step Over `bl +20`: executes entire callee and stops right at base + 12!
        EXPECT_TRUE(cpu.stepOver(1000u));
        EXPECT_EQ(cpu.pc, base + 12u);
        EXPECT_EQ(cpu.gpr[3], 42u);

        // Re-run with explicit PC breakpoint at base + 12
        cpu.pc = base;
        cpu.gpr[3] = 0u;
        cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
        cpu.addBreakpoint(base + 12u);
        EXPECT_TRUE(cpu.hasBreakpoint(base + 12u));
        cpu.run(1000u);
        EXPECT_TRUE(cpu.hitBreakpoint);
        EXPECT_EQ(cpu.lastBreakpointPc, base + 12u);
        EXPECT_EQ(cpu.pc, base + 12u);
        EXPECT_EQ(cpu.gpr[3], 42u);

        // Toggle removes breakpoint; resuming completes cleanly!
        cpu.toggleBreakpoint(base + 12u);
        EXPECT_FALSE(cpu.hasBreakpoint(base + 12u));
        cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000u);
        EXPECT_FALSE(cpu.hitBreakpoint);
        EXPECT_EQ(cpu.gpr[3], 47u);
    }

    // 2. MacWeb (PPC) Toolbar Reload Button & Cmd+R (P0 #113)
    {
        std::vector<uint8_t> dataFork;
        ResourceFork rsrc;
        ASSERT_TRUE(buildMacWebPPCApp(dataFork, rsrc));

        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        WebEngine web(qd);
        PPCToolbox tb(mem, cpu, qd);
        tb.setWebEngine(&web);

        std::string err;
        ASSERT_TRUE(tb.launchApplication("MacWeb (PPC)", dataFork, rsrc, err)) << err;
        for (int i = 0; i < 4; ++i) tb.tickFrame(300000u);

        // Load a page with an interactive JS change; clicking Reload should re-render the fresh page cleanly
        web.loadHtml("about:jstest", "<html><body><p>Reload Test</p></body></html>", true);
        tb.tickFrame(300000u);

        uint32_t winPtr = mem.read32(lm::WindowList);
        ASSERT_NE(winPtr, 0u);
        MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);

        // Click the visible Reload button in toolbar (localX in [86..138), localY < 22)
        int relX = cont.left + 112;
        int relY = cont.top + 11;
        tb.postMouseDown(relX, relY);
        tb.tickFrame(300000u);
        tb.postMouseUp(relX, relY);
        tb.tickFrame(300000u);
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());

        // Also test Cmd+R shortcut
        tb.postKeyDown('r', 0x0F, 0x0100u);
        tb.tickFrame(300000u);
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());

        // Verify Reload was actually wired via WebReload import (callCount >= 2!)
        uint64_t reloadCalls = 0;
        for (const auto& imp : tb.loadedImports()) {
            if (imp.symbol == "WebReload") reloadCalls = imp.callCount;
        }
        EXPECT_GE(reloadCalls, 2u);
    }
}

TEST(PPCToolboxTest, MandelbrotPPCFPUShowcaseZoomPaletteResetAndQuickDrawBounceDemos) {
    // 1. Mandelbrot (PPC): genuine 32-bit BE PowerPC PEF FPU fractal showcase!
    {
        std::vector<uint8_t> dataFork;
        ResourceFork rsrc;
        ASSERT_TRUE(buildMandelbrotPPCApp(dataFork, rsrc));
        EXPECT_TRUE(PEFLoader::isPEF(dataFork.data(), dataFork.size()));
        CfrgMember cfrg{};
        EXPECT_TRUE(PEFLoader::findPowerPCApp(rsrc, cfrg));
        EXPECT_NE(rsrc.find(fourCC("HRES"), 0), nullptr);

        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        PPCToolbox tb(mem, cpu, qd);

        std::string err;
        ASSERT_TRUE(tb.launchApplication("Mandelbrot (PPC)", dataFork, rsrc, err)) << err;
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
        EXPECT_TRUE(tb.missingImports().empty());

        // Pump enough cycles for the full 320x240 IEEE-754 FPU render pass to complete & blit
        for (int i = 0; i < 15; ++i) tb.tickFrame(4000000u);
        ASSERT_TRUE(tb.isAppRunning());
        ASSERT_FALSE(tb.isAppCrashed());

        uint32_t winPtr = mem.read32(lm::WindowList);
        ASSERT_NE(winPtr, 0u);
        MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
        const uint8_t* cfb = qd.colorFramebuffer();
        ASSERT_NE(cfb, nullptr);

        // Scan fractal viewport for colorful exterior gradient + dark Mandelbrot cardioid interior!
        auto sampleViewport = [&](int& darkPx, int& brightColorPx, uint64_t& checksum) {
            darkPx = 0;
            brightColorPx = 0;
            checksum = 0;
            std::unordered_map<uint32_t, int> uniq;
            for (int y = cont.top + 30; y < cont.bottom - 24; y += 2) {
                for (int x = cont.left + 8; x < cont.right - 8; x += 2) {
                    size_t idx = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
                    uint8_t r = cfb[idx + 0], g = cfb[idx + 1], b = cfb[idx + 2];
                    uint32_t rgb = (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
                    uniq[rgb]++;
                    checksum = checksum * 1315423911ull + rgb + 1ull;
                    if (r < 16 && g < 16 && b < 16) ++darkPx;
                    if (std::abs(int(r) - int(g)) > 40 || std::abs(int(r) - int(b)) > 40 || std::abs(int(g) - int(b)) > 40) {
                        ++brightColorPx;
                    }
                }
            }
            return static_cast<int>(uniq.size());
        };

        int dark1 = 0, color1 = 0;
        uint64_t hash1 = 0;
        int uniq1 = sampleViewport(dark1, color1, hash1);
        EXPECT_GT(uniq1, 16);        // Rich smooth gradient palette!
        EXPECT_GT(dark1, 500);       // Mandelbrot cardioid interior (black)!
        EXPECT_GT(color1, 2000);     // Vibrant RGB24 exterior!

        // Press 'P' -> instant palette cycle changes RGB colors!
        tb.postKeyDown('p', 0x23, 0);
        for (int i = 0; i < 4; ++i) tb.tickFrame(2000000u);
        int dark2 = 0, color2 = 0;
        uint64_t hash2 = 0;
        int uniq2 = sampleViewport(dark2, color2, hash2);
        EXPECT_GT(uniq2, 16);
        EXPECT_NE(hash2, hash1);

        // Click to zoom 2x into Seahorse Valley (x ~ 35% across viewport, y ~ 40%)
        int zoomX = cont.left + cont.width() * 35 / 100;
        int zoomY = cont.top + 28 + (cont.height() - 52) * 40 / 100;
        tb.postMouseDown(zoomX, zoomY);
        tb.postMouseUp(zoomX, zoomY);
        for (int i = 0; i < 15; ++i) tb.tickFrame(4000000u);
        int dark3 = 0, color3 = 0;
        uint64_t hash3 = 0;
        sampleViewport(dark3, color3, hash3);
        EXPECT_NE(hash3, hash2);

        // Press 'R' to reset, then 'Q' to exit cleanly!
        tb.postKeyDown('r', 0x0F, 0);
        for (int i = 0; i < 10; ++i) tb.tickFrame(4000000u);
        tb.postKeyDown('q', 0x0C, 0);
        for (int i = 0; i < 4; ++i) tb.tickFrame(500000u);
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
    }

    // 2. QuickDraw (PPC) Styled Text & Color Shapes showcase demo
    {
        std::vector<uint8_t> dataFork;
        ResourceFork rsrc;
        ASSERT_TRUE(buildQuickDrawPPCApp(dataFork, rsrc));
        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        PPCToolbox tb(mem, cpu, qd);
        std::string err;
        ASSERT_TRUE(tb.launchApplication("QuickDraw (PPC)", dataFork, rsrc, err)) << err;
        EXPECT_TRUE(tb.missingImports().empty());
        for (int i = 0; i < 6; ++i) tb.tickFrame(1000000u);
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
        tb.postKeyDown('q', 0x0C, 0);
        for (int i = 0; i < 4; ++i) tb.tickFrame(500000u);
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
    }

    // 3. Bounce (PPC) 60 FPS animation showcase demo
    {
        std::vector<uint8_t> dataFork;
        ResourceFork rsrc;
        ASSERT_TRUE(buildBouncePPCApp(dataFork, rsrc));
        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        PPCToolbox tb(mem, cpu, qd);
        std::string err;
        ASSERT_TRUE(tb.launchApplication("Bounce (PPC)", dataFork, rsrc, err)) << err;
        EXPECT_TRUE(tb.missingImports().empty());
        for (int i = 0; i < 8; ++i) tb.tickFrame(1000000u);
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
        tb.postKeyDown('q', 0x0C, 0);
        for (int i = 0; i < 4; ++i) tb.tickFrame(500000u);
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
    }
}

// =========================================================================
// Sprint 5 Tests: PPC Data Watchpoints, OpenCPicture Recording & Replay,
//                 Component Manager, Printing Manager, Sound & StdC/MathLib
// =========================================================================

TEST(PPCToolboxTest, PPCCPUDataWatchpointsAndZeroOverhead) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    const uint32_t base  = 0x050000u;
    const uint32_t watch = 0x060200u;
    mem.write32(watch, 0x11112222u);

    // +0:  lis r4, 0x0006
    // +4:  ori r4, r4, 0x0200       (r4 = 0x060200)
    // +8:  lis r5, 0xCAFE
    // +12: ori r5, r5, 0xBABE       (r5 = 0xCAFEBABE)
    // +16: stw r5, 0(r4)            <-- mutates watched word!
    // +20: li r3, 77                <-- CPU must pause right here BEFORE executing li r3, 77!
    // +24: addi r5, r5, 1
    // +28: stw r5, 0(r4)            <-- 2nd mutation tested via single-step!
    // +32: blr
    emitProgram(mem, base, {
        lis(4, 0x0006),
        ori(4, 4, 0x0200),
        lis(5, static_cast<int16_t>(0xCAFE)),
        ori(5, 5, 0xBABE),
        stw(5, 0, 4),
        li(3, 77),
        addi(5, 5, 1),
        stw(5, 0, 4),
        blr()
    });
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.gpr[3] = 0u;
    cpu.addWatchpoint(watch);
    ASSERT_TRUE(cpu.hasWatchpoint(watch));
    ASSERT_EQ(cpu.watchpoints().size(), 1u);

    cpu.run(1000u);
    EXPECT_TRUE(cpu.hitWatchpoint);
    EXPECT_EQ(cpu.lastWatchpointAddr, watch);
    EXPECT_EQ(cpu.lastWatchpointOldVal, 0x11112222u);
    EXPECT_EQ(cpu.lastWatchpointNewVal, 0xCAFEBABEu);
    EXPECT_EQ(cpu.pc, base + 20u);
    EXPECT_EQ(cpu.gpr[3], 0u); // Stopped BEFORE executing li r3, 77!

    // Step over li r3, 77 and addi r5, r5, 1 -> no watchpoint hit yet
    cpu.step();
    EXPECT_FALSE(cpu.hitWatchpoint);
    EXPECT_EQ(cpu.gpr[3], 77u);
    cpu.step();
    EXPECT_FALSE(cpu.hitWatchpoint);

    // Step over second stw r5, 0(r4) -> watchpoint fires on step() too!
    cpu.step();
    EXPECT_TRUE(cpu.hitWatchpoint);
    EXPECT_EQ(cpu.lastWatchpointOldVal, 0xCAFEBABEu);
    EXPECT_EQ(cpu.lastWatchpointNewVal, 0xCAFEBABFu);

    // Removing watchpoint lets program finish cleanly via fast zero-overhead path
    cpu.removeWatchpoint(watch);
    EXPECT_TRUE(cpu.watchpoints().empty());
    cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000u);
    EXPECT_FALSE(cpu.hitWatchpoint);
    EXPECT_EQ(cpu.pc, PPCCPU::CALLBACK_RETURN_ADDR);
}

TEST(PPCToolboxTest, PPCOpenCPictureRecordingAndDrawPictureReplay) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;

    auto stub = [&](const char* sym) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };

    uint32_t wRect = mem.newPtr(8, true), wTitle = mem.newPtr(16, true);
    mem.writeRect(wRect, {20, 20, 420, 520});
    mem.writePString(wTitle, "PicRec");
    uint32_t nwArgs[8] = {0, wRect, wTitle, 1, 0, 0xFFFFFFFFu, 1, 0};
    uint32_t winPtr = cpu.callTVector(stub("NewCWindow"), nwArgs, 8);
    ASSERT_NE(winPtr, 0u);
    cpu.callTVector(stub("SetPort"), &winPtr, 1);
    qd.clearScreen(false);

    // OpenCPicture with OpenCPicParams {srcRect={0,0,120,200}, hRes=72, vRes=72, version=-2}
    uint32_t params = mem.newPtr(24, true);
    mem.writeRect(params + 0u, {0, 0, 120, 200});
    mem.write32(params + 8u, 0x00480000u);
    mem.write32(params + 12u, 0x00480000u);
    mem.write16(params + 16u, 0xFFFEu);
    uint32_t picH = cpu.callTVector(stub("OpenCPicture"), &params, 1);
    ASSERT_NE(picH, 0u);

    uint32_t rgbPtr = mem.newPtr(6, true), rPtr = mem.newPtr(8, true), sPtr = mem.newPtr(32, true);
    // Paint red rect inside picture (must NOT paint directly to screen during recording!)
    mem.write16(rgbPtr + 0u, 0xFFFFu); mem.write16(rgbPtr + 2u, 0x0000u); mem.write16(rgbPtr + 4u, 0x0000u);
    cpu.callTVector(stub("RGBForeColor"), &rgbPtr, 1);
    mem.writeRect(rPtr, {10, 10, 50, 80});
    cpu.callTVector(stub("PaintRect"), &rPtr, 1);

    // Paint blue oval inside picture
    mem.write16(rgbPtr + 0u, 0x0000u); mem.write16(rgbPtr + 2u, 0x0000u); mem.write16(rgbPtr + 4u, 0xFFFFu);
    cpu.callTVector(stub("RGBForeColor"), &rgbPtr, 1);
    mem.writeRect(rPtr, {10, 100, 60, 170});
    cpu.callTVector(stub("PaintOval"), &rPtr, 1);

    // Draw bold text inside picture
    mem.write16(rgbPtr + 0u, 0u); mem.write16(rgbPtr + 2u, 0u); mem.write16(rgbPtr + 4u, 0u);
    cpu.callTVector(stub("RGBForeColor"), &rgbPtr, 1);
    uint32_t tfBold = STYLE_BOLD;
    cpu.callTVector(stub("TextFace"), &tfBold, 1);
    uint32_t mvArgs[2] = {16u, 90u};
    cpu.callTVector(stub("MoveTo"), mvArgs, 2);
    mem.writePString(sPtr, "PPC OpenCPicture!");
    cpu.callTVector(stub("DrawString"), &sPtr, 1);

    cpu.callTVector(stub("ClosePicture"), nullptr, 0);

    // Screen at local (30,30) -> global (50,50) must still be untouched white (0) before DrawPicture!
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 50 * 640 + 50), 0u);

    // Now replay recorded PICT v2 at local {80, 60, 200, 260} -> global {100, 80, 220, 280}!
    uint32_t dstR = mem.newPtr(8, true);
    mem.writeRect(dstR, {80, 60, 200, 260});
    uint32_t dpArgs[2] = {picH, dstR};
    cpu.callTVector(stub("DrawPicture"), dpArgs, 2);

    uint8_t redIdx  = static_cast<uint8_t>(tb.colorQD().color2Index({0xFFFF, 0x0000, 0x0000}));
    uint8_t blueIdx = static_cast<uint8_t>(tb.colorQD().color2Index({0x0000, 0x0000, 0xFFFF}));
    // Red rect maps to global y=110..150, x=90..160
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 125 * 640 + 115), redIdx);
    // Blue oval center maps to global y=135, x=215
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 135 * 640 + 215), blueIdx);

    cpu.callTVector(stub("KillPicture"), &picH, 1);
}

TEST(PPCToolboxTest, PPCComponentManagerPrintingManagerSoundVolumeAndStdCMathLib) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;

    auto stub = [&](const char* lib, const char* sym) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub(lib, sym, nullptr, &tv);
        return tv;
    };

    // 1. Component Manager
    uint32_t zeroArg = 0u;
    int32_t allCnt = static_cast<int32_t>(cpu.callTVector(stub("InterfaceLib", "CountComponents"), &zeroArg, 1));
    EXPECT_GE(allCnt, 8);

    uint32_t cdFilter = mem.newPtr(20, true);
    mem.write32(cdFilter + 0u, fourCC("sdec"));
    int32_t sdecCnt = static_cast<int32_t>(cpu.callTVector(stub("InterfaceLib", "CountComponents"), &cdFilter, 1));
    EXPECT_GE(sdecCnt, 3);

    uint32_t fnArgs[2] = {0u, cdFilter};
    uint32_t comp1 = cpu.callTVector(stub("InterfaceLib", "FindNextComponent"), fnArgs, 2);
    ASSERT_NE(comp1, 0u);
    fnArgs[0] = comp1;
    uint32_t comp2 = cpu.callTVector(stub("InterfaceLib", "FindNextComponent"), fnArgs, 2);
    EXPECT_NE(comp2, 0u);
    EXPECT_NE(comp2, comp1);

    uint32_t odcArgs[2] = {fourCC("sdec"), fourCC("ima4")};
    uint32_t inst = cpu.callTVector(stub("InterfaceLib", "OpenDefaultComponent"), odcArgs, 2);
    ASSERT_NE(inst, 0u);

    uint32_t outCd = mem.newPtr(20, true);
    uint32_t nameH = mem.newHandle(4, true), infoH = mem.newHandle(4, true);
    uint32_t gciArgs[5] = {inst, outCd, nameH, infoH, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "GetComponentInfo"), gciArgs, 5)), 0);
    EXPECT_EQ(mem.read32(outCd + 0u), fourCC("sdec"));
    EXPECT_EQ(mem.read32(outCd + 4u), fourCC("ima4"));
    EXPECT_EQ(mem.readPString(mem.derefHandle(nameH)), "IMA4 Sound Decompressor");

    uint32_t stoArgs[2] = {inst, 0x00123456u};
    cpu.callTVector(stub("InterfaceLib", "SetComponentInstanceStorage"), stoArgs, 2);
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "GetComponentInstanceStorage"), &inst, 1), 0x00123456u);

    uint32_t cfiArgs[2] = {inst, static_cast<uint32_t>(static_cast<int32_t>(-3))}; // kComponentCanDoSelect
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "ComponentFunctionImplemented"), cfiArgs, 2), 1u);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "CloseComponent"), &inst, 1)), 0);

    // 2. Printing Manager
    cpu.callTVector(stub("InterfaceLib", "PrOpen"), nullptr, 0);
    uint32_t prH = mem.newHandle(120u, true);
    cpu.callTVector(stub("InterfaceLib", "PrintDefault"), &prH, 1);
    EXPECT_EQ(mem.read16(mem.derefHandle(prH) + 2u), 72u);
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "PrValidate"), &prH, 1), 0u);
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "PrStlDialog"), &prH, 1), 1u);
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "PrJobDialog"), &prH, 1), 1u);
    uint32_t docArgs[3] = {prH, 0u, 0u};
    uint32_t prPort = cpu.callTVector(stub("InterfaceLib", "PrOpenDoc"), docArgs, 3);
    EXPECT_NE(prPort, 0u);
    uint32_t pgArgs[2] = {prPort, 0u};
    cpu.callTVector(stub("InterfaceLib", "PrOpenPage"), pgArgs, 2);
    cpu.callTVector(stub("InterfaceLib", "PrClosePage"), &prPort, 1);
    cpu.callTVector(stub("InterfaceLib", "PrCloseDoc"), &prPort, 1);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "PrError"), nullptr, 0)), 0);
    cpu.callTVector(stub("InterfaceLib", "PrClose"), nullptr, 0);

    // 3. Sound Volume & SysBeep State
    uint32_t volOut = mem.newPtr(4, true), beepOut = mem.newPtr(2, true);
    uint32_t newVol = 0x00800080u;
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "SetDefaultOutputVolume"), &newVol, 1)), 0);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "GetDefaultOutputVolume"), &volOut, 1)), 0);
    EXPECT_EQ(mem.read32(volOut), 0x00800080u);

    uint32_t beepOff = 0u;
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "SndSetSysBeepState"), &beepOff, 1)), 0);
    cpu.callTVector(stub("InterfaceLib", "SndGetSysBeepState"), &beepOut, 1);
    EXPECT_EQ(mem.read16(beepOut), 0u);

    // 4. Expanded StdCLib (strtoll / strtoull / strtod / snprintf / sscanf) & MathLib
    uint32_t sBuf = mem.newPtr(64, true), endPtr = mem.newPtr(4, true);
    tb.writeCString(sBuf, "-9876543210987");
    uint32_t sllArgs[3] = {sBuf, endPtr, 10u};
    uint32_t r4Lo = 0u;
    uint32_t r3Hi = cpu.callTVector(stub("StdCLib", "strtoll"), sllArgs, 3, 5000000u, &r4Lo);
    int64_t gotSigned64 = static_cast<int64_t>((static_cast<uint64_t>(r3Hi) << 32) | r4Lo);
    EXPECT_EQ(gotSigned64, -9876543210987LL);

    tb.writeCString(sBuf, "0x123456789ABCDEF0");
    uint32_t sullArgs[3] = {sBuf, endPtr, 16u};
    r4Lo = 0u;
    r3Hi = cpu.callTVector(stub("StdCLib", "strtoull"), sullArgs, 3, 5000000u, &r4Lo);
    uint64_t gotUnsigned64 = (static_cast<uint64_t>(r3Hi) << 32) | r4Lo;
    EXPECT_EQ(gotUnsigned64, 0x123456789ABCDEF0ULL);

    tb.writeCString(sBuf, "3.14159265");
    uint32_t sdArgs[2] = {sBuf, endPtr};
    cpu.callTVector(stub("StdCLib", "strtod"), sdArgs, 2);
    EXPECT_NEAR(cpu.fpr[1], 3.14159265, 1e-8);

    // MathLib double ops (f1, f2 -> f1)
    auto callMath1 = [&](const char* sym, double x) -> double {
        uint32_t tv = stub("MathLib", sym);
        cpu.fpr[1] = x;
        cpu.callTVector(tv, nullptr, 0);
        return cpu.fpr[1];
    };
    auto callMath2 = [&](const char* sym, double x, double y) -> double {
        uint32_t tv = stub("MathLib", sym);
        cpu.fpr[1] = x;
        cpu.fpr[2] = y;
        cpu.callTVector(tv, nullptr, 0);
        return cpu.fpr[1];
    };
    EXPECT_NEAR(callMath2("fmod", 5.5, 2.0), 1.5, 1e-9);
    EXPECT_NEAR(callMath2("hypot", 3.0, 4.0), 5.0, 1e-9);
    EXPECT_NEAR(callMath1("cbrt", 27.0), 3.0, 1e-9);
    EXPECT_NEAR(callMath2("atan2", 1.0, 1.0), 0.78539816339, 1e-6);
    EXPECT_NEAR(callMath1("sinh", 0.0), 0.0, 1e-9);
    EXPECT_NEAR(callMath1("cosh", 0.0), 1.0, 1e-9);
    EXPECT_NEAR(callMath1("tanh", 1.0), std::tanh(1.0), 1e-9);
    EXPECT_NEAR(callMath1("exp2", 10.0), 1024.0, 1e-9);
}

TEST(PPCToolboxTest, PPCCPUDebuggerStepYieldStepOverStepOutAndStubReturn) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });

    // Register a yielding WaitNextEvent CFM stub [sc; blr; 'STUB'; id]
    uint32_t wneStub = 0u, wneTV = 0u;
    tb.registerImportStub("InterfaceLib", "WaitNextEvent", &wneStub, &wneTV);
    ASSERT_NE(wneStub, 0u);
    ASSERT_EQ(mem.read32(wneStub + 4u), 0x4E800020u); // blr
    ASSERT_EQ(mem.read32(wneStub + 8u), PPCCPU::STUB_MAGIC);

    // Program layout at 0x050000:
    //   +0:  mflr r20
    //   +4:  li r3, 0xFFFF        (eventMask)
    //   +8:  lis r4, 0x0006       (evtPtr = 0x060000)
    //   +12: li r5, 1             (sleep = 1 -> triggers WaitNextEvent cooperative yield!)
    //   +16: li r6, 0
    //   +20: lis r12, hi(wneStub)
    //   +24: ori r12, r12, lo(wneStub)
    //   +28: mtctr r12
    //   +32: bctrl                <-- calls WaitNextEvent stub (yields!)
    //   +36: addi r21, r21, 1     <-- app code right after WaitNextEvent!
    //   +40: bl +16 (sub at +56)
    //   +44: addi r21, r21, 10
    //   +48: mtlr r20
    //   +52: blr
    //   sub (+56):
    //   +56: addi r21, r21, 100
    //   +60: addi r21, r21, 200
    //   +64: blr
    const uint32_t base = 0x050000u;
    emitProgram(mem, base, {
        mflr(20),
        li(3, -1),
        lis(4, 0x0006),
        li(5, 1),
        li(6, 0),
        lis(12, static_cast<int16_t>(wneStub >> 16)),
        ori(12, 12, static_cast<uint16_t>(wneStub & 0xFFFFu)),
        mtctr(12),
        bctrl(),
        addi(21, 21, 1),
        b(16, true),
        addi(21, 21, 10),
        mtlr(20),
        blr(),
        addi(21, 21, 100),
        addi(21, 21, 200),
        blr()
    });

    // (a) Run until WaitNextEvent yields: PC MUST return cleanly to app code (base+36),
    //     NOT remain stranded at synthetic stub `blr` (wneStub+4)!
    cpu.pc = base;
    cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu.gpr[21] = 0u;
    cpu.run(1000u);
    EXPECT_TRUE(cpu.yieldRequested);
    EXPECT_EQ(cpu.pc, base + 36u); // Cleanly back in real app code!

    // (b) Even with yieldRequested == true (post-WaitNextEvent frame boundary),
    //     PPCCPU::step() MUST clear yieldRequested and advance PC by 1 instruction!
    uint32_t stepped = cpu.step();
    EXPECT_EQ(stepped, 1u);
    EXPECT_EQ(cpu.pc, base + 40u);
    EXPECT_EQ(cpu.gpr[21], 1u);

    // (c) PPCCPU::stepOver() across `bctrl` calling a yielding WaitNextEvent stub
    //     MUST complete and land cleanly at callPc + 4 (never hang inside the stub)!
    cpu.pc = base + 32u; // parked on `bctrl` (with CTR == wneStub, r3..r6 intact)
    cpu.yieldRequested = true; // Even if previously yielded!
    uint32_t ov = cpu.stepOver(10000u);
    EXPECT_GT(ov, 0u);
    EXPECT_EQ(cpu.pc, base + 36u);
    EXPECT_FALSE(cpu.hitBreakpoint);

    // (d) Step into `bl sub` (base + 40 -> base + 56), then stepOut() returns cleanly to base + 44!
    cpu.pc = base + 40u;
    EXPECT_EQ(cpu.step(), 1u);
    EXPECT_EQ(cpu.pc, base + 56u); // Inside sub
    EXPECT_EQ(cpu.step(), 1u);
    EXPECT_EQ(cpu.pc, base + 60u);
    EXPECT_EQ(cpu.gpr[21], 101u);
    uint32_t outInsns = cpu.stepOut(1000u);
    EXPECT_GE(outInsns, 2u);
    EXPECT_EQ(cpu.pc, base + 44u); // Returned cleanly to caller!
    EXPECT_EQ(cpu.gpr[21], 301u);
    EXPECT_FALSE(cpu.hitBreakpoint);
}

TEST(PPCToolboxTest, MacWebPPCCursorIBeamUrlCaretHighlightCmdLCmdACmdVPaste) {
    // 1. Verify upgraded I-Beam cursor mask has a full 1px white outline around stem & serifs
    const MacCursor& ib = QuickDraw::standardCursor(CURSOR_IBEAM);
    EXPECT_NE(ib.data[7], 0u);
    EXPECT_NE(static_cast<uint16_t>(ib.mask[7] & ~ib.data[7]), 0u); // White outline flanking vertical stem!
    EXPECT_NE(static_cast<uint16_t>(ib.mask[0] & ~ib.data[0]), 0u); // White outline around top serif!

    // 2. Launch genuine native PowerPC MacWeb (PPC) PEF app
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildMacWebPPCApp(dataFork, rsrc));

    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setHiResMode(true);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string hostClipboard;
    tb.onSetClipboard = [&](const std::string& s) { hostClipboard = s; };
    tb.onGetClipboard = [&]() -> std::string { return hostClipboard; };

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MacWeb (PPC)", dataFork, rsrc, err)) << err;
    EXPECT_TRUE(tb.missingImports().empty());
    for (int i = 0; i < 4; ++i) tb.tickFrame(300000u);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(tb.isAppCrashed());
    EXPECT_FALSE(tb.isCursorHidden());
    EXPECT_EQ(tb.activeCustomCursor(), nullptr);
    EXPECT_EQ(tb.activeColorCursor(), nullptr);

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    const uint8_t* cfb = qd.colorFramebuffer();
    ASSERT_NE(cfb, nullptr);

    // 3. Cursor shape transitions: Arrow on toolbar/title bar, I-Beam on full URL bar, never stuck!
    tb.postMouseMove(cont.left + 110, cont.top + 10, false); // Toolbar
    EXPECT_FALSE(tb.isOverSelectableText());

    tb.postMouseMove(cont.left + 120, cont.top + 30, false); // URL bar (22 <= ly < 42)
    EXPECT_TRUE(tb.isOverSelectableText());

    tb.postMouseMove(cont.left + 120, cont.top - 10, false); // Title bar above window
    EXPECT_FALSE(tb.isOverSelectableText());

    // Load selectable text in viewport -> verify I-Beam in viewport clears immediately upon moving back to toolbar!
    web.loadHtml("about:home", "<html><body><p style='font-size:16px'>Selectable Classic Mac Text Line</p></body></html>", false);
    for (int i = 0; i < 3; ++i) tb.tickFrame(300000u);
    bool sawViewportIBeam = false;
    for (int vy = 48; vy < 140 && !sawViewportIBeam; vy += 4) {
        for (int vx = 16; vx < 260 && !sawViewportIBeam; vx += 8) {
            tb.postMouseMove(cont.left + vx, cont.top + vy, false);
            if (tb.isOverSelectableText()) sawViewportIBeam = true;
        }
    }
    EXPECT_TRUE(sawViewportIBeam);
    // Move directly back to toolbar -> MUST snap cleanly back to Arrow (not stuck as I-Beam)!
    tb.postMouseMove(cont.left + 60, cont.top + 10, false);
    EXPECT_FALSE(tb.isOverSelectableText());

    auto countColorPixels = [&](int lx0, int ly0, int lx1, int ly1, uint8_t tr, uint8_t tg, uint8_t tbB) {
        int cnt = 0;
        for (int ly = ly0; ly < ly1; ++ly) {
            for (int lx = lx0; lx < lx1; ++lx) {
                int gx = cont.left + lx;
                int gy = cont.top + ly;
                size_t idx = (static_cast<size_t>(gy) * 1024u + static_cast<size_t>(gx)) * 3u;
                if (cfb[idx + 0] == tr && cfb[idx + 1] == tg && cfb[idx + 2] == tbB) ++cnt;
            }
        }
        return cnt;
    };

    // Unfocused URL bar has no blue focus ring (#0066FF) and no soft-blue highlight (#B0D2FF)
    EXPECT_EQ(countColorPixels(4, 23, cont.width() - 4, 39, 0, 102, 255), 0);
    EXPECT_EQ(countColorPixels(6, 25, cont.width() - 6, 37, 176, 210, 255), 0);

    // 4. Click URL bar -> crisp 2px blue focus border (#0066FF) + solid black vertical caret '|' at end of "about:home"
    tb.postMouseDown(cont.left + 120, cont.top + 30);
    tb.tickFrame(300000u);
    tb.postMouseUp(cont.left + 120, cont.top + 30);
    tb.tickFrame(300000u);

    EXPECT_GT(countColorPixels(4, 23, cont.width() - 4, 39, 0, 102, 255), 400); // 2px blue border all around!
    int urlWidth = QuickDraw::styledStringWidth(3, "about:home", 0);
    int caretX = 8 + urlWidth + 1;
    // Vertical caret is 2px wide x 11px tall (y = 25..35) -> at least 20 crisp black pixels right at caretX!
    EXPECT_GE(countColorPixels(caretX, 25, caretX + 2, 36, 0, 0, 0), 20);

    // 5. Cmd+A selects all URL text -> soft Mac OS 7.5.5 selection blue (#B0D2FF) fills behind text & hides caret!
    tb.postKeyDown('a', 0x00, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_GT(countColorPixels(7, 25, 10 + urlWidth, 37, 176, 210, 255), 100);

    // Cmd+C copies URL into host clipboard!
    hostClipboard.clear();
    tb.postKeyDown('c', 0x08, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_EQ(hostClipboard, "about:home");

    // Cmd+X cuts URL & clears selection highlight!
    hostClipboard.clear();
    tb.postKeyDown('x', 0x07, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_EQ(hostClipboard, "about:home");
    EXPECT_EQ(countColorPixels(7, 25, cont.width() - 7, 37, 176, 210, 255), 0);

    // 6. Cmd+V pastes "about:jstest" from host clipboard & Return navigates to it!
    hostClipboard = "about:jstest";
    tb.postKeyDown('v', 0x09, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    tb.postKeyDown('\r', 0x24, 0u);
    for (int i = 0; i < 3; ++i) tb.tickFrame(300000u);
    EXPECT_EQ(web.currentUrl(), "about:jstest");
    // Unfocused again -> blue focus ring gone!
    EXPECT_EQ(countColorPixels(4, 23, cont.width() - 4, 39, 0, 102, 255), 0);

    // 7. Cmd+L focuses & highlights full URL ("about:jstest") in soft blue (#B0D2FF), Esc cancels cleanly!
    tb.postKeyDown('l', 0x25, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_GT(countColorPixels(4, 23, cont.width() - 4, 39, 0, 102, 255), 400);
    EXPECT_GT(countColorPixels(7, 25, 10 + QuickDraw::styledStringWidth(3, "about:jstest", 0), 37, 176, 210, 255), 100);

    // Typing replaces selected URL completely, then Esc cancels & removes focus ring!
    tb.postKeyDown('x', 0x07, 0u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_EQ(countColorPixels(7, 25, cont.width() - 7, 37, 176, 210, 255), 0); // Selection replaced!
    tb.postKeyDown(27, 0x35, 0u); // Escape
    for (int i = 0; i < 2; ++i) tb.tickFrame(300000u);
    EXPECT_EQ(countColorPixels(4, 23, cont.width() - 4, 39, 0, 102, 255), 0);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

TEST(PPCToolboxTest, PPCAliasManagerAndNavigationServices) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });

    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };

    // Create two VFS files in Applications folder (APP_DIR_ID)
    int32_t f1Id = 0, f2Id = 0;
    ASSERT_EQ(tb.vfs().createFile(MacVFS::DEFAULT_VREFNUM, MacVFS::APP_DIR_ID, "Report.txt",
                                  fourCC("TEXT"), fourCC("ttxt"), &f1Id), 0);
    ASSERT_EQ(tb.vfs().createFile(MacVFS::DEFAULT_VREFNUM, MacVFS::APP_DIR_ID, "Notes.txt",
                                  fourCC("TEXT"), fourCC("ttxt"), &f2Id), 0);

    // Build FSSpec for Report.txt via FSMakeFSSpec
    uint32_t nameP = mem.newPtr(64, true);
    uint32_t spec1 = mem.newPtr(72, true);
    uint32_t spec2 = mem.newPtr(72, true);
    uint32_t outSpec = mem.newPtr(72, true);
    mem.writePString(nameP, "Report.txt", 63);
    uint32_t mk1[4] = {static_cast<uint32_t>(static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM)),
                       static_cast<uint32_t>(MacVFS::APP_DIR_ID), nameP, spec1};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("FSMakeFSSpec"), mk1, 4)), 0);

    mem.writePString(nameP, "Notes.txt", 63);
    uint32_t mk2[4] = {static_cast<uint32_t>(static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM)),
                       static_cast<uint32_t>(MacVFS::APP_DIR_ID), nameP, spec2};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("FSMakeFSSpec"), mk2, 4)), 0);

    // 1. Alias Manager: NewAliasMinimal -> GetAliasInfo -> ResolveAlias -> UpdateAlias
    uint32_t aliasHOut = mem.newPtr(4, true);
    uint32_t namArgs[2] = {spec1, aliasHOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NewAliasMinimal"), namArgs, 2)), 0);
    uint32_t aliasH = mem.read32(aliasHOut);
    ASSERT_NE(aliasH, 0u);

    uint32_t strOut = mem.newPtr(64, true);
    auto getInfo = [&](int16_t idx) -> std::string {
        uint32_t a[3] = {aliasH, static_cast<uint32_t>(static_cast<uint16_t>(idx)), strOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetAliasInfo"), a, 3)), 0);
        return mem.readPString(strOut);
    };
    EXPECT_EQ(getInfo(-1), "Macintosh HD");
    EXPECT_EQ(getInfo(0),  "Report.txt");
    EXPECT_EQ(getInfo(1),  "Applications");

    uint32_t changedOut = mem.newPtr(4, true);
    uint32_t resArgs[4] = {0u, aliasH, outSpec, changedOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ResolveAlias"), resArgs, 4)), 0);
    EXPECT_EQ(mem.readPString(outSpec + 6u), "Report.txt");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(outSpec + 2u)), MacVFS::APP_DIR_ID);
    EXPECT_EQ(mem.read8(changedOut), 0u);

    // UpdateAlias to Notes.txt -> wasChanged == 1, then unchanged on second call!
    uint32_t updArgs[4] = {0u, spec2, aliasH, changedOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("UpdateAlias"), updArgs, 4)), 0);
    EXPECT_EQ(mem.read8(changedOut), 1u);
    EXPECT_EQ(getInfo(0), "Notes.txt");
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("UpdateAlias"), updArgs, 4)), 0);
    EXPECT_EQ(mem.read8(changedOut), 0u);

    // NewAliasMinimalFromFullPath + ResolveAliasWithMountFlags
    const char* fullPath = "Macintosh HD:Applications:Report.txt";
    uint32_t fpBuf = mem.newPtr(64, true);
    uint32_t zoneP = mem.newPtr(40, true);
    uint32_t srvP  = mem.newPtr(40, true);
    mem.writeBytes(fpBuf, fullPath, static_cast<uint32_t>(std::strlen(fullPath)));
    mem.writePString(zoneP, "LocalZone", 32);
    mem.writePString(srvP,  "MacServer", 31);
    uint32_t fpArgs[5] = {static_cast<uint32_t>(std::strlen(fullPath)), fpBuf, zoneP, srvP, aliasHOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NewAliasMinimalFromFullPath"), fpArgs, 5)), 0);
    uint32_t fpAliasH = mem.read32(aliasHOut);
    ASSERT_NE(fpAliasH, 0u);
    uint32_t giZone[3] = {fpAliasH, static_cast<uint32_t>(static_cast<uint16_t>(-3)), strOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetAliasInfo"), giZone, 3)), 0);
    EXPECT_EQ(mem.readPString(strOut), "LocalZone");
    uint32_t resMF[5] = {0u, fpAliasH, outSpec, changedOut, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ResolveAliasWithMountFlags"), resMF, 5)), 0);
    EXPECT_EQ(mem.readPString(outSpec + 6u), "Report.txt");

    // 2. Navigation Services: NavServicesAvailable, NavLoad, NavGetDefaultDialogOptions, NavGetFile -> AECountItems/AEGetNthPtr -> NavDisposeReply, NavPutFile
    EXPECT_EQ(cpu.callTVector(stub("NavServicesAvailable"), nullptr, 0), 1u);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavLoad"), nullptr, 0)), 0);
    EXPECT_EQ(cpu.callTVector(stub("NavLibraryVersion"), nullptr, 0), 0x02008000u);

    uint32_t navOpts  = mem.newPtr(1600, true);
    uint32_t navReply = mem.newPtr(256, true);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavGetDefaultDialogOptions"), &navOpts, 1)), 0);
    EXPECT_EQ(mem.read32(navOpts + 2u), 0x000000E4u);

    uint32_t ngfArgs[8] = {0u, navReply, navOpts, 0u, 0u, 0u, 0u, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavGetFile"), ngfArgs, 8)), 0);
    EXPECT_EQ(mem.read8(navReply + 2u), 1u); // validRecord
    EXPECT_EQ(mem.read32(navReply + 6u), fourCC("list"));

    // Read selected FSSpec out of reply.selection (+6) via AppleEvent Manager!
    uint32_t cntOut = mem.newPtr(4, true);
    uint32_t cntArgs[2] = {navReply + 6u, cntOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AECountItems"), cntArgs, 2)), 0);
    EXPECT_EQ(mem.read32(cntOut), 1u);

    uint32_t kwOut = mem.newPtr(4, true), tcOut = mem.newPtr(4, true), actOut = mem.newPtr(4, true);
    uint32_t nthArgs[8] = {navReply + 6u, 1u, fourCC("fss "), kwOut, tcOut, outSpec, 70u, actOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEGetNthPtr"), nthArgs, 8)), 0);
    EXPECT_EQ(mem.read32(tcOut), fourCC("fss "));
    EXPECT_EQ(mem.read32(actOut), 70u);
    std::string gotGetName = mem.readPString(outSpec + 6u);
    EXPECT_TRUE(gotGetName == "Report.txt" || gotGetName == "Notes.txt") << gotGetName;

    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavDisposeReply"), &navReply, 1)), 0);
    EXPECT_EQ(mem.read8(navReply + 2u), 0u);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AECountItems"), cntArgs, 2)), 0);
    EXPECT_EQ(mem.read32(cntOut), 0u);

    // NavPutFile for a brand-new filename ("Export.pct") -> replacing == 0
    mem.writePString(navOpts + 1034u, "Export.pct", 255);
    uint32_t npfArgs[7] = {0u, navReply, navOpts, 0u, fourCC("PICT"), fourCC("ttxt"), 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavPutFile"), npfArgs, 7)), 0);
    EXPECT_EQ(mem.read8(navReply + 2u), 1u); // validRecord
    EXPECT_EQ(mem.read8(navReply + 3u), 0u); // replacing = false
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEGetNthPtr"), nthArgs, 8)), 0);
    EXPECT_EQ(mem.readPString(outSpec + 6u), "Export.pct");
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavDisposeReply"), &navReply, 1)), 0);

    // NavPutFile for an existing file ("Report.txt") -> replacing == 1!
    mem.writePString(navOpts + 1034u, "Report.txt", 255);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavPutFile"), npfArgs, 7)), 0);
    EXPECT_EQ(mem.read8(navReply + 3u), 1u); // replacing = true
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavDisposeReply"), &navReply, 1)), 0);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("NavUnload"), nullptr, 0)), 0);
}

TEST(PPCToolboxTest, PPCImmersiveAppleMenuExitDisplayManagerAndControlStrip) {
    // 1. Control Strip Manager + Display Manager + Gestalt selectors at widescreen 1440x900
    {
        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setDisplayMode(1440, 900, 1);
        PPCToolbox tb(mem, cpu, qd);
        cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });

        auto stub = [&](const char* sym) {
            uint32_t tv = 0;
            tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
            return tv;
        };

        // Control Strip Manager
        EXPECT_EQ(cpu.callTVector(stub("SBIsControlStripVisible"), nullptr, 0), 1u);
        uint32_t hideArg[1] = {0u};
        cpu.callTVector(stub("SBShowHideControlStrip"), hideArg, 1);
        EXPECT_EQ(cpu.callTVector(stub("SBIsControlStripVisible"), nullptr, 0), 0u);
        EXPECT_FALSE(tb.isControlStripVisible());
        uint32_t showArg[1] = {1u};
        cpu.callTVector(stub("SBShowHideControlStrip"), showArg, 1);
        EXPECT_EQ(cpu.callTVector(stub("SBIsControlStripVisible"), nullptr, 0), 1u);

        uint32_t modPtr = mem.newPtr(4, true), keyPtr = mem.newPtr(4, true);
        uint32_t hkArgs[2] = {modPtr, keyPtr};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("SBGetShowHideHotKey"), hkArgs, 2)), 0);
        EXPECT_EQ(mem.read16(modPtr), 0x1100u);
        EXPECT_EQ(mem.read8(keyPtr), 0x01u);

        // Display Manager
        uint32_t firstArgs[1] = {1u};
        uint32_t mainGD = cpu.callTVector(stub("DMGetFirstScreenDevice"), firstArgs, 1);
        ASSERT_NE(mainGD, 0u);
        uint32_t nextArgs[2] = {mainGD, 1u};
        EXPECT_EQ(cpu.callTVector(stub("DMGetNextScreenDevice"), nextArgs, 2), 0u);

        uint32_t swInfo = mem.newPtr(32, true);
        uint32_t dmArgs[2] = {mainGD, swInfo};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DMGetDisplayMode"), dmArgs, 2)), 0);
        EXPECT_EQ(mem.read16(swInfo + 0u), 0x0085u); // 32-bit Color QD desktop mode
        EXPECT_EQ(mem.read32(swInfo + 2u), (1440u << 16) | 900u);

        uint32_t outGdPtr = mem.newPtr(4, true), outIdPtr = mem.newPtr(4, true);
        uint32_t byId1[3] = {1u, outGdPtr, 0u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DMGetGDeviceByDisplayID"), byId1, 3)), 0);
        EXPECT_EQ(mem.read32(outGdPtr), mainGD);

        uint32_t byIdBad[3] = {99u, outGdPtr, 0u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DMGetGDeviceByDisplayID"), byIdBad, 3)), -6220);

        uint32_t byIdFailMain[3] = {99u, outGdPtr, 1u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DMGetGDeviceByDisplayID"), byIdFailMain, 3)), 0);
        EXPECT_EQ(mem.read32(outGdPtr), mainGD);

        uint32_t idByGd[3] = {mainGD, outIdPtr, 0u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DMGetDisplayIDByGDevice"), idByGd, 3)), 0);
        EXPECT_EQ(mem.read32(outIdPtr), 1u);

        // Gestalt selectors for Extensions / Control Strip / Display Manager
        uint32_t gOut = mem.newPtr(4, true);
        uint32_t gSdev[2] = {fourCC("sdev"), gOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("Gestalt"), gSdev, 2)), 0);
        EXPECT_EQ(mem.read32(gOut), 1u);
        uint32_t gDply[2] = {fourCC("dply"), gOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("Gestalt"), gDply, 2)), 0);
        EXPECT_EQ(mem.read32(gOut), 0x00000200u);
        uint32_t gExmn[2] = {fourCC("exmn"), gOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("Gestalt"), gExmn, 2)), 0);
        EXPECT_EQ(mem.read32(gOut), 1u);
    }

    // 2. Widescreen 1440x900 MacWeb (PPC) + Apple Menu "Exit Immersive Mode" callback!
    {
        std::vector<uint8_t> dataFork;
        ResourceFork rsrc;
        ASSERT_TRUE(buildMacWebPPCApp(dataFork, rsrc));

        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setDisplayMode(1440, 900, 1);
        WebEngine web(qd);
        PPCToolbox tb(mem, cpu, qd);
        tb.setWebEngine(&web);

        bool exitImmersiveCalled = false;
        tb.setImmersiveMode(true);
        EXPECT_TRUE(tb.isImmersiveMode());
        tb.onExitImmersive = [&]() { exitImmersiveCalled = true; };

        std::string err;
        ASSERT_TRUE(tb.launchApplication("MacWeb (PPC)", dataFork, rsrc, err)) << err;
        EXPECT_TRUE(tb.isImmersiveMode()); // Preserved across launchApplication/reset!
        for (int i = 0; i < 4; ++i) tb.tickFrame(300000u);

        // Verify MacWeb (PPC) automatically adapted to full widescreen 1440x900!
        EXPECT_EQ(mem.screenWidth(), 1440u);
        EXPECT_EQ(mem.screenHeight(), 900u);
        uint32_t winPtr = mem.read32(lm::WindowList);
        ASSERT_NE(winPtr, 0u);
        MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
        EXPECT_EQ(cont.width(), 1408); // 1440 - 32
        EXPECT_EQ(cont.height(), 846); // 900 - 54

        // Click Apple Menu (x=14, y=10), hover injected item 3 ("Exit Immersive Mode" at y=62), release!
        tb.postMouseDown(14, 10);
        tb.tickFrame(300000u);
        tb.postMouseMove(28, 62, true); // Row 0: About (22..38), Row 1: '-' (38..54), Row 2: Exit Immersive (54..70)
        tb.tickFrame(300000u);
        tb.postMouseUp(28, 62);
        tb.tickFrame(300000u);
        EXPECT_TRUE(exitImmersiveCalled);
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());

        // When NOT in immersive mode, clicking y=62 under Apple menu must NOT fire onExitImmersive!
        exitImmersiveCalled = false;
        tb.setImmersiveMode(false);
        tb.postMouseDown(14, 10);
        tb.tickFrame(300000u);
        tb.postMouseMove(28, 62, true);
        tb.tickFrame(300000u);
        tb.postMouseUp(28, 62);
        tb.tickFrame(300000u);
        EXPECT_FALSE(exitImmersiveCalled);
    }
}

TEST(PPCToolboxTest, PPCCFMCallLogDeduplicationAndBreakOnEvent) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildMacWebPPCApp(dataFork, rsrc));

    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setHiResMode(true);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string err;
    ASSERT_TRUE(tb.launchApplication("MacWeb (PPC)", dataFork, rsrc, err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(300000u);

    // 1. Pump 40 idle frames: WaitNextEvent <-> WebPoll alternating loop MUST deduplicate in place
    //    with live (xN) counters instead of flooding kCallLogCap and wiping out real startup/render calls!
    for (int i = 0; i < 40; ++i) tb.tickFrame(200000u);
    EXPECT_TRUE(tb.isIdleInEventLoop());
    const auto& log = tb.callLog();
    ASSERT_FALSE(log.empty());
    EXPECT_LE(log.size(), PPCToolbox::kCallLogCap);

    bool foundRealWebRender = false;
    uint32_t wneCount = 0u, wpCount = 0u;
    for (const auto& e : log) {
        if (e.symbol == "WebRender") foundRealWebRender = true;
        if (e.symbol == "WaitNextEvent" && e.idle && e.count > wneCount) wneCount = e.count;
        if (e.symbol == "WebPoll"       && e.idle && e.count > wpCount)  wpCount  = e.count;
    }
    EXPECT_TRUE(foundRealWebRender); // Real non-idle calls stayed visible!
    EXPECT_GE(wneCount, 30u);        // Live xN idle repeat counter ticked cleanly!
    EXPECT_GE(wpCount,  30u);

    // 2. Arm Break on Event: idle frames do NOT trip it, real keyDown IMMEDIATELY trips it & yields
    //    right at the live event handler (NOT inside a synthetic CFM stub)!
    tb.setBreakOnEvent(true);
    EXPECT_TRUE(tb.breakOnEvent());
    tb.tickFrame(200000u);
    EXPECT_FALSE(tb.consumeBreakOnEventHit());

    tb.postKeyDown('h', 0x04, 0u);
    tb.tickFrame(200000u);
    EXPECT_TRUE(tb.consumeBreakOnEventHit());
    EXPECT_FALSE(tb.consumeBreakOnEventHit()); // Consumed cleanly
    EXPECT_FALSE(tb.isIdleInEventLoop());
    // PC returned cleanly out of WaitNextEvent stub to real app code with r3 == 1 (got event)!
    EXPECT_NE(mem.read32(cpu.pc), 0x4E800020u); // Not stuck on stub blr
    EXPECT_EQ(cpu.gpr[3], 1u);

    // Stepping from the break point advances live PC through the event handler!
    uint32_t breakPc = cpu.pc;
    EXPECT_EQ(cpu.step(), 1u);
    EXPECT_NE(cpu.pc, breakPc);

    // Disarm and resume cleanly
    tb.setBreakOnEvent(false);
    EXPECT_FALSE(tb.breakOnEvent());
    for (int i = 0; i < 3; ++i) tb.tickFrame(300000u);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

TEST(PPCToolboxTest, GraphingCalculatorPPC3DSurfaceRotationAndThreadsQuickTimeSpeechBalloon) {
    // 1. Iconic PowerPC Graphing Calculator (PPC): launchDemo("graphcalc-ppc") -> 3D Ripple, Waves, Saddle, 2D Plot, Drag & Spin!
    {
        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        qd.setColorMode(true);
        qd.setHiResMode(true);
        PPCToolbox tb(mem, cpu, qd);

        std::string err;
        ASSERT_TRUE(tb.launchDemo("graphcalc-ppc", err)) << err;
        EXPECT_TRUE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
        EXPECT_TRUE(tb.missingImports().empty());

        for (int i = 0; i < 3; ++i) tb.tickFrame(3000000u);
        ASSERT_TRUE(tb.isAppRunning());
        ASSERT_FALSE(tb.isAppCrashed());

        uint32_t winPtr = mem.read32(lm::WindowList);
        ASSERT_NE(winPtr, 0u);
        MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
        const uint8_t* cfb = qd.colorFramebuffer();
        ASSERT_NE(cfb, nullptr);

        auto sampleViewport = [&](int& vividPx, uint64_t& hash) {
            vividPx = 0;
            hash = 0;
            std::unordered_map<uint32_t, int> uniq;
            for (int y = cont.top + 38; y < cont.bottom - 26; y += 3) {
                for (int x = cont.left + 12; x < cont.right - 12; x += 3) {
                    size_t idx = (static_cast<size_t>(y) * mem.screenWidth() + static_cast<size_t>(x)) * 3u;
                    uint8_t r = cfb[idx + 0], g = cfb[idx + 1], b = cfb[idx + 2];
                    uint32_t rgb = (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
                    uniq[rgb]++;
                    hash = hash * 1315423911ull + rgb + 1ull;
                    // Distinct from dark navy background (16, 22, 38)
                    if (r > 40 || g > 60 || b > 80) ++vividPx;
                }
            }
            return static_cast<int>(uniq.size());
        };

        // Frame 1: Ripple z = sin(r)/r renders rich shaded multi-color 3D surface!
        int vivid1 = 0;
        uint64_t hash1 = 0;
        int uniq1 = sampleViewport(vivid1, hash1);
        EXPECT_GT(uniq1, 16);
        EXPECT_GT(vivid1, 1500);

        // Auto-Spin rotates surface smoothly on subsequent frames (different frame hash!)
        for (int i = 0; i < 3; ++i) tb.tickFrame(3000000u);
        int vivid2 = 0;
        uint64_t hash2 = 0;
        sampleViewport(vivid2, hash2);
        EXPECT_NE(hash2, hash1);

        // Toggle Spin OFF via ' ' and switch to Waves ('2'), Saddle ('3'), and 2D Plot ('4')!
        tb.postKeyDown(' ', 0x31, 0u);
        tb.tickFrame(3000000u);
        tb.postKeyDown('2', 0x13, 0u); // Waves
        for (int i = 0; i < 2; ++i) tb.tickFrame(3000000u);
        int vividWaves = 0; uint64_t hashWaves = 0;
        EXPECT_GT(sampleViewport(vividWaves, hashWaves), 12);
        EXPECT_GT(vividWaves, 1200);
        EXPECT_NE(hashWaves, hash2);

        tb.postKeyDown('3', 0x14, 0u); // Saddle
        for (int i = 0; i < 2; ++i) tb.tickFrame(3000000u);
        int vividSaddle = 0; uint64_t hashSaddle = 0;
        EXPECT_GT(sampleViewport(vividSaddle, hashSaddle), 12);
        EXPECT_NE(hashSaddle, hashWaves);

        // Interactive mouse drag rotates Saddle surface!
        int mx0 = cont.left + cont.width() / 2;
        int my0 = cont.top + cont.height() / 2;
        tb.postMouseDown(mx0, my0);
        tb.tickFrame(1500000u);
        tb.postMouseMove(mx0 + 60, my0 + 25, true);
        for (int i = 0; i < 2; ++i) tb.tickFrame(3000000u);
        tb.postMouseUp(mx0 + 60, my0 + 25);
        tb.tickFrame(1500000u);
        int vividDrag = 0; uint64_t hashDrag = 0;
        sampleViewport(vividDrag, hashDrag);
        EXPECT_NE(hashDrag, hashSaddle);

        // 2D Plot ('4'): renders grid + axes + cyan curve!
        tb.postKeyDown('4', 0x15, 0u);
        for (int i = 0; i < 2; ++i) tb.tickFrame(3000000u);
        int vivid2D = 0; uint64_t hash2D = 0;
        sampleViewport(vivid2D, hash2D);
        EXPECT_GT(vivid2D, 200);
        EXPECT_NE(hash2D, hashDrag);

        // Quit cleanly via 'q'
        tb.postKeyDown('q', 0x0C, 0u);
        for (int i = 0; i < 3; ++i) tb.tickFrame(500000u);
        EXPECT_FALSE(tb.isAppRunning());
        EXPECT_FALSE(tb.isAppCrashed());
    }

    // 2. PowerPC ThreadsLib, QuickTimeLib, SpeechLib & Balloon Help Managers
    {
        using namespace ppc_asm;
        Memory mem;
        PPCCPU cpu(mem);
        QuickDraw qd(mem);
        PPCToolbox tb(mem, cpu, qd);
        cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });

        auto stub = [&](const char* lib, const char* sym) {
            uint32_t tv = 0;
            tb.registerImportStub(lib, sym, nullptr, &tv);
            return tv;
        };

        // ThreadsLib: GetCurrentThread == 1, NewThread with real PPC entry -> YieldToThread executes it!
        uint32_t curTidOut = mem.newPtr(4, true);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "GetCurrentThread"), &curTidOut, 1)), 0);
        EXPECT_EQ(mem.read32(curTidOut), 1u);

        uint32_t thLog = mem.newPtr(16, true);
        uint32_t thCode = 0x061800u;
        // threadEntry(r3=param): mem[r2 + 0] = r3 + 100; return r3 + 100
        emitProgram(mem, thCode, {
            addi(3, 3, 100), stw(3, 0, 2), blr()
        });
        uint32_t thTV = mem.newPtr(8, true);
        mem.write32(thTV + 0u, thCode);
        mem.write32(thTV + 4u, thLog);

        uint32_t madeIdOut = mem.newPtr(4, true);
        uint32_t ntArgs[7] = {0x636F6F70u /*'coop'*/, thTV, 42u, 32768u, 0u, 0u, madeIdOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "NewThread"), ntArgs, 7)), 0);
        uint32_t tid = mem.read32(madeIdOut);
        ASSERT_GE(tid, 2u);

        uint32_t stOut = mem.newPtr(4, true);
        uint32_t gtsArgs[2] = {tid, stOut};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "GetThreadState"), gtsArgs, 2)), 0);
        EXPECT_EQ(mem.read16(stOut), 0u); // kReadyThreadState

        // Critical section defers yielding; ending critical section lets YieldToAnyThread run our thread!
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "ThreadBeginCritical"), nullptr, 0)), 0);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "YieldToAnyThread"), nullptr, 0)), 0);
        EXPECT_EQ(mem.read32(thLog), 0u); // Still deferred!
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "ThreadEndCritical"), nullptr, 0)), 0);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "YieldToThread"), &tid, 1)), 0);
        EXPECT_EQ(mem.read32(thLog), 142u); // Executed real PPC thread entry (42 + 100)!
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "GetThreadState"), gtsArgs, 2)), 0);
        EXPECT_EQ(mem.read16(stOut), 1u); // kStoppedThreadState after completion

        uint32_t stsArgs[3] = {tid, 0u, 0u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "SetThreadState"), stsArgs, 3)), 0);
        uint32_t dtArgs[3] = {tid, 0u, 0u};
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("ThreadsLib", "DisposeThread"), dtArgs, 3)), 0);

        // QuickTimeLib: EnterMovies -> NewMovie -> StartMovie -> MoviesTask -> GetMovieTimeValue -> DisposeMovie -> ExitMovies
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("QuickTimeLib", "EnterMovies"), nullptr, 0)), 0);
        uint32_t flags0 = 0u;
        uint32_t mov = cpu.callTVector(stub("QuickTimeLib", "NewMovie"), &flags0, 1);
        ASSERT_NE(mov, 0u);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("QuickTimeLib", "GetMoviesError"), nullptr, 0)), 0);
        cpu.callTVector(stub("QuickTimeLib", "StartMovie"), &mov, 1);
        uint32_t mtArgs[2] = {mov, 16u};
        cpu.callTVector(stub("QuickTimeLib", "MoviesTask"), mtArgs, 2);
        EXPECT_GT(static_cast<int32_t>(cpu.callTVector(stub("QuickTimeLib", "GetMovieTimeValue"), &mov, 1)), 0);
        cpu.callTVector(stub("QuickTimeLib", "DisposeMovie"), &mov, 1);
        cpu.callTVector(stub("QuickTimeLib", "ExitMovies"), nullptr, 0);

        // Balloon Help (InterfaceLib)
        EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "HMGetBalloons"), nullptr, 0), 0u);
        uint32_t bOn = 1u, bOff = 0u;
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "HMSetBalloons"), &bOn, 1)), 0);
        EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "HMGetBalloons"), nullptr, 0), 1u);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "HMShowBalloon"), nullptr, 0)), 0);
        EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "HMIsBalloon"), nullptr, 0), 1u);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "HMSetBalloons"), &bOff, 1)), 0);
        EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "HMIsBalloon"), nullptr, 0), 0u);

        // SpeechLib
        EXPECT_EQ(cpu.callTVector(stub("SpeechLib", "SpeechManagerVersion"), nullptr, 0), 0x01048000u);
        uint32_t spP = mem.newPtr(64, true);
        mem.writePString(spP, "Welcome to Power Macintosh!", 63);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("SpeechLib", "SpeakString"), &spP, 1)), 0);
        EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("SpeechLib", "SpeechBusy"), nullptr, 0)), 0);
    }
}

// =========================================================================
// Sprint 9: PowerPC Opcodes (mftb/mftbu, fsel, fres, frsqrte, fnmadd*,
//           fnmsub*, lswi/stswi/lswx/stswx) + Opt-in Hotspot Profiler
// =========================================================================

TEST(PPCCPUTest, TimebaseFselFresFrsqrteFnmaddStringOpsAndProfiler) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    cpu.reset();

    auto encOp31 = [](uint32_t rD, uint32_t rA, uint32_t rB, uint32_t xo, uint32_t rc = 0) -> uint32_t {
        return (31u << 26) | ((rD & 31u) << 21) | ((rA & 31u) << 16) | ((rB & 31u) << 11) | ((xo & 0x3FFu) << 1) | (rc & 1u);
    };
    auto encFP = [](uint32_t op, uint32_t frD, uint32_t frA, uint32_t frB, uint32_t frC, uint32_t xo5, uint32_t rc = 0) -> uint32_t {
        return (op << 26) | ((frD & 31u) << 21) | ((frA & 31u) << 16) | ((frB & 31u) << 11) | ((frC & 31u) << 6) | ((xo5 & 31u) << 1) | (rc & 1u);
    };
    auto mftbInsn  = [&](uint32_t rD, uint32_t tbr) { return encOp31(rD, tbr & 31u, (tbr >> 5) & 31u, 371u); };
    auto mtsprInsn = [&](uint32_t spr, uint32_t rS) { return encOp31(rS, spr & 31u, (spr >> 5) & 31u, 467u); };

    // Verify canonical disassembler mnemonics for all Sprint 9 opcodes!
    EXPECT_EQ(PPCCPU::disassemble(mftbInsn(3, 268)), "mftb r3");
    EXPECT_EQ(PPCCPU::disassemble(mftbInsn(4, 269)), "mftbu r4");
    EXPECT_EQ(PPCCPU::disassemble(encOp31(5, 6, 7, 597u)), "lswi r5, r6, 7");
    EXPECT_EQ(PPCCPU::disassemble(encOp31(5, 6, 7, 725u)), "stswi r5, r6, 7");
    EXPECT_EQ(PPCCPU::disassemble(encOp31(5, 6, 7, 533u)), "lswx r5, r6, r7");
    EXPECT_EQ(PPCCPU::disassemble(encOp31(5, 6, 7, 661u)), "stswx r5, r6, r7");
    EXPECT_EQ(PPCCPU::disassemble(encFP(63, 1, 2, 4, 3, 23)), "fsel f1, f2, f3, f4");
    EXPECT_EQ(PPCCPU::disassemble(encFP(59, 1, 0, 2, 0, 24)), "fres f1, f2");
    EXPECT_EQ(PPCCPU::disassemble(encFP(63, 1, 0, 2, 0, 26)), "frsqrte f1, f2");
    EXPECT_EQ(PPCCPU::disassemble(encFP(63, 1, 2, 4, 3, 31)), "fnmadd f1, f2, f3, f4");
    EXPECT_EQ(PPCCPU::disassemble(encFP(59, 1, 2, 4, 3, 30)), "fnmsubs f1, f2, f3, f4");

    // 1. 64-bit Timebase (mftb / mftbu + 32-bit wraparound via mttbl / mttbu!)
    uint32_t code = 0x050000u;
    emitProgram(mem, code, {
        mtsprInsn(285, 10),     // mttbu r10 (0x00000005)
        mtsprInsn(284, 11),     // mttbl r11 (0xFFFFFFFE)
        mftbInsn(3, 268),       // +1 insn -> 0xFFFFFFFF
        mftbInsn(4, 269),       // +2 insn -> wrapped! TBU == 6
        mftbInsn(5, 268),       // +3 insn -> TBL == 1
        // FP ops: fsel, fres, frsqrte, fnmadd, fnmadds, fnmsub, fnmsubs
        encFP(63, 10, 1, 3, 2, 23), // f10 = fsel(f1=+1.0, f2=11, f3=22) -> 11.0
        encFP(63, 11, 4, 3, 2, 23), // f11 = fsel(f4=-1.0, f2=11, f3=22) -> 22.0
        encFP(63, 12, 5, 3, 2, 23), // f12 = fsel(f5=NaN,  f2=11, f3=22) -> 22.0
        encFP(59, 13, 0, 6, 0, 24), // f13 = fres(0.25) -> 4.0
        encFP(63, 14, 0, 7, 0, 26), // f14 = frsqrte(4.0) -> 0.5
        encFP(63, 15, 6, 8, 7, 31), // f15 = fnmadd(0.25, 4.0, 2.0) = -(0.25*4.0 + 2.0) = -3.0
        encFP(63, 16, 6, 8, 7, 30), // f16 = fnmsub(0.25, 4.0, 2.0) = -(0.25*4.0 - 2.0) = +1.0
        encFP(59, 17, 6, 8, 7, 31), // f17 = fnmadds = -3.0f
        encFP(59, 18, 6, 8, 7, 30, 1), // f18 = fnmsubs. (Rc=1 cold path!) = +1.0f
        // String ops: lswi (7 bytes from r20 into r31..r0 wrapping!), stswi into r21, lswx/stswx via XER
        encOp31(31, 20, 7, 597u),   // lswi r31, r20, 7 -> r31=bytes[0..3], r0=bytes[4..6]<<8
        encOp31(31, 21, 7, 725u),   // stswi r31, r21, 7
        mtsprInsn(1, 22),           // mtxer r22 (byteCount = 5)
        encOp31(24, 20, 23, 533u),  // lswx r24, r20, r23 (ea = r20 + 2, 5 bytes -> r24, r25)
        encOp31(24, 21, 23, 661u),  // stswx r24, r21, r23 (write 5 bytes at r21 + 2)
        blr()
    });
    uint32_t srcBuf = mem.newPtr(32, true);
    uint32_t dstBuf = mem.newPtr(32, true);
    const uint8_t pat[7] = {'P', 'o', 'w', 'e', 'r', 'P', 'C'};
    mem.writeBytes(srcBuf, pat, 7);

    cpu.gpr[10] = 5u;
    cpu.gpr[11] = 0xFFFFFFFEu;
    cpu.gpr[20] = srcBuf;
    cpu.gpr[21] = dstBuf;
    cpu.gpr[22] = 5u; // XER byte count
    cpu.gpr[23] = 2u; // index offset +2
    cpu.fpr[1] = 1.0;
    cpu.fpr[2] = 11.0;
    cpu.fpr[3] = 22.0;
    cpu.fpr[4] = -1.0;
    cpu.fpr[5] = std::numeric_limits<double>::quiet_NaN();
    cpu.fpr[6] = 0.25;
    cpu.fpr[7] = 4.0;
    cpu.fpr[8] = 2.0;
    cpu.pc = code;
    cpu.lr = 0x050200u;
    cpu.runUntil(0x050200u, 1000u);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;

    EXPECT_EQ(cpu.gpr[3], 0xFFFFFFFFu);
    EXPECT_EQ(cpu.gpr[4], 6u);
    EXPECT_EQ(cpu.gpr[5], 1u);
    EXPECT_DOUBLE_EQ(cpu.fpr[10], 11.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[11], 22.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[12], 22.0);
    EXPECT_NEAR(cpu.fpr[13], 4.0, 1e-5);
    EXPECT_NEAR(cpu.fpr[14], 0.5, 1e-6);
    EXPECT_DOUBLE_EQ(cpu.fpr[15], -3.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[16], 1.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[17], -3.0);
    EXPECT_DOUBLE_EQ(cpu.fpr[18], 1.0);
    EXPECT_EQ(cpu.gpr[31], 0x506F7765u); // "Powe"
    EXPECT_EQ(cpu.gpr[0],  0x72504300u); // "rPC\0" (wrapped to r0, low byte zeroed!)
    for (int i = 0; i < 7; ++i) EXPECT_EQ(mem.read8(dstBuf + static_cast<uint32_t>(i)), pat[i]);
    // stswx wrote bytes [2..6] ("werPC") at dstBuf+2..dstBuf+6
    EXPECT_EQ(cpu.gpr[24], 0x77657250u); // "werP"
    EXPECT_EQ(cpu.gpr[25], 0x43000000u); // "C\0\0\0"

    // 2. Opt-in Live Execution Profiler (0 samples when disabled; exact hotspot ranking when enabled!)
    uint32_t loopPc = 0x050400u;
    emitProgram(mem, loopPc, {
        addi(3, 3, 1),          // loopPc + 0
        addi(4, 4, -1),         // loopPc + 4
        cmpwi(0, 4, 0),         // loopPc + 8
        bc(4, 2, -12),          // loopPc + 12 (bne loopPc)
        blr()                   // loopPc + 16
    });
    EXPECT_FALSE(cpu.profilerEnabled());
    cpu.gpr[3] = 0; cpu.gpr[4] = 40;
    cpu.pc = loopPc; cpu.lr = 0x050500u;
    cpu.runUntil(0x050500u, 1000u);
    EXPECT_EQ(cpu.gpr[3], 40u);
    EXPECT_EQ(cpu.profileTotalSamples(), 0u);
    EXPECT_TRUE(cpu.topHotspots().empty());

    cpu.setProfilerEnabled(true);
    cpu.gpr[3] = 0; cpu.gpr[4] = 50;
    cpu.pc = loopPc; cpu.lr = 0x050500u;
    cpu.runUntil(0x050500u, 1000u);
    EXPECT_EQ(cpu.gpr[3], 50u);
    EXPECT_EQ(cpu.profileTotalSamples(), 201u); // 50 * 4 loop insns + 1 blr
    auto spots = cpu.topHotspots(15);
    ASSERT_GE(spots.size(), 5u);
    EXPECT_EQ(spots[0].first, loopPc);
    EXPECT_EQ(spots[0].second, 50u);
    cpu.clearProfileSamples();
    cpu.setProfilerEnabled(false);
    EXPECT_EQ(cpu.profileTotalSamples(), 0u);
}

// =========================================================================
// Sprint 9: DrawSprocketLib Back-Buffer Swap & Gamma Fade + OpenTransportLib
// =========================================================================

TEST(PPCToolboxTest, DrawSprocketBackBufferSwapGammaFadeAndOpenTransport) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);

    auto stub = [&](const char* lib, const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub(lib, sym, nullptr, &tv);
        return tv;
    };

    // Init Toolbox + main screen CGrafPort
    uint32_t qdPortAddr = tb.qdGlobalsAddr() + 202u;
    cpu.callTVector(stub("InterfaceLib", "InitGraf"), &qdPortAddr, 1);
    cpu.callTVector(stub("InterfaceLib", "InitWindows"), nullptr, 0);

    // 1. DrawSprocketLib: Startup -> FindBestContext (32-bit back-buffer!) -> Reserve -> SetState -> GetFront/Back -> SwapBuffers!
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpStartup"), nullptr, 0)), 0);
    uint32_t reqAttr = mem.newPtr(72, true);
    mem.write32(reqAttr + 4u,  320u); // displayWidth
    mem.write32(reqAttr + 8u,  240u); // displayHeight
    mem.write32(reqAttr + 40u, 32u);  // backBufferBestDepth = 32-bit RGBDirect!
    mem.write32(reqAttr + 44u, 8u);   // displayBestDepth = 8-bit
    mem.write32(reqAttr + 48u, 2u);   // pageCount = 2
    uint32_t ctxOut = mem.newPtr(4, true);
    uint32_t fbcArgs[2] = {reqAttr, ctxOut};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpFindBestContext"), fbcArgs, 2)), 0);
    uint32_t ctxRef = mem.read32(ctxOut);
    ASSERT_NE(ctxRef, 0u);

    uint32_t resArgs[2] = {ctxRef, reqAttr};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_Reserve"), resArgs, 2)), 0);
    uint32_t setStArgs[2] = {ctxRef, 0u}; // Active
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_SetState"), setStArgs, 2)), 0);

    uint32_t frontOut = mem.newPtr(4, true), backOut = mem.newPtr(4, true);
    uint32_t gfbArgs[2] = {ctxRef, frontOut};
    uint32_t gbbArgs[3] = {ctxRef, 0u, backOut};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_GetFrontBuffer"), gfbArgs, 2)), 0);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_GetBackBuffer"), gbbArgs, 3)), 0);
    uint32_t frontPort = mem.read32(frontOut);
    uint32_t backPort  = mem.read32(backOut);
    ASSERT_NE(frontPort, 0u);
    ASSERT_NE(backPort, 0u);
    EXPECT_NE(backPort, frontPort); // Real distinct offscreen CGrafPort!

    // Paint pure red (0x00FF0000) directly into 32-bit back-buffer PixMap at (10..30, 10..30)
    ResolvedPixMap bpm = tb.colorQD().resolveBitOrPixMap(backPort + 2u);
    ASSERT_EQ(bpm.pixelSize, 32);
    ASSERT_EQ(bpm.pixelType, 16);
    for (int y = 10; y < 30; ++y) {
        for (int x = 10; x < 30; ++x) {
            mem.write32(bpm.baseAddr + static_cast<uint32_t>(y * bpm.rowBytes + x * 4), 0x00FF0000u);
        }
    }

    // Screen is still white before SwapBuffers; becomes red immediately after SwapBuffers!
    uint8_t redIdx = static_cast<uint8_t>(tb.colorQD().color2Index({0xFFFF, 0x0000, 0x0000}));
    EXPECT_NE(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 20), redIdx);
    uint32_t swpArgs[3] = {ctxRef, 0u, 0u};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_SwapBuffers"), swpArgs, 3)), 0);
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 20 * 640 + 20), redIdx);

    // Smooth Gamma Fading: 50% dims CLUT[0] (white) to ~0x8000, FadeGammaOut -> 0, FadeGammaIn -> 0xFFFF!
    uint32_t fg50Args[3] = {ctxRef, 50u, 0u};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_FadeGamma"), fg50Args, 3)), 0);
    MacRGB16 cMid = tb.colorQD().index2Color(0);
    EXPECT_NEAR(cMid.r, 0x8000, 512);
    uint32_t fgoArgs[2] = {ctxRef, 0u};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_FadeGammaOut"), fgoArgs, 2)), 0);
    MacRGB16 cBlk = tb.colorQD().index2Color(0);
    EXPECT_EQ(cBlk.r, 0u);
    EXPECT_EQ(cBlk.g, 0u);
    EXPECT_EQ(cBlk.b, 0u);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_FadeGammaIn"), fgoArgs, 2)), 0);
    MacRGB16 cRest = tb.colorQD().index2Color(0);
    EXPECT_EQ(cRest.r, 0xFFFFu);

    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpContext_Release"), &ctxRef, 1)), 0);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("DrawSprocketLib", "DSpShutdown"), nullptr, 0)), 0);

    // 2. OpenTransportLib / OpenTptInternetLib + Gestalt 'otan'
    uint32_t gOut = mem.newPtr(4, true);
    uint32_t gArgs[2] = {fourCC("otan"), gOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "Gestalt"), gArgs, 2)), 0);
    EXPECT_EQ(mem.read32(gOut), 0x01110000u);

    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "InitOpenTransport"), nullptr, 0)), 0);
    uint32_t tcpStr = mem.newPtr(16, true);
    mem.writeBytes(tcpStr, reinterpret_cast<const uint8_t*>("tcp\0"), 4);
    uint32_t cfg = cpu.callTVector(stub("OpenTransportLib", "OTCreateConfiguration"), &tcpStr, 1);
    ASSERT_NE(cfg, 0u);

    uint32_t epInfo = mem.newPtr(32, true), epErr = mem.newPtr(4, true);
    uint32_t oeArgs[4] = {cfg, 0u, epInfo, epErr};
    uint32_t ep = cpu.callTVector(stub("OpenTransportLib", "OTOpenEndpoint"), oeArgs, 4);
    ASSERT_NE(ep, 0u);
    EXPECT_EQ(mem.read32(epErr), 0u);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTGetEndpointState"), &ep, 1)), 1); // T_UNBND
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTSetSynchronous"), &ep, 1)), 0);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTSetBlocking"), &ep, 1)), 0);
    EXPECT_EQ(cpu.callTVector(stub("OpenTransportLib", "OTIsBlocking"), &ep, 1), 1u);
    uint32_t bindArgs[3] = {ep, 0u, 0u};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTBind"), bindArgs, 3)), 0);
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTGetEndpointState"), &ep, 1)), 2); // T_IDLE

    // OTInetStringToAddress + OTInetHostToString round-trip!
    uint32_t ipStr = mem.newPtr(32, true), hInfo = mem.newPtr(300, true), outIpStr = mem.newPtr(32, true);
    mem.writeBytes(ipStr, reinterpret_cast<const uint8_t*>("192.168.7.55\0"), 13);
    uint32_t s2aArgs[3] = {0u, ipStr, hInfo};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTptInternetLib", "OTInetStringToAddress"), s2aArgs, 3)), 0);
    uint32_t hostAddr = mem.read32(hInfo + 256u);
    EXPECT_EQ(hostAddr, 0xC0A80737u);
    uint32_t h2sArgs[2] = {hostAddr, outIpStr};
    cpu.callTVector(stub("OpenTptInternetLib", "OTInetHostToString"), h2sArgs, 2);
    EXPECT_EQ(tb.readCString(outIpStr, 32), "192.168.7.55");

    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("OpenTransportLib", "OTCloseProvider"), &ep, 1)), 0);
    cpu.callTVector(stub("OpenTransportLib", "CloseOpenTransport"), nullptr, 0);
}

// =========================================================================
// Sprint 10: PowerPC Atomic Reservations (lwarx/stwcx.) & Cache/Sync Hints
// =========================================================================

TEST(PPCCPUTest, AtomicReservationLwarxStwcxAndCacheSyncOps) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    cpu.reset();

    auto encOp31 = [](uint32_t rD, uint32_t rA, uint32_t rB, uint32_t xo, uint32_t rc = 0) -> uint32_t {
        return (31u << 26) | ((rD & 31u) << 21) | ((rA & 31u) << 16) | ((rB & 31u) << 11) | ((xo & 0x3FFu) << 1) | (rc & 1u);
    };
    const uint32_t insnLwarx  = encOp31(4, 3, 0, 20u);
    const uint32_t insnStwcx  = encOp31(5, 3, 0, 150u, 1);
    const uint32_t insnDcbf   = encOp31(0, 3, 0, 86u);
    const uint32_t insnDcbst  = encOp31(0, 3, 0, 54u);
    const uint32_t insnDcbt   = encOp31(0, 3, 0, 278u);
    const uint32_t insnDcbtst = encOp31(0, 3, 0, 246u);
    const uint32_t insnDcbz   = encOp31(0, 6, 0, 1014u);
    const uint32_t insnIcbi   = encOp31(0, 3, 0, 982u);
    const uint32_t insnSync   = encOp31(0, 0, 0, 598u);
    const uint32_t insnEieio  = encOp31(0, 0, 0, 854u);
    const uint32_t insnIsync  = (19u << 26) | (150u << 1);
    const uint32_t insnDssall = 0x7E00066Cu; // dssall (op31, xo=822, A=1)

    // Verify canonical disassembler mnemonics for all cache/sync/atomic ops!
    EXPECT_EQ(PPCCPU::disassemble(insnLwarx),  "lwarx r4, r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnStwcx),  "stwcx. r5, r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnDcbf),   "dcbf r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnDcbst),  "dcbst r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnDcbt),   "dcbt r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnDcbtst), "dcbtst r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnDcbz),   "dcbz r6, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnIcbi),   "icbi r3, r0");
    EXPECT_EQ(PPCCPU::disassemble(insnSync),   "sync");
    EXPECT_EQ(PPCCPU::disassemble(insnEieio),  "eieio");
    EXPECT_EQ(PPCCPU::disassemble(insnIsync),  "isync");
    EXPECT_EQ(PPCCPU::disassemble(insnDssall), "dssall");

    uint32_t targetAddr = 0x052000u;
    uint32_t zeroLine   = 0x052040u;
    mem.write32(targetAddr, 0x00000010u);
    for (uint32_t i = 0; i < 32u; i += 4u) mem.write32(zeroLine + i, 0xAAAAAAAAu);

    uint32_t code = 0x051000u;
    emitProgram(mem, code, {
        // 1. lwarx + stwcx. succeeds -> writes 0x11 and sets CR0 EQ!
        insnLwarx,
        addi(5, 4, 1),
        insnStwcx,
        encOp31(10, 0, 0, 19u), // mfcr r10 -> CR0.EQ (bit 2 -> 0x20000000) must be set!
        // 2. Second stwcx. without lwarx fails -> memory stays 0x11, CR0.EQ == 0!
        addi(5, 5, 99),
        insnStwcx,
        encOp31(11, 0, 0, 19u), // mfcr r11 -> CR0.EQ must be 0!
        // 3. lwarx followed by dcbf on same cache line invalidates reservation -> stwcx. fails!
        insnLwarx,
        insnDcbf,
        insnStwcx,
        encOp31(12, 0, 0, 19u), // mfcr r12 -> CR0.EQ must be 0!
        // 4. All cache/sync/stream hints execute cleanly with 0 faults (dcbz zeroes 32B block!)
        insnDcbst, insnDcbt, insnDcbtst, insnDcbz, insnIcbi, insnSync, insnEieio, insnIsync, insnDssall,
        blr()
    });

    cpu.gpr[3] = targetAddr;
    cpu.gpr[6] = zeroLine;
    cpu.pc = code;
    cpu.lr = 0x051200u;
    cpu.runUntil(0x051200u, 1000u);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_EQ(mem.read32(targetAddr), 0x00000011u);
    EXPECT_NE(cpu.gpr[10] & 0x20000000u, 0u); // First stwcx. succeeded!
    EXPECT_EQ(cpu.gpr[11] & 0x20000000u, 0u); // Unreserved stwcx. failed!
    EXPECT_EQ(cpu.gpr[12] & 0x20000000u, 0u); // dcbf invalidated reservation!
    for (uint32_t i = 0; i < 32u; i += 4u) EXPECT_EQ(mem.read32(zeroLine + i), 0u);
}

// =========================================================================
// Sprint 10: Native PowerPC MacWeb (PPC) Tabbed Browsing & Reader Mode
// =========================================================================

TEST(PPCToolboxTest, MacWebPPCTabbedBrowsingAndReaderMode) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(tb.isAppCrashed());
    EXPECT_EQ(web.currentUrl(), "about:home");

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);

    // 1. Open Tab 1 via Cmd+T -> navigate to about:jstest via toolbar JSTest button (x=280, y=12)!
    tb.postKeyDown('t', 0x11, 0x0100u); // Cmd+T (File -> New Tab)
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    tb.postMouseDown(cont.left + 280, cont.top + 12);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 280, cont.top + 12);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:jstest");

    // 2. Open Tab 2 by clicking [+] button on the folder-tab strip (6 + 2*140 + 10 = 296, y=54)!
    tb.postMouseDown(cont.left + 296, cont.top + 54);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 296, cont.top + 54);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:home");

    // Load a rich multi-paragraph <article> into Tab 2 and toggle Reader Mode via Cmd+Shift+R!
    web.loadHtml("https://classicmac.local/article",
                 "<html><head><title>PowerPC Architecture</title></head><body>"
                 "<nav><a href='#'>Nav</a></nav>"
                 "<article><h1>PowerPC 601 &amp; G3</h1>"
                 "<p>The PowerPC RISC architecture brought blazing IEEE-754 floating-point speed to Classic Mac OS 7.5.5.</p>"
                 "<p>Native PEF/CFM applications run directly on Power Macintosh systems alongside legacy 68000 code via Mixed Mode.</p>"
                 "</article></body></html>", false);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_FALSE(web.isReaderMode());

    tb.postKeyDown('r', 0x0F, 0x0300u); // Cmd+Shift+R -> Toggle Reader Mode ON!
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(web.isReaderMode());

    // Click Reader toolbar button (x=496, y=12) -> toggles Reader Mode OFF!
    tb.postMouseDown(cont.left + 496, cont.top + 12);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 496, cont.top + 12);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_FALSE(web.isReaderMode());

    // Re-enable Reader Mode on Tab 2 via toolbar button, then switch to Tab 1 (x=6+140+40=186, y=54)!
    tb.postMouseDown(cont.left + 496, cont.top + 12);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 496, cont.top + 12);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(web.isReaderMode());

    // Switch to Tab 1 -> restores about:jstest cleanly!
    tb.postMouseDown(cont.left + 186, cont.top + 54);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 186, cont.top + 54);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:jstest");
    EXPECT_FALSE(web.isReaderMode());

    // Switch back to Tab 0 (x=40, y=54) -> restores about:home!
    tb.postMouseDown(cont.left + 40, cont.top + 54);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 40, cont.top + 54);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:home");

    // Close active tab via Cmd+W -> app stays running & switches to remaining Tab (about:jstest)!
    tb.postKeyDown('w', 0x0D, 0x0100u);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_EQ(web.currentUrl(), "about:jstest");
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 11: PowerPC fsqrt / fsqrts FPSCR semantics, Native Raytracer (PPC),
//            MacWeb (PPC) View Page Source (Cmd+U) & Page Info (Cmd+I)
// =========================================================================

TEST(PPCCPUTest, FsqrtFsqrtsFpscrVxsqrtSnanFprfAndRecordForm) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    cpu.reset();

    auto fsqrtsI = [](uint32_t d, uint32_t b, bool rc = false) { return fpA(59, d, 0, b, 0, 22, rc); };
    auto fsqrtI  = [](uint32_t d, uint32_t b, bool rc = false) { return fpA(63, d, 0, b, 0, 22, rc); };
    auto bitsOf  = [](double d) { uint64_t b = 0; std::memcpy(&b, &d, 8); return b; };
    auto fromBits = [](uint64_t b) { double d = 0; std::memcpy(&d, &b, 8); return d; };
    constexpr uint32_t kFprfMask = 0x0001F000u;

    // Canonical disassembly
    EXPECT_EQ(PPCCPU::disassemble(fsqrtI(1, 2)), "fsqrt f1, f2");
    EXPECT_EQ(PPCCPU::disassemble(fsqrtsI(3, 4)), "fsqrts f3, f4");
    EXPECT_EQ(PPCCPU::disassemble(fsqrtI(5, 6, true)), "fsqrt. f5, f6");
    EXPECT_EQ(PPCCPU::disassemble(fsqrtsI(7, 8, true)), "fsqrts. f7, f8");

    uint32_t code = 0x058000u;
    auto runProgram = [&](const std::vector<uint32_t>& insns) {
        std::vector<uint32_t> prog = insns;
        prog.push_back(blr());
        emitProgram(mem, code, prog);
        cpu.pc = code;
        cpu.lr = 0x058400u;
        cpu.halted = false;
        cpu.runUntil(0x058400u, 100000u);
    };

    // 1. Valid operands on the hot (Rc=0) path: exact IEEE results, no exceptions, FPRF tracks result class
    cpu.fpscr = 0u;
    cpu.fpr[1] = 2.0;
    cpu.fpr[2] = -0.0;
    cpu.fpr[3] = std::numeric_limits<double>::infinity();
    cpu.fpr[4] = 1.0e-310; // subnormal
    runProgram({fsqrtI(10, 1), fsqrtsI(11, 1), fsqrtI(13, 3), fsqrtI(14, 4), fsqrtI(12, 2)});
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    EXPECT_DOUBLE_EQ(cpu.fpr[10], std::sqrt(2.0));
    EXPECT_EQ(cpu.fpr[11], static_cast<double>(static_cast<float>(std::sqrt(2.0)))); // single-rounded!
    EXPECT_NE(cpu.fpr[11], cpu.fpr[10]);
    EXPECT_TRUE(std::isinf(cpu.fpr[13]) && cpu.fpr[13] > 0.0);
    EXPECT_GT(cpu.fpr[14], 0.0);
    EXPECT_EQ(bitsOf(cpu.fpr[12]), 0x8000000000000000ULL);                       // sqrt(-0) == -0
    EXPECT_EQ(cpu.fpscr & (ppc_fpscr::FX | ppc_fpscr::VX | ppc_fpscr::VXSQRT), 0u);
    EXPECT_EQ(cpu.fpscr & kFprfMask, 0x12u << 12);                               // FPRF = -Zero

    runProgram({fsqrtI(10, 1)});
    EXPECT_EQ(cpu.fpscr & kFprfMask, 0x04u << 12);                               // FPRF = +Normal

    // 2. Negative operand -> default QNaN + VXSQRT | VX | FX, FPRF = QNaN
    cpu.fpscr = 0u;
    cpu.fpr[5] = -4.0;
    runProgram({fsqrtI(15, 5)});
    EXPECT_TRUE(std::isnan(cpu.fpr[15]));
    EXPECT_EQ(bitsOf(cpu.fpr[15]), 0x7FF8000000000000ULL);
    EXPECT_NE(cpu.fpscr & ppc_fpscr::VXSQRT, 0u);
    EXPECT_NE(cpu.fpscr & ppc_fpscr::VX, 0u);
    EXPECT_NE(cpu.fpscr & ppc_fpscr::FX, 0u);
    EXPECT_EQ(cpu.fpscr & ppc_fpscr::VXSNAN, 0u);
    EXPECT_EQ(cpu.fpscr & kFprfMask, 0x11u << 12);

    // FX is only raised on a 0 -> 1 exception transition (sticky VXSQRT already set!)
    cpu.fpscr = ppc_fpscr::VXSQRT | ppc_fpscr::VX;
    runProgram({fsqrtsI(16, 5)});
    EXPECT_TRUE(std::isnan(cpu.fpr[16]));
    EXPECT_EQ(cpu.fpscr & ppc_fpscr::FX, 0u);

    // 3. Signaling NaN -> quieted NaN payload + VXSNAN (no VXSQRT)
    cpu.fpscr = 0u;
    cpu.fpr[6] = fromBits(0x7FF4000000000123ULL);
    runProgram({fsqrtI(17, 6)});
    EXPECT_EQ(bitsOf(cpu.fpr[17]), 0x7FFC000000000123ULL);
    EXPECT_NE(cpu.fpscr & ppc_fpscr::VXSNAN, 0u);
    EXPECT_EQ(cpu.fpscr & ppc_fpscr::VXSQRT, 0u);
    EXPECT_NE(cpu.fpscr & ppc_fpscr::FX, 0u);

    // Quiet NaN propagates silently
    cpu.fpscr = 0u;
    cpu.fpr[7] = std::numeric_limits<double>::quiet_NaN();
    runProgram({fsqrtI(18, 7)});
    EXPECT_TRUE(std::isnan(cpu.fpr[18]));
    EXPECT_EQ(cpu.fpscr & (ppc_fpscr::FX | ppc_fpscr::VX), 0u);

    // 4. Record forms (Rc=1, cold path): CR1 <- FPSCR[FX FEX VX OX]
    cpu.fpscr = 0u;
    cpu.cr = 0u;
    runProgram({fsqrtI(19, 5, true)});
    EXPECT_EQ(cpu.getCRField(1), 0xAu); // FX | VX
    cpu.fpscr = 0u;
    cpu.cr = 0u;
    runProgram({fsqrtsI(20, 1, true)});
    EXPECT_EQ(cpu.getCRField(1), 0u);
    EXPECT_EQ(cpu.fpr[20], static_cast<double>(static_cast<float>(std::sqrt(2.0))));

    // 5. Tight Newton-free vector-normalize loop (the Raytracer's hot path) stays exact over 1000 iterations
    cpu.fpscr = 0u;
    cpu.fpr[1] = 3.0; cpu.fpr[2] = 4.0; cpu.fpr[3] = 12.0; cpu.fpr[9] = 0.0;
    cpu.gpr[5] = 1000u;
    runProgram({
        mtctr(5),
        fmul(0, 1, 1), fmadd(0, 2, 2, 0), fmadd(0, 3, 3, 0), // |v|^2 = 169
        fsqrt(8, 0),                                          // 13
        fadd(9, 9, 8),
        bdnz(-20)
    });
    EXPECT_DOUBLE_EQ(cpu.fpr[9], 13000.0);
    EXPECT_EQ(cpu.fpscr & ppc_fpscr::VX, 0u);
}

TEST(PPCToolboxTest, RaytracerPPC32BitDirectColorRenderingDitherLightingAndControls) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildRaytracerPPCApp(dataFork, rsrc));
    EXPECT_TRUE(PEFLoader::isPEF(dataFork.data(), dataFork.size()));
    CfrgMember cfrg{};
    EXPECT_TRUE(PEFLoader::findPowerPCApp(rsrc, cfrg));

    // Genuine PPC FPU opcodes present in the code section: fsqrt, fmsub, fnmsub, fsel, fdiv, fctiwz
    auto countOps = [&](uint32_t op, uint32_t xo5) {
        size_t n = 0;
        for (size_t i = 0; i + 3 < dataFork.size(); i += 4) {
            uint32_t w = (uint32_t(dataFork[i]) << 24) | (uint32_t(dataFork[i + 1]) << 16) |
                         (uint32_t(dataFork[i + 2]) << 8) | uint32_t(dataFork[i + 3]);
            if ((w >> 26) == op && ((w >> 1) & 31u) == xo5) ++n;
        }
        return n;
    };
    EXPECT_GE(countOps(63, 22), 2u); // fsqrt
    EXPECT_GE(countOps(63, 28), 1u); // fmsub
    EXPECT_GE(countOps(63, 30), 4u); // fnmsub
    EXPECT_GE(countOps(63, 23), 6u); // fsel
    EXPECT_GE(countOps(63, 18), 3u); // fdiv

    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("raytrace-ppc", err)) << err;
    EXPECT_TRUE(tb.missingImports().empty());
    for (int i = 0; i < 24; ++i) tb.tickFrame(4000000u);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(tb.isAppCrashed()) << cpu.lastError;

    // Pause auto-orbit for deterministic comparisons ('o')
    tb.postKeyDown('o', 0x1F, 0);
    for (int i = 0; i < 12; ++i) tb.tickFrame(4000000u);
    ASSERT_FALSE(tb.isAppCrashed()) << cpu.lastError;

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    EXPECT_EQ(cont.width(), 2 * kRaytracerPPCRenderW);
    EXPECT_EQ(cont.height(), 30 + 2 * kRaytracerPPCRenderH + 20);
    const int vpTop = cont.top + 30, vpBottom = cont.bottom - 20;
    const uint8_t* cfb = qd.colorFramebuffer();
    auto px = [&](int x, int y) {
        size_t i = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
        return std::array<int, 3>{cfb[i], cfb[i + 1], cfb[i + 2]};
    };
    auto viewportHash = [&]() {
        uint64_t h = 1469598103934665603ull;
        for (int y = vpTop; y < vpBottom; y += 3)
            for (int x = cont.left; x < cont.right; x += 3) {
                auto c = px(x, y);
                h = (h ^ uint64_t((c[0] << 16) | (c[1] << 8) | c[2])) * 1099511628211ull;
            }
        return h;
    };
    auto equalPairRatio = [&]() {
        int eq = 0, total = 0;
        for (int y = vpTop + 4; y < vpBottom - 4; y += 7)
            for (int x = cont.left; x + 1 < cont.right; x += 2) {
                ++total;
                if (px(x, y) == px(x + 1, y)) ++eq;
            }
        return static_cast<double>(eq) / std::max(1, total);
    };

    // Sky (top of viewport) is blue-dominant; floor (bottom) has a high-contrast checkerboard
    auto sky = px(cont.left + 20, vpTop + 50);
    EXPECT_GT(sky[2], sky[0]);
    EXPECT_GT(sky[2], 150);
    int bright = 0, dark = 0;
    for (int x = cont.left; x < cont.right; ++x) {
        auto c = px(x, vpBottom - 8);
        if (c[0] + c[1] + c[2] > 540) ++bright;
        if (c[0] + c[1] + c[2] < 330) ++dark;
    }
    EXPECT_GT(bright, 60);
    EXPECT_GT(dark, 60);
    // Rich shading (spheres, speculars, reflections, fog): hundreds of distinct colors
    std::unordered_map<uint32_t, int> uniq;
    bool sawRed = false, sawBlue = false, sawGold = false;
    for (int y = vpTop; y < vpBottom; y += 2)
        for (int x = cont.left; x < cont.right; x += 2) {
            auto c = px(x, y);
            uniq[uint32_t((c[0] << 16) | (c[1] << 8) | c[2])]++;
            if (c[0] > 170 && c[1] < 80 && c[2] < 80) sawRed = true;
            if (c[2] > 170 && c[0] < 80 && c[1] < 140) sawBlue = true;
            if (c[0] > 180 && c[1] > 120 && c[2] < 70) sawGold = true;
        }
    EXPECT_GT(uniq.size(), 1500u);
    EXPECT_TRUE(sawRed);
    EXPECT_TRUE(sawBlue);
    EXPECT_TRUE(sawGold);

    // Dither ON = bilinear-scaled ditherCopy; 'd' -> Dither OFF = crisp 2x nearest pixel doubling
    double pairsDitherOn = equalPairRatio();
    uint64_t hDitherOn = viewportHash();
    tb.postKeyDown('d', 0x02, 0);
    for (int i = 0; i < 3; ++i) tb.tickFrame(4000000u);
    double pairsDitherOff = equalPairRatio();
    EXPECT_NE(viewportHash(), hDitherOn);
    EXPECT_GT(pairsDitherOff, 0.97);
    EXPECT_LT(pairsDitherOn, pairsDitherOff);

    // Toolbar Dither button (x ~ 250) flips it back ON
    tb.postMouseDown(cont.left + 250, cont.top + 15);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 250, cont.top + 15);
    for (int i = 0; i < 3; ++i) tb.tickFrame(4000000u);
    EXPECT_EQ(viewportHash(), hDitherOn);

    // 'l' -> Sunset lighting: warmer sky + re-rendered scene
    tb.postKeyDown('l', 0x25, 0);
    for (int i = 0; i < 12; ++i) tb.tickFrame(4000000u);
    ASSERT_FALSE(tb.isAppCrashed()) << cpu.lastError;
    auto skySunset = px(cont.left + 20, vpTop + 50);
    EXPECT_GT(skySunset[0], skySunset[2] + 40); // warm red-dominant horizon glow
    EXPECT_GT(skySunset[0], sky[0]);
    uint64_t hSunset = viewportHash();
    EXPECT_NE(hSunset, hDitherOn);

    // Right-arrow orbit nudge re-renders from a new camera angle
    tb.postKeyDown(29, 0x7C, 0);
    for (int i = 0; i < 12; ++i) tb.tickFrame(4000000u);
    EXPECT_NE(viewportHash(), hSunset);

    // Reset toolbar button (x ~ 340): Sun lighting, dither on, initial angle, orbit ON again
    tb.postMouseDown(cont.left + 340, cont.top + 15);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 340, cont.top + 15);
    for (int i = 0; i < 12; ++i) tb.tickFrame(4000000u);
    auto skyReset = px(cont.left + 20, vpTop + 50);
    EXPECT_GT(skyReset[2], skyReset[0]);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());

    tb.postKeyDown('q', 0x0C, 0);
    for (int i = 0; i < 6; ++i) tb.tickFrame(4000000u);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());

    // 8-bit indexed 640x480: ditherCopy produces a richer (Bayer-dithered) index mix than plain srcCopy
    {
        Memory mem8;
        PPCCPU cpu8(mem8);
        QuickDraw qd8(mem8);
        qd8.setColorMode(true);
        qd8.setDisplayMode(640, 480, 8);
        PPCToolbox tb8(mem8, cpu8, qd8);
        std::string err8;
        ASSERT_TRUE(tb8.launchDemo("raytrace-ppc", err8)) << err8;
        tb8.postKeyDown('o', 0x1F, 0);
        for (int i = 0; i < 30; ++i) tb8.tickFrame(4000000u);
        ASSERT_FALSE(tb8.isAppCrashed()) << cpu8.lastError;
        ASSERT_TRUE(mem8.indexedColorMode());
        uint32_t w8 = mem8.read32(lm::WindowList);
        MacRect c8 = mem8.readRect(mem8.derefHandle(mem8.read32(w8 + 118u)) + 2u);
        auto countIdx = [&]() {
            std::unordered_map<uint8_t, int> u;
            const uint8_t* vram = mem8.vram();
            int rb = mem8.activeScreenRowBytes();
            for (int y = c8.top + 34; y < c8.bottom - 24; ++y)
                for (int x = c8.left + 2; x < c8.right - 2; ++x) u[vram[y * rb + x]]++;
            return u.size();
        };
        size_t idxDither = countIdx();
        tb8.postKeyDown('d', 0x02, 0);
        for (int i = 0; i < 4; ++i) tb8.tickFrame(4000000u);
        size_t idxPlain = countIdx();
        EXPECT_GT(idxDither, 40u);
        EXPECT_GT(idxDither, idxPlain);
        EXPECT_FALSE(tb8.isAppCrashed());
    }
}

TEST(PPCToolboxTest, MacWebPPCViewPageSourceAndPageInfoFolderTabs) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_EQ(web.currentUrl(), "about:home");
    EXPECT_TRUE(tb.missingImports().empty());
    const std::string homeHtml = web.pageHtml();
    ASSERT_FALSE(homeHtml.empty());

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    auto clickTab = [&](int idx) {
        int x = cont.left + 6 + idx * 140 + 40;
        tb.postMouseDown(x, cont.top + 54);
        tb.tickFrame(400000u);
        tb.postMouseUp(x, cont.top + 54);
        for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    };

    // 1. Cmd+U -> View Page Source opens in a NEW folder tab (tab 1) with syntax-highlighted markup
    tb.postKeyDown('u', 0x20, 0x0100u);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "view-source:about:home");
    const std::string srcHtml = web.pageHtml();
    EXPECT_NE(srcHtml.find("hl-tag"), std::string::npos);
    EXPECT_NE(srcHtml.find("&lt;"), std::string::npos);
    EXPECT_NE(srcHtml, homeHtml);

    // 2. Back to tab 0 -> Cmd+I -> Page Info in a NEW tab (tab 2)
    clickTab(0);
    EXPECT_EQ(web.currentUrl(), "about:home");
    tb.postKeyDown('i', 0x22, 0x0100u);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:page-info?about:home");
    const std::string infoHtml = web.pageHtml();
    EXPECT_NE(infoHtml.find("about:home"), std::string::npos);
    EXPECT_NE(infoHtml, homeHtml);

    // 3. Folder tabs restore host-generated pages from cache (no network fetch!)
    clickTab(1);
    EXPECT_EQ(web.currentUrl(), "view-source:about:home");
    EXPECT_EQ(web.pageHtml(), srcHtml);
    clickTab(2);
    EXPECT_EQ(web.currentUrl(), "about:page-info?about:home");
    clickTab(0);
    EXPECT_EQ(web.currentUrl(), "about:home");

    // 4. Go menu items 8/9 are wired via MenuSelect dispatch too (MenuKey path verified above)
    for (const auto& imp : tb.loadedImports()) {
        if (imp.symbol == "WebBuildViewSource" || imp.symbol == "WebBuildPageInfo") {
            EXPECT_GE(imp.callCount, 1u) << imp.symbol;
        }
    }
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 12: Run to Cursor, MathLib/StdCLib/SoundLib completeness, MacWeb (PPC) Find & Bookmarks
// =========================================================================

TEST(PPCCPUTest, PPCRunToCursorTemporaryBreakpoint) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    cpu.reset();
    // r3 = 0; ctr = 5; loop: r3 += 3; bdnz loop; r3 += 1 (target); r3 += 2; blr
    uint32_t code = 0x05A000u;
    emitProgram(mem, code, {
        li(3, 0),
        li(4, 5),
        mtctr(4),
        addi(3, 3, 3),      // +12 loop body
        bdnz(-4),           // +16
        addi(3, 3, 1),      // +20 Run-to-Cursor target
        addi(3, 3, 2),      // +24
        blr()
    });
    const uint32_t loopAddr = code + 12u, target = code + 20u, retAddr = 0x05A400u;

    // 1. Unset: zero-overhead fast path
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);
    cpu.pc = code; cpu.lr = retAddr;
    cpu.runUntil(retAddr, 1000u);
    EXPECT_EQ(cpu.gpr[3], 18u);
    EXPECT_FALSE(cpu.hitBreakpoint);

    // 2. Run to Cursor (both run() and runUntil()) stops BEFORE target and auto-clears
    cpu.pc = code; cpu.lr = retAddr;
    cpu.setTempBreakpoint(target | 3u); // low bits masked to word alignment
    EXPECT_EQ(cpu.tempBreakpoint(), target);
    cpu.run(1000u);
    EXPECT_TRUE(cpu.hitBreakpoint);
    EXPECT_TRUE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.lastBreakpointPc, target);
    EXPECT_EQ(cpu.pc, target);
    EXPECT_EQ(cpu.gpr[3], 15u);
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);
    cpu.runUntil(retAddr, 1000u);
    EXPECT_FALSE(cpu.hitBreakpoint);
    EXPECT_FALSE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.gpr[3], 18u);
    EXPECT_TRUE(cpu.breakpoints().empty());

    // 3. Loop-body target: does not fire on the starting PC, fires on the first re-arrival
    cpu.pc = loopAddr; cpu.lr = retAddr; cpu.gpr[3] = 0u; cpu.ctr = 3u;
    cpu.setTempBreakpoint(loopAddr);
    cpu.runUntil(retAddr, 1000u);
    EXPECT_TRUE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.pc, loopAddr);
    EXPECT_EQ(cpu.gpr[3], 3u);

    // 4. Persistent breakpoint at the same address is NOT treated as a Run-to-Cursor stop
    cpu.pc = code; cpu.lr = retAddr;
    cpu.addBreakpoint(target);
    cpu.runUntil(retAddr, 1000u);
    EXPECT_TRUE(cpu.hitBreakpoint);
    EXPECT_FALSE(cpu.hitTempBreakpoint);
    EXPECT_TRUE(cpu.hasBreakpoint(target));
    cpu.setTempBreakpoint(code + 24u);
    cpu.clearBreakpoints();
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);

    // 5. stepOver uses the temp slot internally but never reports a Run-to-Cursor stop
    cpu.pc = code; cpu.lr = retAddr;
    cpu.stepOver();
    EXPECT_FALSE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);
}

TEST(PPCToolboxTest, MathLibTranscendentalsStdCLibAndSoundLib) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* lib, const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub(lib, sym, nullptr, &tv);
        return tv;
    };
    auto m1 = [&](const char* sym, double x) {
        cpu.fpr[1] = x;
        cpu.callTVector(stub("MathLib", sym), nullptr, 0);
        return cpu.fpr[1];
    };
    auto m2 = [&](const char* sym, double x, double y) {
        cpu.fpr[1] = x; cpu.fpr[2] = y;
        cpu.callTVector(stub("MathLib", sym), nullptr, 0);
        return cpu.fpr[1];
    };
    const double kPi = 3.14159265358979323846;

    // 1. MathLib transcendentals (f1[, f2] -> f1)
    EXPECT_NEAR(m1("atan", 1.0), kPi / 4.0, 1e-12);
    EXPECT_NEAR(m2("atan2", 1.0, -1.0), 3.0 * kPi / 4.0, 1e-12);
    EXPECT_NEAR(m1("asin", 0.5), kPi / 6.0, 1e-12);
    EXPECT_NEAR(m1("acos", 0.5), kPi / 3.0, 1e-12);
    EXPECT_NEAR(m1("tan", kPi / 4.0), 1.0, 1e-12);
    EXPECT_NEAR(m1("sinh", 1.0), std::sinh(1.0), 1e-12);
    EXPECT_NEAR(m1("cosh", 1.0), std::cosh(1.0), 1e-12);
    EXPECT_NEAR(m1("tanh", 0.5), std::tanh(0.5), 1e-12);
    EXPECT_NEAR(m2("pow", 2.0, 0.5), std::sqrt(2.0), 1e-12);
    EXPECT_NEAR(m1("log", std::exp(2.0)), 2.0, 1e-12);
    EXPECT_NEAR(m1("log10", 1.0e6), 6.0, 1e-12);
    EXPECT_NEAR(m1("exp", 1.0), std::exp(1.0), 1e-12);
    EXPECT_NEAR(m2("fmod", 7.5, 2.0), 1.5, 1e-12);
    EXPECT_DOUBLE_EQ(m1("ceil", -2.5), -2.0);
    EXPECT_DOUBLE_EQ(m1("floor", -2.5), -3.0);

    // ldexp / frexp / modf: double in f1 shadows r3..r4 -> int / pointer arg arrives in r5 (AIX/CFM ABI)
    cpu.fpr[1] = 0.75;
    uint32_t ldArgs[3] = {0u, 0u, 4u};
    cpu.callTVector(stub("MathLib", "ldexp"), ldArgs, 3);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], 12.0);
    uint32_t expPtr = mem.newPtr(8, true);
    cpu.fpr[1] = 48.0;
    uint32_t frArgs[3] = {0u, 0u, expPtr};
    cpu.callTVector(stub("MathLib", "frexp"), frArgs, 3);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], 0.75);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(expPtr)), 6);
    uint32_t ipPtr = mem.newPtr(8, true);
    cpu.fpr[1] = -3.25;
    uint32_t mfArgs[3] = {0u, 0u, ipPtr};
    cpu.callTVector(stub("MathLib", "modf"), mfArgs, 3);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], -0.25);
    uint64_t ipBits = (uint64_t(mem.read32(ipPtr)) << 32) | mem.read32(ipPtr + 4u);
    double ipVal = 0; std::memcpy(&ipVal, &ipBits, 8);
    EXPECT_DOUBLE_EQ(ipVal, -3.0);

    // 2. StdCLib conversions & formatted I/O
    uint32_t s = mem.newPtr(128, true), endP = mem.newPtr(4, true), buf = mem.newPtr(128, true);
    tb.writeCString(s, "2.5e3xyz");
    uint32_t sdArgs[2] = {s, endP};
    cpu.callTVector(stub("StdCLib", "strtod"), sdArgs, 2);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], 2500.0);
    EXPECT_EQ(mem.read32(endP), s + 5u);
    tb.writeCString(s, "  -0x1F!");
    uint32_t slArgs[3] = {s, endP, 16u};
    EXPECT_EQ(static_cast<int32_t>(cpu.callTVector(stub("StdCLib", "strtol"), slArgs, 3)), -31);
    EXPECT_EQ(mem.read32(endP), s + 7u);
    tb.writeCString(s, "4294967295");
    uint32_t sulArgs[3] = {s, 0u, 10u};
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "strtoul"), sulArgs, 3), 0xFFFFFFFFu);

    uint32_t fmt = mem.newPtr(64, true), strArg = mem.newPtr(32, true);
    tb.writeCString(fmt, "%d-%s");
    tb.writeCString(strArg, "abcdef");
    uint32_t snArgs[5] = {buf, 8u, fmt, 12345u, strArg};
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "snprintf"), snArgs, 5), 12u); // would-be length
    EXPECT_EQ(tb.readCString(buf), "12345-a");                               // truncated to cap-1

    uint32_t iOut = mem.newPtr(4, true), dOut = mem.newPtr(8, true), sOut = mem.newPtr(32, true);
    tb.writeCString(s, "42 3.5 mac");
    tb.writeCString(fmt, "%d %lf %s");
    uint32_t ssArgs[5] = {s, fmt, iOut, dOut, sOut};
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "sscanf"), ssArgs, 5), 3u);
    EXPECT_EQ(mem.read32(iOut), 42u);
    uint64_t dBits = (uint64_t(mem.read32(dOut)) << 32) | mem.read32(dOut + 4u);
    double dVal = 0; std::memcpy(&dVal, &dBits, 8);
    EXPECT_DOUBLE_EQ(dVal, 3.5);
    EXPECT_EQ(tb.readCString(sOut), "mac");

    // 3. <time.h>: Mac epoch (1904) time_t, gmtime / strftime / asctime / localtime+mktime round trip
    const uint32_t kY2kMac = 946684800u + 2082844800u; // 2000-01-01 00:00:00 UTC
    uint32_t tPtr = mem.newPtr(4, true);
    mem.write32(tPtr, kY2kMac);
    uint32_t tArg[1] = {tPtr};
    uint32_t tm = cpu.callTVector(stub("StdCLib", "gmtime"), tArg, 1);
    ASSERT_NE(tm, 0u);
    EXPECT_EQ(mem.read32(tm + 0u), 0u);    // tm_sec
    EXPECT_EQ(mem.read32(tm + 12u), 1u);   // tm_mday
    EXPECT_EQ(mem.read32(tm + 16u), 0u);   // tm_mon (Jan)
    EXPECT_EQ(mem.read32(tm + 20u), 100u); // tm_year (2000)
    EXPECT_EQ(mem.read32(tm + 24u), 6u);   // tm_wday (Saturday)
    EXPECT_EQ(mem.read32(tm + 28u), 0u);   // tm_yday
    tb.writeCString(fmt, "%Y-%m-%d %H:%M:%S");
    uint32_t sfArgs[4] = {buf, 64u, fmt, tm};
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "strftime"), sfArgs, 4), 19u);
    EXPECT_EQ(tb.readCString(buf), "2000-01-01 00:00:00");
    uint32_t atArg[1] = {tm};
    uint32_t asc = cpu.callTVector(stub("StdCLib", "asctime"), atArg, 1);
    EXPECT_EQ(tb.readCString(asc), "Sat Jan  1 00:00:00 2000\n");
    uint32_t ltm = cpu.callTVector(stub("StdCLib", "localtime"), tArg, 1);
    ASSERT_NE(ltm, 0u);
    uint32_t mkArg[1] = {ltm};
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "mktime"), mkArg, 1), kY2kMac); // exact round trip
    EXPECT_NE(cpu.callTVector(stub("StdCLib", "ctime"), tArg, 1), 0u);

    // 4. SoundLib: SndNewChannel / SndDoImmediate / SndChannelStatus (authentic SCStatus layout) / SysBeepState
    uint32_t chanOut = mem.newPtr(4, true);
    uint32_t ncArgs[4] = {chanOut, 5u, 0x80u, 0u}; // sampledSynth, initMono
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "SndNewChannel"), ncArgs, 4) & 0xFFFFu, 0u);
    uint32_t chan = mem.read32(chanOut);
    ASSERT_NE(chan, 0u);
    uint32_t cmd = mem.newPtr(8, true);
    mem.write16(cmd, 3u); // quietCmd
    uint32_t diArgs[2] = {chan, cmd};
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "SndDoImmediate"), diArgs, 2) & 0xFFFFu, 0u);
    uint32_t st = mem.newPtr(32, true);
    std::vector<uint8_t> junk(24, 0xEEu);
    mem.writeBytes(st, junk.data(), 24u);
    uint32_t csArgs[3] = {chan, 24u, st};
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "SndChannelStatus"), csArgs, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read8(st + 12u), 0u);        // scChannelBusy (idle)
    EXPECT_EQ(mem.read8(st + 13u), 0u);        // scChannelDisposed
    EXPECT_EQ(mem.read32(st + 16u), 0x80u);    // scChannelAttributes = initMono
    uint32_t badArgs[3] = {chan, 8u, st};      // too-short status record -> paramErr
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("InterfaceLib", "SndChannelStatus"), badArgs, 3)), -50);
    uint32_t beepState = mem.newPtr(4, true);
    uint32_t sbArgs[1] = {0u};
    cpu.callTVector(stub("InterfaceLib", "SndSetSysBeepState"), sbArgs, 1);
    uint32_t gbArgs[1] = {beepState};
    cpu.callTVector(stub("InterfaceLib", "SndGetSysBeepState"), gbArgs, 1);
    EXPECT_EQ(mem.read16(beepState), 0u);
    uint32_t dcArgs[2] = {chan, 1u};
    EXPECT_EQ(cpu.callTVector(stub("InterfaceLib", "SndDisposeChannel"), dcArgs, 2) & 0xFFFFu, 0u);
}

TEST(PPCToolboxTest, MacWebPPCFindInPageCmdFAndBookmarks) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);

    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());
    web.loadHtml("https://classicmac.local/find",
                 "<html><head><title>PowerPC Find Test</title></head><body>"
                 "<h1>PowerPC</h1><p>The PowerPC 601 powered the first Power Macintosh.</p>"
                 "<p>Later PowerPC G3 chips were faster still.</p></body></html>", false);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    const uint8_t* cfb = qd.colorFramebuffer();
    auto pxAt = [&](int lx, int ly) {
        size_t i = (static_cast<size_t>(cont.top + ly) * 1024u + static_cast<size_t>(cont.left + lx)) * 3u;
        return std::array<int, 3>{cfb[i], cfb[i + 1], cfb[i + 2]};
    };
    const int winH = cont.height();
    auto typeStr = [&](const char* str) {
        for (const char* p = str; *p; ++p) {
            tb.postKeyDown(static_cast<uint8_t>(*p), 0x00, 0);
            tb.tickFrame(400000u);
        }
    };

    // 1. Cmd+F opens the inline Find bar (platinum strip above the status bar)
    tb.postKeyDown('f', 0x03, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(400000u);
    auto fbBg = pxAt(600, winH - 30);
    EXPECT_EQ(fbBg[0], 0xE6);
    EXPECT_EQ(fbBg[2], 0xEC);

    // 2. Typing searches live: "powerpc" -> 3 case-insensitive matches (h1 + 2 paragraphs)
    typeStr("powerpc");
    EXPECT_EQ(web.findQuery(), "powerpc");
    EXPECT_EQ(web.findMatchCount(), 3);
    EXPECT_EQ(web.findCurrentIndex(), 0);

    // 3. Return / Cmd+G -> next, Shift+Return / Cmd+Shift+G -> previous
    tb.postKeyDown(13, 0x24, 0);
    tb.tickFrame(400000u);
    EXPECT_EQ(web.findCurrentIndex(), 1);
    tb.postKeyDown('g', 0x05, 0x0100u);
    tb.tickFrame(400000u);
    EXPECT_EQ(web.findCurrentIndex(), 2);
    tb.postKeyDown(13, 0x24, 0x0200u);
    tb.tickFrame(400000u);
    EXPECT_EQ(web.findCurrentIndex(), 1);
    tb.postKeyDown('g', 0x05, 0x0300u);
    tb.tickFrame(400000u);
    EXPECT_EQ(web.findCurrentIndex(), 0);

    // 4. Backspace narrows/widens the live search; nonsense -> "Not found"
    typeStr(" 601");
    EXPECT_EQ(web.findMatchCount(), 1);
    for (int i = 0; i < 4; ++i) { tb.postKeyDown(8, 0x33, 0); tb.tickFrame(400000u); }
    EXPECT_EQ(web.findMatchCount(), 3);
    typeStr("zzz");
    EXPECT_EQ(web.findMatchCount(), 0);
    for (int i = 0; i < 3; ++i) { tb.postKeyDown(8, 0x33, 0); tb.tickFrame(400000u); }
    EXPECT_EQ(web.findMatchCount(), 3);

    // 5. Next (>) button click in the Find bar, then Esc closes & clears highlights
    int before = web.findCurrentIndex();
    tb.postMouseDown(cont.left + 377, cont.top + winH - 27);
    tb.tickFrame(400000u);
    tb.postMouseUp(cont.left + 377, cont.top + winH - 27);
    tb.tickFrame(400000u);
    EXPECT_EQ(web.findCurrentIndex(), (before + 1) % 3);
    tb.postKeyDown(27, 0x35, 0);
    for (int i = 0; i < 2; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(web.findQuery().empty());
    EXPECT_TRUE(tb.isAppRunning()); // Esc closed the Find bar instead of quitting!
    auto vpBg = pxAt(600, winH - 30);
    EXPECT_FALSE(vpBg[0] == 0xE6 && vpBg[2] == 0xEC); // viewport reclaimed the strip

    // 6. Cmd+D bookmarks the page (+ live Bookmarks menu item), duplicates are ignored
    tb.postKeyDown('d', 0x02, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(400000u);
    ASSERT_EQ(tb.webBookmarks().size(), 1u);
    EXPECT_EQ(tb.webBookmarks()[0].first, "PowerPC Find Test");
    EXPECT_EQ(tb.webBookmarks()[0].second, "https://classicmac.local/find");
    tb.postKeyDown('d', 0x02, 0x0100u);
    tb.tickFrame(400000u);
    EXPECT_EQ(tb.webBookmarks().size(), 1u);
    web.navigate("about:jstest");
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    tb.postKeyDown('d', 0x02, 0x0100u);
    for (int i = 0; i < 2; ++i) tb.tickFrame(400000u);
    ASSERT_EQ(tb.webBookmarks().size(), 2u);
    const PPCMenu* bkMenu = tb.menuByID(132);
    ASSERT_NE(bkMenu, nullptr);
    EXPECT_EQ(bkMenu->title, "Bookmarks");
    ASSERT_EQ(bkMenu->items.size(), 5u); // Add, Show All, -, 2 bookmarks
    EXPECT_EQ(bkMenu->items[1].text, "Show All Bookmarks");
    EXPECT_EQ(bkMenu->items[3].text, "PowerPC Find Test");

    // 7. Go -> Bookmarks... (Cmd+B) opens about:bookmarks in a new folder tab listing both links
    tb.postKeyDown('b', 0x0B, 0x0100u);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:bookmarks");
    EXPECT_NE(web.pageHtml().find("https://classicmac.local/find"), std::string::npos);
    EXPECT_NE(web.pageHtml().find("about:jstest"), std::string::npos);

    // 8. Bookmark navigation import (as dispatched by the Bookmarks menu)
    uint32_t navTv = 0;
    tb.registerImportStub("InterfaceLib", "WebNavBookmark", nullptr, &navTv);
    uint32_t navArgs[1] = {1u};
    EXPECT_EQ(cpu.callTVector(navTv, navArgs, 1), 1u);
    EXPECT_EQ(web.currentUrl(), "about:jstest");
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 13: PowerPC CFM parity -- Icon Utilities, AppleEvents, Picture Utilities, MacWeb Dark Mode
// =========================================================================

TEST(PPCToolboxTest, IconUtilitiesSuitesPlotLabelsAndMaskHitTesting) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };

    // ICN#: 32x32 1-bit data (solid) + circular mask; icl8: 32x32 pure red (std CLUT index 35)
    uint32_t icnH = mem.newHandle(256, true), icl8H = mem.newHandle(1024, true);
    uint32_t icn = mem.derefHandle(icnH), icl8 = mem.derefHandle(icl8H);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            bool inCircle = (x - 15.5) * (x - 15.5) + (y - 15.5) * (y - 15.5) <= 15.0 * 15.0;
            uint32_t off = static_cast<uint32_t>(y * 4 + x / 8);
            mem.write8(icn + off, static_cast<uint8_t>(mem.read8(icn + off) | (0x80u >> (x & 7))));
            if (inCircle) mem.write8(icn + 128u + off, static_cast<uint8_t>(mem.read8(icn + 128u + off) | (0x80u >> (x & 7))));
            mem.write8(icl8 + static_cast<uint32_t>(y * 32 + x), 35u);
        }
    }
    uint32_t suiteOut = mem.newPtr(4, true);
    uint32_t a1[1] = {suiteOut};
    ASSERT_EQ(cpu.callTVector(stub("NewIconSuite"), a1, 1) & 0xFFFFu, 0u);
    uint32_t suite = mem.read32(suiteOut);
    ASSERT_NE(suite, 0u);
    uint32_t add1[3] = {icnH, suite, 0x49434E23u /* 'ICN#' */};
    uint32_t add2[3] = {icl8H, suite, 0x69636C38u /* 'icl8' */};
    EXPECT_EQ(cpu.callTVector(stub("AddIconToSuite"), add1, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(cpu.callTVector(stub("AddIconToSuite"), add2, 3) & 0xFFFFu, 0u);
    uint32_t got = mem.newPtr(4, true);
    uint32_t g1[3] = {got, suite, 0x69636C38u};
    EXPECT_EQ(cpu.callTVector(stub("GetIconFromSuite"), g1, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(got), icl8H);
    uint32_t g2[3] = {got, suite, 0x69637338u /* 'ics8' */};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetIconFromSuite"), g2, 3)), -2582); // noSuchIconErr

    // Finder labels
    uint32_t rgb = mem.newPtr(8, true), str = mem.newPtr(256, true);
    uint32_t gl[3] = {2u, rgb, str};
    EXPECT_EQ(cpu.callTVector(stub("GetLabel"), gl, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.readPString(str), "Hot");
    EXPECT_GT(mem.read16(rgb), 0xC000u);
    mem.write16(rgb, 0x1111u); mem.write16(rgb + 2u, 0x2222u); mem.write16(rgb + 4u, 0x3333u);
    mem.writePString(str, "Urgent");
    EXPECT_EQ(cpu.callTVector(stub("SetLabel"), gl, 3) & 0xFFFFu, 0u);
    mem.write16(rgb, 0u); mem.writePString(str, "");
    cpu.callTVector(stub("GetLabel"), gl, 3);
    EXPECT_EQ(mem.readPString(str), "Urgent");
    EXPECT_EQ(mem.read16(rgb + 2u), 0x2222u);
    uint32_t sl0[3] = {0u, rgb, str};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("SetLabel"), sl0, 3)), -50); // label 0 is fixed
    uint32_t ssl[2] = {suite, 5u};
    EXPECT_EQ(cpu.callTVector(stub("SetSuiteLabel"), ssl, 2) & 0xFFFFu, 0u);
    uint32_t gsl[1] = {suite};
    EXPECT_EQ(cpu.callTVector(stub("GetSuiteLabel"), gsl, 1) & 0xFFFFu, 5u);
    uint32_t ssl0[2] = {suite, 0u};
    cpu.callTVector(stub("SetSuiteLabel"), ssl0, 2);

    // PlotIconSuite: 8-bit icl8 masked by the ICN# circle, centered in a 48x48 rect
    uint32_t rect = mem.newPtr(8, true);
    mem.writeRect(rect, {100, 100, 148, 148}); // icon lands at (108,108)-(140,140)
    uint32_t pl[4] = {rect, 0u, 0u, suite};
    EXPECT_EQ(cpu.callTVector(stub("PlotIconSuite"), pl, 4) & 0xFFFFu, 0u);
    const uint8_t* vram = mem.vram();
    const int rb = mem.activeScreenRowBytes();
    const uint8_t redIdx = qd.nearestClutIndex({255, 0, 0});
    EXPECT_EQ(vram[124 * rb + 124], redIdx);     // icon center (inside mask)
    EXPECT_NE(vram[108 * rb + 108], redIdx);     // corner (outside circular mask) untouched
    // Selected transform darkens the icon
    uint32_t plSel[4] = {rect, 0u, 0x4000u, suite};
    cpu.callTVector(stub("PlotIconSuite"), plSel, 4);
    EXPECT_NE(vram[124 * rb + 124], redIdx);
    // Mask-accurate hit testing (Point passed by value: v << 16 | h)
    uint32_t hitIn[4] = {(124u << 16) | 124u, rect, 0u, suite};
    uint32_t hitCorner[4] = {(109u << 16) | 109u, rect, 0u, suite};
    uint32_t hitOut[4] = {(10u << 16) | 10u, rect, 0u, suite};
    EXPECT_EQ(cpu.callTVector(stub("PtInIconSuite"), hitIn, 4) & 0xFFu, 1u);
    EXPECT_EQ(cpu.callTVector(stub("PtInIconSuite"), hitCorner, 4) & 0xFFu, 0u);
    EXPECT_EQ(cpu.callTVector(stub("PtInIconSuite"), hitOut, 4) & 0xFFu, 0u);
    // GetIconSuite / PlotIconID with no resources -> resNotFound
    uint32_t gis[3] = {suiteOut, 128u, 0x707u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetIconSuite"), gis, 3)), -192);
    // DisposeIconSuite(disposeData = true)
    uint32_t dis[2] = {suite, 1u};
    EXPECT_EQ(cpu.callTVector(stub("DisposeIconSuite"), dis, 2) & 0xFFFFu, 0u);
    EXPECT_EQ(cpu.callTVector(stub("GetSuiteLabel"), gsl, 1) & 0xFFFFu, 0u);
}

TEST(PPCToolboxTest, AppleEventsListsRecordsCoercionDuplicateAndAESend) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto fcc = [](const char* s) { return (uint32_t(uint8_t(s[0])) << 24) | (uint32_t(uint8_t(s[1])) << 16) | (uint32_t(uint8_t(s[2])) << 8) | uint8_t(s[3]); };

    // 1. List of mixed shor/TEXT items with coercion on read
    uint32_t list = mem.newPtr(8, true), buf = mem.newPtr(64, true), tOut = mem.newPtr(4, true), szOut = mem.newPtr(4, true);
    uint32_t cl[4] = {0u, 0u, 0u, list};
    ASSERT_EQ(cpu.callTVector(stub("AECreateList"), cl, 4) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(list), fcc("list"));
    mem.write16(buf, 42u);
    uint32_t p1[5] = {list, 0u, fcc("shor"), buf, 2u};
    EXPECT_EQ(cpu.callTVector(stub("AEPutPtr"), p1, 5) & 0xFFFFu, 0u);
    mem.write16(buf, 7u);
    EXPECT_EQ(cpu.callTVector(stub("AEPutPtr"), p1, 5) & 0xFFFFu, 0u);
    tb.writeCString(buf, "123");
    uint32_t p3[5] = {list, 0u, fcc("TEXT"), buf, 3u};
    EXPECT_EQ(cpu.callTVector(stub("AEPutPtr"), p3, 5) & 0xFFFFu, 0u);
    uint32_t cntOut = mem.newPtr(4, true);
    uint32_t ci[2] = {list, cntOut};
    cpu.callTVector(stub("AECountItems"), ci, 2);
    EXPECT_EQ(mem.read32(cntOut), 3u);
    uint32_t gn3[8] = {list, 3u, fcc("long"), 0u, tOut, buf, 16u, szOut};
    EXPECT_EQ(cpu.callTVector(stub("AEGetNthPtr"), gn3, 8) & 0xFFFFu, 0u); // TEXT "123" -> long
    EXPECT_EQ(mem.read32(tOut), fcc("long"));
    EXPECT_EQ(mem.read32(buf), 123u);
    uint32_t gn1[8] = {list, 1u, fcc("TEXT"), 0u, tOut, buf, 16u, szOut};
    EXPECT_EQ(cpu.callTVector(stub("AEGetNthPtr"), gn1, 8) & 0xFFFFu, 0u); // shor 42 -> "42"
    EXPECT_EQ(mem.read32(szOut), 2u);
    EXPECT_EQ(mem.read8(buf), '4');
    EXPECT_EQ(mem.read8(buf + 1u), '2');
    uint32_t gnBad[8] = {list, 1u, fcc("PICT"), 0u, tOut, buf, 16u, szOut};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AEGetNthPtr"), gnBad, 8)), -1700); // errAECoercionFail

    // 2. AEDuplicateDesc is a deep copy
    uint32_t dup = mem.newPtr(8, true);
    uint32_t dd[2] = {list, dup};
    EXPECT_EQ(cpu.callTVector(stub("AEDuplicateDesc"), dd, 2) & 0xFFFFu, 0u);
    uint32_t del[2] = {dup, 1u};
    EXPECT_EQ(cpu.callTVector(stub("AEDeleteItem"), del, 2) & 0xFFFFu, 0u);
    uint32_t ciDup[2] = {dup, cntOut};
    cpu.callTVector(stub("AECountItems"), ciDup, 2);
    EXPECT_EQ(mem.read32(cntOut), 2u);
    cpu.callTVector(stub("AECountItems"), ci, 2);
    EXPECT_EQ(mem.read32(cntOut), 3u);

    // 3. AERecord keyword access + AECoerceDesc / AECoercePtr
    uint32_t rec = mem.newPtr(8, true);
    uint32_t cr[4] = {0u, 0u, 1u, rec};
    cpu.callTVector(stub("AECreateList"), cr, 4);
    EXPECT_EQ(mem.read32(rec), fcc("reco"));
    tb.writeCString(buf, "Mac");
    uint32_t pk[5] = {rec, fcc("name"), fcc("TEXT"), buf, 3u};
    EXPECT_EQ(cpu.callTVector(stub("AEPutKeyPtr"), pk, 5) & 0xFFFFu, 0u);
    mem.zeroBytes(buf, 16);
    uint32_t gk[7] = {rec, fcc("name"), fcc("TEXT"), tOut, buf, 16u, szOut};
    EXPECT_EQ(cpu.callTVector(stub("AEGetKeyPtr"), gk, 7) & 0xFFFFu, 0u);
    EXPECT_EQ(tb.readCString(buf), "Mac");
    uint32_t shDesc = mem.newPtr(8, true), txtDesc = mem.newPtr(8, true);
    mem.write16(buf, 7u);
    uint32_t cd[4] = {fcc("shor"), buf, 2u, shDesc};
    cpu.callTVector(stub("AECreateDesc"), cd, 4);
    uint32_t co[3] = {shDesc, fcc("TEXT"), txtDesc};
    EXPECT_EQ(cpu.callTVector(stub("AECoerceDesc"), co, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(txtDesc), fcc("TEXT"));
    EXPECT_EQ(mem.read8(mem.derefHandle(mem.read32(txtDesc + 4u))), '7');
    tb.writeCString(buf, "abc");
    uint32_t cp[5] = {fcc("TEXT"), buf, 3u, fcc("long"), txtDesc};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AECoercePtr"), cp, 5)), -1700);

    // 4. AESend dispatches to the installed guest handler (refcon delivered, kAEWaitReply reply)
    uint32_t hCode = 0x05C000u, hit = 0x05C800u;
    emitProgram(mem, hCode, {
        lis(6, static_cast<int16_t>(hit >> 16)), ori(6, 6, static_cast<uint16_t>(hit & 0xFFFFu)),
        stw(5, 0, 6),            // *hit = refcon
        lwz(7, 4, 6),            // r7 = *(hit+4) = desired result
        mr(3, 7),
        blr()
    });
    uint32_t hTvec = mem.newPtr(8, true);
    mem.write32(hTvec, hCode); mem.write32(hTvec + 4u, 0u);
    uint32_t nu[1] = {hTvec};
    uint32_t upp = cpu.callTVector(stub("NewAEEventHandlerUPP"), nu, 1);
    ASSERT_NE(upp, 0u);
    uint32_t ins[5] = {fcc("ccls"), fcc("eevt"), upp, 0x1234u, 0u};
    EXPECT_EQ(cpu.callTVector(stub("AEInstallEventHandler"), ins, 5) & 0xFFFFu, 0u);
    uint32_t ae = mem.newPtr(8, true), reply = mem.newPtr(8, true);
    uint32_t cae[6] = {fcc("ccls"), fcc("eevt"), 0u, 0xFFFFu, 0u, ae};
    EXPECT_EQ(cpu.callTVector(stub("AECreateAppleEvent"), cae, 6) & 0xFFFFu, 0u);
    mem.write32(hit + 4u, 0u);
    uint32_t snd[7] = {ae, reply, 3u /* kAEWaitReply */, 0u, 0xFFFFFFFFu, 0u, 0u};
    EXPECT_EQ(cpu.callTVector(stub("AESend"), snd, 7) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(hit), 0x1234u);
    EXPECT_EQ(mem.read32(reply), fcc("aevt"));
    // Handler failure is reported in the reply's 'errn' parameter
    mem.write32(hit + 4u, static_cast<uint32_t>(-1712));
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AESend"), snd, 7)), -1712);
    uint32_t ge[7] = {reply, fcc("errn"), fcc("shor"), tOut, buf, 4u, szOut};
    EXPECT_EQ(cpu.callTVector(stub("AEGetParamPtr"), ge, 7) & 0xFFFFu, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(buf)), -1712);
    // Unhandled event class -> errAEEventNotHandled
    uint32_t cae2[6] = {fcc("zzzz"), fcc("none"), 0u, 0xFFFFu, 0u, ae};
    cpu.callTVector(stub("AECreateAppleEvent"), cae2, 6);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("AESend"), snd, 7)), -1708);
    uint32_t dz[1] = {list};
    EXPECT_EQ(cpu.callTVector(stub("AEDisposeDesc"), dz, 1) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(list + 4u), 0u);
}

TEST(PPCToolboxTest, PictureUtilitiesGetPictInfoPixMapInfoAndRecordRetrieve) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };

    // PICT v2: red rect, blue oval, green polygon, 2 comments, 1 font, 1 text run
    std::vector<uint8_t> p;
    auto u8 = [&](uint8_t v) { p.push_back(v); };
    auto u16 = [&](uint16_t v) { u8(static_cast<uint8_t>(v >> 8)); u8(static_cast<uint8_t>(v)); };
    auto u32 = [&](uint32_t v) { u16(static_cast<uint16_t>(v >> 16)); u16(static_cast<uint16_t>(v)); };
    auto rect = [&](int16_t t, int16_t l, int16_t b, int16_t r) { u16(uint16_t(t)); u16(uint16_t(l)); u16(uint16_t(b)); u16(uint16_t(r)); };
    u16(0); rect(0, 0, 40, 60);
    u16(0x0011); u16(0x02FF);
    u16(0x0C00); u16(0xFFFE); u16(0); u32(0x00900000u); u32(0x00900000u); rect(0, 0, 40, 60); u32(0); // ext v2 header, 144 dpi
    u16(0x001A); u16(0xFFFF); u16(0); u16(0);          // red
    u16(0x0031); rect(4, 4, 20, 30);                   // paintRect
    u16(0x001A); u16(0); u16(0); u16(0xFFFF);          // blue
    u16(0x0051); rect(20, 30, 36, 56);                 // paintOval
    u16(0x001A); u16(0); u16(0xFFFF); u16(0);          // green
    u16(0x0071); u16(22); rect(2, 40, 18, 58); u16(2); u16(49); u16(18); u16(58); u16(18); u16(40); // triangle (v,h)
    u16(0x00A0); u16(100);                             // short comment kind 100
    u16(0x00A1); u16(200); u16(4); u32(0xCAFEF00Du);   // long comment kind 200
    u16(0x0003); u16(3);                               // TxFont Geneva
    u16(0x00FF);
    uint32_t picH = mem.newHandle(static_cast<uint32_t>(p.size()), true);
    mem.writeBytes(mem.derefHandle(picH), p.data(), static_cast<uint32_t>(p.size()));

    uint32_t info = mem.newPtr(104, true);
    uint32_t gpi[6] = {picH, info, 1u | 2u | 4u | 8u, 16u, 0u, 0u};
    ASSERT_EQ(cpu.callTVector(stub("GetPictInfo"), gpi, 6) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(info + 2u), 4u);           // uniqueColors: white, red, blue, green
    EXPECT_EQ(mem.read32(info + 14u), 0x00900000u); // hRes 144 dpi
    EXPECT_EQ(mem.readRect(info + 24u).right, 60);  // sourceRect
    EXPECT_EQ(mem.read32(info + 40u), 1u);          // rectCount
    EXPECT_EQ(mem.read32(info + 48u), 1u);          // ovalCount
    EXPECT_EQ(mem.read32(info + 56u), 1u);          // polyCount
    EXPECT_EQ(mem.read32(info + 72u), 2u);          // commentCount
    EXPECT_EQ(mem.read32(info + 76u), 2u);          // uniqueComments (recordComments)
    EXPECT_EQ(mem.read32(info + 84u), 1u);          // uniqueFonts (recordFontInfo)
    uint32_t ctH = mem.read32(info + 10u), palH = mem.read32(info + 6u);
    ASSERT_NE(ctH, 0u);
    ASSERT_NE(palH, 0u);
    EXPECT_EQ(mem.read16(mem.derefHandle(ctH) + 6u), 3u); // ctSize = 4 colors - 1
    EXPECT_EQ(mem.read16(mem.derefHandle(palH)), 4u);     // pmEntries
    EXPECT_EQ(mem.read16(mem.derefHandle(ctH) + 8u + 2u), 0xFFFFu); // most popular = white background
    // suppressBlackAndWhite drops white from the census
    uint32_t gpi2[6] = {picH, info, 16u, 16u, 0u, 0u};
    cpu.callTVector(stub("GetPictInfo"), gpi2, 6);
    EXPECT_EQ(mem.read32(info + 2u), 3u);
    // version / colorsRequested validation
    uint32_t gpiBadVer[6] = {picH, info, 0u, 16u, 0u, 1u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetPictInfo"), gpiBadVer, 6)), -11000);
    uint32_t gpiBadCol[6] = {picH, info, 0u, 300u, 0u, 0u};
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("GetPictInfo"), gpiBadCol, 6)), -11004);

    // GetPixMapInfo on a 32-bit PixMap with exactly 3 colors
    uint32_t pmH = mem.newHandle(50, true);
    uint32_t pm = mem.derefHandle(pmH);
    uint32_t px = mem.newPtr(8 * 8 * 4, true);
    for (int i = 0; i < 64; ++i) mem.write32(px + static_cast<uint32_t>(i * 4), i < 32 ? 0x00FF0000u : (i < 48 ? 0x0000FF00u : 0x000000FFu));
    mem.write32(pm, px); mem.write16(pm + 4u, 0x8000u | 32u); mem.writeRect(pm + 6u, {0, 0, 8, 8});
    mem.write32(pm + 22u, 0x00480000u); mem.write32(pm + 26u, 0x00480000u);
    mem.write16(pm + 30u, 16u); mem.write16(pm + 32u, 32u); mem.write16(pm + 34u, 3u); mem.write16(pm + 36u, 8u);
    uint32_t gpm[6] = {pmH, info, 0u, 0u, 0u, 0u};
    ASSERT_EQ(cpu.callTVector(stub("GetPixMapInfo"), gpm, 6) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(info + 2u), 3u);
    EXPECT_EQ(mem.read16(info + 22u), 32u);   // depth
    EXPECT_EQ(mem.read32(info + 68u), 1u);    // pixMapCount

    // NewPictInfo + RecordPictInfo + RecordPixMapInfo + RetrievePictInfo accumulate across sources
    uint32_t idOut = mem.newPtr(4, true);
    uint32_t npi[5] = {idOut, 1u, 8u, 0u, 0u};
    ASSERT_EQ(cpu.callTVector(stub("NewPictInfo"), npi, 5) & 0xFFFFu, 0u);
    uint32_t id = mem.read32(idOut);
    uint32_t rpi[2] = {id, picH};
    uint32_t rpm[2] = {id, pmH};
    EXPECT_EQ(cpu.callTVector(stub("RecordPictInfo"), rpi, 2) & 0xFFFFu, 0u);
    EXPECT_EQ(cpu.callTVector(stub("RecordPixMapInfo"), rpm, 2) & 0xFFFFu, 0u);
    uint32_t rtv[3] = {id, info, 8u};
    EXPECT_EQ(cpu.callTVector(stub("RetrievePictInfo"), rtv, 3) & 0xFFFFu, 0u);
    EXPECT_EQ(mem.read32(info + 40u), 1u);    // rectCount from the PICT
    EXPECT_EQ(mem.read32(info + 68u), 1u);    // pixMapCount from the PixMap
    EXPECT_EQ(mem.read32(info + 2u), 4u);     // union of {white, red, blue, green} and {red, green, blue}
    EXPECT_EQ(mem.read16(info + 22u), 32u);
    uint32_t dpi[1] = {id};
    EXPECT_EQ(cpu.callTVector(stub("DisposPictInfo"), dpi, 1) & 0xFFFFu, 0u);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("DisposePictInfo"), dpi, 1)), -11001); // pictInfoIDErr
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(stub("RetrievePictInfo"), rtv, 3)), -11001);
}

TEST(PPCToolboxTest, MacWebPPCPreferDarkModeMenuToggle) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());
    const PPCMenu* go = tb.menuByID(131);
    ASSERT_NE(go, nullptr);
    ASSERT_EQ(go->items.size(), 15u);
    EXPECT_EQ(go->items[12].text, "Prefer Dark Mode");
    EXPECT_FALSE(go->items[12].checked);
    EXPECT_FALSE(web.prefersDarkMode());

    auto pickGoItem13 = [&]() {
        tb.postMouseDown(118, 10);                 // "Go" menu title
        tb.tickFrame(400000u);
        tb.postMouseMove(150, 30 + 12 * 16, true); // row 13 (16px rows from y=22)
        tb.tickFrame(400000u);
        tb.postMouseUp(150, 30 + 12 * 16);
        for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    };
    pickGoItem13();
    EXPECT_TRUE(web.prefersDarkMode());
    EXPECT_TRUE(tb.menuByID(131)->items[12].checked);
    pickGoItem13();
    EXPECT_FALSE(web.prefersDarkMode());
    EXPECT_FALSE(tb.menuByID(131)->items[12].checked);
    // Host-side preference (e.g. classicmac.ini prefer_dark_mode) is reflected at app launch
    tb.stopApplication();
    web.setPrefersDarkMode(true);
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    ASSERT_NE(tb.menuByID(131), nullptr);
    EXPECT_TRUE(tb.menuByID(131)->items[12].checked);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 14 Tests: FixMath + Math64 wide, Styled TextEdit, Pop-Up CDEF,
//                  Mandelbrot (PPC) Julia / zoom-out / color cycling
// =========================================================================

TEST(PPCToolboxTest, PPCFixMathWide64BitAndTrigCFMImports) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    auto s32 = [](uint32_t v) { return static_cast<int32_t>(v); };
    const double kPi = 3.14159265358979323846;

    // 1. Fixed (16.16) arithmetic
    EXPECT_EQ(call("FixMul", {0x00018000u, 0x00020000u}), 0x00030000u);              // 1.5 * 2.0
    EXPECT_EQ(s32(call("FixMul", {0xFFFF8000u, 0x00040000u})), -0x00020000);         // -0.5 * 4
    EXPECT_EQ(call("FixDiv", {0x00030000u, 0x00020000u}), 0x00018000u);              // 3 / 2
    EXPECT_EQ(call("FixDiv", {0x00010000u, 0u}), 0x7FFFFFFFu);                       // divide by zero saturates
    EXPECT_EQ(call("FixRatio", {1u, 3u}), 0x5555u);
    EXPECT_EQ(static_cast<int16_t>(call("FixRound", {0x00018000u})), 2);
    EXPECT_EQ(static_cast<int16_t>(call("FixRound", {0x00014000u})), 1);
    EXPECT_EQ(call("Long2Fix", {7u}), 0x00070000u);
    EXPECT_EQ(call("Long2Fix", {40000u}), 0x7FFFFFFFu);                              // saturates
    EXPECT_EQ(call("Fix2Long", {0x00034000u}), 3u);
    // 2. Fract (2.30) arithmetic
    EXPECT_EQ(call("Fix2Frac", {0x00008000u}), 0x20000000u);                         // 0.5
    EXPECT_EQ(call("Frac2Fix", {0x40000000u}), 0x00010000u);                         // 1.0
    EXPECT_EQ(call("FracMul", {0x40000000u, 0x20000000u}), 0x20000000u);
    EXPECT_EQ(call("FracDiv", {0x20000000u, 0x40000000u}), 0x20000000u);
    EXPECT_EQ(call("FracSqrt", {0x10000000u}), 0x20000000u);                         // sqrt(0.25) = 0.5
    EXPECT_EQ(call("FracSqrt", {0x40000000u}), 0x40000000u);
    // 3. Trig in fixed-point radians
    const int32_t halfPi = static_cast<int32_t>(std::lround(kPi / 2.0 * 65536.0));
    EXPECT_NEAR(s32(call("FracSin", {static_cast<uint32_t>(halfPi)})), std::sin(halfPi / 65536.0) * 1073741824.0, 2.0);
    EXPECT_EQ(call("FracCos", {0u}), 0x40000000u);
    EXPECT_NEAR(s32(call("FracSin", {0xFFFF0000u})), std::sin(-1.0) * 1073741824.0, 2.0);
    EXPECT_NEAR(s32(call("FixATan2", {0x00010000u, 0x00010000u})), kPi / 4.0 * 65536.0, 1.0);
    EXPECT_NEAR(s32(call("FixATan2", {0xFFFF0000u, 0u})), kPi * 65536.0, 1.0);
    // 4. Fixed/Fract <-> double (f1)
    cpu.callTVector(stub("Fix2X"), std::array<uint32_t, 1>{0x00018000u}.data(), 1);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], 1.5);
    cpu.callTVector(stub("Frac2X"), std::array<uint32_t, 1>{0x20000000u}.data(), 1);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], 0.5);
    cpu.fpr[1] = 2.25;
    EXPECT_EQ(cpu.callTVector(stub("X2Fix"), nullptr, 0), 0x00024000u);
    cpu.fpr[1] = -0.25;
    EXPECT_EQ(s32(cpu.callTVector(stub("X2Frac"), nullptr, 0)), -0x10000000);

    // 5. Math64 wide = {SInt32 hi; UInt32 lo}
    uint32_t wA = mem.newPtr(8, true), wB = mem.newPtr(8, true), rem = mem.newPtr(4, true);
    auto setW = [&](uint32_t p, int64_t v) { mem.write32(p, static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32)); mem.write32(p + 4u, static_cast<uint32_t>(v)); };
    auto getW = [&](uint32_t p) { return static_cast<int64_t>((static_cast<uint64_t>(mem.read32(p)) << 32) | mem.read32(p + 4u)); };
    EXPECT_EQ(call("WideMultiply", {0x7FFFFFFFu, 0x7FFFFFFFu, wA}), wA);
    EXPECT_EQ(mem.read32(wA), 0x3FFFFFFFu);
    EXPECT_EQ(mem.read32(wA + 4u), 0x00000001u);
    call("WideMultiply", {static_cast<uint32_t>(-2), 3u, wA});
    EXPECT_EQ(getW(wA), -6);
    setW(wA, 0xFFFFFFFFll); setW(wB, 1);
    call("WideAdd", {wA, wB});
    EXPECT_EQ(getW(wA), 0x100000000ll);                                              // carry into hi
    EXPECT_EQ(static_cast<int16_t>(call("WideCompare", {wA, wB})), 1);
    EXPECT_EQ(static_cast<int16_t>(call("WideCompare", {wB, wA})), -1);
    EXPECT_EQ(static_cast<int16_t>(call("WideCompare", {wA, wA})), 0);
    call("WideSubtract", {wA, wB});
    EXPECT_EQ(getW(wA), 0xFFFFFFFFll);                                               // borrow from hi
    call("WideNegate", {wA});
    EXPECT_EQ(getW(wA), -0xFFFFFFFFll);
    setW(wA, 0x100000000ll);
    EXPECT_EQ(call("WideDivide", {wA, 3u, rem}), 1431655765u);
    EXPECT_EQ(mem.read32(rem), 1u);
    setW(wA, 0x200000001ll);
    call("WideWideDivide", {wA, 2u, rem});
    EXPECT_EQ(getW(wA), 0x100000000ll);
    EXPECT_EQ(mem.read32(rem), 1u);
    setW(wA, 10); call("WideShift", {wA, 2u});
    EXPECT_EQ(getW(wA), 3);                                                          // 10/4 = 2.5 rounds to 3
    setW(wA, 10); call("WideBitShift", {wA, 2u});
    EXPECT_EQ(getW(wA), 2);                                                          // truncating
    setW(wA, 3); call("WideBitShift", {wA, static_cast<uint32_t>(-33)});
    EXPECT_EQ(getW(wA), 3ll << 33);
    setW(wA, 1000000ll * 1000000ll);
    EXPECT_EQ(call("WideSquareRoot", {wA}), 1000000u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCStyledTextEditAndPopupMenuCDEF) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    const uint8_t* vram = mem.vram();
    const int rb = mem.activeScreenRowBytes();

    uint32_t wRect = mem.newPtr(8, true), wTitle = mem.newPtr(16, true);
    mem.writeRect(wRect, {40, 40, 360, 460});
    mem.writePString(wTitle, "Styled");
    uint32_t winPtr = call("NewCWindow", {0, wRect, wTitle, 1, 0, 0xFFFFFFFFu, 1, 0});
    ASSERT_NE(winPtr, 0u);
    call("SetPort", {winPtr});

    // ---- 1. Styled TextEdit ----
    uint32_t teRect = mem.newPtr(8, true);
    mem.writeRect(teRect, {130, 10, 240, 300});
    uint32_t teH = call("TEStyleNew", {teRect, teRect});
    ASSERT_NE(teH, 0u);
    const int16_t font = static_cast<int16_t>(mem.read16(mem.derefHandle(teH) + 74u));
    uint32_t txt = mem.newPtr(64, true);
    const char* init = "Hello Styled World";
    mem.writeBytes(txt, init, 18u);
    call("TESetText", {txt, 18u, teH});
    call("TEActivate", {teH});

    uint32_t ts = mem.newPtr(12, true), lh = mem.newPtr(2, true), asc = mem.newPtr(2, true);
    auto writeTS = [&](int16_t f, uint8_t face, int16_t size, uint16_t r, uint16_t g, uint16_t b) {
        mem.write16(ts, static_cast<uint16_t>(f)); mem.write8(ts + 2u, face); mem.write8(ts + 3u, 0u);
        mem.write16(ts + 4u, static_cast<uint16_t>(size));
        mem.write16(ts + 6u, r); mem.write16(ts + 8u, g); mem.write16(ts + 10u, b);
    };
    struct Got { int16_t font; uint8_t face; int16_t size; uint16_t r, g, b; int16_t lineH, ascent; };
    auto getStyle = [&](uint32_t off) {
        call("TEGetStyle", {off, ts, lh, asc, teH});
        return Got{static_cast<int16_t>(mem.read16(ts)), mem.read8(ts + 2u), static_cast<int16_t>(mem.read16(ts + 4u)),
                   mem.read16(ts + 6u), mem.read16(ts + 8u), mem.read16(ts + 10u),
                   static_cast<int16_t>(mem.read16(lh)), static_cast<int16_t>(mem.read16(asc))};
    };
    Got plain = getStyle(2);
    EXPECT_EQ(plain.face, 0u);
    const int16_t plainLineH = plain.lineH;

    // "Styled" [6..12): bold + 24pt + red (doFace | doSize | doColor)
    call("TESetSelect", {6u, 12u, teH});
    writeTS(font, 1, 24, 0xFFFF, 0, 0);
    call("TESetStyle", {2u | 4u | 8u, ts, 1u, teH});
    Got s7 = getStyle(7);
    EXPECT_EQ(s7.face, 1u);
    EXPECT_EQ(s7.size, 24);
    EXPECT_EQ(s7.r, 0xFFFFu);
    EXPECT_EQ(s7.g, 0u);
    EXPECT_EQ(s7.font, font);
    EXPECT_GE(s7.lineH, 28);                 // line grows to fit the 24pt run
    EXPECT_GT(s7.lineH, plainLineH);
    Got s2 = getStyle(2);
    EXPECT_EQ(s2.face, 0u);
    EXPECT_EQ(s2.size, 12);
    EXPECT_EQ(s2.lineH, s7.lineH);           // same line -> same (tallest-run) metrics

    // TEContinuousStyle: continuous over "Styled", not over "Hello Styled"
    uint32_t modeP = mem.newPtr(2, true);
    mem.write16(modeP, 15u);
    EXPECT_EQ(call("TEContinuousStyle", {modeP, ts, teH}) & 0xFFu, 1u);
    EXPECT_EQ(mem.read16(modeP), 15u);
    EXPECT_EQ(mem.read8(ts + 2u), 1u);
    EXPECT_EQ(mem.read16(ts + 4u), 24u);
    call("TESetSelect", {0u, 12u, teH});
    mem.write16(modeP, 15u);
    EXPECT_EQ(call("TEContinuousStyle", {modeP, ts, teH}) & 0xFFu, 0u);
    EXPECT_EQ(mem.read16(modeP), 3u);        // size + color not continuous; font + face kept
    EXPECT_EQ(mem.read8(ts + 2u), 0u);       // no face bit common to every char

    // doToggle + doFace: italic on, then off again over "Hello"
    call("TESetSelect", {0u, 5u, teH});
    writeTS(font, 2, 0, 0, 0, 0);
    call("TESetStyle", {2u | 32u, ts, 1u, teH});
    EXPECT_EQ(getStyle(1).face, 2u);
    call("TESetStyle", {2u | 32u, ts, 1u, teH});
    EXPECT_EQ(getStyle(1).face, 0u);
    // addSize: +6pt
    writeTS(font, 0, 6, 0, 0, 0);
    call("TESetStyle", {16u, ts, 1u, teH});
    EXPECT_EQ(getStyle(0).size, 18);
    EXPECT_EQ(getStyle(5).size, 12);         // the space after "Hello" is untouched

    // TEGetHeight (styled, 1-based lines) and TEGetPoint / TEGetOffset round trip
    EXPECT_EQ(static_cast<int32_t>(call("TEGetHeight", {1u, 1u, teH})), s7.lineH);
    uint32_t p0 = call("TEGetPoint", {0u, teH});
    EXPECT_EQ(static_cast<int16_t>(p0 & 0xFFFFu), 12);           // destRect.left + 2
    EXPECT_EQ(static_cast<int16_t>(p0 >> 16), 130 + s7.lineH);    // bottom of line 1
    uint32_t p6 = call("TEGetPoint", {6u, teH}), p7 = call("TEGetPoint", {7u, teH});
    EXPECT_EQ(static_cast<int>(p7 & 0xFFFFu) - static_cast<int>(p6 & 0xFFFFu), QuickDraw::styledCharWidth(font, 'S', 1));
    uint32_t q7 = (((p7 >> 16) - 3u) << 16) | ((p7 & 0xFFFFu) + 1u);
    EXPECT_EQ(static_cast<int16_t>(call("TEGetOffset", {q7, teH})), 7);

    // TEStyleInsert with a StScrpRec: " Mac" underlined blue
    call("TESetSelect", {18u, 18u, teH});
    uint32_t stH = mem.newHandle(22, true);
    {
        uint32_t sp = mem.derefHandle(stH);
        mem.write16(sp, 1u);
        mem.write32(sp + 2u, 0u);  mem.write16(sp + 6u, 16u); mem.write16(sp + 8u, 12u);
        mem.write16(sp + 10u, static_cast<uint16_t>(font)); mem.write8(sp + 12u, 4u);
        mem.write16(sp + 14u, 12u);
        mem.write16(sp + 16u, 0u); mem.write16(sp + 18u, 0u); mem.write16(sp + 20u, 0xFFFFu);
    }
    mem.writeBytes(txt, " Mac", 4u);
    call("TEStyleInsert", {txt, 4u, stH, teH});
    Got s19 = getStyle(19);
    EXPECT_EQ(s19.face, 4u);
    EXPECT_EQ(s19.b, 0xFFFFu);
    EXPECT_EQ(s19.r, 0u);
    // Null-selection style: bold applied at the caret is used by the next typed char
    writeTS(font, 1, 0, 0, 0, 0);
    call("TESetStyle", {2u, ts, 0u, teH});
    call("TEKey", {'!', teH});
    Got sBang = getStyle(22);
    EXPECT_EQ(sBang.face, 5u);               // underline (inherited) | bold (null style)
    EXPECT_EQ(sBang.b, 0xFFFFu);
    uint32_t hText = call("TEGetText", {teH});
    std::string full(mem.getHandleSize(hText), '\0');
    mem.readBytes(mem.derefHandle(hText), &full[0], static_cast<uint32_t>(full.size()));
    EXPECT_EQ(full, "Hello Styled World Mac!");

    // Second line: plain text below the tall first line
    mem.writeBytes(txt, "\rLine two", 9u);
    call("TEInsert", {txt, 9u, teH});
    Got l2 = getStyle(27);
    EXPECT_EQ(static_cast<int32_t>(call("TEGetHeight", {2u, 1u, teH})), s7.lineH + l2.lineH);
    EXPECT_LT(l2.lineH, s7.lineH);
    uint32_t p27 = call("TEGetPoint", {27u, teH});
    EXPECT_EQ(static_cast<int16_t>(p27 >> 16), 130 + s7.lineH + l2.lineH);

    // Rendering: red "Styled" run and blue " Mac" run are both visible on screen
    call("TESetSelect", {0u, 0u, teH});
    call("TEUpdate", {teRect, teH});
    const uint8_t redIdx = qd.nearestClutIndex({255, 0, 0}), blueIdx = qd.nearestClutIndex({0, 0, 255});
    int redPx = 0, bluePx = 0;
    for (int y = 170; y < 280; ++y) {
        for (int x = 50; x < 340; ++x) {
            uint8_t v = vram[y * rb + x];
            redPx += (v == redIdx);
            bluePx += (v == blueIdx);
        }
    }
    EXPECT_GT(redPx, 40);
    EXPECT_GT(bluePx, 20);
    call("TEDispose", {teH});

    // ---- 2. Pop-Up Menu CDEF (popupMenuProc = 1008) ----
    uint32_t mTitle = mem.newPtr(16, true), mItems = mem.newPtr(64, true);
    mem.writePString(mTitle, "Colors");
    uint32_t menuH = call("NewMenu", {300u, mTitle});
    ASSERT_NE(menuH, 0u);
    mem.writePString(mItems, "Red;Green;Blue;Cyan");
    call("AppendMenu", {menuH, mItems});

    uint32_t cRect = mem.newPtr(8, true), cTitle = mem.newPtr(16, true);
    mem.writeRect(cRect, {20, 20, 40, 220});
    mem.writePString(cTitle, "Color:");
    mem.write32(cpu.gpr[1] + 56u, 0x1234u); // arg 8: refCon
    uint32_t ctlH = call("NewControl", {winPtr, cRect, cTitle, 1u, 0u, 300u, 60u, 1008u});
    ASSERT_NE(ctlH, 0u);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlMinimum", {ctlH})), 1);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlMaximum", {ctlH})), 4);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlValue", {ctlH})), 1);
    EXPECT_EQ(call("GetControlPopupMenuHandle", {ctlH}), menuH);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlPopupMenuID", {ctlH})), 300);

    // Box at local (20, 80)-(39, 219) -> global top 60, left 120; frame + drop shadow drawn in black
    const uint8_t blackIdx = qd.nearestClutIndex({0, 0, 0});
    EXPECT_EQ(vram[70 * rb + 120], blackIdx);       // left frame edge
    EXPECT_EQ(vram[60 * rb + 200], blackIdx);       // top frame edge
    EXPECT_EQ(vram[79 * rb + 200], blackIdx);       // bottom shadow
    auto boxHash = [&]() {
        uint64_t h = 1469598103934665603ull;
        for (int y = 61; y < 78; ++y) for (int x = 121; x < 250; ++x) h = (h ^ vram[y * rb + x]) * 1099511628211ull;
        return h;
    };
    auto titleInk = [&]() {
        int n = 0;
        for (int y = 61; y < 78; ++y) for (int x = 60; x < 118; ++x) n += (vram[y * rb + x] == blackIdx);
        return n;
    };
    EXPECT_GT(titleInk(), 20);                       // "Color:" in the title column
    uint64_t hRed = boxHash();
    const uint8_t underDropdown = vram[110 * rb + 160];

    // FindControl hit -> kControlMenuPart (2)
    uint32_t whichCtl = mem.newPtr(4, true);
    EXPECT_EQ(static_cast<int16_t>(call("FindControl", {(30u << 16) | 150u, winPtr, whichCtl})), 2);
    EXPECT_EQ(mem.read32(whichCtl), ctlH);

    // TrackControl: release over item 3 ("Blue"): dropdown row k top = boxTop + 1 + (k-1)*16
    tb.postMouseUp(140, 60 + 1 + 32 + 8);
    EXPECT_EQ(static_cast<int16_t>(call("TrackControl", {ctlH, (30u << 16) | 150u, 0u})), 2);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlValue", {ctlH})), 3);
    uint64_t hBlue = boxHash();
    EXPECT_NE(hBlue, hRed);                          // box now shows "Blue"
    EXPECT_EQ(vram[110 * rb + 160], underDropdown);  // dropdown pixels restored
    // Release outside the menu -> 0, value unchanged
    tb.postMouseUp(500, 400);
    EXPECT_EQ(static_cast<int16_t>(call("TrackControl", {ctlH, (30u << 16) | 150u, 0u})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlValue", {ctlH})), 3);
    // SetControlValue(1) redraws "Red" exactly as at creation
    call("SetControlValue", {ctlH, 1u});
    EXPECT_EQ(boxHash(), hRed);
    // Dragging down from item 1 to item 4 ("Cyan") also works with the box re-centered on item 1
    tb.postMouseUp(140, 60 + 1 + 48 + 8);
    EXPECT_EQ(static_cast<int16_t>(call("TrackControl", {ctlH, (30u << 16) | 150u, 0u})), 2);
    EXPECT_EQ(static_cast<int16_t>(call("GetControlValue", {ctlH})), 4);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, MandelbrotPPCInteractiveZoomJuliaAndPaletteCycle) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildMandelbrotPPCApp(dataFork, rsrc));
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setHiResMode(true);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("Mandelbrot (PPC)", dataFork, rsrc, err)) << err;
    EXPECT_TRUE(tb.missingImports().empty());
    auto pump = [&](int frames) { for (int i = 0; i < frames; ++i) tb.tickFrame(4000000u); };
    pump(15);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(tb.isAppCrashed());

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    const uint8_t* cfb = qd.colorFramebuffer();
    ASSERT_NE(cfb, nullptr);
    const int kHud = 28, kStatus = 20;
    auto hashRegion = [&](int y0, int y1, int& dark) {
        uint64_t h = 1469598103934665603ull;
        dark = 0;
        for (int y = y0; y < y1; y += 2) {
            for (int x = cont.left + 4; x < cont.right - 4; x += 2) {
                size_t idx = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
                uint32_t rgb = (uint32_t(cfb[idx]) << 16) | (uint32_t(cfb[idx + 1]) << 8) | cfb[idx + 2];
                if (cfb[idx] < 16 && cfb[idx + 1] < 16 && cfb[idx + 2] < 16) ++dark;
                h = (h ^ rgb) * 1099511628211ull;
            }
        }
        return h;
    };
    auto fractal = [&](int& dark) { return hashRegion(cont.top + kHud + 2, cont.bottom - kStatus - 2, dark); };
    auto statusInk = [&]() {
        int n = 0;
        for (int y = cont.bottom - kStatus + 2; y < cont.bottom - 2; ++y) {
            for (int x = cont.left + 4; x < cont.left + 400; ++x) {
                size_t idx = (static_cast<size_t>(y) * 1024u + static_cast<size_t>(x)) * 3u;
                n += (cfb[idx] < 64 && cfb[idx + 1] < 64 && cfb[idx + 2] < 64);
            }
        }
        return n;
    };
    int darkM = 0;
    uint64_t hM = fractal(darkM);
    EXPECT_GT(darkM, 300);                     // cardioid interior
    EXPECT_GT(statusInk(), 150);               // bottom status bar text (mode | zoom | center)

    // J -> Julia set (z0 = pixel, c = -0.8 + 0.156i) at its default view
    tb.postKeyDown('j', 0x26, 0);
    pump(15);
    int darkJ0 = 0;
    uint64_t hJ0 = fractal(darkJ0);
    EXPECT_NE(hJ0, hM);
    EXPECT_NE(darkJ0, darkM);

    // Click -> zoom in 2x; R -> back to the Julia default view (identical pixels)
    int cx = cont.left + cont.width() * 60 / 100;
    int cy = cont.top + kHud + (cont.height() - kHud - kStatus) * 45 / 100;
    tb.postMouseDown(cx, cy);
    tb.postMouseUp(cx, cy);
    pump(15);
    int dz = 0;
    uint64_t hJ1 = fractal(dz);
    EXPECT_NE(hJ1, hJ0);
    tb.postKeyDown('r', 0x0F, 0);
    pump(15);
    EXPECT_EQ(fractal(dz), hJ0);

    // Shift+click -> zoom out 2x around the click (different from both views)
    tb.postMouseDown(cx, cy, 0x0200);
    tb.postMouseUp(cx, cy, 0x0200);
    pump(15);
    uint64_t hJ2 = fractal(dz);
    EXPECT_NE(hJ2, hJ0);
    EXPECT_NE(hJ2, hJ1);

    // Toolbar "Julia" button toggles back to the Mandelbrot default view (identical to launch)
    tb.postMouseDown(cont.left + 283, cont.top + 14);
    tb.postMouseUp(cont.left + 283, cont.top + 14);
    pump(15);
    EXPECT_EQ(fractal(dz), hM);

    // C -> color cycling animates the palette without recomputing (frames differ over time)
    tb.postKeyDown('c', 0x08, 0);
    pump(3);
    uint64_t hC1 = fractal(dz);
    pump(3);
    uint64_t hC2 = fractal(dz);
    pump(3);
    uint64_t hC3 = fractal(dz);
    EXPECT_NE(hC1, hC2);
    EXPECT_NE(hC2, hC3);
    // C again -> cycling stops: the image is stable
    tb.postKeyDown('c', 0x08, 0);
    pump(3);
    uint64_t hS1 = fractal(dz);
    pump(4);
    EXPECT_EQ(fractal(dz), hS1);

    tb.postKeyDown('q', 0x0C, 0);
    for (int i = 0; i < 4; ++i) tb.tickFrame(500000u);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 15 Tests: PPC Palette Manager animation, SoundConverter, Alias
//                  Manager search / Finder alias files, MacWeb Load Images
// =========================================================================

TEST(PPCToolboxTest, PPCPaletteManagerAnimateEntryAndCTabCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setDisplayMode(640, 480, 8);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    ColorQD& cqd = tb.colorQD();
    cqd.initMainDevice(640, 480, 8);
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    uint32_t wRect = mem.newPtr(8, true), wTitle = mem.newPtr(16, true);
    mem.writeRect(wRect, {60, 60, 300, 400});
    mem.writePString(wTitle, "Palette");
    uint32_t win = call("NewCWindow", {0, wRect, wTitle, 1, 0, 0xFFFFFFFFu, 1, 0});
    ASSERT_NE(win, 0u);
    call("SetPort", {win});

    // 4-entry source CTab: red, green, blue, white
    const MacRGB16 cols[4] = {{0xFFFF, 0, 0}, {0, 0xFFFF, 0}, {0, 0, 0xFFFF}, {0xFFFF, 0xFFFF, 0xFFFF}};
    uint32_t ctH = mem.newHandle(8 + 4 * 8, true);
    {
        uint32_t p = mem.derefHandle(ctH);
        mem.write32(p, 0x00001234u); mem.write16(p + 4u, 0u); mem.write16(p + 6u, 3u);
        for (int i = 0; i < 4; ++i) {
            uint32_t e = p + 8u + static_cast<uint32_t>(i) * 8u;
            mem.write16(e, static_cast<uint16_t>(i));
            mem.write16(e + 2u, cols[i].r); mem.write16(e + 4u, cols[i].g); mem.write16(e + 6u, cols[i].b);
        }
    }
    uint32_t palH = call("NewPalette", {4u, ctH, 2u /* pmTolerant */, 0u});
    ASSERT_NE(palH, 0u);
    call("SetPalette", {win, palH, 1u});
    EXPECT_EQ(call("GetPalette", {win}), palH);
    call("ActivatePalette", {win});
    uint32_t rgb = mem.newPtr(8, true);
    call("GetEntryColor", {palH, 1u, rgb});
    EXPECT_EQ(mem.read16(rgb), 0u);
    EXPECT_EQ(mem.read16(rgb + 2u), 0xFFFFu);

    // Usage / tolerance round trip
    uint32_t usage = mem.newPtr(2, true), tol = mem.newPtr(2, true);
    call("SetEntryUsage", {palH, 2u, 4u /* pmAnimated */, 0x1000u});
    call("GetEntryUsage", {palH, 2u, usage, tol});
    EXPECT_EQ(mem.read16(usage), 4u);
    EXPECT_EQ(mem.read16(tol), 0x1000u);

    // Entry2Index maps the front window's palette entry to the device index of its color
    EXPECT_EQ(call("Entry2Index", {1u}), cqd.color2Index(cols[1]));

    // AnimateEntry: device CLUT entry 10 changes live; pixels using index 10 change color without redraw
    uint8_t* vram = mem.vram();
    const int rb = mem.activeScreenRowBytes();
    vram[200 * rb + 200] = 10;
    mem.write16(rgb, 0x1200u); mem.write16(rgb + 2u, 0x5600u); mem.write16(rgb + 4u, 0x9A00u);
    call("AnimateEntry", {win, 10u, rgb});
    MacRGB16 dev10 = cqd.index2Color(10);
    EXPECT_EQ(dev10.r >> 8, 0x12);
    EXPECT_EQ(dev10.g >> 8, 0x56);
    EXPECT_EQ(dev10.b >> 8, 0x9A);
    std::vector<uint8_t> frame(640 * 480 * 3);
    qd.renderIndexedToRGB(frame.data());
    size_t pi = (static_cast<size_t>(200) * 640 + 200) * 3;
    EXPECT_EQ(frame[pi + 0], 0x12u);
    EXPECT_EQ(frame[pi + 1], 0x56u);
    EXPECT_EQ(frame[pi + 2], 0x9Au);

    // AnimatePalette: copy CTab entries 0..2 into device entries 20..22 (live color cycling)
    call("AnimatePalette", {win, ctH, 0u, 20u, 3u});
    for (int i = 0; i < 3; ++i) {
        MacRGB16 d = cqd.index2Color(static_cast<uint32_t>(20 + i));
        EXPECT_EQ(d.r, cols[i].r);
        EXPECT_EQ(d.g, cols[i].g);
        EXPECT_EQ(d.b, cols[i].b);
    }
    // Rotating the CTab one slot and animating again cycles the on-screen colors
    vram[210 * rb + 210] = 20;
    qd.renderIndexedToRGB(frame.data());
    size_t pj = (static_cast<size_t>(210) * 640 + 210) * 3;
    EXPECT_EQ(frame[pj + 0], 0xFFu);
    call("AnimatePalette", {win, ctH, 1u, 20u, 3u});
    qd.renderIndexedToRGB(frame.data());
    EXPECT_EQ(frame[pj + 0], 0x00u);
    EXPECT_EQ(frame[pj + 1], 0xFFu);

    // PmForeColor uses the palette entry color
    call("PmForeColor", {1u});
    EXPECT_EQ(cqd.getRGBForeColor(win).g, 0xFFFFu);
    EXPECT_EQ(cqd.getRGBForeColor(win).r, 0u);

    // ResizePalette grows with zeroed entries; Palette2CTab / CTab2Palette round trip
    call("ResizePalette", {palH, 8u});
    EXPECT_EQ(mem.read16(mem.derefHandle(palH)), 8u);
    call("GetEntryColor", {palH, 6u, rgb});
    EXPECT_EQ(mem.read16(rgb) | mem.read16(rgb + 2u) | mem.read16(rgb + 4u), 0);
    call("GetEntryColor", {palH, 2u, rgb});
    EXPECT_EQ(mem.read16(rgb + 4u), 0xFFFFu);
    uint32_t ct2 = mem.newHandle(8, true);
    call("Palette2CTab", {palH, ct2});
    uint32_t c2p = mem.derefHandle(ct2);
    EXPECT_EQ(mem.read16(c2p + 6u), 7u); // ctSize = entries - 1
    EXPECT_EQ(mem.read16(c2p + 8u + 2u * 8u + 6u), 0xFFFFu); // entry 2 blue
    uint32_t pal2 = call("NewPalette", {8u, 0u, 0u, 0u});
    call("CTab2Palette", {ct2, pal2, 2u, 0u});
    call("GetEntryColor", {pal2, 0u, rgb});
    EXPECT_EQ(mem.read16(rgb), 0xFFFFu);
    EXPECT_EQ(mem.read16(rgb + 2u), 0u);

    // pmUpdates, version, GetGray
    call("SetPaletteUpdates", {palH, 0x4000u});
    EXPECT_EQ(static_cast<int16_t>(call("GetPaletteUpdates", {palH})), 0x4000);
    EXPECT_EQ(static_cast<int16_t>(call("GetPaletteUpdates", {pal2})), static_cast<int16_t>(0xE000));
    EXPECT_EQ(static_cast<int16_t>(call("PMgrVersion", {})), 0x0202);
    uint32_t back = mem.newPtr(8, true), fore = mem.newPtr(8, true);
    mem.write16(back, 0xFFFFu); mem.write16(back + 2u, 0xFFFFu); mem.write16(back + 4u, 0xFFFFu);
    mem.write16(fore, 0u); mem.write16(fore + 2u, 0u); mem.write16(fore + 4u, 0u);
    EXPECT_EQ(call("GetGray", {0u, back, fore}) & 0xFFu, 1u);
    uint16_t gr = mem.read16(fore);
    EXPECT_GT(gr, 0x2000u);
    EXPECT_LT(gr, 0xE000u);
    call("DisposePalette", {pal2});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCSoundConverterIMA4AndAliasManagerCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* lib, const char* sym) { uint32_t tv = 0; tb.registerImportStub(lib, sym, nullptr, &tv); return tv; };
    auto callL = [&](const char* lib, const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(lib, sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    auto snd = [&](const char* sym, std::initializer_list<uint32_t> args) { return static_cast<int16_t>(callL("SoundLib", sym, args)); };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) { return callL("InterfaceLib", sym, args); };

    // ---- 1. SoundConverter: IMA4 (2 packets, mono) -> 16-bit 'twos', checked against the reference decoder ----
    auto makeFmt = [&](uint32_t fmt, uint16_t ch, uint16_t bits) {
        uint32_t p = mem.newPtr(28, true);
        mem.write32(p + 4u, fmt); mem.write16(p + 8u, ch); mem.write16(p + 10u, bits);
        mem.write32(p + 12u, 22050u << 16);
        return p;
    };
    uint32_t inFmt = makeFmt(fourCC("ima4"), 1, 16), outFmt = makeFmt(fourCC("twos"), 1, 16);
    uint32_t scOut = mem.newPtr(4, true);
    ASSERT_EQ(snd("SoundConverterOpen", {inFmt, outFmt, scOut}), 0);
    uint32_t sc = mem.read32(scOut);
    ASSERT_NE(sc, 0u);
    std::vector<uint8_t> ima(68);
    uint32_t seed = 12345u;
    for (size_t i = 0; i < ima.size(); ++i) { seed = seed * 1103515245u + 12345u; ima[i] = static_cast<uint8_t>(seed >> 16); }
    ima[0] = 0x12; ima[1] = 0x05; ima[34] = 0xF0; ima[35] = 0x20; // predictor / step-index headers
    uint32_t inBuf = mem.newPtr(68, true), outBuf = mem.newPtr(1024, true);
    mem.writeBytes(inBuf, ima.data(), 68u);
    uint32_t v1 = mem.newPtr(4, true), v2 = mem.newPtr(4, true), v3 = mem.newPtr(4, true);
    EXPECT_EQ(snd("SoundConverterGetBufferSizes", {sc, 340u, v1, v2, v3}), 0);
    EXPECT_EQ(mem.read32(v1), 10u);   // packets
    EXPECT_EQ(mem.read32(v2), 340u);  // bytes
    EXPECT_GE(mem.read32(v3), 1280u); // 640 samples * 2 bytes
    uint32_t info = mem.newPtr(8, true);
    EXPECT_EQ(snd("SoundConverterGetInfo", {sc, fourCC("cmpi"), info}), 0);
    EXPECT_EQ(mem.read32(info), 64u);
    EXPECT_EQ(mem.read32(info + 4u), 34u);
    EXPECT_EQ(snd("SoundConverterBeginConversion", {sc}), 0);
    EXPECT_EQ(snd("SoundConverterConvertBuffer", {sc, inBuf, 2u, outBuf, v1, v2}), 0);
    EXPECT_EQ(mem.read32(v1), 128u);
    EXPECT_EQ(mem.read32(v2), 256u);
    std::vector<int16_t> ref;
    ASSERT_EQ(MacAudio::decodeIMA4(ima.data(), ima.size(), 2, 1, ref), 2u); // returns packet count
    ASSERT_EQ(ref.size(), 128u);
    int mismatch = 0, nonZero = 0;
    for (int i = 0; i < 128; ++i) {
        int16_t got = static_cast<int16_t>(mem.read16(outBuf + static_cast<uint32_t>(i) * 2u));
        mismatch += (got != ref[static_cast<size_t>(i)]);
        nonZero += (got != 0);
    }
    EXPECT_EQ(mismatch, 0);
    EXPECT_GT(nonZero, 64);
    EXPECT_EQ(snd("SoundConverterEndConversion", {sc, outBuf, v1, v2}), 0);
    EXPECT_EQ(mem.read32(v1), 0u);
    EXPECT_EQ(snd("SoundConverterClose", {sc}), 0);
    EXPECT_EQ(snd("SoundConverterClose", {sc}), -3000);
    EXPECT_EQ(snd("SoundConverterBeginConversion", {sc}), -3000);
    // 8-bit offset-binary 'raw ' -> 16-bit 'twos' (mono -> stereo)
    uint32_t rawFmt = makeFmt(fourCC("raw "), 1, 8), st16 = makeFmt(fourCC("twos"), 2, 16);
    ASSERT_EQ(snd("SoundConverterOpen", {rawFmt, st16, scOut}), 0);
    uint32_t sc2 = mem.read32(scOut);
    const uint8_t rawIn[3] = {0x80, 0xC0, 0x40};
    mem.writeBytes(inBuf, rawIn, 3u);
    snd("SoundConverterBeginConversion", {sc2});
    EXPECT_EQ(snd("SoundConverterConvertBuffer", {sc2, inBuf, 3u, outBuf, v1, v2}), 0);
    EXPECT_EQ(mem.read32(v1), 3u);
    EXPECT_EQ(mem.read32(v2), 12u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(outBuf + 0u)), 0);
    EXPECT_GT(static_cast<int16_t>(mem.read16(outBuf + 4u)), 0x3000);   // L of sample 1 (+64)
    EXPECT_EQ(mem.read16(outBuf + 4u), mem.read16(outBuf + 6u));          // R duplicated
    EXPECT_LT(static_cast<int16_t>(mem.read16(outBuf + 8u)), -0x3000);  // sample 2 (-64)
    snd("SoundConverterClose", {sc2});
    // Unsupported format -> badFormat
    uint32_t badFmt = makeFmt(fourCC("xxxx"), 1, 16);
    EXPECT_EQ(snd("SoundConverterOpen", {badFmt, outFmt, scOut}), -206);
    EXPECT_EQ(mem.read32(scOut), 0u);

    // ---- 2. Alias Manager: rename via node ID, same-name search, MatchAlias, Finder alias files ----
    MacVFS& vfs = tb.vfs();
    int32_t docsId = 0, planId = 0;
    ASSERT_EQ(vfs.createDir(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "Docs", docsId), 0);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, docsId, "Plan.txt", fourCC("TEXT"), fourCC("ttxt"), &planId), 0);
    uint32_t spec = mem.newPtr(72, true), out = mem.newPtr(72, true), changed = mem.newPtr(2, true);
    auto setSpec = [&](uint32_t s, int32_t par, const char* name) {
        mem.write16(s, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
        mem.write32(s + 2u, static_cast<uint32_t>(par));
        mem.writePString(s + 6u, name, 63);
    };
    setSpec(spec, docsId, "Plan.txt");
    uint32_t aliasOut = mem.newPtr(4, true);
    ASSERT_EQ(static_cast<int16_t>(call("NewAlias", {0u, spec, aliasOut})), 0);
    uint32_t aliasH = mem.read32(aliasOut);
    ASSERT_NE(aliasH, 0u);
    // Renamed in place -> found by node ID, wasChanged, record refreshed
    ASSERT_EQ(vfs.renameItem(MacVFS::DEFAULT_VREFNUM, docsId, "Plan.txt", "Plan v2.txt"), 0);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAlias", {0u, aliasH, out, changed})), 0);
    EXPECT_EQ(mem.readPString(out + 6u), "Plan v2.txt");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(out + 2u)), docsId);
    EXPECT_EQ(mem.read8(changed), 1u);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAlias", {0u, aliasH, out, changed})), 0);
    EXPECT_EQ(mem.read8(changed), 0u);
    // MatchAlias: a second "Plan v2.txt" at the volume root is reported only with kARMSearchMore
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "Plan v2.txt", fourCC("TEXT"), fourCC("ttxt")), 0);
    uint32_t cnt = mem.newPtr(2, true), list = mem.newPtr(70 * 4, true), needs = mem.newPtr(2, true);
    mem.write16(cnt, 4u);
    EXPECT_EQ(static_cast<int16_t>(call("MatchAlias", {0u, 0x0100u, aliasH, cnt, list, needs, 0u, 0u})), 0);
    EXPECT_EQ(mem.read16(cnt), 1u);
    mem.write16(cnt, 4u);
    EXPECT_EQ(static_cast<int16_t>(call("MatchAlias", {0u, 0x0300u, aliasH, cnt, list, needs, 0u, 0u})), 0);
    EXPECT_EQ(mem.read16(cnt), 2u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(list + 2u)), docsId);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(list + 70u + 2u)), MacVFS::ROOT_DIR_ID);
    EXPECT_EQ(mem.readPString(list + 70u + 6u), "Plan v2.txt");
    EXPECT_EQ(mem.read8(needs), 0u);
    // Original deleted -> same-name search finds the root copy
    ASSERT_EQ(vfs.deleteItem(MacVFS::DEFAULT_VREFNUM, docsId, "Plan v2.txt"), 0);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAlias", {0u, aliasH, out, changed})), 0);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(out + 2u)), MacVFS::ROOT_DIR_ID);
    EXPECT_EQ(mem.read8(changed), 1u);
    // Unique type/creator match in the original folder (node ID and name both gone)
    int32_t memoId = 0;
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, docsId, "Memo.txt", fourCC("TEXT"), fourCC("ttxt"), &memoId), 0);
    setSpec(spec, docsId, "Memo.txt");
    uint32_t a2Out = mem.newPtr(4, true);
    ASSERT_EQ(static_cast<int16_t>(call("NewAlias", {0u, spec, a2Out})), 0);
    uint32_t alias2 = mem.read32(a2Out);
    ASSERT_EQ(vfs.deleteItem(MacVFS::DEFAULT_VREFNUM, docsId, "Memo.txt"), 0);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, docsId, "Memo (recovered)", fourCC("TEXT"), fourCC("ttxt")), 0);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAlias", {0u, alias2, out, changed})), 0);
    EXPECT_EQ(mem.readPString(out + 6u), "Memo (recovered)");
    EXPECT_EQ(mem.read8(changed), 1u);
    ASSERT_EQ(vfs.deleteItem(MacVFS::DEFAULT_VREFNUM, docsId, "Memo (recovered)"), 0);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAlias", {0u, alias2, out, changed})), -43); // fnfErr

    // Finder alias file (kIsAlias + 'alis' 0 holding the PPC alias record) -> ResolveAliasFile follows it
    auto makeAliasFile = [&](const char* name, const std::vector<uint8_t>& alis) {
        EXPECT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, name, fourCC("TEXT"), fourCC("ttxt")), 0);
        MacVFS::VfsNode* n = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, name);
        ASSERT_NE(n, nullptr);
        ResourceFork rf;
        rf.addResource(fourCC("alis"), 0, alis);
        n->resFork = rf.serialize();
        n->finderFlags = static_cast<uint16_t>(n->finderFlags | 0x8000u);
    };
    std::vector<uint8_t> rec(mem.getHandleSize(aliasH));
    mem.readBytes(mem.derefHandle(aliasH), rec.data(), static_cast<uint32_t>(rec.size()));
    makeAliasFile("Plan alias", rec);
    uint32_t isA = mem.newPtr(2, true), isF = mem.newPtr(2, true);
    setSpec(spec, MacVFS::ROOT_DIR_ID, "Plan alias");
    EXPECT_EQ(static_cast<int16_t>(call("IsAliasFile", {spec, isA, isF})), 0);
    EXPECT_EQ(mem.read8(isA), 1u);
    EXPECT_EQ(mem.read8(isF), 0u);
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAliasFile", {spec, 1u, isF, isA})), 0);
    EXPECT_EQ(mem.readPString(spec + 6u), "Plan v2.txt");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(spec + 2u)), MacVFS::ROOT_DIR_ID);
    EXPECT_EQ(mem.read8(isA), 1u); // wasAliased
    EXPECT_EQ(mem.read8(isF), 0u);
    // 68k-format 'ALIS' record (as written by the 68k Alias Manager) pointing at the Docs folder
    std::vector<uint8_t> alis;
    auto p16 = [&](uint16_t v) { alis.push_back(static_cast<uint8_t>(v >> 8)); alis.push_back(static_cast<uint8_t>(v)); };
    auto p32 = [&](uint32_t v) { p16(static_cast<uint16_t>(v >> 16)); p16(static_cast<uint16_t>(v)); };
    auto pStr = [&](const std::string& s) { p16(static_cast<uint16_t>(s.size())); alis.insert(alis.end(), s.begin(), s.end()); };
    p32(0); p16(0); p32(0x414C4953u); p16(3); p16(static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    p32(static_cast<uint32_t>(docsId)); p32(static_cast<uint32_t>(MacVFS::ROOT_DIR_ID)); p16(1);
    pStr("Docs"); pStr("Macintosh HD:Docs"); pStr("Macintosh HD"); p32(0); p32(0);
    makeAliasFile("Docs alias", alis);
    setSpec(spec, MacVFS::ROOT_DIR_ID, "Docs alias");
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAliasFile", {spec, 1u, isF, isA})), 0);
    EXPECT_EQ(mem.readPString(spec + 6u), "Docs");
    EXPECT_EQ(mem.read8(isF), 1u);
    EXPECT_EQ(mem.read8(isA), 1u);
    // Plain folder / file: not aliases
    setSpec(spec, MacVFS::ROOT_DIR_ID, "Docs");
    EXPECT_EQ(static_cast<int16_t>(call("IsAliasFile", {spec, isA, isF})), 0);
    EXPECT_EQ(mem.read8(isA), 0u);
    EXPECT_EQ(mem.read8(isF), 1u);
    setSpec(spec, MacVFS::ROOT_DIR_ID, "Plan v2.txt");
    EXPECT_EQ(static_cast<int16_t>(call("ResolveAliasFile", {spec, 1u, isF, isA})), 0);
    EXPECT_EQ(mem.read8(isA), 0u);
    setSpec(spec, MacVFS::ROOT_DIR_ID, "Missing");
    EXPECT_EQ(static_cast<int16_t>(call("IsAliasFile", {spec, isA, isF})), -43);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, MacWebPPCToggleLoadImages) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());
    const PPCMenu* go = tb.menuByID(131);
    ASSERT_NE(go, nullptr);
    ASSERT_EQ(go->items.size(), 15u);
    EXPECT_EQ(go->items[13].text, "Load Images");
    EXPECT_TRUE(go->items[13].checked);        // images load by default
    EXPECT_TRUE(web.loadImages());

    // Go -> Load Images (row 14) turns images off and clears the checkmark
    tb.postMouseDown(118, 10);
    tb.tickFrame(400000u);
    tb.postMouseMove(150, 30 + 13 * 16, true);
    tb.tickFrame(400000u);
    tb.postMouseUp(150, 30 + 13 * 16);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_FALSE(web.loadImages());
    EXPECT_FALSE(tb.menuByID(131)->items[13].checked);
    EXPECT_FALSE(web.prefersDarkMode());       // neighbouring item untouched

    // Cmd+Shift+I toggles back on; plain Cmd+I still opens Page Info (does not toggle images)
    tb.postKeyDown('i', 0x22, 0x0100 | 0x0200);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(web.loadImages());
    EXPECT_TRUE(tb.menuByID(131)->items[13].checked);
    tb.postKeyDown('i', 0x22, 0x0100);
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    EXPECT_TRUE(web.loadImages());

    // Host-side preference is reflected at launch
    tb.stopApplication();
    web.setLoadImages(false);
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 3; ++i) tb.tickFrame(400000u);
    ASSERT_NE(tb.menuByID(131), nullptr);
    EXPECT_FALSE(tb.menuByID(131)->items[13].checked);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 16 Tests: TempMem/Munger/FSpExchangeFiles, Color Picker,
//                  MacWeb Cookies & Storage tab, Upgraded QuickDraw (PPC)
// =========================================================================

TEST(PPCToolboxTest, PPCTempMemMungerAndFSpExchangeFilesCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v); };
    auto s32 = [](uint32_t v) { return static_cast<int32_t>(v); };
    auto readHStr = [&](uint32_t h) {
        uint32_t sz = mem.getHandleSize(h);
        std::string s(sz, '\0');
        if (sz > 0) mem.readBytes(mem.derefHandle(h), &s[0], sz);
        return s;
    };

    // 1. TempMem validation & MemErr mirroring (resolve MemError stub before triggering -108 so stub alloc won't reset MemErr)
    uint32_t memErrTV = stub("MemError");
    uint32_t errP = mem.newPtr(4, true), growP = mem.newPtr(4, true);
    EXPECT_GT(call("TempFreeMem", {}), 0u);
    EXPECT_GT(call("TempMaxMem", {growP}), 0u);
    EXPECT_EQ(mem.read32(growP), 0u);
    EXPECT_EQ(call("TempNewHandle", {static_cast<uint32_t>(-4), errP}), 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), -108);
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0)), -108);
    call("TempHLock", {0u, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), -109);
    call("TempHUnlock", {0u, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), -109);
    call("TempDisposeHandle", {0u, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), -109);
    uint32_t th = call("TempNewHandle", {32u, errP});
    ASSERT_NE(th, 0u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), 0);
    call("TempHLock", {th, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), 0);
    call("TempHUnlock", {th, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), 0);
    call("TempDisposeHandle", {th, errP});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(errP)), 0);

    // 2. Handle utilities (PtrToHand, PtrToXHand, HandToHand, HandAndHand, PtrAndHand)
    uint32_t src = mem.newPtr(32, true), hOut = mem.newPtr(4, true);
    mem.writeBytes(src, "Classic", 7u);
    EXPECT_EQ(s16(call("PtrToHand", {src, hOut, 7u})), 0);
    uint32_t h1 = mem.read32(hOut);
    ASSERT_NE(h1, 0u);
    EXPECT_EQ(readHStr(h1), "Classic");
    EXPECT_EQ(s16(call("HandToHand", {hOut})), 0);
    uint32_t h2 = mem.read32(hOut);
    EXPECT_NE(h2, h1);
    EXPECT_EQ(readHStr(h2), "Classic");
    mem.writeBytes(src, " Mac", 4u);
    EXPECT_EQ(s16(call("PtrAndHand", {src, h2, 4u})), 0);
    EXPECT_EQ(readHStr(h2), "Classic Mac");
    mem.writeBytes(src, "!", 1u);
    EXPECT_EQ(s16(call("PtrToXHand", {src, h1, 1u})), 0);
    EXPECT_EQ(s16(call("HandAndHand", {h1, h2})), 0);
    EXPECT_EQ(readHStr(h2), "Classic Mac!");
    // Nil handle errors
    EXPECT_EQ(s16(call("PtrToXHand", {src, 0u, 1u})), -109);
    EXPECT_EQ(s16(call("HandAndHand", {0u, h2})), -109);
    EXPECT_EQ(s16(call("PtrAndHand", {src, 0u, 1u})), -109);
    mem.write32(hOut, 0u);
    EXPECT_EQ(s16(call("HandToHand", {hOut})), -109);

    // 3. Munger: find-only, replace, insert (len1=0), delete (ptr1=0), not-found, bad offset
    uint32_t pNeedle = mem.newPtr(32, true), pRepl = mem.newPtr(32, true);
    mem.writeBytes(pNeedle, "Mac", 3u);
    mem.writeBytes(pRepl, "PowerPC", 7u);
    EXPECT_EQ(s32(call("Munger", {h2, 0u, pNeedle, 3u, 0u, 0u})), 8); // find-only
    EXPECT_EQ(s32(call("Munger", {h2, 0u, pNeedle, 3u, pRepl, 7u})), 15);
    EXPECT_EQ(readHStr(h2), "Classic PowerPC!");
    mem.writeBytes(pRepl, "OS ", 3u);
    EXPECT_EQ(s32(call("Munger", {h2, 8u, pNeedle, 0u, pRepl, 3u})), 11); // insert at offset 8
    EXPECT_EQ(readHStr(h2), "Classic OS PowerPC!");
    EXPECT_EQ(s32(call("Munger", {h2, 8u, 0u, 3u, pRepl, 0u})), 8); // delete 3 bytes
    EXPECT_EQ(readHStr(h2), "Classic PowerPC!");
    EXPECT_EQ(s32(call("Munger", {h2, 0u, pNeedle, 3u, 0u, 0u})), -1); // not found
    EXPECT_EQ(s32(call("Munger", {h2, 999u, 0u, 1u, pRepl, 0u})), -1); // offset past end

    // 4. FSpCatMove & FSpExchangeFiles
    MacVFS& vfs = tb.vfs();
    int32_t dirA = 0, dirB = 0, id1 = 0, id2 = 0;
    ASSERT_EQ(vfs.createDir(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "DirA", dirA), 0);
    ASSERT_EQ(vfs.createDir(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "DirB", dirB), 0);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, dirA, "First.txt", fourCC("TEXT"), fourCC("ttxt"), &id1), 0);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, dirB, "Second.txt", fourCC("TEXT"), fourCC("ttxt"), &id2), 0);
    auto* n1 = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirA, "First.txt");
    auto* n2 = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirB, "Second.txt");
    ASSERT_NE(n1, nullptr);
    ASSERT_NE(n2, nullptr);
    n1->dataFork = {'A', 'A', 'A'};
    n2->dataFork = {'B', 'B', 'B', 'B'};

    auto makeSpec = [&](int32_t par, const char* name) {
        uint32_t s = mem.newPtr(72, true);
        mem.write16(s, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
        mem.write32(s + 2u, static_cast<uint32_t>(par));
        mem.writePString(s + 6u, name, 63);
        return s;
    };
    uint32_t s1 = makeSpec(dirA, "First.txt"), s2 = makeSpec(dirB, "Second.txt");
    EXPECT_EQ(s16(call("FSpExchangeFiles", {s1, s2})), 0);
    // Data forks swapped while file IDs & names remain on original nodes
    EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirA, "First.txt")->id, id1);
    EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirA, "First.txt")->dataFork.size(), 4u);
    EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirB, "Second.txt")->id, id2);
    EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirB, "Second.txt")->dataFork.size(), 3u);
    // Move First.txt from DirA into DirB
    uint32_t sDstDir = makeSpec(MacVFS::ROOT_DIR_ID, "DirB");
    EXPECT_EQ(s16(call("FSpCatMove", {s1, sDstDir})), 0);
    EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirA, "First.txt"), nullptr);
    EXPECT_NE(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, dirB, "First.txt"), nullptr);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCColorPickerHsvHslCmySmallFractCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("ColorPickerLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    uint32_t a = mem.newPtr(8, true), b = mem.newPtr(8, true), c = mem.newPtr(8, true);
    auto setC = [&](uint32_t p, uint16_t x, uint16_t y, uint16_t z) {
        mem.write16(p, x); mem.write16(p + 2u, y); mem.write16(p + 4u, z);
    };

    // SmallFract clamping & round-trip
    EXPECT_EQ(call("Fix2SmallFract", {static_cast<uint32_t>(-100)}), 0u);
    EXPECT_EQ(call("Fix2SmallFract", {0x00008000u}), 0x8000u);
    EXPECT_EQ(call("Fix2SmallFract", {0x00010000u}), 0xFFFFu);
    EXPECT_EQ(call("SmallFract2Fix", {0x1234u}), 0x1234u);

    // CMY <-> RGB
    setC(a, 0xFFFF, 0x4000, 0x0000);
    call("RGB2CMY", {a, b});
    EXPECT_EQ(mem.read16(b), 0u);
    EXPECT_EQ(mem.read16(b + 2u), 0xBFFFu);
    EXPECT_EQ(mem.read16(b + 4u), 0xFFFFu);
    call("CMY2RGB", {b, c});
    EXPECT_EQ(mem.read16(c), 0xFFFFu);
    EXPECT_EQ(mem.read16(c + 2u), 0x4000u);
    EXPECT_EQ(mem.read16(c + 4u), 0u);

    // HSV <-> RGB (pure green + arbitrary RGB round trip)
    setC(a, 0x0000, 0xFFFF, 0x0000);
    call("RGB2HSV", {a, b});
    EXPECT_NEAR(mem.read16(b), 65535.0 / 3.0, 2.0);
    EXPECT_EQ(mem.read16(b + 2u), 0xFFFFu);
    EXPECT_EQ(mem.read16(b + 4u), 0xFFFFu);
    setC(a, 0xC000, 0x6000, 0x3000);
    call("RGB2HSV", {a, b});
    call("HSV2RGB", {b, c});
    EXPECT_NEAR(mem.read16(c), 0xC000, 4);
    EXPECT_NEAR(mem.read16(c + 2u), 0x6000, 4);
    EXPECT_NEAR(mem.read16(c + 4u), 0x3000, 4);

    // HSL <-> RGB round trip
    setC(a, 0x2000, 0xA000, 0xE000);
    call("RGB2HSL", {a, b});
    call("HSL2RGB", {b, c});
    EXPECT_NEAR(mem.read16(c), 0x2000, 4);
    EXPECT_NEAR(mem.read16(c + 2u), 0xA000, 4);
    EXPECT_NEAR(mem.read16(c + 4u), 0xE000, 4);

    // GetColor copies inColor -> outColor and returns true
    setC(a, 0x1111, 0x2222, 0x3333);
    EXPECT_EQ(call("GetColor", {0u, 0u, a, c}) & 0xFFu, 1u);
    EXPECT_EQ(mem.read16(c), 0x1111u);
    EXPECT_EQ(mem.read16(c + 2u), 0x2222u);
    EXPECT_EQ(mem.read16(c + 4u), 0x3333u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, MacWebPPCCookiesStorageInspectorTab) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());
    const PPCMenu* go = tb.menuByID(131);
    ASSERT_NE(go, nullptr);
    ASSERT_EQ(go->items.size(), 15u);
    EXPECT_EQ(go->items[14].text, "Cookies & Storage...");

    // Pick Go -> Cookies & Storage... (row 15) -> opens about:storage in a new folder tab!
    tb.postMouseDown(118, 10);
    tb.tickFrame(400000u);
    tb.postMouseMove(150, 30 + 14 * 16, true);
    tb.tickFrame(400000u);
    tb.postMouseUp(150, 30 + 14 * 16);
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    EXPECT_EQ(web.currentUrl(), "about:storage");
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

TEST(PPCToolboxTest, QuickDrawPPCUpgradedDirectColorAndPolygonsShowcase) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildQuickDrawPPCApp(dataFork, rsrc));
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("QuickDraw (PPC)", dataFork, rsrc, err)) << err;
    EXPECT_TRUE(tb.missingImports().empty());

    // Run enough cycles for the 32-bit GWorld gradient, star polygon, PixPat & first AnimatePalette tick
    for (int i = 0; i < 10; ++i) tb.tickFrame(1500000u);
    ASSERT_TRUE(tb.isAppRunning());
    ASSERT_FALSE(tb.isAppCrashed());

    std::vector<uint8_t> rgb1(640 * 480 * 3), rgb2(640 * 480 * 3);
    qd.renderIndexedToRGB(rgb1.data());
    auto hashRect = [&](const std::vector<uint8_t>& img, int x0, int y0, int x1, int y1) {
        uint64_t h = 1469598103934665603ull;
        for (int y = y0; y < y1; y += 2) {
            for (int x = x0; x < x1; x += 2) {
                size_t i = (static_cast<size_t>(y) * 640u + static_cast<size_t>(x)) * 3u;
                h = (h ^ img[i] ^ (uint32_t(img[i + 1]) << 8) ^ (uint32_t(img[i + 2]) << 16)) * 1099511628211ull;
            }
        }
        return h;
    };
    auto uniqueColors = [&](const std::vector<uint8_t>& img, int x0, int y0, int x1, int y1) {
        std::set<uint32_t> s;
        for (int y = y0; y < y1; y += 2) {
            for (int x = x0; x < x1; x += 2) {
                size_t i = (static_cast<size_t>(y) * 640u + static_cast<size_t>(x)) * 3u;
                s.insert((uint32_t(img[i]) << 16) | (uint32_t(img[i + 1]) << 8) | img[i + 2]);
            }
        }
        return s.size();
    };
    // 1. 32-bit GWorld ditherCopy panel (window left=20, top=44; panel at local 344..584, 30..134)
    EXPECT_GT(uniqueColors(rgb1, 20 + 348, 44 + 34, 20 + 580, 44 + 130), 20u);
    // 2. Even-odd star polygon center pentagon (local ~398, 218) remains white/unfilled!
    size_t cIdx = (static_cast<size_t>(44 + 218) * 640u + static_cast<size_t>(20 + 398)) * 3u;
    EXPECT_GT(rgb1[cIdx + 0], 240u);
    EXPECT_GT(rgb1[cIdx + 1], 240u);
    EXPECT_GT(rgb1[cIdx + 2], 240u);
    // 3. Multi-color 32-bit PixPat fill panel (local 472..584, 168..212) has multiple vibrant colors
    EXPECT_GE(uniqueColors(rgb1, 20 + 476, 44 + 172, 20 + 580, 44 + 208), 3u);
    // 4. AnimatePalette color-cycling strip (local 16..584, 324..376) visibly animates across frames
    uint64_t h1 = hashRect(rgb1, 20 + 20, 44 + 328, 20 + 580, 44 + 372);
    for (int i = 0; i < 6; ++i) tb.tickFrame(1500000u);
    qd.renderIndexedToRGB(rgb2.data());
    uint64_t h2 = hashRect(rgb2, 20 + 20, 44 + 328, 20 + 580, 44 + 372);
    EXPECT_NE(h1, h2);

    // Pause with 'c', then exit cleanly with 'q'
    tb.postKeyDown('c', 0x08, 0);
    for (int i = 0; i < 3; ++i) tb.tickFrame(500000u);
    tb.postKeyDown('q', 0x0C, 0);
    for (int i = 0; i < 4; ++i) tb.tickFrame(500000u);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

// =========================================================================
// Sprint 17 Tests: Date/LongDate & MacRoman, ICM & Multi-Flavor Scrap,
//                  MacWeb (PPC) live CSS cursorAt
// =========================================================================

TEST(PPCToolboxTest, PPCDateTimeLongDateAndMacRomanTextCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* sym) { uint32_t tv = 0; tb.registerImportStub("InterfaceLib", sym, nullptr, &tv); return tv; };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(sym), a.data(), static_cast<uint32_t>(a.size()));
    };

    // 1. 1904-epoch Date2Secs / Secs2Date (leap year 2000-02-29 + epoch day 0 = Friday)
    uint32_t dt = mem.newPtr(16, true), secsP = mem.newPtr(8, true);
    call("SecondsToDate", {0u, dt});
    EXPECT_EQ(mem.read16(dt + 0u), 1904u);
    EXPECT_EQ(mem.read16(dt + 2u), 1u);
    EXPECT_EQ(mem.read16(dt + 4u), 1u);
    EXPECT_EQ(mem.read16(dt + 12u), 6u); // Friday

    mem.write16(dt + 0u, 2000u); mem.write16(dt + 2u, 2u); mem.write16(dt + 4u, 29u);
    mem.write16(dt + 6u, 14u);   mem.write16(dt + 8u, 30u); mem.write16(dt + 10u, 45u);
    call("DateToSeconds", {dt, secsP});
    uint32_t s2000 = mem.read32(secsP);
    mem.zeroBytes(dt, 14u);
    call("SecondsToDate", {s2000, dt});
    EXPECT_EQ(mem.read16(dt + 0u), 2000u);
    EXPECT_EQ(mem.read16(dt + 2u), 2u);
    EXPECT_EQ(mem.read16(dt + 4u), 29u);
    EXPECT_EQ(mem.read16(dt + 6u), 14u);
    EXPECT_EQ(mem.read16(dt + 8u), 30u);
    EXPECT_EQ(mem.read16(dt + 10u), 45u);
    EXPECT_EQ(mem.read16(dt + 12u), 3u); // Tuesday

    // 2. 64-bit LongDateToSeconds / LongSecondsToDate (pre-1904 negative timestamp)
    uint32_t ld = mem.newPtr(32, true), ls = mem.newPtr(8, true);
    mem.zeroBytes(ld, 28u);
    mem.write16(ld + 2u, 1899u); mem.write16(ld + 4u, 12u); mem.write16(ld + 6u, 31u);
    mem.write16(ld + 8u, 23u);   mem.write16(ld + 10u, 59u); mem.write16(ld + 12u, 59u);
    call("LongDateToSeconds", {ld, ls});
    EXPECT_NE(mem.read32(ls) & 0x80000000u, 0u); // negative 64-bit timestamp
    mem.zeroBytes(ld, 28u);
    call("LongSecondsToDate", {ls, ld});
    EXPECT_EQ(mem.read16(ld + 2u), 1899u);
    EXPECT_EQ(mem.read16(ld + 4u), 12u);
    EXPECT_EQ(mem.read16(ld + 6u), 31u);
    EXPECT_EQ(mem.read16(ld + 8u), 23u);
    EXPECT_EQ(mem.read16(ld + 20u), 1u); // pm = 1

    // 3. MacRoman UppercaseText / LowercaseText / StripDiacritics / FindScriptRun
    uint32_t buf = mem.newPtr(32, true), lenUsed = mem.newPtr(4, true);
    const uint8_t sample[8] = {0x8E /* é */, 0x9F /* ü */, 0x96 /* ñ */, 0x8D /* ç */, 0xBE /* æ */, 0xD8 /* ÿ */, 'a', 'B'};
    mem.writeBytes(buf, sample, 8u);
    call("UppercaseText", {buf, 8u, 0u});
    EXPECT_EQ(mem.read8(buf + 0u), 0x83u); // É
    EXPECT_EQ(mem.read8(buf + 1u), 0x86u); // Ü
    EXPECT_EQ(mem.read8(buf + 2u), 0x84u); // Ñ
    EXPECT_EQ(mem.read8(buf + 3u), 0x82u); // Ç
    EXPECT_EQ(mem.read8(buf + 4u), 0xAEu); // Æ
    EXPECT_EQ(mem.read8(buf + 5u), 0xD9u); // Ÿ
    EXPECT_EQ(mem.read8(buf + 6u), 'A');
    EXPECT_EQ(mem.read8(buf + 7u), 'B');
    call("LowercaseText", {buf, 8u, 0u});
    EXPECT_EQ(mem.read8(buf + 0u), 0x8Eu);
    EXPECT_EQ(mem.read8(buf + 5u), 0xD8u);
    EXPECT_EQ(mem.read8(buf + 7u), 'b');
    call("StripDiacritics", {buf, 8u, 0u});
    EXPECT_EQ(mem.read8(buf + 0u), 'e');
    EXPECT_EQ(mem.read8(buf + 1u), 'u');
    EXPECT_EQ(mem.read8(buf + 2u), 'n');
    EXPECT_EQ(mem.read8(buf + 3u), 'c');
    EXPECT_EQ(mem.read8(buf + 4u), 0xBEu); // ligature æ preserved
    EXPECT_EQ(mem.read8(buf + 5u), 'y');
    EXPECT_EQ(call("FindScriptRun", {buf, 8u, lenUsed}), 0u);
    EXPECT_EQ(mem.read32(lenUsed), 8u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCImageCompressionManagerAndMultiFlavorScrapCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    cpu.setImportHandler([&](PPCCPU&, uint32_t id) { tb.handleImportCall(id); });
    cpu.gpr[1] = STACK_TOP - 256u;
    auto stub = [&](const char* lib, const char* sym) { uint32_t tv = 0; tb.registerImportStub(lib, sym, nullptr, &tv); return tv; };
    auto callL = [&](const char* lib, const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> a(args);
        return cpu.callTVector(stub(lib, sym), a.data(), static_cast<uint32_t>(a.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v); };
    auto s32 = [](uint32_t v) { return static_cast<int32_t>(v); };

    // 1. QuickTimeLib ICM: CodecManagerVersion, GetCodecNameList, GetCodecInfo, FindCodec, GetMaxCompressionSize, DecompressImage
    uint32_t verP = mem.newPtr(4, true), listOut = mem.newPtr(4, true), infoP = mem.newPtr(72, true);
    EXPECT_EQ(s16(callL("QuickTimeLib", "CodecManagerVersion", {verP})), 0);
    EXPECT_EQ(mem.read32(verP), 0x00020500u);
    EXPECT_EQ(s16(callL("QuickTimeLib", "GetCodecNameList", {listOut, 1u})), 0);
    uint32_t listP = mem.read32(listOut);
    ASSERT_NE(listP, 0u);
    EXPECT_EQ(mem.read16(listP), 1u);
    EXPECT_EQ(mem.read32(listP + 6u), fourCC("raw "));
    EXPECT_EQ(s16(callL("QuickTimeLib", "DisposeCodecNameList", {listP})), 0);

    EXPECT_EQ(s16(callL("QuickTimeLib", "GetCodecInfo", {infoP, fourCC("raw "), 0u})), 0);
    EXPECT_EQ(mem.readPString(infoP), "None");
    EXPECT_EQ(s16(callL("QuickTimeLib", "GetCodecInfo", {infoP, fourCC("xxxx"), 0u})), -8961); // noCodecErr
    uint32_t compP = mem.newPtr(4, true), decompP = mem.newPtr(4, true);
    EXPECT_EQ(s16(callL("QuickTimeLib", "FindCodec", {fourCC("raw "), 0u, compP, decompP})), 0);
    EXPECT_NE(mem.read32(decompP), 0u);
    EXPECT_EQ(s16(callL("QuickTimeLib", "FindCodec", {fourCC("jpeg"), 0u, compP, decompP})), -8961);

    uint32_t rectP = mem.newPtr(8, true), sizeP = mem.newPtr(4, true);
    mem.writeRect(rectP, {0, 0, 4, 4});
    EXPECT_EQ(s16(callL("QuickTimeLib", "GetMaxCompressionSize", {0u, rectP, 32u, 0u, fourCC("raw "), 0u, sizeP})), 0);
    EXPECT_GE(mem.read32(sizeP), 64u);

    // DecompressImage: 4x4 raw 32-bit xRGB -> 32-bit PixMap
    uint32_t rawSrc = mem.newPtr(4 * 4 * 4, true), dstPx = mem.newPtr(4 * 4 * 4, true);
    for (int i = 0; i < 16; ++i) mem.write32(rawSrc + static_cast<uint32_t>(i * 4), 0x00112233u + static_cast<uint32_t>(i));
    uint32_t descH = mem.newHandle(86, true), dstPmH = mem.newHandle(50, true);
    uint32_t descP = mem.derefHandle(descH), dstPm = mem.derefHandle(dstPmH);
    mem.write32(descP + 4u, fourCC("raw "));
    mem.write16(descP + 32u, 4u); mem.write16(descP + 34u, 4u); mem.write16(descP + 82u, 32u);
    mem.write32(dstPm + 0u, dstPx); mem.write16(dstPm + 4u, 0x8000u | 16u);
    mem.writeRect(dstPm + 6u, {0, 0, 4, 4}); mem.write16(dstPm + 32u, 32u);
    EXPECT_EQ(s16(callL("QuickTimeLib", "DecompressImage", {rawSrc, descH, dstPmH, rectP, rectP, 0u, 0u})), 0);
    EXPECT_EQ(mem.read32(dstPx + 0u), 0x00112233u);
    EXPECT_EQ(mem.read32(dstPx + 15u * 4u), 0x00112233u + 15u);

    // 2. Multi-flavor Scrap Manager (TEXT, PICT, styl coexist without clobbering!)
    EXPECT_EQ(s32(callL("InterfaceLib", "ZeroScrap", {})), 0);
    uint32_t pTxt = mem.newPtr(16, true), pStyl = mem.newPtr(16, true), pPict = mem.newPtr(16, true);
    mem.writeBytes(pTxt, "Hello", 5u);
    mem.writeBytes(pStyl, "\x00\x01\xAA\xBB", 4u);
    mem.writeBytes(pPict, "\x11\x22\x33\x44\x55\x66", 6u);
    EXPECT_EQ(s32(callL("InterfaceLib", "PutScrap", {5u, fourCC("TEXT"), pTxt})), 0);
    EXPECT_EQ(s32(callL("InterfaceLib", "PutScrap", {4u, fourCC("styl"), pStyl})), 0);
    EXPECT_EQ(s32(callL("InterfaceLib", "PutScrap", {6u, fourCC("PICT"), pPict})), 0);
    uint32_t info = callL("InterfaceLib", "InfoScrap", {});
    ASSERT_NE(info, 0u);
    EXPECT_GE(mem.read32(info + 0u), 39u); // 3 flavor headers (24B) + 5 + 4 + 6 = 39B
    EXPECT_EQ(mem.read16(info + 10u), 1u); // scrapState > 0 (in memory)

    uint32_t hOut = mem.newHandle(0, true), offP = mem.newPtr(4, true);
    EXPECT_EQ(s32(callL("InterfaceLib", "GetScrap", {hOut, fourCC("TEXT"), offP})), 5);
    EXPECT_EQ(mem.getHandleSize(hOut), 5u);
    EXPECT_EQ(mem.read8(mem.derefHandle(hOut) + 0u), 'H');
    EXPECT_EQ(s32(callL("InterfaceLib", "GetScrap", {hOut, fourCC("styl"), offP})), 4);
    EXPECT_EQ(mem.read8(mem.derefHandle(hOut) + 2u), 0xAAu);
    EXPECT_EQ(s32(callL("InterfaceLib", "GetScrap", {0u, fourCC("PICT"), offP})), 6); // size probe
    EXPECT_EQ(s32(callL("InterfaceLib", "GetScrap", {hOut, fourCC("NOPE"), offP})), -102); // noTypeErr
    EXPECT_EQ(s32(callL("InterfaceLib", "ZeroScrap", {})), 0);
    EXPECT_EQ(s32(callL("InterfaceLib", "GetScrap", {hOut, fourCC("PICT"), offP})), -102);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, MacWebPPCLiveCssCursorAtReflection) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    WebEngine web(qd);
    PPCToolbox tb(mem, cpu, qd);
    tb.setWebEngine(&web);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("browser-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());

    // Load a page with explicit CSS cursor zones + hyperlink
    const std::string html =
        "<!doctype html><html><body style='margin:0'>"
        "<div style='height:40px;background:#eef'><a href='https://example.com' style='display:block;height:40px'>Link</a></div>"
        "<div style='height:40px;cursor:crosshair'>Cross</div>"
        "<div style='height:40px;cursor:move'>Move</div>"
        "<div style='height:40px;cursor:not-allowed'>Blocked</div>"
        "<div style='height:40px;cursor:wait'>Wait</div>"
        "</body></html>";
    web.loadHtml("https://cursor.test/", html, false);
    for (int i = 0; i < 4; ++i) tb.tickFrame(400000u);

    uint32_t winPtr = mem.read32(lm::WindowList);
    ASSERT_NE(winPtr, 0u);
    MacRect cont = mem.readRect(mem.derefHandle(mem.read32(winPtr + 118u)) + 2u);
    int vx = cont.left + 40;
    int vpTop = cont.top + 65;

    // Hover link -> pointer hand custom cursor
    tb.postMouseMove(vx, vpTop + 20, false);
    EXPECT_EQ(tb.lastWebCursorName(), "pointer");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);
    const uint16_t handRow0 = tb.activeCustomCursor()->data[0];
    EXPECT_NE(handRow0, 0u);

    // Hover crosshair -> CURSOR_CROSS
    tb.postMouseMove(vx, vpTop + 60, false);
    EXPECT_EQ(tb.lastWebCursorName(), "crosshair");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);
    EXPECT_EQ(tb.activeCustomCursor()->data[7], QuickDraw::standardCursor(CURSOR_CROSS).data[7]);

    // Hover move -> 4-way move cursor (distinct from hand)
    tb.postMouseMove(vx, vpTop + 100, false);
    EXPECT_EQ(tb.lastWebCursorName(), "move");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);
    EXPECT_NE(tb.activeCustomCursor()->data[0], handRow0);

    // Hover not-allowed -> crossed-circle custom cursor
    tb.postMouseMove(vx, vpTop + 140, false);
    EXPECT_EQ(tb.lastWebCursorName(), "not-allowed");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);

    // Hover wait -> CURSOR_WATCH
    tb.postMouseMove(vx, vpTop + 180, false);
    EXPECT_EQ(tb.lastWebCursorName(), "wait");
    ASSERT_NE(tb.activeCustomCursor(), nullptr);
    EXPECT_EQ(tb.activeCustomCursor()->data[0], QuickDraw::standardCursor(CURSOR_WATCH).data[0]);

    // Leaving viewport clears custom cursor back to default arrow
    tb.postMouseMove(cont.left + 40, cont.top + 8, false);
    EXPECT_EQ(tb.lastWebCursorName(), "default");
    EXPECT_EQ(tb.activeCustomCursor(), nullptr);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
}

TEST(PPCToolboxTest, SynthPPCOscilloscopeWaveformsAndKeyboardCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("synth-ppc", err)) << err;
    for (int i = 0; i < 6; ++i) tb.tickFrame(1500000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_EQ(tb.currentAppName(), "Synth & Oscilloscope (PPC)");
    EXPECT_TRUE(tb.missingImports().empty());

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashRegion = [&](int x0, int y0, int x1, int y1) -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 1469598103934665603ULL;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                size_t idx = static_cast<size_t>((y * 640 + x) * 3);
                h = (h ^ rgb[idx + 0]) * 1099511628211ULL;
                h = (h ^ rgb[idx + 1]) * 1099511628211ULL;
                h = (h ^ rgb[idx + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto stepKey = [&](uint8_t ascii, uint8_t vk) {
        tb.postKeyDown(ascii, vk, 0);
        for (int i = 0; i < 5; ++i) tb.tickFrame(1500000u);
    };

    // Window content origin is (left=40, top=42); scope=(12..368, 38..216), spectrum=(380..548, 38..216)
    const uint64_t scopeSine = hashRegion(52, 80, 408, 296);
    const uint64_t specSine  = hashRegion(420, 80, 588, 296);
    const uint64_t pianoA4   = hashRegion(52, 272, 588, 406);

    stepKey('2', 0x13); // Square
    const uint64_t scopeSq = hashRegion(52, 80, 408, 296);
    const uint64_t specSq  = hashRegion(420, 80, 588, 296);
    stepKey('3', 0x14); // Saw
    const uint64_t scopeSaw = hashRegion(52, 80, 408, 296);
    const uint64_t specSaw  = hashRegion(420, 80, 588, 296);
    stepKey('4', 0x15); // Triangle
    const uint64_t scopeTri = hashRegion(52, 80, 408, 296);
    const uint64_t specTri  = hashRegion(420, 80, 588, 296);

    // All 4 waveforms produce distinct oscilloscope traces and distinct 16-band harmonic spectra
    EXPECT_NE(scopeSine, scopeSq);
    EXPECT_NE(scopeSine, scopeSaw);
    EXPECT_NE(scopeSine, scopeTri);
    EXPECT_NE(scopeSq, scopeSaw);
    EXPECT_NE(scopeSq, scopeTri);
    EXPECT_NE(scopeSaw, scopeTri);
    EXPECT_NE(specSine, specSq);
    EXPECT_NE(specSine, specSaw);
    EXPECT_NE(specSq, specSaw);
    EXPECT_NE(specSaw, specTri);

    // Click C4 piano key (leftmost key: x=40+30, y=42+330) -> highlight moves from A4 to C4
    tb.postMouseDown(70, 372, 0);
    tb.postMouseUp(70, 372, 0);
    for (int i = 0; i < 5; ++i) tb.tickFrame(1500000u);
    const uint64_t pianoC4 = hashRegion(52, 272, 588, 406);
    EXPECT_NE(pianoC4, pianoA4);

    // Press 'k' -> C5 key highlight differs from both A4 and C4
    stepKey('k', 0x28);
    const uint64_t pianoC5 = hashRegion(52, 272, 588, 406);
    EXPECT_NE(pianoC5, pianoC4);
    EXPECT_NE(pianoC5, pianoA4);

    // Quit cleanly with 'q'
    stepKey('q', 0x0C);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCDialogManagerAppendDITLAndGuestModalFilterCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 1);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().initMainDevice(640, 480, 8);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    auto makeDitl = [&](const std::vector<std::tuple<int16_t, int16_t, int16_t, int16_t, uint8_t, std::string>>& items) {
        std::vector<uint8_t> raw;
        uint16_t nMinus1 = static_cast<uint16_t>(items.size() - 1u);
        raw.push_back(static_cast<uint8_t>(nMinus1 >> 8));
        raw.push_back(static_cast<uint8_t>(nMinus1 & 0xFFu));
        for (const auto& [t, l, b, r, ty, txt] : items) {
            raw.insert(raw.end(), {0, 0, 0, 0});
            auto push16 = [&](int16_t v) {
                raw.push_back(static_cast<uint8_t>((static_cast<uint16_t>(v) >> 8) & 0xFFu));
                raw.push_back(static_cast<uint8_t>(static_cast<uint16_t>(v) & 0xFFu));
            };
            push16(t); push16(l); push16(b); push16(r);
            raw.push_back(ty);
            raw.push_back(static_cast<uint8_t>(txt.size()));
            raw.insert(raw.end(), txt.begin(), txt.end());
            if (txt.size() & 1u) raw.push_back(0);
        }
        uint32_t h = mem.newHandle(static_cast<uint32_t>(raw.size()), true);
        mem.writeBytes(mem.derefHandle(h), raw.data(), static_cast<uint32_t>(raw.size()));
        return h;
    };

    uint32_t qdG = tb.qdGlobalsAddr();
    call("InitGraf", {qdG + 202u});
    call("InitWindows", {});

    uint32_t ditlBase = makeDitl({
        {60, 180, 80, 240, 4, "OK"},
        {60, 100, 80, 160, 4, "Cancel"},
    });
    uint32_t rectP = mem.newPtr(16u, true);
    mem.writeRect(rectP, {80, 120, 180, 380}); // 260 x 100
    uint32_t titleP = mem.newPtr(32u, true);
    mem.writePString(titleP, "TestDlg");
    uint32_t dlg = call("NewDialog", {0u, rectP, titleP, 1u, 1u, 0xFFFFFFFFu, 0u, 0u, ditlBase});
    ASSERT_NE(dlg, 0u);
    EXPECT_EQ(s16(call("CountDITL", {dlg})), 2);

    // Append 2 items at bottom (method=2) and check window grew taller
    uint32_t ditlExt = makeDitl({
        {8, 16, 26, 180, 5, "Option"},
        {32, 16, 48, 220, 8, "Extra"},
    });
    call("AppendDITL", {dlg, ditlExt, 2u});
    EXPECT_EQ(s16(call("CountDITL", {dlg})), 4);
    MacRect afterPr = mem.readRect(dlg + 16u);
    EXPECT_GT(afterPr.height(), 100);

    // ShortenDITL removes 1 trailing item
    call("ShortenDITL", {dlg, 1u});
    EXPECT_EQ(s16(call("CountDITL", {dlg})), 3);

    // Default / Cancel / TracksCursor
    EXPECT_EQ(s16(call("SetDialogDefaultItem", {dlg, 1u})), 0);
    EXPECT_EQ(s16(call("SetDialogCancelItem", {dlg, 2u})), 0);
    EXPECT_EQ(s16(call("SetDialogTracksCursor", {dlg, 1u})), 0);

    // GetStdFilterProc returns a callable TVector
    uint32_t procOut = mem.newPtr(8u, true);
    EXPECT_EQ(s16(call("GetStdFilterProc", {procOut})), 0);
    uint32_t stdProc = mem.read32(procOut);
    ASSERT_NE(stdProc, 0u);

    uint32_t itemHitP = mem.newPtr(4u, true);
    // Return -> defaultItem (1)
    tb.postKeyDown(0x0D, 0x24, 0);
    call("ModalDialog", {0u, itemHitP});
    EXPECT_EQ(s16(mem.read16(itemHitP)), 1);
    // Esc -> cancelItem (2)
    tb.postKeyDown(0x1B, 0x35, 0);
    call("ModalDialog", {0u, itemHitP});
    EXPECT_EQ(s16(mem.read16(itemHitP)), 2);
    // Cmd+. -> cancelItem (2)
    tb.postKeyDown('.', 0x2F, 0x0100);
    call("ModalDialog", {0u, itemHitP});
    EXPECT_EQ(s16(mem.read16(itemHitP)), 2);

    // Direct invocation of stdProc TVector with synthetic Esc event
    uint32_t synEvt = mem.newPtr(20u, true);
    mem.write16(synEvt + 0u, 3u); // keyDown
    mem.write32(synEvt + 2u, 0x1Bu);
    mem.write16(itemHitP, 99u);
    uint32_t stdArgs[3] = {dlg, synEvt, itemHitP};
    EXPECT_EQ(cpu.callTVector(stdProc, stdArgs, 3u) & 0xFFu, 1u);
    EXPECT_EQ(s16(mem.read16(itemHitP)), 2);

    // Guest 32-bit BE PPC ModalFilterProc wrapped in a real 0xAAFE RoutineDescriptor (kPowerPCISA = 1)
    uint32_t codeP = mem.newPtr(32u, true);
    uint32_t tvecP = mem.newPtr(16u, true);
    uint32_t uppP  = mem.newPtr(32u, true);
    mem.write32(codeP + 0u,  0x38600003u); // li r3, 3
    mem.write32(codeP + 4u,  0xB0650000u); // sth r3, 0(r5)
    mem.write32(codeP + 8u,  0x38600001u); // li r3, 1
    mem.write32(codeP + 12u, 0x4E800020u); // blr
    mem.write32(tvecP + 0u, codeP);
    mem.write32(tvecP + 4u, 0u);
    mem.write16(uppP + 0u,  0xAAFEu);      // _MixedModeMagic
    mem.write16(uppP + 10u, 0u);           // routineCount - 1 = 0
    mem.write8 (uppP + 12u + 5u, 1u);      // ISA = kPowerPCISA (1)
    mem.write32(uppP + 12u + 8u, tvecP);   // procDescriptor = TVector*
    mem.write16(itemHitP, 0u);
    tb.postKeyDown('x', 0x07, 0);
    call("ModalDialog", {uppP, itemHitP});
    EXPECT_EQ(s16(mem.read16(itemHitP)), 3);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCWindowManagerZoomColorTablesAndInvalRgnCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 1);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().initMainDevice(640, 480, 8);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    call("InitGraf", {tb.qdGlobalsAddr() + 202u});
    call("InitWindows", {});

    uint32_t rectP = mem.newPtr(16u, true);
    mem.writeRect(rectP, {60, 50, 260, 350}); // 300 x 200
    uint32_t titleP = mem.newPtr(32u, true);
    mem.writePString(titleP, "WMgrTest");
    uint32_t win = call("NewCWindow", {0u, rectP, titleP, 1u, 8u /*zoomDocProc*/, 0xFFFFFFFFu, 1u, 0u});
    ASSERT_NE(win, 0u);
    call("SetPort", {win});

    // GetAuxWin before SetWinColor returns false (default table)
    uint32_t auxOut = mem.newPtr(8u, true);
    EXPECT_EQ(call("GetAuxWin", {win, auxOut}) & 0xFFu, 0u);
    uint32_t defAuxH = mem.read32(auxOut);
    ASSERT_NE(defAuxH, 0u);
    EXPECT_NE(mem.read32(mem.derefHandle(defAuxH) + 8u), 0u);

    // Custom WinCTab via SetWinColor -> GetAuxWin returns true and exact handle
    uint32_t ctabH = mem.newHandle(48u, true);
    uint32_t cp = mem.derefHandle(ctabH);
    mem.write32(cp + 0u, 7u);
    mem.write16(cp + 6u, 4u);
    mem.write16(cp + 8u, 0u);
    mem.write16(cp + 10u, 0x2000u);
    mem.write16(cp + 12u, 0x8000u);
    mem.write16(cp + 14u, 0xA000u);
    call("SetWinColor", {win, ctabH});
    EXPECT_EQ(call("GetAuxWin", {win, auxOut}) & 0xFFu, 1u);
    uint32_t custAuxH = mem.read32(auxOut);
    EXPECT_EQ(mem.read32(mem.derefHandle(custAuxH) + 8u), ctabH);

    // SetDeskCPat changes desktop background pixels cleanly
    std::vector<uint8_t> deskRgb(640 * 480 * 3);
    auto sampleDesk = [&]() -> uint32_t {
        qd.renderIndexedToRGB(deskRgb.data());
        size_t i = static_cast<size_t>((400 * 640 + 500) * 3);
        return (static_cast<uint32_t>(deskRgb[i]) << 16) |
               (static_cast<uint32_t>(deskRgb[i + 1]) << 8) | deskRgb[i + 2];
    };
    const uint32_t deskBefore = sampleDesk();
    uint32_t ppH = call("NewPixPat", {});
    ASSERT_NE(ppH, 0u);
    uint32_t rgbP = mem.newPtr(8u, true);
    mem.write16(rgbP + 0u, 0x1000u);
    mem.write16(rgbP + 2u, 0x6000u);
    mem.write16(rgbP + 4u, 0xB000u);
    call("MakeRGBPat", {ppH, rgbP});
    call("SetDeskCPat", {ppH});
    const uint32_t deskAfter = sampleDesk();
    EXPECT_NE(deskAfter, deskBefore);
    call("SetDeskCPat", {0u}); // revert cleanly

    // Exact updateRgn algebra: EndUpdate clears; InvalRect/ValidRect/InvalRgn/ValidRgn update it
    call("EndUpdate", {win});
    uint32_t ur = mem.read32(win + 122u);
    ASSERT_NE(ur, 0u);
    EXPECT_TRUE(tb.colorQD().emptyRgn(ur));

    mem.writeRect(rectP, {10, 20, 90, 120});
    call("InvalRect", {rectP});
    EXPECT_FALSE(tb.colorQD().emptyRgn(ur));
    // ValidRect half of it -> still non-empty
    mem.writeRect(rectP, {10, 20, 50, 120});
    call("ValidRect", {rectP});
    EXPECT_FALSE(tb.colorQD().emptyRgn(ur));
    // ValidRect remaining half -> empty!
    mem.writeRect(rectP, {50, 20, 90, 120});
    call("ValidRect", {rectP});
    EXPECT_TRUE(tb.colorQD().emptyRgn(ur));

    // InvalRgn + ValidRgn round-trip
    uint32_t rgn = call("NewRgn", {});
    tb.colorQD().setRectRgn(rgn, 5, 5, 45, 55);
    call("InvalRgn", {rgn});
    EXPECT_FALSE(tb.colorQD().emptyRgn(ur));
    call("ValidRgn", {rgn});
    EXPECT_TRUE(tb.colorQD().emptyRgn(ur));

    // ZoomWindow out -> stdState (bigger than 300x200), ZoomWindow in -> restores 300x200
    call("ZoomWindow", {win, 8u /*inZoomOut*/, 1u});
    MacRect zoomed = mem.readRect(win + 16u);
    EXPECT_GT(zoomed.width(), 300);
    EXPECT_GT(zoomed.height(), 200);
    call("ZoomWindow", {win, 7u /*inZoomIn*/, 1u});
    MacRect restored = mem.readRect(win + 16u);
    EXPECT_EQ(restored.width(), 300);
    EXPECT_EQ(restored.height(), 200);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMultiFileResourceChainReadOnlyAndUnique1ID) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t pBase = mem.newPtr(32u, true);
    uint32_t pOver = mem.newPtr(32u, true);
    uint32_t pName = mem.newPtr(32u, true);
    mem.writePString(pBase, "BaseRes");
    mem.writePString(pOver, "OverRes");
    mem.writePString(pName, "item");

    const uint32_t kType = fourCC("TEST");
    int16_t vRef = tb.vfs().curVolRefNum();

    // Create & populate BaseRes (read-write first)
    call("CreateResFile", {pBase});
    int16_t baseRW = s16(call("OpenRFPerm", {pBase, static_cast<uint32_t>(vRef), 3u /*fsRdWrPerm*/}));
    ASSERT_GT(baseRW, 1);
    uint32_t hB = mem.newHandle(4u, true);
    mem.write32(mem.derefHandle(hB), 0x42415345u); // 'BASE'
    call("AddResource", {hB, kType, 128u, pName});
    EXPECT_EQ(s16(call("ResError", {})), 0);
    call("UpdateResFile", {static_cast<uint32_t>(baseRW)});
    call("CloseResFile", {static_cast<uint32_t>(baseRW)});

    // Reopen BaseRes read-only via OpenRFPerm(fsRdPerm=1) -> AddResource fails with mapReadOnly (-199)
    int16_t baseRO = s16(call("OpenRFPerm", {pBase, static_cast<uint32_t>(vRef), 1u /*fsRdPerm*/}));
    ASSERT_GT(baseRO, 1);
    uint32_t hRO = mem.newHandle(4u, true);
    mem.write32(mem.derefHandle(hRO), 0x4E4F5045u);
    call("AddResource", {hRO, kType, 200u, pName});
    EXPECT_EQ(s16(call("ResError", {})), MacVFS::mapReadOnly);

    // Create & open OverRes via HOpenResFile read-write, add 128 and 129
    call("CreateResFile", {pOver});
    int16_t overRef = s16(call("HOpenResFile", {static_cast<uint32_t>(vRef), 0u, pOver, 3u}));
    ASSERT_GT(overRef, 1);
    EXPECT_EQ(s16(call("CurResFile", {})), overRef);
    uint32_t hO1 = mem.newHandle(4u, true);
    uint32_t hO2 = mem.newHandle(4u, true);
    mem.write32(mem.derefHandle(hO1), 0x4F565231u);
    mem.write32(mem.derefHandle(hO2), 0x4F565232u);
    call("AddResource", {hO1, kType, 128u, pName});
    EXPECT_EQ(s16(call("ResError", {})), 0);
    call("AddResource", {hO2, kType, 129u, pName});
    EXPECT_EQ(s16(call("ResError", {})), 0);

    // Unique1ID avoids 128 and 129 in OverRes
    int16_t uid = s16(call("Unique1ID", {kType}));
    EXPECT_NE(uid, 128);
    EXPECT_NE(uid, 129);

    // Get1Resource finds OverRes's 128; switching UseResFile(baseRO) finds BaseRes's 128
    uint32_t gotOver = call("Get1Resource", {kType, 128u});
    ASSERT_NE(gotOver, 0u);
    EXPECT_EQ(s16(call("HomeResFile", {gotOver})), overRef);
    EXPECT_EQ(mem.read32(mem.derefHandle(gotOver)), 0x4F565231u);

    call("UseResFile", {static_cast<uint32_t>(baseRO)});
    EXPECT_EQ(s16(call("CurResFile", {})), baseRO);
    uint32_t gotBase = call("Get1Resource", {kType, 128u});
    ASSERT_NE(gotBase, 0u);
    EXPECT_EQ(s16(call("HomeResFile", {gotBase})), baseRO);
    EXPECT_EQ(mem.read32(mem.derefHandle(gotBase)), 0x42415345u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, LifePPCDemoSimulationPresetsAndCellPaint) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("life-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Conway's Life Lab (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashCanvas = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 1469598103934665603ULL;
        // Window content origin (left=24, top=34); canvas (8..584, 34..418) -> screen (32..608, 68..452)
        for (int y = 68; y < 452; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>((y * 640 + x) * 3);
                h = (h ^ rgb[i + 0]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(1500000u);
    };

    tickN(2);
    const uint64_t gunGenEarly = hashCanvas();
    tickN(12);
    const uint64_t gunGenLater = hashCanvas();
    EXPECT_NE(gunGenEarly, gunGenLater);

    tb.postKeyDown('2', 0x13, 0); tickN(3);
    const uint64_t pulsar = hashCanvas();
    tb.postKeyDown('3', 0x14, 0); tickN(3);
    const uint64_t rpent = hashCanvas();
    tb.postKeyDown('4', 0x15, 0); tickN(3);
    const uint64_t soup = hashCanvas();
    tb.postKeyDown('5', 0x17, 0); tickN(3);
    const uint64_t acorn = hashCanvas();

    EXPECT_NE(pulsar, rpent);
    EXPECT_NE(pulsar, soup);
    EXPECT_NE(rpent, acorn);
    EXPECT_NE(soup, acorn);

    // Pause (' '), Clear ('c'), click-to-paint one live cell, Single-Step ('s'), Quit ('q')
    tb.postKeyDown(' ', 0x31, 0); tickN(3);
    tb.postKeyDown('c', 0x08, 0); tickN(3);
    const uint64_t cleared = hashCanvas();
    tb.postMouseDown(32 + 20 * 6 + 2, 68 + 15 * 6 + 2, 0);
    tb.postMouseUp(32 + 20 * 6 + 2, 68 + 15 * 6 + 2, 0);
    tickN(3);
    const uint64_t painted = hashCanvas();
    EXPECT_NE(painted, cleared);

    tb.postKeyDown('s', 0x01, 0); tickN(3); // lonely cell dies under B3/S23!
    const uint64_t afterStep = hashCanvas();
    EXPECT_EQ(afterStep, cleared);

    tb.postKeyDown('q', 0x0C, 0); tickN(3);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMenuManagerExtendedAndResMenuCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t pTitle = mem.newPtr(32u, true);
    uint32_t pSpec  = mem.newPtr(128u, true);
    uint32_t pOut   = mem.newPtr(16u, true);
    mem.writePString(pTitle, "Tools");
    uint32_t menu = call("NewMenu", {10u, pTitle});
    ASSERT_NE(menu, 0u);

    mem.writePString(pSpec, "First/F;Second!*(<B^2;Third;-;Fifth");
    call("InsMenuItem", {menu, pSpec, 0u});
    EXPECT_EQ(s16(call("CountMItems", {menu})), 5);

    call("GetItemMark", {menu, 2u, pOut});
    EXPECT_EQ(mem.read16(pOut), '*');
    call("GetItemStyle", {menu, 2u, pOut});
    EXPECT_EQ(mem.read8(pOut), 0x01u); // bold
    call("GetItemIcon", {menu, 2u, pOut});
    EXPECT_EQ(mem.read16(pOut), 0x0200u); // icon 2 in high byte

    call("SetItemStyle", {menu, 1u, 0x06u}); // italic + underline
    call("GetItemStyle", {menu, 1u, pOut});
    EXPECT_EQ(mem.read8(pOut), 0x06u);
    call("SetItemIcon", {menu, 1u, 5u});
    call("GetItemIcon", {menu, 1u, pOut});
    EXPECT_EQ(mem.read16(pOut), 0x0500u);
    call("SetItemMark", {menu, 3u, 0x12u});
    call("GetItemMark", {menu, 3u, pOut});
    EXPECT_EQ(mem.read16(pOut), 0x12u);

    call("DelMenuItem", {menu, 4u});
    EXPECT_EQ(s16(call("CountMItems", {menu})), 4);

    // AppendResMenu / InsertResMenu enumerate open resource files and skip leading '.'/'%'
    uint32_t pFile = mem.newPtr(32u, true);
    mem.writePString(pFile, "MenuResFile");
    call("CreateResFile", {pFile});
    int16_t ref = s16(call("OpenRFPerm", {pFile, static_cast<uint32_t>(tb.vfs().curVolRefNum()), 3u}));
    ASSERT_GT(ref, 1);
    auto addNamed = [&](int16_t id, const char* name) {
        uint32_t h = mem.newHandle(4u, true);
        uint32_t pNm = mem.newPtr(32u, true);
        mem.writePString(pNm, name);
        call("AddResource", {h, fourCC("FONT"), static_cast<uint32_t>(static_cast<uint16_t>(id)), pNm});
    };
    addNamed(128, "Zebra");
    addNamed(129, "Alpha");
    addNamed(130, ".Hidden");
    call("AppendResMenu", {menu, fourCC("FONT")});
    EXPECT_EQ(s16(call("CountMItems", {menu})), 6);
    call("InsertResMenu", {menu, fourCC("FONT"), 1u});
    EXPECT_EQ(s16(call("CountMItems", {menu})), 8);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMemoryHandleStateAndBlockMoveDataOverlap) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t memErrTV = stub("MemError");
    uint32_t h = call("NewHandleClear", {64u});
    ASSERT_NE(h, 0u);
    call("HPurge", {h});
    EXPECT_NE(call("HGetState", {h}) & 0x40u, 0u);
    call("HNoPurge", {h});
    EXPECT_EQ(call("HGetState", {h}) & 0x40u, 0u);
    call("HLockHi", {h});
    EXPECT_NE(call("HGetState", {h}) & 0x80u, 0u);
    call("HSetState", {h, 0x40u});
    EXPECT_EQ(call("HGetState", {h}) & 0xC0u, 0x40u);
    call("MoveHHi", {h});
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), 0);

    // NIL handle validation sets nilHandleErr (-109)
    call("HPurge", {0u});
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), -109);
    call("HSetState", {0u, 0x80u});
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), -109);
    EXPECT_EQ(static_cast<int32_t>(call("HGetState", {0u})), -109);
    call("HLockHi", {0u});
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), -109);
    call("MoveHHi", {0u});
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), -109);

    // Overlapping forward & backward BlockMoveData / BlockMoveUncached + negative byte count safety
    uint32_t buf = mem.newPtr(64u, true);
    for (uint32_t i = 0; i < 16u; ++i) mem.write8(buf + i, static_cast<uint8_t>('A' + i));
    call("BlockMoveData", {buf, buf + 4u, 12u}); // overlap dst > src
    for (uint32_t i = 0; i < 12u; ++i) EXPECT_EQ(mem.read8(buf + 4u + i), static_cast<uint8_t>('A' + i));
    call("BlockMoveUncached", {buf + 4u, buf + 1u, 12u}); // overlap dst < src
    for (uint32_t i = 0; i < 12u; ++i) EXPECT_EQ(mem.read8(buf + 1u + i), static_cast<uint8_t>('A' + i));
    const uint8_t before = mem.read8(buf + 1u);
    call("BlockMoveDataUncached", {buf, buf + 1u, 0xFFFFFFFCu}); // negative count (-4) ignored
    EXPECT_EQ(mem.read8(buf + 1u), before);
    EXPECT_EQ(s16(cpu.callTVector(memErrTV, nullptr, 0u)), 0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCLifeHeatmapAndMultiGenEvolution) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("life-ppc", err)) << err;
    for (int i = 0; i < 55; ++i) tb.tickFrame(1500000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());

    std::vector<uint8_t> rgb(640 * 480 * 3);
    qd.renderIndexedToRGB(rgb.data());
    std::set<uint32_t> colors;
    bool hasCyan = false, hasWarmOrMagenta = false;
    for (int y = 68; y < 452; ++y) {
        for (int x = 32; x < 608; ++x) {
            size_t i = static_cast<size_t>((y * 640 + x) * 3);
            uint8_t r = rgb[i], g = rgb[i + 1], b = rgb[i + 2];
            colors.insert((static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b);
            if (b > 170 && g > 170 && r < 180) hasCyan = true;
            if (r > 180 && (g > 140 || b > 140)) hasWarmOrMagenta = true;
        }
    }
    EXPECT_GE(colors.size(), 6u);
    EXPECT_TRUE(hasCyan);
    EXPECT_TRUE(hasWarmOrMagenta);
}

TEST(PPCToolboxTest, Cube3DPPCDemoMeshesShadingWireframeAndTrackball) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("cube3d-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "3D Solid Renderer (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 1469598103934665603ULL;
        for (int y = 68; y < 452; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>((y * 640 + x) * 3);
                h = (h ^ rgb[i + 0]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(3000000u);
    };

    tickN(2);
    const uint64_t torusA = hashView();
    tickN(3);
    const uint64_t torusB = hashView();
    EXPECT_NE(torusA, torusB); // auto-spin rotates mesh!

    // Pause auto-spin so comparisons test exact mesh/mode/trackball/zoom deltas
    tb.postKeyDown(' ', 0x31, 0); tickN(3);
    const uint64_t mTorus = hashView();
    tb.postKeyDown('1', 0x12, 0); tickN(3);
    const uint64_t mCube = hashView();
    tb.postKeyDown('2', 0x13, 0); tickN(3);
    const uint64_t mOcta = hashView();
    tb.postKeyDown('3', 0x14, 0); tickN(3);
    const uint64_t mIcosa = hashView();
    EXPECT_NE(mTorus, mCube);
    EXPECT_NE(mCube, mOcta);
    EXPECT_NE(mOcta, mIcosa);
    EXPECT_NE(mTorus, mIcosa);

    // Wireframe toggle ('w')
    tb.postKeyDown('w', 0x0D, 0); tickN(3);
    const uint64_t mIcosaWire = hashView();
    EXPECT_NE(mIcosaWire, mIcosa);

    // Zoom in ('+')
    tb.postKeyDown('+', 0x18, 0); tickN(3);
    const uint64_t mIcosaZoom = hashView();
    EXPECT_NE(mIcosaZoom, mIcosaWire);

    // Click-drag trackball rotation inside viewport (hold button across tick so Button() stays true)
    tb.postMouseDown(300, 260, 0);
    tb.postMouseMove(380, 210, true);
    tickN(2);
    tb.postMouseUp(380, 210, 0);
    tickN(2);
    const uint64_t mIcosaDrag = hashView();
    EXPECT_NE(mIcosaDrag, mIcosaZoom);

    tb.postKeyDown('q', 0x0C, 0); tickN(3);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCListManagerAndGuestSearchCallbackCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    call("InitGraf", {tb.qdGlobalsAddr() + 202u});
    call("InitWindows", {});
    uint32_t rP = mem.newPtr(16u, true);
    mem.writeRect(rP, {40, 40, 240, 340});
    uint32_t titleP = mem.newPtr(32u, true);
    mem.writePString(titleP, "ListTest");
    uint32_t win = call("NewCWindow", {0u, rP, titleP, 1u, 0u, 0xFFFFFFFFu, 1u, 0u});
    ASSERT_NE(win, 0u);
    call("SetPort", {win});

    uint32_t rViewP = mem.newPtr(8u, true), boundsP = mem.newPtr(8u, true), cSizeP = mem.newPtr(4u, true);
    mem.writeRect(rViewP, {10, 10, 110, 210});
    mem.writeRect(boundsP, {0, 0, 0, 2}); // 0 rows, 2 cols
    mem.writePoint(cSizeP, {20, 100});
    uint32_t lH = call("LNew", {rViewP, boundsP, mem.read32(cSizeP), 0u, win, 1u, 0u, 0u, 1u});
    ASSERT_NE(lH, 0u);
    EXPECT_EQ(static_cast<int16_t>(call("LAddRow", {4u, 0u, lH}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("LAddColumn", {1u, 2u, lH}) & 0xFFFFu), 2);
    call("LCellSize", {mem.read32(cSizeP), lH});

    auto putCell = [&](int16_t r, int16_t c, const std::string& s) {
        uint32_t p = mem.newPtr(32u, true);
        mem.writeBytes(p, s.data(), static_cast<uint32_t>(s.size()));
        MacPoint cell{r, c};
        call("LSetCell", {p, static_cast<uint32_t>(s.size()), (static_cast<uint32_t>(static_cast<uint16_t>(cell.v)) << 16) | static_cast<uint16_t>(cell.h), lH});
    };
    putCell(0, 0, "Alpha");
    putCell(1, 0, "Beta");
    putCell(2, 0, "Gamma");
    putCell(2, 1, "Target");

    uint32_t outBuf = mem.newPtr(32u, true), lenP = mem.newPtr(4u, true);
    mem.write16(lenP, 32u);
    call("LGetCell", {outBuf, lenP, (2u << 16) | 1u, lH});
    EXPECT_EQ(mem.read16(lenP), 6u);
    EXPECT_EQ(mem.read8(outBuf), 'T');

    // Selection & LAutoScroll
    call("LSetSelect", {1u, (2u << 16) | 0u, lH});
    uint32_t cellP = mem.newPtr(4u, true);
    mem.writePoint(cellP, {0, 0});
    EXPECT_EQ(call("LGetSelect", {1u, cellP, lH}) & 0xFFu, 1u);
    EXPECT_EQ(mem.readPoint(cellP).v, 2);
    call("LAutoScroll", {lH});
    call("LScroll", {0u, 1u, lH});
    call("LActivate", {1u, lH});
    call("LUpdate", {0u, lH});

    // Default memcmp LSearch finds "Target" at (2, 1)
    uint32_t needleP = mem.newPtr(16u, true);
    mem.writeBytes(needleP, "Target", 6u);
    mem.writePoint(cellP, {0, 0});
    EXPECT_EQ(call("LSearch", {needleP, 6u, 0u, cellP, lH}) & 0xFFu, 1u);
    EXPECT_EQ(mem.readPoint(cellP).v, 2);
    EXPECT_EQ(mem.readPoint(cellP).h, 1);

    // Guest 32-bit BE PPC ListSearchUPP (matches cell whose length == 5 -> "Alpha" at (0,0), "Gamma" at (2,0))
    uint32_t codeP = mem.newPtr(32u, true), tvP = mem.newPtr(16u, true), uppP = mem.newPtr(32u, true);
    // subfic r3, r5, 5; (Wait: 5 - cellLen -> 0 iff cellLen == 5!) blr
    mem.write32(codeP + 0u, 0x20650005u); // subfic r3, r5, 5
    mem.write32(codeP + 4u, 0x4E800020u); // blr
    mem.write32(tvP + 0u, codeP); mem.write32(tvP + 4u, 0u);
    mem.write16(uppP + 0u, 0xAAFEu); mem.write16(uppP + 10u, 0u);
    mem.write8(uppP + 17u, 1u); mem.write32(uppP + 20u, tvP);
    mem.writePoint(cellP, {1, 0});
    EXPECT_EQ(call("LSearch", {0u, 0u, uppP, cellP, lH}) & 0xFFu, 1u);
    EXPECT_EQ(mem.readPoint(cellP).v, 2);
    EXPECT_EQ(mem.readPoint(cellP).h, 0);

    call("LDelRow", {1u, 0u, lH});
    call("LDelColumn", {1u, 0u, lH});
    call("LDispose", {lH});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCTextEditAutoScrollAndSysEnvironsFindFolderCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    call("InitGraf", {tb.qdGlobalsAddr() + 202u});
    call("InitWindows", {});
    uint32_t rP = mem.newPtr(16u, true), tP = mem.newPtr(32u, true);
    mem.writeRect(rP, {40, 40, 200, 320});
    mem.writePString(tP, "TETest");
    uint32_t win = call("NewCWindow", {0u, rP, tP, 1u, 0u, 0xFFFFFFFFu, 1u, 0u});
    call("SetPort", {win});

    uint32_t dR = mem.newPtr(8u, true), vR = mem.newPtr(8u, true);
    mem.writeRect(dR, {10, 10, 50, 240});
    mem.writeRect(vR, {10, 10, 50, 240}); // 40px tall view
    uint32_t hTE = call("TENew", {dR, vR});
    ASSERT_NE(hTE, 0u);
    std::string multi = "Line01\rLine02\rLine03\rLine04\rLine05\rLine06\rLine07\rLine08\rLine09\rLine10";
    uint32_t txtP = mem.newPtr(128u, true);
    mem.writeBytes(txtP, multi.data(), static_cast<uint32_t>(multi.size()));
    call("TEInsert", {txtP, static_cast<uint32_t>(multi.size()), hTE});
    call("TECalText", {hTE});

    // TEFeatureFlag sets/tests teFAutoScroll (bit 0)
    EXPECT_EQ(s16(call("TEFeatureFlag", {0u, 1u /*teBitSet*/, hTE})), 0);
    EXPECT_EQ(s16(call("TEFeatureFlag", {0u, 0xFFFFu /*teBitTest*/, hTE})), 1);
    call("TEAutoView", {1u, hTE});
    call("TESetSelect", {static_cast<uint32_t>(multi.size()), static_cast<uint32_t>(multi.size()), hTE});
    call("TESelView", {hTE});
    EXPECT_LT(mem.readRect(mem.derefHandle(hTE) + 0u).top, 10); // scrolled up!

    // TEPinScroll(+9999) clamps destRect.top cleanly to viewRect.top (10)
    call("TEPinScroll", {0u, 9999u, hTE});
    EXPECT_EQ(mem.readRect(mem.derefHandle(hTE) + 0u).top, 10);

    // TEGetPoint (baseline v) & TEGetOffset (v - 1 inside glyph line) round-trip
    uint32_t ptPacked = call("TEGetPoint", {10u, hTE});
    int16_t ptV = static_cast<int16_t>((ptPacked >> 16) & 0xFFFFu);
    uint32_t insidePt = (static_cast<uint32_t>(static_cast<uint16_t>(ptV - 1)) << 16) | (ptPacked & 0xFFFFu);
    EXPECT_EQ(s16(call("TEGetOffset", {insidePt, hTE})), 10);

    // SysEnvirons 7.5.5
    uint32_t envP = mem.newPtr(32u, true);
    EXPECT_EQ(s16(call("SysEnvirons", {2u, envP})), 0);
    EXPECT_EQ(mem.read16(envP + 2u), 67u);      // PowerMac
    EXPECT_EQ(mem.read16(envP + 4u), 0x0755u);  // System 7.5.5
    EXPECT_EQ(mem.read8(envP + 8u), 1u);        // hasFPU
    EXPECT_EQ(mem.read8(envP + 9u), 1u);        // hasColorQD

    // FindFolder across all 12 standard Mac OS 7.5.5 folders
    static const char* const kFolders[12] = {
        "syst", "pref", "extn", "ctrl", "amnu", "font",
        "trsh", "desk", "temp", "strt", "shdf", "prnt"
    };
    uint32_t outVP = mem.newPtr(4u, true), outDP = mem.newPtr(8u, true);
    std::set<int32_t> dirs;
    for (const char* f : kFolders) {
        int16_t err = s16(call("FindFolder", {static_cast<uint32_t>(static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM)),
                                              fourCC(f), 1u, outVP, outDP}));
        EXPECT_EQ(err, 0) << "FindFolder failed for " << f;
        int32_t did = static_cast<int32_t>(mem.read32(outDP));
        EXPECT_NE(did, 0);
        dirs.insert(did);
    }
    EXPECT_EQ(dirs.size(), 12u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, Cube3DPPCTorusAndIcosahedronProjection) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("3d-ppc", err)) << err; // alias check!
    for (int i = 0; i < 6; ++i) tb.tickFrame(3000000u);
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto countColors = [&]() -> size_t {
        qd.renderIndexedToRGB(rgb.data());
        std::set<uint32_t> c;
        for (int y = 68; y < 452; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>((y * 640 + x) * 3);
                c.insert((static_cast<uint32_t>(rgb[i]) << 16) | (static_cast<uint32_t>(rgb[i + 1]) << 8) | rgb[i + 2]);
            }
        }
        return c.size();
    };
    EXPECT_GE(countColors(), 8u); // Rich Lambertian shaded Torus facets + rim!
    tb.postKeyDown('3', 0x14, 0); // Switch to Icosahedron
    for (int i = 0; i < 4; ++i) tb.tickFrame(3000000u);
    EXPECT_GE(countColors(), 8u);
}

TEST(PPCToolboxTest, PlasmaFirePPCDemoAllFourEffectsPalettesAndSpark) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("plasma-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Plasma & Fire Lab (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 1469598103934665603ULL;
        for (int y = 68; y < 452; y += 3) {
            for (int x = 32; x < 608; x += 3) {
                size_t i = static_cast<size_t>((y * 640 + x) * 3);
                h = (h ^ rgb[i + 0]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(3500000u);
    };

    tickN(2);
    const uint64_t plasmaA = hashView();
    tickN(3);
    const uint64_t plasmaB = hashView();
    EXPECT_NE(plasmaA, plasmaB); // animated!

    // Palette cycle ('p')
    tb.postKeyDown('p', 0x23, 0); tickN(2);
    const uint64_t plasmaCyber = hashView();
    EXPECT_NE(plasmaCyber, plasmaB);

    // Pause then switch effects 2:Fire, 3:Tunnel, 4:Metaballs
    tb.postKeyDown(' ', 0x31, 0); tickN(2);
    tb.postKeyDown('2', 0x13, 0); tickN(3);
    const uint64_t fire = hashView();
    tb.postKeyDown('3', 0x14, 0); tickN(3);
    const uint64_t tunnel = hashView();
    tb.postKeyDown('4', 0x15, 0); tickN(3);
    const uint64_t meta = hashView();

    EXPECT_NE(plasmaCyber, fire);
    EXPECT_NE(fire, tunnel);
    EXPECT_NE(tunnel, meta);
    EXPECT_NE(plasmaCyber, tunnel);

    // Interactive click-to-spark/stir updates canvas even while paused
    tb.postMouseDown(320, 260, 0);
    tb.postMouseUp(320, 260, 0);
    tickN(2);
    EXPECT_NE(hashView(), meta);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCNotificationAndDeferredTaskManagerGuestCallbacks) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("bounce-ppc", err)) << err; // active running context for tickVBLTasks

    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    auto makeUPP = [&](uint32_t w0, uint32_t w1, uint32_t w2) {
        uint32_t code = mem.newPtr(16u, true), tv = mem.newPtr(12u, true), upp = mem.newPtr(32u, true);
        mem.write32(code + 0u, w0);
        mem.write32(code + 4u, w1);
        mem.write32(code + 8u, w2);
        mem.write32(tv + 0u, code); mem.write32(tv + 4u, 0u);
        mem.write16(upp + 0u, 0xAAFEu); mem.write16(upp + 10u, 0u);
        mem.write8(upp + 17u, 1u); mem.write32(upp + 20u, tv);
        return upp;
    };

    // Guest callback writes r3 into [r3+32]? Use scratch field at nmRec+32 (refCon) / dtParam pointer:
    // NM callback: li r4, 0x5A5A; stw r4, 32(r3); blr
    uint32_t nmUPP = makeUPP(0x38805A5Au, 0x90830020u, 0x4E800020u);
    uint32_t nmRec = mem.newPtr(40u, true);
    mem.write16(nmRec + 4u, 3u); // wrong qType -> vTypErr (-2)
    EXPECT_EQ(s16(call("NMInstall", {nmRec})), -2);
    mem.write16(nmRec + 4u, 8u); // nmType = 8
    mem.write32(nmRec + 28u, nmUPP);
    mem.write32(nmRec + 32u, 0u);
    EXPECT_EQ(s16(call("NMInstall", {nmRec})), 0);

    // Second NMRec removed before firing
    uint32_t nmCancel = mem.newPtr(40u, true);
    mem.write16(nmCancel + 4u, 8u);
    mem.write32(nmCancel + 28u, nmUPP);
    EXPECT_EQ(s16(call("NMInstall", {nmCancel})), 0);
    EXPECT_EQ(s16(call("NMRemove", {nmCancel})), 0);
    EXPECT_EQ(s16(call("NMRemove", {nmCancel})), -1);

    // DT callback: lwz r4, 0(r3); addi r4, r4, 1; (store back) -> use 4 insns:
    uint32_t dtOut = mem.newPtr(8u, true);
    mem.write32(dtOut, 10u);
    uint32_t dtCode = mem.newPtr(16u, true), dtTV = mem.newPtr(12u, true), dtUPP = mem.newPtr(32u, true);
    mem.write32(dtCode + 0u,  0x80830000u); // lwz r4, 0(r3)
    mem.write32(dtCode + 4u,  0x38840007u); // addi r4, r4, 7
    mem.write32(dtCode + 8u,  0x90830000u); // stw r4, 0(r3)
    mem.write32(dtCode + 12u, 0x4E800020u); // blr
    mem.write32(dtTV + 0u, dtCode); mem.write32(dtTV + 4u, 0u);
    mem.write16(dtUPP + 0u, 0xAAFEu); mem.write16(dtUPP + 10u, 0u);
    mem.write8(dtUPP + 17u, 1u); mem.write32(dtUPP + 20u, dtTV);

    uint32_t dtRec = mem.newPtr(24u, true);
    mem.write16(dtRec + 4u, 9u); // wrong qType -> -2
    EXPECT_EQ(s16(call("DTInstall", {dtRec})), -2);
    mem.write16(dtRec + 4u, 7u); // dtQType = 7
    mem.write32(dtRec + 8u, dtUPP);
    mem.write32(dtRec + 12u, dtOut);
    EXPECT_EQ(s16(call("DTInstall", {dtRec})), 0);

    tb.tickFrame(50000u);
    EXPECT_EQ(mem.read32(nmRec + 32u), 0x5A5Au);
    EXPECT_EQ(mem.read32(nmCancel + 32u), 0u);
    EXPECT_EQ(mem.read32(dtOut), 17u);
    EXPECT_EQ(mem.read16(dtRec + 4u) & 0x8000u, 0u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCExtendedTimeManagerInsXTimeAndMicrosCallbacks) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("bounce-ppc", err)) << err; // active running context for tickVBLTasks
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // Guest PPC tmAddr callback writes 0x1234 at qElem+24
    uint32_t code = mem.newPtr(16u, true), tv = mem.newPtr(12u, true), upp = mem.newPtr(32u, true);
    mem.write32(code + 0u, 0x38801234u); // li r4, 0x1234
    mem.write32(code + 4u, 0x90830018u); // stw r4, 24(r3)
    mem.write32(code + 8u, 0x4E800020u); // blr
    mem.write32(tv + 0u, code); mem.write32(tv + 4u, 0u);
    mem.write16(upp + 0u, 0xAAFEu); mem.write16(upp + 10u, 0u);
    mem.write8(upp + 17u, 1u); mem.write32(upp + 20u, tv);

    // Extended task with negative microsecond count (-100 us) fires on tickFrame
    uint32_t tmFast = mem.newPtr(32u, true);
    mem.write32(tmFast + 6u, upp);
    mem.write32(tmFast + 14u, 0xDEADBEEFu); // InsXTime must clear tmWakeUp
    call("InsXTime", {tmFast});
    EXPECT_EQ(mem.read32(tmFast + 14u), 0u);
    call("PrimeTime", {tmFast, static_cast<uint32_t>(-100)});
    EXPECT_NE(mem.read16(tmFast + 4u) & 0x8000u, 0u);

    // Slow task (5000 ms) cancelled with RmvTime before firing
    uint32_t tmSlow = mem.newPtr(32u, true);
    mem.write32(tmSlow + 6u, upp);
    call("InsTime", {tmSlow});
    call("PrimeTime", {tmSlow, 5000u});
    call("RmvTime", {tmSlow});
    EXPECT_EQ(mem.read16(tmSlow + 4u) & 0x8000u, 0u);
    EXPECT_GT(static_cast<int32_t>(mem.read32(tmSlow + 10u)), 0);

    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    tb.tickFrame(10000u);
    EXPECT_EQ(mem.read32(tmFast + 24u), 0x1234u);
    EXPECT_EQ(mem.read16(tmFast + 4u) & 0x8000u, 0u);
    EXPECT_EQ(mem.read32(tmSlow + 24u), 0u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCPBCatSearchPBSetCatInfoAndFSpOpenRF) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    int16_t vRef = tb.vfs().curVolRefNum();
    int32_t dirID = tb.vfs().curDirID();
    ASSERT_EQ(tb.vfs().createFile(vRef, dirID, "DemoA.txt", fourCC("TEXT"), fourCC("ttxt")), 0);
    ASSERT_EQ(tb.vfs().createFile(vRef, dirID, "DemoB.app", fourCC("APPL"), fourCC("TEST")), 0);

    // PBSetCatInfoSync updates DemoA.txt fdType='DATA', fdCreator='LABS', fdFlags=0x2000
    uint32_t pbSet = mem.newPtr(128u, true), pNameA = mem.newPtr(32u, true);
    mem.writePString(pNameA, "DemoA.txt");
    mem.write32(pbSet + 18u, pNameA);
    mem.write16(pbSet + 22u, static_cast<uint16_t>(vRef));
    mem.write32(pbSet + 32u, fourCC("DATA"));
    mem.write32(pbSet + 36u, fourCC("LABS"));
    mem.write16(pbSet + 40u, 0x2000u);
    mem.write32(pbSet + 48u, static_cast<uint32_t>(dirID));
    EXPECT_EQ(s16(call("PBSetCatInfoSync", {pbSet})), 0);
    const MacVFS::VfsNode* nA = tb.vfs().resolveNode(vRef, dirID, "DemoA.txt");
    ASSERT_NE(nA, nullptr);
    EXPECT_EQ(nA->fileType, fourCC("DATA"));
    EXPECT_EQ(nA->creator, fourCC("LABS"));
    EXPECT_EQ(nA->finderFlags, 0x2000u);

    // PBCatSearchSync by partial name "demo" finds both; with FinderInfo matches only DemoA.txt
    uint32_t pbSrch = mem.newPtr(128u, true), info1 = mem.newPtr(128u, true), info2 = mem.newPtr(128u, true);
    uint32_t matches = mem.newPtr(70u * 4u, true), pPat = mem.newPtr(32u, true);
    mem.writePString(pPat, "demo");
    mem.write32(info1 + 18u, pPat);
    mem.write32(pbSrch + 28u, matches);
    mem.write32(pbSrch + 32u, 4u);
    mem.write32(pbSrch + 40u, 0x0001u); // fsSBPartialName
    mem.write32(pbSrch + 44u, info1);
    mem.write32(pbSrch + 48u, info2);
    EXPECT_EQ(s16(call("PBCatSearchSync", {pbSrch})), MacVFS::eofErr);
    EXPECT_EQ(mem.read32(pbSrch + 36u), 2u);

    mem.write32(info1 + 32u, fourCC("DATA"));
    mem.write32(info1 + 36u, fourCC("LABS"));
    mem.write32(info2 + 32u, 0xFFFFFFFFu);
    mem.write32(info2 + 36u, 0xFFFFFFFFu);
    mem.write32(pbSrch + 40u, 0x0009u); // fsSBPartialName | fsSBFlFndrInfo
    EXPECT_EQ(s16(call("PBCatSearchSync", {pbSrch})), MacVFS::eofErr);
    EXPECT_EQ(mem.read32(pbSrch + 36u), 1u);
    EXPECT_EQ(mem.readPString(matches + 6u), "DemoA.txt");

    // FSpOpenRF opens the resource fork cleanly
    uint32_t spec = mem.newPtr(72u, true), refOut = mem.newPtr(4u, true);
    EXPECT_EQ(s16(call("FSMakeFSSpec", {static_cast<uint32_t>(static_cast<uint16_t>(vRef)),
                                        static_cast<uint32_t>(dirID), pNameA, spec})), 0);
    EXPECT_EQ(s16(call("FSpOpenRF", {spec, 3u, refOut})), 0);
    EXPECT_GT(static_cast<int16_t>(mem.read16(refOut)), 0);
    EXPECT_EQ(s16(call("FSClose", {mem.read16(refOut)})), 0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, ParticlePhysicsPPCDemoAllModesTrailsAndAttractor) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("particles-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Particle Physics Lab (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 1469598103934665603ULL;
        for (int y = 68; y < 452; y += 3) {
            for (int x = 32; x < 608; x += 3) {
                size_t i = static_cast<size_t>((y * 640 + x) * 3);
                h = (h ^ rgb[i + 0]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(4000000u);
    };

    tickN(3);
    const uint64_t galA = hashView();
    tickN(6);
    const uint64_t galB = hashView();
    EXPECT_NE(galA, galB); // N-body orbital motion!

    // Switch through all 4 modes
    tb.postKeyDown('2', 0x13, 0); tickN(6);
    const uint64_t fount = hashView();
    tb.postKeyDown('3', 0x14, 0); tickN(5);
    const uint64_t attr = hashView();
    tb.postKeyDown('4', 0x15, 0); tickN(5);
    const uint64_t firewk = hashView();
    EXPECT_NE(galB, fount);
    EXPECT_NE(fount, attr);
    EXPECT_NE(attr, firewk);
    EXPECT_NE(galB, firewk);

    // Toggle trails ('t') & flip gravity ('g') + interactive attractor drag
    tb.postKeyDown('t', 0x11, 0); tickN(3);
    tb.postKeyDown('g', 0x05, 0); tickN(3);
    tb.postMouseDown(220, 180, 0);
    tb.postMouseMove(380, 260, true);
    tickN(2);
    tb.postMouseUp(380, 260, 0);
    tickN(2);
    EXPECT_NE(hashView(), firewk);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCGWorldUpdateStateAndMultiDepthCopyBitsCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t gwOut = mem.newPtr(8u, true), bnds = mem.newPtr(8u, true);
    mem.writeRect(bnds, {0, 0, 32, 32});
    ASSERT_EQ(static_cast<int16_t>(call("NewGWorld", {gwOut, 32u, bnds, 0u, 0u, 0u}) & 0xFFFFu), 0);
    uint32_t gw = mem.read32(gwOut);
    uint32_t pm = call("GetGWorldPixMap", {gw});
    ASSERT_NE(pm, 0u);

    // Fill 32-bit GWorld with solid bright red (0x00FF0000)
    uint32_t base = call("GetPixBaseAddr", {pm});
    uint32_t rb   = call("GetPixRowBytes", {pm});
    for (uint32_t y = 0; y < 32u; ++y)
        for (uint32_t x = 0; x < 32u; ++x)
            mem.write32(base + y * rb + x * 4u, 0x00FF0000u);

    // Pixel state flags round-trip
    call("AllowPurgePixels", {pm});
    EXPECT_NE(call("GetPixelsState", {pm}) & 0x40u, 0u);
    call("NoPurgePixels", {pm});
    EXPECT_EQ(call("GetPixelsState", {pm}) & 0x40u, 0u);
    call("UnlockPixels", {pm});
    EXPECT_EQ(call("GetPixelsState", {pm}) & 0x80u, 0u);
    EXPECT_EQ(call("LockPixels", {pm}) & 0xFFu, 1u);
    EXPECT_NE(call("GetPixelsState", {pm}) & 0x80u, 0u);
    call("SetPixelsState", {pm, 0xC0u});
    EXPECT_EQ(call("GetPixelsState", {pm}), 0xC0u);

    // UpdateGWorld cross-depth 32 -> 16 with stretchPix (1<<29)
    mem.writeRect(bnds, {0, 0, 48, 48});
    int32_t flags = static_cast<int32_t>(call("UpdateGWorld", {gwOut, 16u, bnds, 0u, 0u, (1u << 29)}));
    EXPECT_NE(flags & (1 << 18), 0); // newDepth
    EXPECT_NE(flags & (1 << 29), 0); // stretchPix
    uint32_t newPm = mem.derefHandle(call("GetGWorldPixMap", {mem.read32(gwOut)}));
    EXPECT_EQ(mem.read16(newPm + 32u), 16u);
    EXPECT_EQ(mem.readRect(newPm + 6u).width(), 48);
    // Center pixel in 16-bit RGB555 should be pure red (0x7C00)
    uint32_t newBase = mem.read32(newPm);
    uint32_t newRB   = mem.read16(newPm + 4u) & 0x3FFFu;
    EXPECT_EQ(mem.read16(newBase + 24u * newRB + 24u * 2u), 0x7C00u);

    // UpdateGWorld 16 -> 8 with clipPix (1<<28)
    mem.writeRect(bnds, {0, 0, 24, 24});
    int32_t flags8 = static_cast<int32_t>(call("UpdateGWorld", {gwOut, 8u, bnds, 0u, 0u, (1u << 28)}));
    EXPECT_NE(flags8 & (1 << 18), 0);
    EXPECT_NE(flags8 & (1 << 28), 0);
    call("DisposeGWorld", {mem.read32(gwOut)});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCTrackControlGuestActionProcAndSoundDispatchCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    call("InitGraf", {tb.qdGlobalsAddr() + 202u});
    call("InitWindows", {});
    uint32_t rP = mem.newPtr(16u, true), tP = mem.newPtr(32u, true);
    mem.writeRect(rP, {40, 40, 240, 300});
    mem.writePString(tP, "CtlWin");
    uint32_t win = call("NewCWindow", {0u, rP, tP, 1u, 0u, 0xFFFFFFFFu, 1u, 0u});
    call("SetPort", {win});

    // Vertical scrollbar at local (10, 10) .. (26, 150)
    mem.writeRect(rP, {10, 10, 150, 26});
    mem.writePString(tP, "");
    uint32_t ctl = call("NewControl", {win, rP, tP, 1u, 0u, 0u, 100u, 16u /*scrollBarProc*/, 0u});
    ASSERT_NE(ctl, 0u);

    // Guest PPC ControlActionUPP: writes partCode (r4) into ctlRefCon slot via known RAM addr
    uint32_t outSlot = mem.newPtr(8u, true);
    mem.write32(outSlot, 0u);
    uint32_t code = mem.newPtr(20u, true), tv = mem.newPtr(12u, true), upp = mem.newPtr(32u, true);
    // lis r5, hi(outSlot); ori r5, r5, lo(outSlot); stw r4, 0(r5); blr
    mem.write32(code + 0u,  0x3CA00000u | (outSlot >> 16));
    mem.write32(code + 4u,  0x60A50000u | (outSlot & 0xFFFFu));
    mem.write32(code + 8u,  0x90850000u);
    mem.write32(code + 12u, 0x4E800020u);
    mem.write32(tv + 0u, code); mem.write32(tv + 4u, 0u);
    mem.write16(upp + 0u, 0xAAFEu); mem.write16(upp + 10u, 0u);
    mem.write8(upp + 17u, 1u); mem.write32(upp + 20u, tv);

    call("SetControlAction", {ctl, upp});
    EXPECT_EQ(call("GetControlAction", {ctl}), upp);

    // Click inDownButton (local x=18, y=144 -> global x=58, y=184), then release
    tb.postMouseMove(58, 184, true);
    uint32_t localPt = (144u << 16) | 18u;
    call("TrackControl", {ctl, localPt, 0xFFFFFFFFu /*use control's actionProc*/});
    EXPECT_EQ(mem.read32(outSlot), 21u); // inDownButton

    // SoundDispatch: SysBeepState & DefaultOutputVolume round-trip
    uint32_t sOut = mem.newPtr(8u, true);
    EXPECT_EQ(static_cast<int16_t>(call("SndSetSysBeepState", {0u}) & 0xFFFFu), 0);
    call("SndGetSysBeepState", {sOut});
    EXPECT_EQ(mem.read16(sOut), 0u);
    EXPECT_EQ(static_cast<int16_t>(call("SndSetSysBeepState", {1u}) & 0xFFFFu), 0);
    call("SndGetSysBeepState", {sOut});
    EXPECT_EQ(mem.read16(sOut), 1u);

    EXPECT_EQ(static_cast<int16_t>(call("SetDefaultOutputVolume", {0x008000C0u}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("GetDefaultOutputVolume", {sOut}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(sOut), 0x008000C0u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCStripAddressAndTranslate24To32CFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    EXPECT_EQ(call("StripAddress", {0xC0123456u}), 0x00123456u);
    EXPECT_EQ(call("StripAddress", {0x8000ABCDu}), 0x0000ABCDu);
    EXPECT_EQ(call("Translate24To32", {0xFF056789u}), 0x00056789u);
    EXPECT_EQ(call("Translate24To32", {0x00102030u}), 0x00102030u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, Maze3DPPCDemoRaycasterTexturesMinimapAndAutoPilot) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("maze3d-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "3D Maze Explorer (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(4);
    uint64_t hStart = hashView();
    // Auto-pilot is ON by default; stepping advances/turns the camera
    tickN(12);
    uint64_t hAuto = hashView();
    EXPECT_NE(hAuto, hStart);

    // Switch to Map 2 (Tech Base) and Map 3 (Vault)
    tb.postKeyDown('2', 0x13, 0); tickN(3);
    uint64_t hTech = hashView();
    EXPECT_NE(hTech, hAuto);

    tb.postKeyDown('3', 0x14, 0); tickN(3);
    uint64_t hVault = hashView();
    EXPECT_NE(hVault, hTech);

    // Toggle minimap off ('m')
    tb.postKeyDown('m', 0x2E, 0); tickN(2);
    uint64_t hNoMap = hashView();
    EXPECT_NE(hNoMap, hVault);

    // Toggle auto-pilot off ('a') and test manual rotation & forward step
    tb.postKeyDown('a', 0x00, 0); tickN(2);
    uint64_t hManual0 = hashView();
    tb.postKeyDown('l', 0x25, 0); tickN(2);
    tb.postKeyDown('w', 0x0D, 0); tickN(2);
    EXPECT_NE(hashView(), hManual0);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCNonRectRegionSetAlgebraAndTransformsCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto ptArg = [](int16_t v, int16_t h) -> uint32_t {
        return (static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16) |
               static_cast<uint32_t>(static_cast<uint16_t>(h));
    };

    call("InitGraf", {tb.qdGlobalsAddr() + 202u});
    call("InitWindows", {});
    uint32_t rP = mem.newPtr(16u, true), srcR = mem.newPtr(8u, true), dstR = mem.newPtr(8u, true);
    uint32_t tP = mem.newPtr(16u, true);
    mem.writeRect(rP, {0, 0, 200, 200});
    mem.writePString(tP, "Rgn");
    uint32_t win = call("NewCWindow", {0u, rP, tP, 1u, 0u, 0xFFFFFFFFu, 0u, 0u});
    call("SetPort", {win});

    uint32_t rgnA = call("NewRgn", {});
    uint32_t rgnB = call("NewRgn", {});
    uint32_t rgnC = call("NewRgn", {});
    uint32_t rgnD = call("NewRgn", {});
    ASSERT_NE(rgnA, 0u);

    // Build L-shaped non-rectangular region: (0,0)-(60,60) U (0,60)-(20,100) via OpenRgn/CloseRgn
    // (Using adjacent non-overlapping rects because QuickDraw OpenRgn uses XOR inversion edges.)
    call("OpenRgn", {});
    mem.writeRect(rP, {0, 0, 60, 60});
    call("FrameRect", {rP});
    mem.writeRect(rP, {0, 60, 20, 100});
    call("FrameRect", {rP});
    call("CloseRgn", {rgnA});

    EXPECT_FALSE(call("EmptyRgn", {rgnA}) & 0xFFu);
    EXPECT_TRUE(call("PtInRgn", {ptArg(10, 85), rgnA}) & 0xFFu);
    EXPECT_FALSE(call("PtInRgn", {ptArg(40, 85), rgnA}) & 0xFFu);
    EXPECT_TRUE(call("PtInRgn", {ptArg(40, 30), rgnA}) & 0xFFu);

    // Build inner hole (20,20)-(40,40) and subtract to create a donut/notched L-shape
    call("SetRectRgn", {rgnB, 20u, 20u, 40u, 40u});
    call("DiffRgn", {rgnA, rgnB, rgnC});
    EXPECT_FALSE(call("PtInRgn", {ptArg(30, 30), rgnC}) & 0xFFu);
    EXPECT_TRUE(call("PtInRgn", {ptArg(10, 30), rgnC}) & 0xFFu);

    // Union back with hole == original rgnA
    call("UnionRgn", {rgnC, rgnB, rgnD});
    EXPECT_TRUE(call("EqualRgn", {rgnA, rgnD}) & 0xFFu);

    // SectRgn(rgnA, rgnB) == rgnB; XorRgn(rgnA, rgnB) == rgnC
    call("SectRgn", {rgnA, rgnB, rgnD});
    EXPECT_TRUE(call("EqualRgn", {rgnB, rgnD}) & 0xFFu);
    call("XorRgn", {rgnA, rgnB, rgnD});
    EXPECT_TRUE(call("EqualRgn", {rgnC, rgnD}) & 0xFFu);

    // RectInRgn hits inside arm, misses empty lower-right corner
    mem.writeRect(rP, {5, 70, 15, 90});
    EXPECT_TRUE(call("RectInRgn", {rP, rgnC}) & 0xFFu);
    mem.writeRect(rP, {40, 70, 55, 90});
    EXPECT_FALSE(call("RectInRgn", {rP, rgnC}) & 0xFFu);

    // OffsetRgn shifts rgnB by (+10, +20)
    call("OffsetRgn", {rgnB, 10u, 20u});
    EXPECT_TRUE(call("PtInRgn", {ptArg(50, 40), rgnB}) & 0xFFu);
    EXPECT_FALSE(call("PtInRgn", {ptArg(25, 25), rgnB}) & 0xFFu);

    // InsetRgn shrinks rgnB from (40,30)-(60,50) to (44,34)-(56,46)
    call("InsetRgn", {rgnB, 4u, 4u});
    EXPECT_TRUE(call("PtInRgn", {ptArg(50, 40), rgnB}) & 0xFFu);
    EXPECT_FALSE(call("PtInRgn", {ptArg(41, 31), rgnB}) & 0xFFu);

    // MapRgn doubles (0,0)-(50,50) -> (0,0)-(100,100)
    call("SetRectRgn", {rgnB, 0u, 0u, 20u, 30u});
    mem.writeRect(srcR, {0, 0, 50, 50});
    mem.writeRect(dstR, {0, 0, 100, 100});
    call("MapRgn", {rgnB, srcR, dstR});
    EXPECT_TRUE(call("PtInRgn", {ptArg(50, 30), rgnB}) & 0xFFu);
    EXPECT_FALSE(call("PtInRgn", {ptArg(70, 30), rgnB}) & 0xFFu);

    call("DisposeRgn", {rgnA});
    call("DisposeRgn", {rgnB});
    call("DisposeRgn", {rgnC});
    call("DisposeRgn", {rgnD});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMapPtScalePtSeedFillCalcMaskCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t ptP = mem.newPtr(8u, true), rP = mem.newPtr(8u, true);
    uint32_t srcR = mem.newPtr(8u, true), dstR = mem.newPtr(8u, true);
    mem.writeRect(srcR, {10, 20, 110, 220}); // h=100, w=200
    mem.writeRect(dstR, {0, 0, 200, 100});   // h=200, w=100 (scaleY=2, scaleX=0.5)

    // MapPt
    mem.writePoint(ptP, {35, 120});
    call("MapPt", {ptP, srcR, dstR});
    MacPoint mp = mem.readPoint(ptP);
    EXPECT_EQ(mp.v, 50);
    EXPECT_EQ(mp.h, 50);

    // MapRect
    mem.writeRect(rP, {20, 40, 60, 120});
    call("MapRect", {rP, srcR, dstR});
    MacRect mr = mem.readRect(rP);
    EXPECT_EQ(mr.top, 20);
    EXPECT_EQ(mr.left, 10);
    EXPECT_EQ(mr.bottom, 100);
    EXPECT_EQ(mr.right, 50);

    // ScalePt (scales vector magnitude ignoring src/dst origin)
    mem.writePoint(ptP, {20, 80});
    call("ScalePt", {ptP, srcR, dstR});
    MacPoint sp = mem.readPoint(ptP);
    EXPECT_EQ(sp.v, 40);
    EXPECT_EQ(sp.h, 40);

    // MapPoly (10B header + 3 points = 22B)
    uint32_t polyH = mem.newHandle(22u, true);
    uint32_t pp = mem.derefHandle(polyH);
    mem.write16(pp, 22u);
    mem.writeRect(pp + 2u, {10, 20, 60, 120});
    mem.writePoint(pp + 10u, {10, 20});
    mem.writePoint(pp + 14u, {60, 120});
    mem.writePoint(pp + 18u, {10, 120});
    call("MapPoly", {polyH, srcR, dstR});
    MacRect pb = mem.readRect(pp + 2u);
    EXPECT_EQ(pb.top, 0);
    EXPECT_EQ(pb.left, 0);
    EXPECT_EQ(pb.bottom, 100);
    EXPECT_EQ(pb.right, 50);
    EXPECT_EQ(mem.readPoint(pp + 14u).v, 100);
    EXPECT_EQ(mem.readPoint(pp + 14u).h, 50);

    // SeedFill & CalcMask on 16x8 1-bit bitmap (rowBytes=2, words=1, height=8)
    uint32_t srcB = mem.newPtr(16u, true), dstB = mem.newPtr(16u, true);
    // Draw a closed box at rows 1..6, cols 2..13
    mem.write16(srcB + 1u * 2u, 0x3FFCu);
    for (int y = 2; y <= 5; ++y) mem.write16(srcB + y * 2u, 0x2004u);
    mem.write16(srcB + 6u * 2u, 0x3FFCu);

    call("SeedFill", {srcB, dstB, 2u, 2u, 8u, 1u, 7u, 3u});
    EXPECT_EQ(mem.read16(dstB + 3u * 2u), 0x1FF8u); // cols 3..12 filled inside box
    EXPECT_EQ(mem.read16(dstB + 0u * 2u), 0x0000u); // outside stays clear

    call("CalcMask", {srcB, dstB, 2u, 2u, 8u, 1u});
    EXPECT_EQ(mem.read16(dstB + 3u * 2u), 0x3FFCu); // lasso mask covers border + interior
    EXPECT_EQ(mem.read16(dstB + 0u * 2u), 0x0000u); // outside stays clear
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMultiFileResourceChainAndDetachCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t pBase = mem.newPtr(32u, true), pOver = mem.newPtr(32u, true), pName = mem.newPtr(32u, true);
    uint32_t outType = mem.newPtr(8u, true);
    mem.writePString(pBase, "BaseChain.rsrc");
    mem.writePString(pOver, "OverChain.rsrc");
    mem.writePString(pName, "Item");
    int16_t vRef = tb.vfs().curVolRefNum();
    constexpr uint32_t kTypeA = 0x54595041u; // 'TYPA'
    constexpr uint32_t kTypeB = 0x54595042u; // 'TYPB'

    call("CreateResFile", {pBase});
    int16_t baseRef = s16(call("HOpenResFile", {static_cast<uint32_t>(vRef), 0u, pBase, 3u}));
    ASSERT_GT(baseRef, 1);
    uint32_t hB1 = mem.newHandle(4u, true);
    mem.write32(mem.derefHandle(hB1), 0x42313131u);
    call("AddResource", {hB1, kTypeA, 128u, pName});
    EXPECT_EQ(s16(call("ResError", {})), 0);

    call("CreateResFile", {pOver});
    int16_t overRef = s16(call("HOpenResFile", {static_cast<uint32_t>(vRef), 0u, pOver, 3u}));
    ASSERT_GT(overRef, 1);
    uint32_t hO1 = mem.newHandle(4u, true), hO2 = mem.newHandle(4u, true);
    mem.write32(mem.derefHandle(hO1), 0x4F313131u);
    mem.write32(mem.derefHandle(hO2), 0x4F323232u);
    call("AddResource", {hO1, kTypeB, 128u, pName});
    call("AddResource", {hO2, kTypeB, 129u, pName});

    // Top resource file has 1 type ('TYPB') with 2 resources; full chain has both 'TYPA' and 'TYPB'
    EXPECT_EQ(s16(call("Count1Types", {})), 1);
    call("Get1IndType", {outType, 1u});
    EXPECT_EQ(mem.read32(outType), kTypeB);
    EXPECT_GE(s16(call("CountTypes", {})), 2);
    bool foundA = false, foundB = false;
    int16_t totalTypes = s16(call("CountTypes", {}));
    for (int16_t i = 1; i <= totalTypes; ++i) {
        call("GetIndType", {outType, static_cast<uint32_t>(i)});
        uint32_t t = mem.read32(outType);
        if (t == kTypeA) foundA = true;
        if (t == kTypeB) foundB = true;
    }
    EXPECT_TRUE(foundA);
    EXPECT_TRUE(foundB);
    EXPECT_EQ(s16(call("Count1Resources", {kTypeB})), 2);
    uint32_t indH = call("Get1IndResource", {kTypeB, 2u});
    ASSERT_NE(indH, 0u);
    EXPECT_EQ(s16(call("HomeResFile", {indH})), overRef);

    int16_t uid = s16(call("Unique1ID", {kTypeB}));
    EXPECT_NE(uid, 128);
    EXPECT_NE(uid, 129);

    // DetachResource removes handle from resource map; detaching again sets resNotFound (-192)
    call("DetachResource", {indH});
    EXPECT_EQ(s16(call("ResError", {})), 0);
    call("DetachResource", {indH});
    EXPECT_EQ(s16(call("ResError", {})), MacVFS::resNotFound);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, BreakoutPPCDemoLevelsPhysicsBrickBreakSparksAndAI) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("breakout-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Brick Breaker Arcade (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(3);
    uint64_t hStart = hashView();
    // Auto-Demo AI is ON; advancing frames moves ball, breaks rainbow bricks & emits sparks
    tickN(20);
    uint64_t hPlay = hashView();
    EXPECT_NE(hPlay, hStart);

    // Pause (' ') freezes animation
    tb.postKeyDown(' ', 0x31, 0); tickN(2);
    uint64_t hPaused0 = hashView();
    tickN(6);
    EXPECT_EQ(hashView(), hPaused0);
    tb.postKeyDown(' ', 0x31, 0); tickN(2);

    // Switch levels: 2 (Fortress), 3 (Diamond)
    tb.postKeyDown('2', 0x13, 0); tickN(4);
    uint64_t hFort = hashView();
    EXPECT_NE(hFort, hPlay);

    tb.postKeyDown('3', 0x14, 0); tickN(4);
    uint64_t hDiam = hashView();
    EXPECT_NE(hDiam, hFort);

    // Toggle Auto-Demo off ('a'), move paddle right ('l') and reset ('r')
    tb.postKeyDown('a', 0x00, 0); tickN(2);
    uint64_t hMan0 = hashView();
    tb.postKeyDown('l', 0x25, 0); tickN(2);
    tb.postKeyDown('l', 0x25, 0); tickN(2);
    EXPECT_NE(hashView(), hMan0);
    tb.postKeyDown('r', 0x0F, 0); tickN(2);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCFontMetricsMeasureTextRealFontAndFractEnableCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t nameP = mem.newPtr(64u, true), outId = mem.newPtr(8u, true);
    mem.writePString(nameP, "Geneva");
    call("GetFNum", {nameP, outId});
    EXPECT_EQ(mem.read16(outId), 3u);
    mem.writePString(nameP, "Times");
    call("GetFNum", {nameP, outId});
    EXPECT_EQ(mem.read16(outId), 20u);

    call("GetFontName", {21u, nameP});
    EXPECT_EQ(mem.readPString(nameP), "Helvetica");
    call("GetFontName", {4u, nameP});
    EXPECT_EQ(mem.readPString(nameP), "Monaco");

    EXPECT_TRUE(call("RealFont", {0u, 12u}) & 0xFFu);
    EXPECT_FALSE(call("RealFont", {0u, 13u}) & 0xFFu);
    EXPECT_TRUE(call("RealFont", {20u, 13u}) & 0xFFu); // scalable TrueType

    call("SetFractEnable", {1u});
    EXPECT_EQ(mem.read8(0x0BF4u), 1u);
    call("SetFractEnable", {0u});
    EXPECT_EQ(mem.read8(0x0BF4u), 0u);

    // MeasureText fills count+1 cumulative positions
    uint32_t txtP = mem.newPtr(16u, true), locsP = mem.newPtr(32u, true);
    mem.writeBytes(txtP, reinterpret_cast<const uint8_t*>("Hi!"), 3u);
    call("MeasureText", {3u, txtP, locsP});
    EXPECT_EQ(mem.read16(locsP + 0u), 0u);
    EXPECT_GT(mem.read16(locsP + 2u), 0u);
    EXPECT_GT(mem.read16(locsP + 4u), mem.read16(locsP + 2u));
    EXPECT_GT(mem.read16(locsP + 6u), mem.read16(locsP + 4u));

    // FontMetrics fills Fixed 16.16 fields + 256-entry wTabHandle
    uint32_t mP = mem.newPtr(24u, true);
    call("FontMetrics", {mP});
    EXPECT_GT(mem.read32(mP + 0u), 0u);  // ascent
    EXPECT_GT(mem.read32(mP + 12u), 0u); // widMax
    uint32_t wTabH = mem.read32(mP + 16u);
    ASSERT_NE(wTabH, 0u);
    EXPECT_GT(mem.read32(mem.derefHandle(wTabH) + static_cast<uint32_t>('W') * 4u), 0u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCOSQueueBitOpsAndDelayCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    // OS Queue Enqueue / Dequeue (qErr = -1 when missing)
    uint32_t qHdr = mem.newPtr(12u, true), e1 = mem.newPtr(16u, true), e2 = mem.newPtr(16u, true), e3 = mem.newPtr(16u, true);
    call("Enqueue", {e1, qHdr});
    call("Enqueue", {e2, qHdr});
    EXPECT_EQ(mem.read32(qHdr + 2u), e1);
    EXPECT_EQ(mem.read32(qHdr + 6u), e2);
    EXPECT_EQ(mem.read32(e1 + 0u), e2);
    EXPECT_EQ(s16(call("Dequeue", {e3, qHdr})), -1); // qErr
    EXPECT_EQ(s16(call("Dequeue", {e1, qHdr})), 0);
    EXPECT_EQ(mem.read32(qHdr + 2u), e2);
    EXPECT_EQ(s16(call("Dequeue", {e2, qHdr})), 0);
    EXPECT_EQ(mem.read32(qHdr + 2u), 0u);
    EXPECT_EQ(mem.read32(qHdr + 6u), 0u);

    // Big-endian BitTst / BitSet / BitClr + BitAnd/Or/Xor/Not/Shift
    uint32_t buf = mem.newPtr(4u, true);
    mem.write32(buf, 0u);
    call("BitSet", {buf, 0u});  // MSB of byte 0 -> 0x80
    call("BitSet", {buf, 15u}); // LSB of byte 1 -> 0x01
    EXPECT_EQ(mem.read8(buf + 0u), 0x80u);
    EXPECT_EQ(mem.read8(buf + 1u), 0x01u);
    EXPECT_TRUE(call("BitTst", {buf, 0u}) & 0xFFu);
    EXPECT_TRUE(call("BitTst", {buf, 15u}) & 0xFFu);
    EXPECT_FALSE(call("BitTst", {buf, 1u}) & 0xFFu);
    call("BitClr", {buf, 0u});
    EXPECT_FALSE(call("BitTst", {buf, 0u}) & 0xFFu);

    EXPECT_EQ(call("BitAnd",   {0xF0F0u, 0x0FF0u}), 0x00F0u);
    EXPECT_EQ(call("BitOr",    {0xF000u, 0x000Fu}), 0xF00Fu);
    EXPECT_EQ(call("BitXor",   {0xAAAAu, 0xFFFFu}), 0x5555u);
    EXPECT_EQ(call("BitNot",   {0x12345678u}), 0xEDCBA987u);
    EXPECT_EQ(call("BitShift", {0x00000003u, 4u}), 0x00000030u);
    EXPECT_EQ(call("BitShift", {0x00000030u, static_cast<uint32_t>(-4)}), 0x00000003u);

    // Delay advances Ticks by requested amount
    uint32_t finalTicks = mem.newPtr(8u, true);
    uint32_t t0 = call("TickCount", {});
    call("Delay", {7u, finalTicks});
    EXPECT_EQ(mem.read32(finalTicks), t0 + 7u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCComponentManagerBuiltinsStorageAndRegisterCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t baseCount = call("CountComponents", {0u});
    EXPECT_GE(baseCount, 8u);
    uint32_t seed0 = call("GetComponentListModSeed", {});

    // Open built-in 'imco'/'raw ' component and check version/info/storage
    uint32_t inst = call("OpenDefaultComponent", {fourCC("imco"), fourCC("raw ")});
    ASSERT_NE(inst, 0u);
    EXPECT_EQ(call("GetComponentVersion", {inst}), 0x00020000u);
    call("SetComponentInstanceStorage", {inst, 0xCAFEBABEu});
    EXPECT_EQ(call("GetComponentInstanceStorage", {inst}), 0xCAFEBABEu);
    uint32_t cdP = mem.newPtr(24u, true), nameH = mem.newHandle(4u, true), infoH = mem.newHandle(4u, true);
    EXPECT_EQ(s16(call("GetComponentInfo", {inst, cdP, nameH, infoH})), 0);
    EXPECT_EQ(mem.read32(cdP + 0u), fourCC("imco"));
    EXPECT_EQ(mem.read32(cdP + 4u), fourCC("raw "));
    EXPECT_EQ(s16(call("CloseComponent", {inst})), 0);
    EXPECT_EQ(s16(call("CloseComponent", {inst})), -3000);

    // Register custom component, verify FindNextComponent + mod seed + UnregisterComponent
    mem.write32(cdP + 0u, fourCC("test"));
    mem.write32(cdP + 4u, fourCC("s24 "));
    mem.write32(cdP + 8u, fourCC("cmac"));
    mem.write32(cdP + 12u, 0u);
    mem.write32(cdP + 16u, 0u);
    mem.setHandleSize(nameH, 16u);
    mem.writePString(mem.derefHandle(nameH), "S24Test");
    uint32_t cid = call("RegisterComponent", {cdP, 0u, 0u, nameH, 0u, 0u});
    ASSERT_NE(cid, 0u);
    EXPECT_EQ(call("CountComponents", {0u}), baseCount + 1u);
    EXPECT_GT(call("GetComponentListModSeed", {}), seed0);
    EXPECT_EQ(call("FindNextComponent", {0u, cdP}), cid);
    uint32_t cInst = call("OpenComponent", {cid});
    ASSERT_NE(cInst, 0u);
    EXPECT_EQ(s16(call("UnregisterComponent", {cid})), 0);
    EXPECT_EQ(call("CountComponents", {0u}), baseCount);
    EXPECT_EQ(s16(call("CloseComponent", {cInst})), -3000); // auto-closed on unregister
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, BlocksPPCDemoStackingRotationGhostHoldAndLineClearAI) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("blocks-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Falling Blocks Arcade (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(2);
    uint64_t h0 = hashView();
    // Hold piece ('c') updates HOLD box and swaps active piece
    tb.postKeyDown('c', 0x08, 0); tickN(2);
    uint64_t hHold = hashView();
    EXPECT_NE(hHold, h0);

    // Smart Auto-Play AI is ON; advancing stacks pieces and changes playfield + score
    tickN(35);
    uint64_t hAI = hashView();
    EXPECT_NE(hAI, hHold);

    // Even if host resets QuickDraw origin to (0,0) between frames, render_and_hud restores window origin!
    qd.setOrigin(0, 0);
    tickN(2);
    EXPECT_EQ(qd.state().origin.h, 24);
    EXPECT_EQ(qd.state().origin.v, 34);

    // Turn AI off ('a') and test manual move, rotate & hard drop
    tb.postKeyDown('a', 0x00, 0); tickN(2);
    uint64_t hMan0 = hashView();
    tb.postKeyDown('w', 0x0D, 0); tickN(2);
    tb.postKeyDown('l', 0x25, 0); tickN(2);
    EXPECT_NE(hashView(), hMan0);
    tb.postKeyDown(' ', 0x31, 0); tickN(2);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, BlocksPPCPauseResetAndScoreProgression) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("blocks", err)) << err;

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(40);
    uint64_t hProg = hashView();
    // Pause ('p') freezes frames
    tb.postKeyDown('p', 0x23, 0); tickN(2);
    uint64_t hP0 = hashView();
    tickN(8);
    EXPECT_EQ(hashView(), hP0);

    // Reset ('r') unpauses & clears board/score back to fresh state
    tb.postKeyDown('r', 0x0F, 0); tickN(2);
    EXPECT_NE(hashView(), hProg);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCRandomParkMillerLCGAndStringHandleUtilsCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    // InitGraf syncs qd.randSeed and lm::RndSeed; 64-bit Park-Miller LCG is deterministic
    uint32_t qdG = mem.newPtr(256u, true);
    call("InitGraf", {qdG + 202u});
    call("LMSetRndSeed", {1u});
    EXPECT_EQ(call("LMGetRndSeed", {}), 1u);
    EXPECT_EQ(s16(call("Random", {})), static_cast<int16_t>(16807));
    uint32_t s2 = static_cast<uint32_t>((16807ULL * 16807ULL) % 2147483647ULL);
    EXPECT_EQ(s16(call("Random", {})), static_cast<int16_t>(s2 & 0xFFFFu));
    EXPECT_EQ(mem.read32(qdG + 76u), s2);
    EXPECT_EQ(mem.read32(lm::RndSeed), s2);

    // String utilities: RelString, EqualString, UpperString, NumToString, StringToNum
    uint32_t pA = mem.newPtr(64u, true), pB = mem.newPtr(64u, true), pNum = mem.newPtr(8u, true);
    mem.writePString(pA, "Hello");
    mem.writePString(pB, "hello");
    EXPECT_EQ(s16(call("RelString", {pA, pB, 0u})), 0);
    EXPECT_LT(s16(call("RelString", {pA, pB, 1u})), 0);
    EXPECT_TRUE(call("EqualString", {pA, pB, 0u}) & 0xFFu);
    EXPECT_FALSE(call("EqualString", {pA, pB, 1u}) & 0xFFu);
    call("UpperString", {pB});
    EXPECT_EQ(mem.readPString(pB), "HELLO");

    call("NumToString", {static_cast<uint32_t>(-2147483648LL), pA});
    EXPECT_EQ(mem.readPString(pA), "-2147483648");
    call("StringToNum", {pA, pNum});
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pNum)), INT32_MIN);
    call("NumToString", {2147483647u, pA});
    call("StringToNum", {pA, pNum});
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pNum)), INT32_MAX);

    // Handle utilities: PtrToHand, PtrToXHand, HandToHand, HandAndHand, PtrAndHand
    uint32_t src = mem.newPtr(16u, true), hOut = mem.newPtr(8u, true);
    mem.writeBytes(src, reinterpret_cast<const uint8_t*>("AB"), 2u);
    ASSERT_EQ(s16(call("PtrToHand", {src, hOut, 2u})), 0);
    uint32_t h1 = mem.read32(hOut);
    mem.writeBytes(src, reinterpret_cast<const uint8_t*>("CD"), 2u);
    EXPECT_EQ(s16(call("PtrAndHand", {src, h1, 2u})), 0);
    EXPECT_EQ(mem.getHandleSize(h1), 4u);
    EXPECT_EQ(mem.read8(mem.derefHandle(h1) + 2u), 'C');
    mem.write32(hOut, h1);
    EXPECT_EQ(s16(call("HandToHand", {hOut})), 0);
    uint32_t h2 = mem.read32(hOut);
    EXPECT_NE(h2, h1);
    EXPECT_EQ(s16(call("HandAndHand", {h2, h1})), 0);
    EXPECT_EQ(mem.getHandleSize(h1), 8u);
    EXPECT_EQ(s16(call("PtrToXHand", {src, h2, 2u})), 0);
    EXPECT_EQ(mem.getHandleSize(h2), 2u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCWorkingDirectoryFileLockAndPBHGetVInfoCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    // OpenWD / GetWDInfo / CloseWD round-trip
    int16_t vRef = tb.vfs().curVolRefNum();
    uint32_t wdOut = mem.newPtr(8u, true), vOut = mem.newPtr(8u, true);
    uint32_t dOut = mem.newPtr(8u, true), pOut = mem.newPtr(8u, true);
    ASSERT_EQ(s16(call("OpenWD", {static_cast<uint32_t>(vRef), static_cast<uint32_t>(MacVFS::SYS_DIR_ID), fourCC("MACS"), wdOut})), 0);
    int16_t wd = static_cast<int16_t>(mem.read16(wdOut));
    ASSERT_EQ(s16(call("GetWDInfo", {static_cast<uint32_t>(wd), vOut, dOut, pOut})), 0);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(vOut)), MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(dOut)), MacVFS::SYS_DIR_ID);
    EXPECT_EQ(mem.read32(pOut), fourCC("MACS"));
    EXPECT_EQ(s16(call("CloseWD", {static_cast<uint32_t>(wd)})), 0);
    EXPECT_EQ(s16(call("GetWDInfo", {static_cast<uint32_t>(wd), vOut, dOut, pOut})), MacVFS::nsvErr);

    // FSpCreate + FSpSetFLock blocks FSpDelete with fLckdErr (-45); FSpRstFLock allows delete
    uint32_t spec = mem.newPtr(80u, true);
    mem.write16(spec + 0u, static_cast<uint16_t>(vRef));
    mem.write32(spec + 2u, static_cast<uint32_t>(MacVFS::ROOT_DIR_ID));
    mem.writePString(spec + 6u, "LockMe.txt");
    ASSERT_EQ(s16(call("FSpCreate", {spec, fourCC("ttxt"), fourCC("TEXT"), 0u})), 0);
    ASSERT_EQ(s16(call("FSpSetFLock", {spec})), 0);
    EXPECT_EQ(s16(call("FSpDelete", {spec})), MacVFS::fLckdErr);
    ASSERT_EQ(s16(call("FSpRstFLock", {spec})), 0);
    EXPECT_EQ(s16(call("FSpDelete", {spec})), 0);

    // PBHGetVInfoSync populates volume name, vRef, block count, block size, free blocks
    uint32_t pb = mem.newPtr(128u, true), nameBuf = mem.newPtr(64u, true);
    mem.write32(pb + 18u, nameBuf);
    EXPECT_EQ(s16(call("PBHGetVInfoSync", {pb})), 0);
    EXPECT_GT(mem.readPString(nameBuf).size(), 0u);
    EXPECT_GT(mem.read16(pb + 40u), 0u);
    EXPECT_GT(mem.read32(pb + 42u), 0u);
    EXPECT_GT(mem.read16(pb + 54u), 0u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, AsteroidsPPCDemoVectorShipLasersSplittingAndAutoPilot) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("asteroids-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Space Rocks Vector Arcade (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(3);
    uint64_t h0 = hashView();
    // Auto-Pilot AI aims (fsqrt), rotates, thrusts, fires bolts, splits asteroids
    tickN(40);
    uint64_t hPlay = hashView();
    EXPECT_NE(hPlay, h0);

    // Host origin reset recovery check
    qd.setOrigin(0, 0);
    tickN(2);
    EXPECT_EQ(qd.state().origin.h, 24);
    EXPECT_EQ(qd.state().origin.v, 34);

    // Pause ('p') freezes view
    tb.postKeyDown('p', 0x23, 0); tickN(2);
    uint64_t hP0 = hashView();
    tickN(6);
    EXPECT_EQ(hashView(), hP0);
    tb.postKeyDown('p', 0x23, 0); tickN(2);

    // Disable Auto-Pilot ('a'), rotate/thrust/fire/hyperspace manually, then reset ('r')
    tb.postKeyDown('a', 0x00, 0); tickN(2);
    uint64_t hM0 = hashView();
    tb.postKeyDown('l', 0x25, 0); tickN(2);
    tb.postKeyDown('w', 0x0D, 0); tickN(2);
    tb.postKeyDown(' ', 0x31, 0); tickN(2);
    tb.postKeyDown('h', 0x04, 0); tickN(2);
    EXPECT_NE(hashView(), hM0);
    tb.postKeyDown('r', 0x0F, 0); tickN(2);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCColorQDArithmeticModesAnd24BitRGBFix) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 24); // non-indexed 24-bit RGB mode (dst.pixelSize == 1)!
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t qdG = mem.newPtr(256u, true);
    call("InitGraf", {qdG + 202u});
    call("InitWindows", {});
    uint32_t rP = mem.newPtr(16u, true), tP = mem.newPtr(16u, true);
    uint32_t rgbP = mem.newPtr(8u, true), outRgb = mem.newPtr(8u, true);
    mem.writeRect(rP, {0, 0, 120, 120});
    mem.writePString(tP, "Arith");
    uint32_t win = call("NewCWindow", {0u, rP, tP, 1u, 0u, 0xFFFFFFFFu, 0u, 0u});
    call("SetPort", {win});

    // OpColor / HiliteColor / SetCPixel / GetCPixel round-trip
    mem.write16(rgbP + 0u, 0x8000u);
    mem.write16(rgbP + 2u, 0x8000u);
    mem.write16(rgbP + 4u, 0x8000u);
    call("OpColor", {rgbP});
    call("HiliteColor", {rgbP});
    call("SetCPixel", {10u, 10u, rgbP});
    call("GetCPixel", {10u, 10u, outRgb});
    EXPECT_NEAR(mem.read16(outRgb + 0u), 0x8000u, 0x0200u);

    // Build 32-bit GWorld filled with red (0x00FF0000) & fill screen (20,20)-(40,40) with blue (0,0,255)
    uint32_t gwOut = mem.newPtr(8u, true), bnds = mem.newPtr(8u, true);
    mem.writeRect(bnds, {0, 0, 20, 20});
    ASSERT_EQ(static_cast<int16_t>(call("NewGWorld", {gwOut, 32u, bnds, 0u, 0u, 0u}) & 0xFFFFu), 0);
    uint32_t gw = mem.read32(gwOut);
    uint32_t pm = call("GetGWorldPixMap", {gw});
    uint32_t base = call("GetPixBaseAddr", {pm}), rb = call("GetPixRowBytes", {pm});
    for (uint32_t y = 0; y < 20u; ++y)
        for (uint32_t x = 0; x < 20u; ++x)
            mem.write32(base + y * rb + x * 4u, 0x00FF0000u);

    // Background RGB (0, 0, 255) at (25, 25)
    qd.setPixelRGBGlobal(25, 25, {0, 0, 255});
    // CopyBits with blend (32) and OpColor 50% -> ~(128, 0, 128) on 24-bit RGB display!
    uint32_t dstR = mem.newPtr(8u, true);
    mem.writeRect(dstR, {20, 20, 40, 40});
    call("CopyBits", {gw + 2u, win + 2u, bnds, dstR, 32u /*blend*/, 0u});
    const uint8_t* cfb = qd.colorFramebuffer();
    size_t idx = (25u * 640u + 25u) * 3u;
    EXPECT_GT(cfb[idx + 0u], 90u);
    EXPECT_LT(cfb[idx + 0u], 170u);
    EXPECT_GT(cfb[idx + 2u], 90u);
    EXPECT_LT(cfb[idx + 2u], 170u);

    // CopyBits with addPin (33), OpColor = (0xFFFF, 0xFFFF, 0xFFFF) over blue -> magenta ~(255, 0, 255)
    mem.write16(rgbP + 0u, 0xFFFFu);
    mem.write16(rgbP + 2u, 0xFFFFu);
    mem.write16(rgbP + 4u, 0xFFFFu);
    call("OpColor", {rgbP});
    qd.setPixelRGBGlobal(25, 25, {0, 0, 255});
    call("CopyBits", {gw + 2u, win + 2u, bnds, dstR, 33u /*addPin*/, 0u});
    EXPECT_GT(cfb[idx + 0u], 240u);
    EXPECT_GT(cfb[idx + 2u], 240u);

    call("DisposeGWorld", {gw});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCMemZoneHeapIntrospectionAndStackSpaceCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    EXPECT_EQ(call("ApplicationZone", {}), HEAP_BASE);
    EXPECT_EQ(call("SystemZone", {}), HEAP_BASE);
    EXPECT_EQ(call("GetZone", {}), HEAP_BASE);
    call("SetZone", {HEAP_BASE + 0x100u});
    EXPECT_EQ(call("GetZone", {}), HEAP_BASE + 0x100u);
    EXPECT_EQ(mem.read32(lm::TheZone), HEAP_BASE + 0x100u);
    call("SetZone", {HEAP_BASE});
    EXPECT_EQ(call("GetZone", {}), HEAP_BASE);

    EXPECT_GT(call("FreeMem", {}), 0u);
    EXPECT_GT(call("MaxBlock", {}), 0u);
    EXPECT_GT(call("StackSpace", {}), 0u);
    uint32_t growP = mem.newPtr(8u, true);
    mem.write32(growP, 123u);
    EXPECT_GT(call("MaxMem", {growP}), 0u);
    EXPECT_EQ(mem.read32(growP), 0u);
    EXPECT_GE(call("CompactMem", {1024u}), 0u);
    EXPECT_GE(call("PurgeMem", {1024u}), 0u);
    call("MoreMasters", {});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCEventManagerFlushStopMaskAndOSEventAvailCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // Post: keyDown(3), mouseDown(1), keyDown(3)
    call("PostEvent", {3u, 'A'});
    call("PostEvent", {1u, 0u});
    call("PostEvent", {3u, 'B'});

    // Flush keyDown (bit 3 = 0x0008), stopping at mouseDown (bit 1 = 0x0002)
    call("FlushEvents", {0x0008u, 0x0002u});

    // Next event should be mouseDown (1), then keyDown 'B' (preserved past stopMask!)
    uint32_t evtP = mem.newPtr(24u, true);
    EXPECT_TRUE(call("OSEventAvail", {0xFFFFu, evtP}) & 0xFFu);
    EXPECT_EQ(mem.read16(evtP + 0u), 1u);
    EXPECT_TRUE(call("GetOSEvent", {0xFFFFu, evtP}) & 0xFFu);
    EXPECT_EQ(mem.read16(evtP + 0u), 1u);
    EXPECT_TRUE(call("GetOSEvent", {0xFFFFu, evtP}) & 0xFFu);
    EXPECT_EQ(mem.read16(evtP + 0u), 3u);
    EXPECT_EQ(mem.read32(evtP + 2u), static_cast<uint32_t>('B'));
    EXPECT_FALSE(call("OSEventAvail", {0xFFFFu, evtP}) & 0xFFu);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, ReversiPPCDemoRulesFlippingAIUndoAndNewGame) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("reversi-ppc", err)) << err;
    ASSERT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "Classic Reversi AI (PPC)");

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(2);
    uint64_t hStart = hashView();
    // AI vs AI plays moves and flips discs cleanly across the 8x8 emerald board
    tickN(40);
    uint64_t hMid = hashView();
    EXPECT_NE(hMid, hStart);

    // Host origin reset recovery check
    qd.setOrigin(0, 0);
    tickN(2);
    EXPECT_EQ(qd.state().origin.h, 24);
    EXPECT_EQ(qd.state().origin.v, 34);

    // Switch to Human vs AI ('h'), undo ('u'), and verify board reverts
    tb.postKeyDown('h', 0x04, 0); tickN(2);
    uint64_t hBeforeUndo = hashView();
    tb.postKeyDown('u', 0x20, 0); tickN(2);
    EXPECT_NE(hashView(), hBeforeUndo);

    // New game ('n') resets board to opening 4 discs
    tb.postKeyDown('n', 0x2D, 0); tickN(2);
    EXPECT_NE(hashView(), hBeforeUndo);

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCProcessManagerGetInfoAndSameProcessCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t psnCur = mem.newPtr(8u, true), psnFront = mem.newPtr(8u, true), psnNext = mem.newPtr(8u, true);
    uint32_t sameOut = mem.newPtr(4u, true), info = mem.newPtr(64u, true), nameP = mem.newPtr(64u, true);
    ASSERT_EQ(s16(call("GetCurrentProcess", {psnCur})), 0);
    ASSERT_EQ(s16(call("GetFrontProcess", {psnFront})), 0);
    ASSERT_EQ(s16(call("SameProcess", {psnCur, psnFront, sameOut})), 0);
    EXPECT_EQ(mem.read8(sameOut), 1u);
    ASSERT_EQ(s16(call("SetFrontProcess", {psnCur})), 0);
    ASSERT_EQ(s16(call("WakeUpProcess", {psnCur})), 0);

    mem.write32(psnNext, 0u); mem.write32(psnNext + 4u, 0u);
    ASSERT_EQ(s16(call("GetNextProcess", {psnNext})), 0);
    EXPECT_EQ(mem.read32(psnNext + 4u), 1u); // Finder

    mem.write32(info + 0u, 60u);
    mem.write32(info + 4u, nameP);
    ASSERT_EQ(s16(call("GetProcessInformation", {psnCur, info})), 0);
    EXPECT_EQ(mem.read32(info + 16u), fourCC("APPL"));
    EXPECT_EQ(mem.read32(info + 24u), 0x000018C0u);
    EXPECT_GT(mem.read32(info + 48u), 0u);
    EXPECT_LE(mem.read32(info + 36u), mem.read32(info + 32u));
    EXPECT_EQ(s16(call("SameProcess", {0u, psnCur, sameOut})), -50);
    EXPECT_EQ(s16(call("SetFrontProcess", {0u})), -50);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCResourceManagerLazyLoadSetInfoAndWriteCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t pFile = mem.newPtr(32u, true), pName = mem.newPtr(32u, true), pNew = mem.newPtr(32u, true);
    mem.writePString(pFile, "LazyS27.rsrc");
    mem.writePString(pName, "Orig");
    mem.writePString(pNew, "Renamed");
    constexpr uint32_t kType = 0x4C415A59u; // 'LAZY'

    call("CreateResFile", {pFile});
    int16_t rf = s16(call("OpenRFPerm", {pFile, static_cast<uint32_t>(tb.vfs().curVolRefNum()), 3u}));
    ASSERT_GT(rf, 1);
    uint32_t h = mem.newHandle(8u, true);
    mem.write32(mem.derefHandle(h), 0x12345678u);
    mem.write32(mem.derefHandle(h) + 4u, 0x9ABCDEF0u);
    call("AddResource", {h, kType, 128u, pName});
    call("WriteResource", {h});
    call("SetResInfo", {h, 129u, pNew});
    EXPECT_EQ(s16(call("GetMaxResourceSize", {h})), 8);
    call("UpdateResFile", {static_cast<uint32_t>(rf)});
    call("CloseResFile", {static_cast<uint32_t>(rf)});

    // Reopen with SetResLoad(false): unloaded handle until LoadResource populates it
    call("SetResLoad", {0u});
    int16_t rf2 = s16(call("OpenRFPerm", {pFile, static_cast<uint32_t>(tb.vfs().curVolRefNum()), 3u}));
    ASSERT_GT(rf2, 1);
    uint32_t lazyH = call("Get1Resource", {kType, 129u});
    ASSERT_NE(lazyH, 0u);
    EXPECT_EQ(s16(call("GetMaxResourceSize", {lazyH})), 8);
    call("LoadResource", {lazyH});
    EXPECT_EQ(mem.getHandleSize(lazyH), 8u);
    EXPECT_EQ(mem.read32(mem.derefHandle(lazyH)), 0x12345678u);
    call("SetResLoad", {1u});
    call("RmveResource", {lazyH});
    EXPECT_EQ(call("GetMaxResourceSize", {mem.newHandle(4u, true)}), 0xFFFFFFFFu);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCPrintManagerPrDefaultValidateAndDocCycleCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    call("PrOpen", {});
    EXPECT_EQ(s16(call("PrError", {})), 0);
    uint32_t hPrint = mem.newHandle(120u, true);
    call("PrintDefault", {hPrint});
    uint32_t p = mem.derefHandle(hPrint);
    EXPECT_EQ(mem.read16(p + 0u), 3u);  // iPrVersion
    EXPECT_EQ(mem.read16(p + 2u), 72u); // iHRes
    EXPECT_EQ(mem.read16(p + 4u), 72u); // iVRes
    EXPECT_FALSE(call("PrValidate", {hPrint}) & 0xFFu);
    // Corrupt version triggers PrValidate repair
    mem.write16(p + 0u, 99u);
    EXPECT_TRUE(call("PrValidate", {hPrint}) & 0xFFu);
    EXPECT_EQ(mem.read16(p + 0u), 3u);

    uint32_t prPort = call("PrOpenDoc", {hPrint, 0u, 0u});
    ASSERT_NE(prPort, 0u);
    call("PrOpenPage", {prPort, 0u});
    call("PrClosePage", {prPort});
    call("PrCloseDoc", {prPort});
    call("PrClose", {});
    EXPECT_EQ(s16(call("PrError", {})), 0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, SnakePPCDemoArenasEatingSparksAIAndOriginRecovery) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ASSERT_TRUE(tb.launchDemo("snake-ppc", err)) << err;
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());

    std::vector<uint8_t> rgb(640 * 480 * 3);
    auto hashView = [&]() -> uint64_t {
        qd.renderIndexedToRGB(rgb.data());
        uint64_t h = 14695981039346656037ULL;
        for (int y = 60; y < 440; y += 2) {
            for (int x = 32; x < 608; x += 2) {
                size_t i = static_cast<size_t>(y * 640 + x) * 3;
                h = (h ^ rgb[i]) * 1099511628211ULL;
                h = (h ^ rgb[i + 1]) * 1099511628211ULL;
                h = (h ^ rgb[i + 2]) * 1099511628211ULL;
            }
        }
        return h;
    };
    auto tickN = [&](int n) {
        for (int i = 0; i < n; ++i) tb.tickFrame(5000000u);
    };

    tickN(4);
    uint64_t hStart = hashView();
    // Auto-Play AI steers the neon snake around the Cross Maze and eats apples
    tickN(40);
    uint64_t hMid = hashView();
    EXPECT_NE(hMid, hStart);

    // Host origin reset recovery check (SetPort(kWinPtr) restores (24,34))
    qd.setOrigin(0, 0);
    tickN(2);
    EXPECT_EQ(qd.state().origin.h, 24);
    EXPECT_EQ(qd.state().origin.v, 34);

    // Switch arenas ('1' Open, '2' Box) and verify visual change
    tb.postKeyDown('1', 0x12, 0); tickN(3);
    uint64_t hOpen = hashView();
    tb.postKeyDown('2', 0x13, 0); tickN(3);
    uint64_t hBox = hashView();
    EXPECT_NE(hBox, hOpen);

    // Toggle Pause (Space), turn Auto-Play off ('a') for manual move, then Reset ('r')
    tb.postKeyDown(' ', 0x31, 0); tickN(2);
    tb.postKeyDown(' ', 0x31, 0); tickN(2);
    tb.postKeyDown('a', 0x00, 0); tickN(2);
    tb.postKeyDown(0x1D, 0x7C, 0); tickN(8); // Right arrow
    tb.postKeyDown('r', 0x0F, 0); tickN(3);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());

    tb.postKeyDown('q', 0x0C, 0); tickN(2);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCSoundManagerChannelCmdsStatusAndCallBackCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    // Build guest 32-bit BE PPC SndCallBackUPP: stw r3, 4(r2); stw r4, 0(r2); blr
    uint32_t codeP = mem.newPtr(16u, true);
    uint32_t tvecP = mem.newPtr(16u, true);
    uint32_t flagP = mem.newPtr(16u, true);
    mem.write32(codeP + 0u, 0x90620004u);
    mem.write32(codeP + 4u, 0x90820000u);
    mem.write32(codeP + 8u, 0x4E800020u);
    mem.write32(tvecP + 0u, codeP);
    mem.write32(tvecP + 4u, flagP);
    uint32_t cbUPP = call("NewRoutineDescriptor", {tvecP, 0x00000FF0u, 1u});
    ASSERT_NE(cbUPP, 0u);
    EXPECT_EQ(mem.read16(cbUPP), 0xAAFEu);

    uint32_t chPtrOut = mem.newPtr(4u, true);
    uint32_t cmdP = mem.newPtr(16u, true);
    uint32_t valP = mem.newPtr(16u, true);
    uint32_t stP  = mem.newPtr(32u, true);
    ASSERT_EQ(s16(call("SndNewChannel", {chPtrOut, 5u, 0x0080u, cbUPP})), 0);
    uint32_t ch = mem.read32(chPtrOut);
    ASSERT_NE(ch, 0u);

    auto doCmd = [&](uint16_t cmd, uint16_t p1, uint32_t p2) {
        mem.write16(cmdP + 0u, cmd);
        mem.write16(cmdP + 2u, p1);
        mem.write32(cmdP + 4u, p2);
        return s16(call("SndDoCommand", {ch, cmdP, 1u}));
    };

    ASSERT_EQ(doCmd(46u, 0u, 0x00C00080u), 0); // volumeCmd
    mem.write32(valP, 0u);
    ASSERT_EQ(doCmd(47u, 0u, valP), 0);        // getVolumeCmd
    EXPECT_EQ(mem.read32(valP), 0x00C00080u);

    ASSERT_EQ(doCmd(82u, 0u, 0x00028000u), 0); // rateCmd
    mem.write32(valP, 0u);
    ASSERT_EQ(doCmd(85u, 0u, valP), 0);        // getRateCmd (85)
    EXPECT_EQ(mem.read32(valP), 0x00028000u);
    mem.write32(valP, 0u);
    ASSERT_EQ(doCmd(83u, 0u, valP), 0);        // getRateCmd alias (83)
    EXPECT_EQ(mem.read32(valP), 0x00028000u);

    ASSERT_EQ(doCmd(43u, 177u, 0u), 0);        // ampCmd
    mem.write16(valP, 0u);
    ASSERT_EQ(doCmd(45u, 0u, valP), 0);        // getAmpCmd
    EXPECT_EQ(mem.read16(valP), 177u);

    ASSERT_EQ(doCmd(11u, 0u, 0u), 0);          // pauseCmd
    ASSERT_EQ(s16(call("SndChannelStatus", {ch, 24u, stP})), 0);
    EXPECT_EQ(mem.read8(stP + 12u), 0u);       // scChannelBusy
    EXPECT_EQ(mem.read8(stP + 13u), 0u);       // scChannelDisposed
    EXPECT_EQ(mem.read8(stP + 14u), 1u);       // scChannelPaused
    EXPECT_EQ(mem.read32(stP + 16u), 0x0080u); // initMono

    ASSERT_EQ(doCmd(12u, 0u, 0u), 0);          // resumeCmd
    ASSERT_EQ(s16(call("SndChannelStatus", {ch, 24u, stP})), 0);
    EXPECT_EQ(mem.read8(stP + 14u), 0u);

    ASSERT_EQ(doCmd(13u, 0x1234u, 0x5678u), 0); // callBackCmd invokes guest PPC UPP
    EXPECT_EQ(mem.read32(flagP + 0u), cmdP);
    EXPECT_EQ(mem.read32(flagP + 4u), ch);

    ASSERT_EQ(doCmd(11u, 0u, 0u), 0);          // pause then quiet clears paused
    ASSERT_EQ(doCmd(3u, 0u, 0u), 0);           // quietCmd
    ASSERT_EQ(doCmd(4u, 0u, 0u), 0);           // flushCmd
    ASSERT_EQ(s16(call("SndChannelStatus", {ch, 24u, stP})), 0);
    EXPECT_EQ(mem.read8(stP + 14u), 0u);

    ASSERT_EQ(s16(call("SndDisposeChannel", {ch, 1u})), 0);
    ASSERT_EQ(s16(call("SndChannelStatus", {ch, 24u, stP})), 0);
    EXPECT_EQ(mem.read8(stP + 13u), 1u);       // scChannelDisposed
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCDeviceManagerUnitTableAndDCtlEntryCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t nameP = mem.newPtr(32u, true);
    uint32_t refOut = mem.newPtr(4u, true);
    mem.writePString(nameP, ".Sound");
    ASSERT_EQ(s16(call("OpenDriver", {nameP, refOut})), 0);
    uint32_t uTable = mem.read32(0x011Cu); // lm::UTableBase
    ASSERT_NE(uTable, 0u);
    EXPECT_EQ(mem.read16(0x01D2u), 64u);   // lm::UnitNtryCnt
    int16_t refNum = s16(mem.read16(refOut));
    EXPECT_EQ(refNum, -4);

    uint32_t dceH = call("GetDCtlEntry", {static_cast<uint32_t>(refNum)});
    ASSERT_NE(dceH, 0u);
    uint32_t dceP = mem.derefHandle(dceH);
    ASSERT_NE(dceP, 0u);
    EXPECT_NE(mem.read16(dceP + 4u) & 0x0020u, 0u); // dOpened set

    ASSERT_EQ(s16(call("CloseDriver", {static_cast<uint32_t>(refNum)})), 0);
    EXPECT_EQ(mem.read16(dceP + 4u) & 0x0020u, 0u); // dOpened cleared

    mem.writePString(nameP, ".NoSuchDriver");
    EXPECT_EQ(s16(call("OpenDriver", {nameP, refOut})), -43); // fnfErr
    EXPECT_EQ(s16(call("CloseDriver", {static_cast<uint32_t>(-64)})), -21);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCPack6IUGetIntlAndDateTimePStringsCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t h0 = call("IUGetIntl", {0u});
    uint32_t h1 = call("IUGetIntl", {1u});
    uint32_t h2 = call("IUGetIntl", {2u});
    uint32_t h4 = call("IUGetIntl", {4u});
    ASSERT_NE(h0, 0u);
    ASSERT_NE(h1, 0u);
    ASSERT_NE(h2, 0u);
    ASSERT_NE(h4, 0u);
    EXPECT_EQ(call("IUGetIntl", {0u}), h0); // cached
    EXPECT_EQ(call("IUGetIntl", {9u}), 0u); // unknown
    EXPECT_EQ(mem.read8(mem.derefHandle(h0) + 0u), '.');
    EXPECT_EQ(mem.read8(mem.derefHandle(h0) + 4u), '$');
    EXPECT_EQ(mem.readPString(mem.derefHandle(h1) + 0u), "Sunday");
    EXPECT_EQ(mem.readPString(mem.derefHandle(h1) + 112u), "January");

    uint32_t outP = mem.newPtr(64u, true);
    uint32_t sampleSecs = 2082844800u + 86400u * 365u * 26u; // ~1996
    call("IUDateString",  {sampleSecs, 0u, outP});
    std::string dShort = mem.readPString(outP);
    EXPECT_NE(dShort.find('/'), std::string::npos);
    call("IUDatePString", {sampleSecs, 1u, outP});
    std::string dLong = mem.readPString(outP);
    EXPECT_NE(dLong.find(','), std::string::npos);
    call("IUTimeString",  {sampleSecs, 0u, outP});
    std::string tNoSec = mem.readPString(outP);
    EXPECT_NE(tNoSec.find(':'), std::string::npos);
    call("IUTimePString", {sampleSecs, 1u, outP});
    std::string tSec = mem.readPString(outP);
    EXPECT_GT(tSec.size(), tNoSec.size());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCExitRestoresColorClutDepthResolutionAndGamma) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    PPCToolbox tb(mem, cpu, qd);

    // Snapshot clean standard Mac II system CLUT entry 0 (white) & 100
    const uint32_t stdClut0 = mem.clutRGBA()[0];
    const uint32_t stdClut100 = mem.clutRGBA()[100];

    // Launch a simple guest PPC app that switches into 8-bit indexed mode, mutates CLUT & origin
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildBouncePPCApp(dataFork, rsrc));
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ClutMutator", dataFork, rsrc, err, nullptr)) << err;
    qd.setDisplayMode(640, 480, 8);
    ASSERT_TRUE(mem.indexedColorMode());
    mem.setClutEntry(0, 0x11, 0x22, 0x33);
    mem.setClutEntry(100, 0xAA, 0x55, 0x00);
    qd.setOrigin(37, 49);
    qd.setForeColor({200, 10, 20});
    qd.setBackColor({10, 20, 30});

    tb.stopApplication();
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);
    EXPECT_EQ(mem.clutRGBA()[0], stdClut0);
    EXPECT_EQ(mem.clutRGBA()[100], stdClut100);
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
    EXPECT_EQ(qd.state().foreColor.r, 0u);
    EXPECT_EQ(qd.state().backColor.r, 255u);

    // Also verify ExitToShell restores state cleanly
    ASSERT_TRUE(tb.launchApplication("ClutMutator2", dataFork, rsrc, err, nullptr)) << err;
    qd.setDisplayMode(640, 480, 8);
    mem.setClutEntry(0, 0x44, 0x55, 0x66);
    uint32_t exitTV = 0;
    tb.registerImportStub("InterfaceLib", "ExitToShell", nullptr, &exitTV);
    cpu.callTVector(exitTV, nullptr, 0u);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);
    EXPECT_EQ(mem.clutRGBA()[0], stdClut0);
}

TEST(PPCToolboxTest, PPCDemoWindowsCenteredAt1024x684And1920x1080) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;

    qd.setDisplayMode(1024, 684, 1);
    ASSERT_TRUE(tb.launchDemo("snake-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_EQ(qd.state().origin.h, 216); // (1024 - 592) / 2
    EXPECT_EQ(qd.state().origin.v, 134); // 20 + (664 - 436) / 2
    tb.stopApplication();
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);

    qd.setDisplayMode(1920, 1080, 1);
    ASSERT_TRUE(tb.launchDemo("reversi-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_EQ(qd.state().origin.h, 664); // (1920 - 592) / 2
    EXPECT_EQ(qd.state().origin.v, 332); // 20 + (1060 - 436) / 2
    tb.stopApplication();
    EXPECT_EQ(mem.screenWidth(), 1920u);
    EXPECT_EQ(mem.screenHeight(), 1080u);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCModularDemoDispatchSmoke) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;

    EXPECT_FALSE(launchModularPPCDemo(tb, "nonexistent-ppc", err));
    EXPECT_FALSE(err.empty());

    const char* kIds[] = {"bounce-ppc", "quickdraw-ppc", "cube3d-ppc", "maze3d-ppc", "snake-ppc"};
    for (const char* id : kIds) {
        err.clear();
        ASSERT_TRUE(launchModularPPCDemo(tb, id, err)) << id << ": " << err;
        for (int i = 0; i < 3; ++i) tb.tickFrame(5000000u);
        EXPECT_TRUE(tb.isAppRunning()) << id;
        EXPECT_FALSE(tb.isAppCrashed()) << id;
        EXPECT_TRUE(tb.missingImports().empty()) << id;
        tb.stopApplication();
    }
}

TEST(PPCToolboxTest, PPCCenteredDemoPreserves640x480AndCentersSynthAt1024x684) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;

    // 640x480 keeps classic (24, 34) origin for 592x436 arcade demos
    qd.setDisplayMode(640, 480, 8);
    ASSERT_TRUE(tb.launchDemo("snake-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_EQ(qd.state().origin.h, 24);
    EXPECT_EQ(qd.state().origin.v, 34);
    tb.stopApplication();

    // 560x380 Synth window centers cleanly at 1024x684 -> (232, 162)
    qd.setDisplayMode(1024, 684, 1);
    ASSERT_TRUE(tb.launchDemo("synth-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_EQ(qd.state().origin.h, 232);
    EXPECT_EQ(qd.state().origin.v, 162);
    tb.stopApplication();
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCScriptManagerAndTextUtilsParityCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    EXPECT_EQ(call("GetScriptManagerVariable", {cm_smVersion}), 0x0755u);
    EXPECT_EQ(call("GetScriptManagerVariable", {cm_smEnabled}), 1u);
    EXPECT_EQ(s16(call("SetScriptManagerVariable", {cm_smKeyScript, 3u})), 0);
    EXPECT_EQ(call("GetScriptManagerVariable", {cm_smKeyScript}), 3u);
    EXPECT_EQ(call("GetScriptVariable", {static_cast<uint32_t>(-1), cm_smScriptEnabled}), 1u);
    EXPECT_EQ(call("GetScriptVariable", {0u, cm_smScriptSysFondSize}), (0u << 16) | 12u);
    EXPECT_EQ(call("GetScriptVariable", {0u, cm_smScriptAppFond}), 3u);
    EXPECT_EQ(s16(call("CharacterByteType", {0u, 0u, 0u})), 0);

    // CharacterType incl. MacRoman Euro letters (AE/AF/D9 upper, BF/D8 lower)
    uint32_t txtP = mem.newPtr(64u, true);
    const uint8_t sample[] = {'A', 'z', '5', ' ', 0xAE, 0xBF, 0xD9, 0xD8, '$'};
    mem.writeBytes(txtP, sample, sizeof(sample));
    EXPECT_EQ(call("CharacterType", {txtP, 0u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharUpper | cm_smCharAscii));
    EXPECT_EQ(call("CharacterType", {txtP, 1u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharLower | cm_smCharAscii));
    EXPECT_EQ(call("CharacterType", {txtP, 2u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smPunctNumber));
    EXPECT_EQ(call("CharacterType", {txtP, 3u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smPunctBlank));
    EXPECT_EQ(call("CharacterType", {txtP, 4u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharUpper | cm_smCharEuro));
    EXPECT_EQ(call("CharacterType", {txtP, 5u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharLower | cm_smCharEuro));
    EXPECT_EQ(call("CharacterType", {txtP, 6u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharUpper | cm_smCharEuro));
    EXPECT_EQ(call("CharacterType", {txtP, 7u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smCharLower | cm_smCharEuro));
    EXPECT_EQ(call("CharacterType", {txtP, 8u, 0u}) & 0xFFFFu, static_cast<uint32_t>(cm_smPunctSymbol));

    // LowercaseText / UppercaseText / StripDiacritics round-trip
    const uint8_t cafe[] = {'C', 'a', 'f', 0x8E}; // "Café" in MacRoman
    mem.writeBytes(txtP, cafe, 4u);
    call("UppercaseText", {txtP, 4u, 0u});
    EXPECT_EQ(mem.read8(txtP + 3u), 0x83u); // 'É'
    call("StripDiacritics", {txtP, 4u, 0u});
    EXPECT_EQ(mem.read8(txtP + 3u), 'E');
    call("LowercaseText", {txtP, 4u, 0u});
    EXPECT_EQ(mem.read8(txtP + 0u), 'c');
    EXPECT_EQ(mem.read8(txtP + 3u), 'e');

    // FindWordBreaks & StyledLineBreak
    const std::string sent = "Classic MacOS PowerPC rocks";
    mem.writeBytes(txtP, reinterpret_cast<const uint8_t*>(sent.data()), static_cast<uint32_t>(sent.size()));
    uint32_t offsP = mem.newPtr(16u, true);
    call("FindWordBreaks", {txtP, static_cast<uint32_t>(sent.size()), 9u, 1u, 0u, offsP, 0u});
    EXPECT_EQ(mem.read16(offsP + 0u), 8u);
    EXPECT_EQ(mem.read16(offsP + 2u), 13u);

    uint32_t widP = mem.newPtr(4u, true), outOffP = mem.newPtr(4u, true);
    mem.write32(widP, 90u << 16); // narrow width forces word break
    mem.write32(outOffP, 1u);
    uint32_t code = call("StyledLineBreak", {txtP, static_cast<uint32_t>(sent.size()), 0u, static_cast<uint32_t>(sent.size()), 0u, widP, outOffP});
    EXPECT_EQ(code & 0xFFu, static_cast<uint32_t>(cm_smBreakWord));
    EXPECT_GT(mem.read32(outOffP), 0u);
    EXPECT_LT(mem.read32(outOffP), sent.size());
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCColorQDInvertRealColorGetSubTableAndPaletteCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    uint32_t rgbP = mem.newPtr(8u, true);
    mem.write16(rgbP + 0u, 0xFFFFu); mem.write16(rgbP + 2u, 0x0000u); mem.write16(rgbP + 4u, 0xFFFFu);
    uint32_t idx = call("Color2Index", {rgbP});
    uint32_t outRgb = mem.newPtr(8u, true);
    call("Index2Color", {idx, outRgb});
    EXPECT_EQ(mem.read16(outRgb + 0u), 0xFFFFu);
    EXPECT_EQ(mem.read16(outRgb + 2u), 0x0000u);
    EXPECT_EQ(mem.read16(outRgb + 4u), 0xFFFFu);
    EXPECT_TRUE(call("RealColor", {rgbP}) & 0xFFu);

    call("InvertColor", {rgbP});
    EXPECT_EQ(mem.read16(rgbP + 0u), 0x0000u);
    EXPECT_EQ(mem.read16(rgbP + 2u), 0xFFFFu);
    EXPECT_EQ(mem.read16(rgbP + 4u), 0x0000u);

    // Build 2-entry target ColorTable (idx 10=red, idx 20=blue) and match 2 source colors
    uint32_t tgtH = mem.newHandle(8u + 16u, true), myH = mem.newHandle(8u + 16u, true);
    uint32_t tp = mem.derefHandle(tgtH), mp = mem.derefHandle(myH);
    mem.write16(tp + 6u, 1u); // count-1 = 1 (2 entries)
    mem.write16(tp + 8u, 10u); mem.write16(tp + 10u, 0xFFFFu); mem.write16(tp + 12u, 0u); mem.write16(tp + 14u, 0u);
    mem.write16(tp + 16u, 20u); mem.write16(tp + 18u, 0u); mem.write16(tp + 20u, 0u); mem.write16(tp + 22u, 0xFFFFu);
    mem.write16(mp + 6u, 1u);
    mem.write16(mp + 8u, 0u); mem.write16(mp + 10u, 0x1000u); mem.write16(mp + 12u, 0x0800u); mem.write16(mp + 14u, 0xF000u); // near blue
    mem.write16(mp + 16u, 0u); mem.write16(mp + 18u, 0xF000u); mem.write16(mp + 20u, 0x0500u); mem.write16(mp + 22u, 0x0500u); // near red
    call("GetSubTable", {myH, 0u, tgtH});
    EXPECT_EQ(mem.read16(mp + 8u), 20u);
    EXPECT_EQ(mem.read16(mp + 16u), 10u);

    uint32_t iTabH = mem.newHandle(16u, true);
    call("MakeITable", {tgtH, iTabH, 3u});
    uint32_t palH = call("NewPalette", {2u, tgtH, 0u, 0u});
    ASSERT_NE(palH, 0u);
    call("CTab2Palette", {tgtH, palH, 0u, 0u});
    call("Palette2CTab", {palH, myH});
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCPowerManagerParityCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t stP = mem.newPtr(4u, true), pwrP = mem.newPtr(4u, true), infoP = mem.newPtr(8u, true);
    ASSERT_EQ(s16(call("BatteryStatus", {stP, pwrP})), 0);
    EXPECT_EQ(mem.read8(stP), 0x05u);
    EXPECT_EQ(mem.read8(pwrP), 0xFFu);
    ASSERT_EQ(s16(call("ModemStatus", {stP})), 0);
    EXPECT_EQ(mem.read8(stP), 0x00u);
    ASSERT_EQ(s16(call("GetBatteryInfo", {0u, infoP})), 0);
    EXPECT_EQ(mem.read32(infoP), 0x012000FFu);
    EXPECT_EQ(s16(call("CurrentProcessorSpeed", {})), 33);
    EXPECT_EQ(s16(call("MaximumProcessorSpeed", {})), 33);
    EXPECT_EQ(s16(call("MinimumProcessorSpeed", {})), 16);
    EXPECT_EQ(s16(call("NumBatteriesInstalled", {})), 1);
    EXPECT_EQ(s16(call("BatteryCount", {})), 1);
    EXPECT_EQ(s16(call("GetBatteryVoltage", {0u})), 7200);
    EXPECT_TRUE(call("FullProcessorSpeed", {}) & 0xFFu);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, ExternalPPCSdkAppExecutionAndCleanExitRestoration) {
    // Exercise classicmac_ppc_sdk.h geometry & constants in an external Joy!peff guest app
    CMRect r = cmCenterRect(500, 340, 1400, 800);
    EXPECT_EQ(r.left, 450);
    EXPECT_EQ(r.right, 950);
    EXPECT_EQ(r.top, 240);
    EXPECT_EQ(r.bottom, 580);
    EXPECT_EQ(CM_FOURCC('c', 'f', 'r', 'g'), fourCC("cfrg"));

    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1400, 800, 1);
    PPCToolbox tb(mem, cpu, qd);
    const uint32_t origClut0 = mem.clutRGBA()[0];

    // Minimal external PEF app using ExitToShell
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildBouncePPCApp(dataFork, rsrc));
    std::string err;
    ASSERT_TRUE(tb.launchApplication("ExternalSDKApp", dataFork, rsrc, err, nullptr)) << err;
    // Simulate app switching to 8-bit 640x480 and mutating CLUT entry 0
    qd.setDisplayMode(640, 480, 8);
    mem.setClutEntry(0, 0xFE, 0x10, 0x20);
    uint32_t spdTV = 0, exitTV = 0;
    tb.registerImportStub("InterfaceLib", "CurrentProcessorSpeed", nullptr, &spdTV);
    tb.registerImportStub("InterfaceLib", "ExitToShell", nullptr, &exitTV);
    EXPECT_EQ(static_cast<int16_t>(cpu.callTVector(spdTV, nullptr, 0u) & 0xFFFFu), 33);
    cpu.callTVector(exitTV, nullptr, 0u);

    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 1400u);
    EXPECT_EQ(mem.screenHeight(), 800u);
    EXPECT_EQ(mem.clutRGBA()[0], origClut0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCDragManagerHardenedFlavorsBoundsAndAttributesCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("DragLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t refOut = mem.newPtr(4u, true), cntP = mem.newPtr(4u, true), itemOut = mem.newPtr(4u, true);
    uint32_t typeP = mem.newPtr(4u, true), flgP = mem.newPtr(4u, true), szP = mem.newPtr(4u, true);
    uint32_t attrsP = mem.newPtr(4u, true), rectP = mem.newPtr(8u, true), outRectP = mem.newPtr(8u, true);
    uint32_t dataP = mem.newPtr(32u, true), recvP = mem.newPtr(32u, true);
    const std::string payload = "ClassicMac-PPC";
    mem.writeBytes(dataP, reinterpret_cast<const uint8_t*>(payload.data()), static_cast<uint32_t>(payload.size()));

    ASSERT_EQ(s16(call("NewDrag", {refOut})), 0);
    uint32_t dragRef = mem.read32(refOut);
    ASSERT_NE(dragRef, 0u);
    ASSERT_EQ(s16(call("AddDragItemFlavor", {dragRef, 42u, fourCC("TEXT"), dataP, static_cast<uint32_t>(payload.size()), 0x0003u})), 0);
    ASSERT_EQ(s16(call("CountDragItems", {dragRef, cntP})), 0);
    EXPECT_EQ(mem.read16(cntP), 1u);
    ASSERT_EQ(s16(call("GetDragItemReferenceNumber", {dragRef, 1u, itemOut})), 0);
    EXPECT_EQ(mem.read32(itemOut), 42u);
    ASSERT_EQ(s16(call("CountDragItemFlavors", {dragRef, 42u, cntP})), 0);
    EXPECT_EQ(mem.read16(cntP), 1u);
    ASSERT_EQ(s16(call("GetFlavorType", {dragRef, 42u, 1u, typeP})), 0);
    EXPECT_EQ(mem.read32(typeP), fourCC("TEXT"));
    ASSERT_EQ(s16(call("GetFlavorFlags", {dragRef, 42u, fourCC("TEXT"), flgP})), 0);
    EXPECT_EQ(mem.read32(flgP), 0x0003u);
    ASSERT_EQ(s16(call("GetFlavorDataSize", {dragRef, 42u, fourCC("TEXT"), szP})), 0);
    EXPECT_EQ(mem.read32(szP), payload.size());
    ASSERT_EQ(s16(call("GetFlavorData", {dragRef, 42u, fourCC("TEXT"), recvP, szP, 0u})), 0);
    std::string got(payload.size(), '\0');
    mem.readBytes(recvP, &got[0], static_cast<uint32_t>(got.size()));
    EXPECT_EQ(got, payload);

    mem.writeRect(rectP, {10, 20, 50, 80});
    ASSERT_EQ(s16(call("SetDragItemBounds", {dragRef, 42u, rectP})), 0);
    ASSERT_EQ(s16(call("GetDragItemBounds", {dragRef, 42u, outRectP})), 0);
    MacRect rb = mem.readRect(outRectP);
    EXPECT_EQ(rb.top, 10); EXPECT_EQ(rb.left, 20); EXPECT_EQ(rb.bottom, 50); EXPECT_EQ(rb.right, 80);

    // Out-of-bounds RAM pointer rejected with paramErr (-50)
    EXPECT_EQ(s16(call("SetDragItemBounds", {dragRef, 42u, RAM_SIZE})), -50);
    EXPECT_EQ(s16(call("GetDragItemBounds", {dragRef, 42u, RAM_SIZE})), -50);

    ASSERT_EQ(s16(call("TrackDrag", {dragRef, 0u, 0u})), 0);
    ASSERT_EQ(s16(call("GetDragAttributes", {dragRef, attrsP})), 0);
    EXPECT_NE(mem.read32(attrsP) & 1u, 0u); // kDragHasLeftSenderWindow

    ASSERT_EQ(s16(call("DisposeDrag", {dragRef})), 0);
    EXPECT_EQ(s16(call("CountDragItems", {dragRef, cntP})), -1850);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCDragManagerInvalidRefsAndCallbacksCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("DragLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto s16 = [](uint32_t v) { return static_cast<int16_t>(v & 0xFFFFu); };

    uint32_t refOut = mem.newPtr(4u, true), outP = mem.newPtr(8u, true);
    ASSERT_EQ(s16(call("NewDrag", {refOut})), 0);
    uint32_t dragRef = mem.read32(refOut);
    EXPECT_EQ(s16(call("GetDragItemReferenceNumber", {dragRef, 1u, outP})), -1852);
    EXPECT_EQ(s16(call("GetFlavorType", {dragRef, 99u, 1u, outP})), -1852);
    EXPECT_EQ(s16(call("GetFlavorDataSize", {dragRef, 99u, fourCC("TEXT"), outP})), -1853);
    EXPECT_EQ(s16(call("GetDragAttributes", {0xDEADu, outP})), -1850);

    // Live 0xAAFE guest PPC tracking & receive callbacks (record call count at flagP)
    uint32_t codeP = mem.newPtr(24u, true), tvecP = mem.newPtr(16u, true), flagP = mem.newPtr(8u, true);
    mem.write32(codeP + 0u,  0x80C20000u); // lwz r6, 0(r2)
    mem.write32(codeP + 4u,  0x38C60001u); // addi r6, r6, 1
    mem.write32(codeP + 8u,  0x90C20000u); // stw r6, 0(r2)
    mem.write32(codeP + 12u, 0x38600000u); // li r3, 0
    mem.write32(codeP + 16u, 0x4E800020u); // blr
    mem.write32(tvecP + 0u, codeP);
    mem.write32(tvecP + 4u, flagP);
    uint32_t newRdTV = 0;
    tb.registerImportStub("InterfaceLib", "NewRoutineDescriptor", nullptr, &newRdTV);
    uint32_t rdArgs[3] = {tvecP, 0x00000FF0u, 1u};
    uint32_t upp = cpu.callTVector(newRdTV, rdArgs, 3u);
    ASSERT_EQ(mem.read16(upp), 0xAAFEu);
    ASSERT_EQ(s16(call("InstallTrackingHandler", {upp, 0u, 0u})), 0);
    ASSERT_EQ(s16(call("InstallReceiveHandler", {upp, 0u, 0u})), 0);
    ASSERT_EQ(s16(call("TrackDrag", {dragRef, 0u, 0u})), 0);
    EXPECT_EQ(mem.read32(flagP), 4u); // EnterWindow + InWindow + LeaveWindow + Receive
    ASSERT_EQ(s16(call("RemoveTrackingHandler", {upp, 0u})), 0);
    ASSERT_EQ(s16(call("RemoveReceiveHandler", {upp, 0u})), 0);
    ASSERT_EQ(s16(call("DisposeDrag", {dragRef})), 0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, PPCFindFolderAllSystem755ConstantsCFM) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    uint32_t findTV = 0;
    tb.registerImportStub("InterfaceLib", "FindFolder", nullptr, &findTV);
    uint32_t vOut = mem.newPtr(4u, true), dOut = mem.newPtr(4u, true);
    const char* kFolders[] = {
        "asup", "cont", "cmnu", "empt", "shdf", "strt", "font",
        "desk", "trsh", "pref", "extn", "ctrl", "amnu", "prnt", "macs"
    };
    for (const char* tag : kFolders) {
        mem.write32(dOut, 0u);
        uint32_t args[5] = {static_cast<uint32_t>(-32768), fourCC(tag), 1u, vOut, dOut};
        int16_t err = static_cast<int16_t>(cpu.callTVector(findTV, args, 5u) & 0xFFFFu);
        EXPECT_EQ(err, 0) << tag;
        EXPECT_NE(mem.read32(dOut), 0u) << tag;
    }
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, RealCompiledPPCSdkElf32Execution) {
    // Compiled directly from apps/ppc_sdk/hello_ppc.cpp using powerpc-linux-gnu-g++ (GCC 15.2.0, -mcpu=603e)
    static constexpr uint8_t kHelloPPCElf[] = {
        0x7F, 0x45, 0x4C, 0x46, 0x01, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x02, 0x00, 0x14, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34,
        0x00, 0x00, 0x01, 0x44, 0x00, 0x00, 0x80, 0x00, 0x00, 0x34, 0x00, 0x20, 0x00, 0x02, 0x00, 0x28,
        0x00, 0x04, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x74, 0x00, 0x01, 0x00, 0x00,
        0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x94, 0x00, 0x00, 0x00, 0x94, 0x00, 0x00, 0x00, 0x05,
        0x00, 0x00, 0x00, 0x04, 0x64, 0x74, 0xE5, 0x51, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06,
        0x00, 0x00, 0x00, 0x10, 0x2C, 0x03, 0x00, 0x00, 0x41, 0x82, 0x00, 0x84, 0x70, 0x67, 0x00, 0x03,
        0x39, 0x20, 0x00, 0x01, 0x39, 0x40, 0x00, 0x00, 0x38, 0xC3, 0xFF, 0xFF, 0x7C, 0x68, 0x1B, 0x78,
        0x41, 0x82, 0x00, 0x40, 0x2C, 0x07, 0x00, 0x01, 0x41, 0x82, 0x00, 0x24, 0x2C, 0x07, 0x00, 0x02,
        0x41, 0x82, 0x00, 0x0C, 0x7C, 0xC3, 0x33, 0x78, 0x39, 0x40, 0x00, 0x01, 0x7D, 0x27, 0x4B, 0x78,
        0x38, 0x63, 0xFF, 0xFF, 0x7D, 0x29, 0x52, 0x14, 0x7C, 0xEA, 0x3B, 0x78, 0x2C, 0x03, 0x00, 0x01,
        0x7D, 0x23, 0x4B, 0x78, 0x7D, 0x29, 0x52, 0x14, 0x7C, 0x6A, 0x1B, 0x78, 0x41, 0x82, 0x00, 0x24,
        0x55, 0x08, 0xF0, 0xBE, 0x7D, 0x09, 0x03, 0xA6, 0x7D, 0x49, 0x52, 0x14, 0x7D, 0x2A, 0x4A, 0x14,
        0x7C, 0x69, 0x52, 0x14, 0x7D, 0x23, 0x4A, 0x14, 0x7C, 0x6A, 0x1B, 0x78, 0x42, 0x00, 0xFF, 0xEC,
        0x3C, 0x63, 0x42, 0x8F, 0x38, 0x63, 0x50, 0xB3, 0x4E, 0x80, 0x00, 0x20, 0x3C, 0x60, 0x42, 0x8F,
        0x60, 0x63, 0x50, 0xB3, 0x4E, 0x80, 0x00, 0x20, 0x47, 0x43, 0x43, 0x3A, 0x20, 0x28, 0x44, 0x65,
        0x62, 0x69, 0x61, 0x6E, 0x20, 0x31, 0x35, 0x2E, 0x32, 0x2E, 0x30, 0x2D, 0x31, 0x34, 0x29, 0x20,
        0x31, 0x35, 0x2E, 0x32, 0x2E, 0x30, 0x00, 0x00, 0x2E, 0x73, 0x68, 0x73, 0x74, 0x72, 0x74, 0x61,
        0x62, 0x00, 0x2E, 0x74, 0x65, 0x78, 0x74, 0x00, 0x2E, 0x63, 0x6F, 0x6D, 0x6D, 0x65, 0x6E, 0x74,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x74,
        0x00, 0x00, 0x00, 0x94, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x30,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x08, 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x27,
        0x00, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x00,
    };
    ASSERT_TRUE(PEFLoader::isELF32PPC(kHelloPPCElf, sizeof(kHelloPPCElf)));
    Memory mem;
    PPCCPU cpu(mem);
    LoadedFragment frag;
    std::string err;
    ASSERT_TRUE(PEFLoader::loadELF32(kHelloPPCElf, sizeof(kHelloPPCElf), mem, frag, err, "hello_ppc")) << err;
    const uint32_t base = ((450u << 16) | 240u) ^ CM_FOURCC('C', 'M', 'P', 'C');

    auto runStart = [&](uint32_t n) -> uint32_t {
        cpu.reset();
        cpu.gpr[1] = frag.stackTop;
        cpu.gpr[3] = n;
        cpu.pc = frag.entryCodeAddr;
        cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
        cpu.halted = false;
        uint32_t guard = 0;
        while (!cpu.halted && cpu.pc != PPCCPU::CALLBACK_RETURN_ADDR && ++guard < 10000u) {
            cpu.step();
        }
        EXPECT_EQ(cpu.pc, PPCCPU::CALLBACK_RETURN_ADDR);
        return cpu.gpr[3];
    };
    EXPECT_EQ(runStart(0u),  base + 0u);
    EXPECT_EQ(runStart(1u),  base + 1u);
    EXPECT_EQ(runStart(10u), base + 55u);
    EXPECT_EQ(runStart(20u), base + 6765u);
}

TEST(PPCToolboxTest, OptionalPPCDemosCompileGuardBehavior) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
#ifdef CLASSICMAC_WITH_PPC_DEMOS
    ASSERT_TRUE(tb.launchDemo("bounce-ppc", err)) << err;
    EXPECT_TRUE(tb.isAppRunning());
    tb.stopApplication();
    EXPECT_FALSE(tb.isAppRunning());
#else
    EXPECT_FALSE(tb.launchDemo("bounce-ppc", err));
    EXPECT_NE(err.find("CLASSICMAC_WITH_PPC_DEMOS=OFF"), std::string::npos);
#endif
}

TEST(PPCToolboxTest, PPCSdkGuiToolboxTableAndCenteredGeometry) {
    struct MockState {
        int newWinCalls = 0, setPortCalls = 0, paintRectCalls = 0, paintOvalCalls = 0;
        int drawStrCalls = 0, exitCalls = 0;
        CMRect lastWinBounds{};
        std::string lastTitle, lastText;
    };
    static MockState s;
    s = MockState{};

    CMToolboxTable tbl{};
    tbl.InitCursor = []() {};
    tbl.NewCWindow = [](void*, const CMRect* b, const uint8_t* title, uint8_t, int16_t, void*, uint8_t, uint32_t) -> void* {
        s.newWinCalls++;
        if (b) s.lastWinBounds = *b;
        if (title) s.lastTitle.assign(reinterpret_cast<const char*>(title + 1), title[0]);
        return reinterpret_cast<void*>(0x12345678u);
    };
    tbl.SetPort = [](void* p) { if (p) s.setPortCalls++; };
    tbl.SetRect = [](CMRect* r, int16_t l, int16_t t, int16_t ri, int16_t bo) {
        r->left = l; r->top = t; r->right = ri; r->bottom = bo;
    };
    tbl.EraseRect = [](const CMRect*) {};
    tbl.RGBForeColor = [](const CMRGBColor*) {};
    tbl.ForeColor = [](int32_t) {};
    tbl.PaintRect = [](const CMRect*) { s.paintRectCalls++; };
    tbl.PaintOval = [](const CMRect*) { s.paintOvalCalls++; };
    tbl.MoveTo = [](int16_t, int16_t) {};
    tbl.DrawString = [](const uint8_t* ps) {
        s.drawStrCalls++;
        if (ps) s.lastText.assign(reinterpret_cast<const char*>(ps + 1), ps[0]);
    };
    tbl.WaitNextEvent = [](uint16_t, CMEventRecord* ev, uint32_t, void*) -> uint8_t {
        ev->what = cm_keyDown;
        return 1u;
    };
    tbl.ExitToShell = []() { s.exitCalls++; };

    EXPECT_EQ(cmRunQDDemoPPC(&tbl, 1400, 684), cm_noErr);
    EXPECT_EQ(s.newWinCalls, 1);
    EXPECT_EQ(s.lastWinBounds.left, 490);  // (1400 - 420) / 2
    EXPECT_EQ(s.lastWinBounds.top, 222);   // 20 + (664 - 260) / 2
    EXPECT_EQ(s.lastWinBounds.right, 910);
    EXPECT_EQ(s.lastWinBounds.bottom, 482);
    EXPECT_EQ(s.lastTitle, "ClassicMac PPC GUI");
    EXPECT_EQ(s.setPortCalls, 1);
    EXPECT_EQ(s.paintRectCalls, 1);
    EXPECT_EQ(s.paintOvalCalls, 1);
    EXPECT_EQ(s.drawStrCalls, 1);
    EXPECT_EQ(s.lastText, "Hello from PowerPC SDK");
    EXPECT_EQ(s.exitCalls, 1);
    EXPECT_EQ(cmRunQDDemoPPC(nullptr, 640, 480), cm_paramErr);
}

TEST(PPCToolboxTest, PPCDemoExitRestoresFullSystemClutAfterMutation) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    std::array<uint32_t, 256> origClut{};
    std::memcpy(origClut.data(), mem.clutRGBA(), sizeof(origClut));

    PPCToolbox tb(mem, cpu, qd);
    std::string err;
#ifdef CLASSICMAC_WITH_PPC_DEMOS
    ASSERT_TRUE(tb.launchDemo("raytrace-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(4000000u);
    qd.setDisplayMode(640, 480, 8);
    for (int i = 0; i < 256; ++i) {
        mem.setClutEntry(static_cast<uint8_t>(i), static_cast<uint8_t>(i), static_cast<uint8_t>(255 - i), 0x77u);
    }
    tb.stopApplication();
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
    for (int i = 0; i < 256; ++i) {
        EXPECT_EQ(mem.clutRGBA()[static_cast<size_t>(i)], origClut[static_cast<size_t>(i)]) << "idx=" << i;
    }
#endif
}

TEST(PPCToolboxTest, SingleAppModePPCLaunchAndOnExitCallback) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(1024, 684, 1);
    PPCToolbox tb(mem, cpu, qd);
    bool exitFired = false;
    tb.onExitToShell = [&]() { exitFired = true; };
    std::string err;
#ifdef CLASSICMAC_WITH_PPC_DEMOS
    ASSERT_TRUE(tb.launchDemo("snake-ppc", err)) << err;
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_EQ(qd.state().origin.h, 216);
    EXPECT_EQ(qd.state().origin.v, 134);
    // Quit via 'q' (triggers ExitToShell -> clean restoration + onExitToShell callback)
    tb.postKeyDown('q', 0x0C, 0);
    for (int i = 0; i < 4; ++i) tb.tickFrame(5000000u);
    EXPECT_FALSE(tb.isAppRunning());
    EXPECT_TRUE(exitFired);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 1024u);
    EXPECT_EQ(mem.screenHeight(), 684u);
    EXPECT_EQ(qd.state().origin.h, 0);
    EXPECT_EQ(qd.state().origin.v, 0);
#endif
}

TEST(PPCToolboxTest, RawPEFDropLaunchAndEmptyRsrc) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    ASSERT_TRUE(buildBouncePPCApp(dataFork, rsrc));
    ASSERT_TRUE(PEFLoader::isPEF(dataFork.data(), dataFork.size()));

    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    std::string err;
    ResourceFork emptyRsrc;
    ASSERT_TRUE(tb.launchPEF("DroppedPEF", dataFork, emptyRsrc, err)) << err;
    EXPECT_TRUE(tb.isAppRunning());
    EXPECT_EQ(tb.currentAppName(), "DroppedPEF");
    for (int i = 0; i < 3; ++i) tb.tickFrame(5000000u);
    EXPECT_FALSE(tb.isAppCrashed());
    EXPECT_TRUE(tb.missingImports().empty());
    tb.stopApplication();
    EXPECT_FALSE(tb.isAppRunning());
}

TEST(PPCToolboxTest, DropFileClassificationImagesAppsShadersAndDirs) {
    EXPECT_EQ(classifyDropAction("/tmp/photos", true), DropAction::MountDirectory);
    EXPECT_EQ(classifyDropAction("/tmp/retro.frag", false), DropAction::LoadShader);
    EXPECT_EQ(classifyDropAction("/tmp/crt.GLSL", false), DropAction::LoadShader);
    EXPECT_EQ(classifyDropAction("/tmp/scan.fs", false), DropAction::LoadShader);
    EXPECT_EQ(classifyDropAction("/tmp/Classic.PNG", false), DropAction::SetWallpaper);
    EXPECT_EQ(classifyDropAction("/tmp/Sunset.jpg", false), DropAction::SetWallpaper);
    EXPECT_EQ(classifyDropAction("/tmp/Swirl.JPEG", false), DropAction::SetWallpaper);
    EXPECT_EQ(classifyDropAction("/tmp/Tile.bmp", false), DropAction::SetWallpaper);
    EXPECT_EQ(classifyDropAction("/tmp/Game.sit", false), DropAction::LaunchMacFile);
    EXPECT_EQ(classifyDropAction("/tmp/App.dsk", false), DropAction::LaunchMacFile);
    EXPECT_EQ(classifyDropAction("/tmp/Tool.pef", false), DropAction::LaunchMacFile);
    EXPECT_EQ(classifyDropAction("/tmp/hello_ppc.elf", false), DropAction::LaunchMacFile);
    EXPECT_EQ(classifyDropAction("/tmp/rawbinary", false), DropAction::LaunchMacFile);
}

TEST(PPCToolboxTest, MacPkgMacBinaryIIRoundTripAndCRC16) {
    macpkg::PackagedFile pf;
    pf.name = "DemoApp";
    pf.fileType = fourCC("APPL");
    pf.creator = fourCC("CMDP");
    pf.finderFlags = 0x2000u;
    pf.dataFork = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03};
    ResourceFork rf;
    rf.addResource(fourCC("STR "), 128, {0x05, 'H', 'e', 'l', 'l', 'o'}, "Greeting");
    pf.resourceFork = rf.serialize();

    std::vector<uint8_t> bin = macpkg::writeMacBinaryII(pf);
    ASSERT_GE(bin.size(), 128u + 128u + 128u);
    EXPECT_EQ(bin[122], 129u);
    EXPECT_EQ(bin[123], 129u);
    uint16_t storedCrc = static_cast<uint16_t>((bin[124] << 8) | bin[125]);
    EXPECT_EQ(storedCrc, macpkg::crc16CCITT(bin.data(), 124u));

    MacFileRecord parsed;
    ASSERT_TRUE(DiskLoader::parseMacBinary(bin, parsed));
    EXPECT_EQ(parsed.name, "DemoApp");
    EXPECT_EQ(parsed.fileType, fourCC("APPL"));
    EXPECT_EQ(parsed.creator, fourCC("CMDP"));
    EXPECT_TRUE(parsed.executable);
    EXPECT_EQ(parsed.dataFork, pf.dataFork);
    EXPECT_EQ(parsed.resourceFork, pf.resourceFork);
}

TEST(PPCToolboxTest, MacPkgHFSDiskImageAndExecutePackagedPPCApp) {
    macpkg::PackagedFile helloApp;
    helloApp.name = "HelloPPC";
    helloApp.fileType = fourCC("APPL");
    helloApp.creator = fourCC("CMHP");
    helloApp.finderFlags = 0x2000u;
    std::string err;
    ASSERT_TRUE(macpkg::buildSelfContainedPEFApp(
        "HelloPPC", helloApp.creator, macpkg::sampleHelloPPCCodeBE(), {},
        helloApp.dataFork, helloApp.resourceFork, err)) << err;

    macpkg::PackagedFile readme;
    readme.name = "ReadMe.txt";
    readme.fileType = fourCC("TEXT");
    readme.creator = fourCC("ttxt");
    const std::string text = "ClassicMac HFS round-trip!";
    readme.dataFork.assign(text.begin(), text.end());

    std::vector<uint8_t> hfsImg;
    ASSERT_TRUE(macpkg::buildHFSDiskImage("PackagedVol", {helloApp, readme}, hfsImg, err, 1474560u)) << err;
    EXPECT_EQ(hfsImg.size(), 1474560u);
    EXPECT_EQ((hfsImg[1024] << 8) | hfsImg[1025], 0x4244); // 'BD' MDB signature

    MountedVolume vol;
    ASSERT_TRUE(DiskLoader::parseHFS(hfsImg, vol));
    EXPECT_EQ(vol.format, "HFS");
    EXPECT_EQ(vol.name, "PackagedVol");
    ASSERT_EQ(vol.files.size(), 2u);

    const MacFileRecord* appRec = nullptr;
    for (const auto& f : vol.files) {
        if (f.name == "HelloPPC") appRec = &f;
    }
    ASSERT_NE(appRec, nullptr);
    EXPECT_TRUE(appRec->executable);
    EXPECT_EQ(appRec->fileType, fourCC("APPL"));
    EXPECT_EQ(appRec->creator, fourCC("CMHP"));
    EXPECT_TRUE(PEFLoader::isPEF(appRec->dataFork.data(), appRec->dataFork.size()));

    ResourceFork rf;
    ASSERT_TRUE(rf.parse(appRec->resourceFork));
    EXPECT_NE(rf.find(fourCC("cfrg"), 0), nullptr);
    EXPECT_NE(rf.find(fourCC("SIZE"), -1), nullptr);
    EXPECT_NE(rf.find(fourCC("BNDL"), 128), nullptr);
    EXPECT_NE(rf.find(fourCC("FREF"), 128), nullptr);
    EXPECT_NE(rf.find(fourCC("ICN#"), 128), nullptr);

    // Execute the packaged PowerPC PEF app straight off the generated HFS .dsk!
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    ASSERT_TRUE(tb.launchApplication("HelloPPC", appRec->dataFork, rf, err, &vol)) << err;
    const uint32_t expectedBase = ((450u << 16) | 240u) ^ fourCC("CMPC");
    uint32_t mainTvec = tb.loadedFragment().mainTVectorAddr;
    ASSERT_NE(mainTvec, 0u);
    uint32_t arg0 = 0u, arg10 = 10u, arg20 = 20u;
    EXPECT_EQ(cpu.callTVector(mainTvec, &arg0, 1u), expectedBase + 0u);
    EXPECT_EQ(cpu.callTVector(mainTvec, &arg10, 1u), expectedBase + 55u);
    EXPECT_EQ(cpu.callTVector(mainTvec, &arg20, 1u), expectedBase + 6765u);
    tb.stopApplication();
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, MacPkgSuiteGenerationAndMultiLeafCatalog) {
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_macpkg_s35_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    std::string err;
    ASSERT_TRUE(macpkg::buildPackagedSuite(tmpDir.string(), err)) << err;
    EXPECT_TRUE(fs::exists(tmpDir / "HelloPPC.bin"));
    EXPECT_TRUE(fs::exists(tmpDir / "ClassicMac_Apps.dsk"));

    MountedVolume binVol, hfsVol;
    ASSERT_TRUE(DiskLoader::loadFile((tmpDir / "HelloPPC.bin").string(), binVol, err)) << err;
    ASSERT_EQ(binVol.files.size(), 1u);
    EXPECT_EQ(binVol.files[0].name, "HelloPPC");
    ASSERT_TRUE(DiskLoader::loadFile((tmpDir / "ClassicMac_Apps.dsk").string(), hfsVol, err)) << err;
    EXPECT_EQ(hfsVol.files.size(), 3u);
    fs::remove_all(tmpDir, ec);

    // Multi-leaf Catalog B-Tree stress check (24 files spanning multiple 512B leaf nodes)
    std::vector<macpkg::PackagedFile> many;
    for (int i = 0; i < 24; ++i) {
        macpkg::PackagedFile f;
        f.name = "Item_" + std::to_string(i + 1) + ".txt";
        std::string body = "Payload " + std::to_string(i + 1);
        f.dataFork.assign(body.begin(), body.end());
        many.push_back(std::move(f));
    }
    std::vector<uint8_t> img;
    ASSERT_TRUE(macpkg::buildHFSDiskImage("ManyFiles", many, img, err, 1474560u)) << err;
    MountedVolume manyVol;
    ASSERT_TRUE(DiskLoader::parseHFS(img, manyVol));
    EXPECT_EQ(manyVol.files.size(), 24u);
}

TEST(PPCToolboxTest, SndCallBackNonReentrantAndCallTVectorPreservesVolatileRegs) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    PPCToolbox tb(mem, cpu, qd);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // 1. Verify PPCCPU::callTVector preserves r0, r11, r12, and xer across nested invocation!
    uint32_t clobberCode = mem.newPtr(28u, true);
    uint32_t clobberTvec = mem.newPtr(8u, true);
    mem.write32(clobberCode + 0u,  0x38001234u); // li r0, 0x1234
    mem.write32(clobberCode + 4u,  0x39605678u); // li r11, 0x5678
    mem.write32(clobberCode + 8u,  0x398000ABu); // li r12, 0x00AB
    mem.write32(clobberCode + 12u, 0x7C0103A6u); // mtxer r0
    mem.write32(clobberCode + 16u, 0x38600042u); // li r3, 0x42
    mem.write32(clobberCode + 20u, 0x4E800020u); // blr
    mem.write32(clobberTvec + 0u,  clobberCode);
    mem.write32(clobberTvec + 4u,  0u);
    cpu.gpr[0]  = 0xDEADBEEFu;
    cpu.gpr[11] = 0xCAFEBABEu;
    cpu.gpr[12] = 0x11223344u;
    cpu.xer     = 0x20000005u;
    EXPECT_EQ(cpu.callTVector(clobberTvec, nullptr, 0u), 0x42u);
    EXPECT_EQ(cpu.gpr[0],  0xDEADBEEFu);
    EXPECT_EQ(cpu.gpr[11], 0xCAFEBABEu);
    EXPECT_EQ(cpu.gpr[12], 0x11223344u);
    EXPECT_EQ(cpu.xer,     0x20000005u);

    // 2. Self-requeueing SndDoCommand(callBackCmd = 13) inside SndCallBack must NEVER stack-overflow!
    uint32_t sndCmdTvec = stub("SndDoCommand");
    uint32_t dataP = mem.newPtr(32u, true); // +0: count, +4: sndCmdTvec, +8: cmdP
    uint32_t cmdP  = mem.newPtr(16u, true);
    uint32_t codeP = mem.newPtr(64u, true);
    uint32_t tvecP = mem.newPtr(8u, true);
    mem.write16(cmdP + 0u, 13u); // callBackCmd
    mem.write16(cmdP + 2u, 0u);
    mem.write32(cmdP + 4u, 0u);
    mem.write32(dataP + 0u, 0u);
    mem.write32(dataP + 4u, sndCmdTvec);
    mem.write32(dataP + 8u, cmdP);

    // Prologue: save LR, R2, allocate 64B frame, increment *(r2+0), re-queue SndDoCommand(r3, cmdP, 1)
    uint32_t pc = codeP;
    auto emit = [&](uint32_t insn) { mem.write32(pc, insn); pc += 4u; };
    emit(0x7C0802A6u); // mflr r0
    emit(0x90010008u); // stw r0, 8(r1)
    emit(0x9421FFC0u); // stwu r1, -64(r1)
    emit(0x90410014u); // stw r2, 20(r1)
    emit(0x80E20000u); // lwz r7, 0(r2)
    emit(0x38E70001u); // addi r7, r7, 1
    emit(0x90E20000u); // stw r7, 0(r2)
    emit(0x80820008u); // lwz r4, 8(r2)   (cmdP)
    emit(0x38A00001u); // li r5, 1        (noWait = true)
    emit(0x81820004u); // lwz r12, 4(r2)  (SndDoCommand tvec)
    emit(0x800C0000u); // lwz r0, 0(r12)
    emit(0x804C0004u); // lwz r2, 4(r12)
    emit(0x7C0903A6u); // mtctr r0
    emit(0x4E800421u); // bctrl
    emit(0x80410014u); // lwz r2, 20(r1)
    emit(0x38210040u); // addi r1, r1, 64
    emit(0x80010008u); // lwz r0, 8(r1)
    emit(0x7C0803A6u); // mtlr r0
    emit(0x4E800020u); // blr
    mem.write32(tvecP + 0u, codeP);
    mem.write32(tvecP + 4u, dataP);
    uint32_t cbUPP = call("NewRoutineDescriptor", {tvecP, 0x00000FF0u, 1u});
    uint32_t chPtrOut = mem.newPtr(4u, true);
    ASSERT_EQ(static_cast<int16_t>(call("SndNewChannel", {chPtrOut, 5u, 0x0080u, cbUPP}) & 0xFFFFu), 0);
    uint32_t ch = mem.read32(chPtrOut);
    ASSERT_EQ(static_cast<int16_t>(call("SndDoCommand", {ch, cmdP, 1u}) & 0xFFFFu), 0);
    // Initial call ran once; re-entrant SndDoCommand(callBackCmd) was deferred instead of recursing!
    EXPECT_EQ(mem.read32(dataP + 0u), 1u);

    // 3. CallUniversalProc recursion depth guard returns cleanly instead of overflowing stack.
    uint32_t selfUppTvec = stub("CallUniversalProc");
    uint32_t loopCode = mem.newPtr(48u, true);
    uint32_t loopTvec = mem.newPtr(8u, true);
    uint32_t loopData = mem.newPtr(12u, true);
    pc = loopCode;
    emit(0x7C0802A6u); // mflr r0
    emit(0x90010008u); // stw r0, 8(r1)
    emit(0x9421FFC0u); // stwu r1, -64(r1)
    emit(0x90410014u); // stw r2, 20(r1)
    emit(0x80620000u); // lwz r3, 0(r2)   (self UPP)
    emit(0x38800000u); // li r4, 0
    emit(0x81820004u); // lwz r12, 4(r2)  (CallUniversalProc tvec)
    emit(0x800C0000u); // lwz r0, 0(r12)
    emit(0x804C0004u); // lwz r2, 4(r12)
    emit(0x7C0903A6u); // mtctr r0
    emit(0x4E800421u); // bctrl
    emit(0x80410014u); // lwz r2, 20(r1)
    emit(0x38210040u); // addi r1, r1, 64
    emit(0x80010008u); // lwz r0, 8(r1)
    emit(0x7C0803A6u); // mtlr r0
    emit(0x4E800020u); // blr
    mem.write32(loopTvec + 0u, loopCode);
    mem.write32(loopTvec + 4u, loopData);
    uint32_t selfUPP = call("NewRoutineDescriptor", {loopTvec, 0u, 1u});
    mem.write32(loopData + 0u, selfUPP);
    mem.write32(loopData + 4u, selfUppTvec);
    EXPECT_EQ(call("CallUniversalProc", {selfUPP, 0u}), 0u);
}

TEST(PPCToolboxTest, OpenPortCreates1BitGrafPortForSetPortBitsAndCopyMask) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().setDepth(tb.colorQD().mainGDevice(), 8, 0, 0);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // OpenPort MUST initialize a true 1-bit GrafPort (rowBytes bit 15 == 0, NOT 0xC000 CGrafPort!)
    uint32_t maskPort = mem.newPtr(108u, true);
    call("OpenPort", {maskPort});
    EXPECT_EQ(mem.read16(maskPort + 6u) & 0xC000u, 0u);

    // Point maskPort at a 1-bit 8x4 mask where only the left 4 pixels are opaque (0xF0)
    uint32_t maskBits = mem.newPtr(4u * 2u, true);
    for (int y = 0; y < 4; ++y) mem.write8(maskBits + static_cast<uint32_t>(y * 2), 0xF0u);
    uint32_t bm = mem.newPtr(14u, true);
    mem.write32(bm + 0u, maskBits);
    mem.write16(bm + 4u, 2u);
    mem.writeRect(bm + 6u, {0, 0, 4, 8});
    call("SetPortBits", {bm});
    EXPECT_EQ(mem.read32(maskPort + 2u), maskBits);
    EXPECT_EQ(mem.read16(maskPort + 6u), 2u);

    // CopyMask an 8x4 solid source (index 7) onto destination (index 3) using maskPort->portBits
    uint32_t srcBuf = mem.newPtr(8u * 4u, true);
    uint32_t dstBuf = mem.newPtr(8u * 4u, true);
    for (uint32_t i = 0; i < 32u; ++i) { mem.write8(srcBuf + i, 7u); mem.write8(dstBuf + i, 3u); }
    uint32_t srcPM = tb.colorQD().newPixMap();
    uint32_t dstPM = tb.colorQD().newPixMap();
    uint32_t sp = mem.derefHandle(srcPM), dp = mem.derefHandle(dstPM);
    mem.write32(sp + 0u, srcBuf); mem.write16(sp + 4u, 0x8008u); mem.writeRect(sp + 6u, {0, 0, 4, 8}); mem.write16(sp + 32u, 8u);
    mem.write32(dp + 0u, dstBuf); mem.write16(dp + 4u, 0x8008u); mem.writeRect(dp + 6u, {0, 0, 4, 8}); mem.write16(dp + 32u, 8u);
    uint32_t srcBox = mem.newPtr(8u, true); mem.write32(srcBox, srcPM); mem.write16(srcBox + 4u, 0xC000u);
    uint32_t dstBox = mem.newPtr(8u, true); mem.write32(dstBox, dstPM); mem.write16(dstBox + 4u, 0xC000u);
    uint32_t rectP  = mem.newPtr(8u, true); mem.writeRect(rectP, {0, 0, 4, 8});
    call("CopyMask", {srcBox, maskPort + 2u, dstBox, rectP, rectP, rectP});
    EXPECT_EQ(mem.read8(dstBuf + 0u), 7u);
    EXPECT_EQ(mem.read8(dstBuf + 3u), 7u);
    EXPECT_EQ(mem.read8(dstBuf + 4u), 3u);
    EXPECT_EQ(mem.read8(dstBuf + 7u), 3u);
    call("ClosePort", {maskPort});
}

TEST(PPCToolboxTest, HardwareDacFadePixPatResourceAndSprint36CFMParity) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().setDepth(tb.colorQD().mainGDevice(), 8, 0, 0);
    auto stub = [&](const char* lib, const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub(lib, sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub("InterfaceLib", sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // 1. PBControlSync(cscSetEntries = 3) updates hardware RAMDAC without clobbering logical pmTable!
    uint32_t origIdx = tb.colorQD().color2Index({0xFFFFu, 0x0000u, 0x0000u});
    uint32_t tbl = mem.newPtr(256u * 8u, true); // all black ColorSpec entries
    uint32_t vdSet = mem.newPtr(8u, true);
    mem.write32(vdSet + 0u, tbl);
    mem.write16(vdSet + 4u, 0u);
    mem.write16(vdSet + 6u, 255u);
    uint32_t pb = mem.newPtr(64u, true);
    mem.write16(pb + 26u, 3u); // cscSetEntries
    mem.write32(pb + 28u, vdSet);
    EXPECT_EQ(static_cast<int16_t>(call("PBControlSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.clutRGBA()[0], 0xFF000000u); // hardware DAC faded to black
    EXPECT_EQ(mem.clutRGBA()[10], 0xFF000000u);
    EXPECT_EQ(tb.colorQD().color2Index({0xFFFFu, 0x0000u, 0x0000u}), origIdx); // logical ColorTable preserved!

    // 2. instantiatePixPatResource unpacks self-relative 'ppat' offsets into real RAM handles
    uint32_t resH = mem.newHandle(28u + 50u + 16u + 4u, true); // header + PixMap + 2-entry CTab + 2x2x8px data
    uint32_t rp = mem.derefHandle(resH);
    mem.write16(rp + 0u, 1u);   // patType = indexed color
    mem.write32(rp + 2u, 28u);  // patMapOffset
    mem.write32(rp + 6u, 94u);  // patDataOffset
    mem.write16(rp + 28u + 4u, 0x8002u); // rowBytes = 2
    mem.writeRect(rp + 28u + 6u, {0, 0, 2, 2});
    mem.write16(rp + 28u + 32u, 8u);     // pixelSize = 8
    mem.write32(rp + 28u + 42u, 78u);    // pmTableOffset
    mem.write16(rp + 78u + 6u, 1u);      // ctSize = 1 (2 entries)
    mem.write16(rp + 78u + 8u + 2u, 0xFFFFu); // entry 0 red
    mem.write8(rp + 94u, 0u);
    uint32_t ppH = tb.colorQD().instantiatePixPatResource(resH);
    ASSERT_NE(ppH, 0u);
    uint32_t pp = mem.derefHandle(ppH);
    EXPECT_EQ(mem.read16(pp + 0u), 1u);
    EXPECT_NE(mem.read32(pp + 2u), 28u);
    EXPECT_NE(mem.read32(pp + 6u), 94u);
    uint32_t pm = mem.derefHandle(mem.read32(pp + 2u));
    ASSERT_NE(pm, 0u);
    EXPECT_NE(mem.read32(pm + 42u), 78u);

    // 3. Marathon/Civ2/Glider/CarbonLib InterfaceLib + StdCLib parity checks
    uint32_t s1 = call("GetCTSeed", {});
    uint32_t s2 = call("GetCTSeed", {});
    EXPECT_GT(s2, s1);
    EXPECT_EQ(static_cast<int16_t>(call("GetSysFont", {}) & 0xFFFFu), FONT_CHICAGO);
    EXPECT_GE(static_cast<int16_t>(call("GetMBarHeight", {}) & 0xFFFFu), 20);
    EXPECT_EQ(static_cast<int16_t>(call("GetSysDirection", {}) & 0xFFFFu), 0);
    EXPECT_NE(call("LMGetGrayRgn", {}), 0u);
    EXPECT_NE(call("NGetTrapAddress", {0xA89Fu}), 0u);
    EXPECT_NE(call("GetDrvQHdr", {}), 0u);
    EXPECT_EQ(static_cast<int16_t>(call("CrsrDevNextDevice", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(pb), 0u);
    EXPECT_EQ(static_cast<int16_t>(call("PBFlushVolSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("PBFlushFileSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("PBStatusSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("SetVol", {0u, 0u}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("HSetVol", {0u, 0u, 42u}) & 0xFFFFu), 0);
    EXPECT_EQ(call("LMGetCurDirStore", {}), 42u);
    call("SetA5", {0x12340000u});
    EXPECT_EQ(call("SetCurrentA5", {}), 0x12340000u);
    call("SetSoundVol", {5u});
    uint32_t volOut = mem.newPtr(4u, true);
    call("GetSoundVol", {volOut});
    EXPECT_EQ(mem.read16(volOut), 5u);
    uint32_t env = mem.newPtr(128u, true);
    EXPECT_EQ(cpu.callTVector(stub("StdCLib", "__setjmp"), &env, 1u), 0u);
    uint32_t bits = mem.newPtr(14u, true);
    cpu.callTVector(stub("CarbonLib", "GetQDGlobalsScreenBits"), &bits, 1u);
    EXPECT_EQ(mem.read32(bits + 0u), mem.activeScreenBase());
    EXPECT_EQ(cpu.callTVector(stub("CarbonLib", "GetDialogWindow"), &bits, 1u), bits);
    uint32_t mH = call("NewMenu", {10u, 0u});
    uint32_t strP = mem.newPtr(16u, true);
    mem.writePString(strP, "Open/O");
    call("AppendMenu", {mH, strP});
    uint32_t cmdOut = mem.newPtr(4u, true);
    call("GetItemCmd", {mH, 1u, cmdOut});
    EXPECT_EQ(mem.read16(cmdOut), static_cast<uint16_t>('O'));
    uint32_t vbl = mem.newPtr(16u, true);
    EXPECT_EQ(static_cast<int16_t>(call("SlotVInstall", {vbl, 9u}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("SlotVRemove", {vbl, 9u}) & 0xFFFFu), 0);
    uint32_t fmOut = call("FMSwapFont", {pb});
    EXPECT_NE(fmOut, 0u);
    EXPECT_EQ(mem.read8(fmOut + 14u), 9u);
}

TEST(PPCToolboxTest, Sprint37SoundVersionGestaltAndFileSystemParity) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    auto stubLib = [&](const char* lib, const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub(lib, sym, nullptr, &tv);
        return tv;
    };
    auto callLib = [&](const char* lib, const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stubLib(lib, sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        return callLib("InterfaceLib", sym, args);
    };

    // 1. SndSoundManagerVersion hidden r3 struct-return pointer ABI (DOOM I & Warcraft I PPC)
    uint32_t verOut = mem.newPtr(8u, true);
    mem.write32(verOut, 0xDEADBEEFu);
    uint32_t verRet = call("SndSoundManagerVersion", {verOut});
    EXPECT_EQ(verRet, 0x03208000u);
    EXPECT_EQ(mem.read32(verOut), 0x03208000u);

    // 2. Gestalt('qdrw') bit 0 (gestaltHasColor) & Gestalt('vers')
    uint32_t resp = mem.newPtr(8u, true);
    EXPECT_EQ(static_cast<int16_t>(call("Gestalt", {fourCC("qdrw"), resp}) & 0xFFFFu), 0);
    EXPECT_NE(mem.read32(resp) & 1u, 0u);
    EXPECT_EQ(static_cast<int16_t>(call("Gestalt", {fourCC("vers"), resp}) & 0xFFFFu), 0);
    EXPECT_GE(mem.read32(resp), 1u);

    // 3. NewString, PBHCreateSync, PBHSetFInfoSync, PBWriteSync, PBReadSync, PBGetEOFSync, PBCloseSync
    uint32_t strPtr = mem.newPtr(32u, true);
    mem.writePString(strPtr, "HelloS37");
    uint32_t sh = call("NewString", {strPtr});
    ASSERT_NE(sh, 0u);
    EXPECT_EQ(mem.readPString(mem.derefHandle(sh)), "HelloS37");

    uint32_t pb = mem.newPtr(128u, true);
    uint32_t nameP = mem.newPtr(64u, true);
    mem.writePString(nameP, "s37test.dat");
    mem.write32(pb + 18u, nameP);
    mem.write16(pb + 22u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48u, static_cast<uint32_t>(tb.vfs().appDirID()));
    EXPECT_EQ(static_cast<int16_t>(call("PBHCreateSync", {pb}) & 0xFFFFu), 0);
    mem.write32(pb + 32u, fourCC("TEXT"));
    mem.write32(pb + 36u, fourCC("S37!"));
    EXPECT_EQ(static_cast<int16_t>(call("PBHSetFInfoSync", {pb}) & 0xFFFFu), 0);

    // Open, write, rewind, read back via PBHOpenDFSync / PBWriteSync / PBReadSync / PBGetEOFSync / PBCloseSync
    mem.write8(pb + 27u, 3u); // fsRdWrPerm
    EXPECT_EQ(static_cast<int16_t>(call("PBHOpenDFSync", {pb}) & 0xFFFFu), 0);
    uint16_t ref = mem.read16(pb + 24u);
    ASSERT_NE(ref, 0u);
    uint32_t wBuf = mem.newPtr(16u, true);
    const char payload[] = "ClassicMac37";
    mem.writeBytes(wBuf, payload, 12u);
    mem.write32(pb + 32u, wBuf);
    mem.write32(pb + 36u, 12u);
    mem.write16(pb + 44u, 1u); // fsFromStart
    mem.write32(pb + 46u, 0u);
    EXPECT_EQ(static_cast<int16_t>(call("PBWriteSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(pb + 40u), 12u);
    EXPECT_EQ(static_cast<int16_t>(call("PBGetEOFSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(pb + 28u), 12u);
    uint32_t rBuf = mem.newPtr(16u, true);
    mem.write32(pb + 32u, rBuf);
    mem.write32(pb + 36u, 12u);
    mem.write16(pb + 44u, 1u);
    mem.write32(pb + 46u, 0u);
    EXPECT_EQ(static_cast<int16_t>(call("PBReadSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(pb + 40u), 12u);
    char got[13] = {};
    mem.readBytes(rBuf, got, 12u);
    EXPECT_STREQ(got, "ClassicMac37");
    EXPECT_EQ(static_cast<int16_t>(call("PBCloseSync", {pb}) & 0xFFFFu), 0);

    // 4. dirID == 2 -> appDirID fallback & relative-colon subdir fallback (Warcraft I & II PPC)
    int32_t subDirID = 0;
    ASSERT_EQ(tb.vfs().createDir(MacVFS::DEFAULT_VREFNUM, tb.vfs().appDirID(), "Demo Data", subDirID), 0);
    ASSERT_EQ(tb.vfs().createFile(MacVFS::DEFAULT_VREFNUM, subDirID, "MAIN.WAR", fourCC("DATA"), fourCC("WC2!")), 0);
    uint32_t spec = mem.newPtr(72u, true);
    uint32_t relName = mem.newPtr(64u, true);
    mem.writePString(relName, "Demo Data:MAIN.WAR");
    EXPECT_EQ(static_cast<int16_t>(call("FSMakeFSSpec", {static_cast<uint32_t>(MacVFS::DEFAULT_VREFNUM),
              static_cast<uint32_t>(tb.vfs().appDirID()), relName, spec}) & 0xFFFFu), 0);
    mem.write16(spec + 0u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(spec + 2u, 2u);
    mem.writePString(spec + 6u, "Demo Data:MAIN.WAR");
    uint32_t refOut = mem.newPtr(4u, true);
    EXPECT_EQ(static_cast<int16_t>(call("FSpOpenDF", {spec, 1u, refOut}) & 0xFFFFu), 0);
    EXPECT_NE(mem.read16(refOut), 0u);
    call("FSClose", {mem.read16(refOut)});

    // 5. PBHGetVInfoSync ioVolIndex > 1 -> nsvErr (-35) & PBHGetFInfoSync ioFDirIndex enumeration
    mem.write16(pb + 28u, 2u);
    EXPECT_EQ(static_cast<int16_t>(call("PBHGetVInfoSync", {pb}) & 0xFFFFu), -35);
    mem.write16(pb + 28u, 1u);
    mem.write32(pb + 48u, static_cast<uint32_t>(subDirID));
    EXPECT_EQ(static_cast<int16_t>(call("PBHGetFInfoSync", {pb}) & 0xFFFFu), 0);
    mem.write16(pb + 28u, 99u);
    EXPECT_EQ(static_cast<int16_t>(call("PBHGetFInfoSync", {pb}) & 0xFFFFu), MacVFS::fnfErr);

    // 6. Communications Toolbox, Sound Input & CarbonLib getters
    EXPECT_EQ(static_cast<int16_t>(call("InitCTBUtilities", {}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("InitCRM", {}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("InitCM", {}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("SPBOpenDevice", {0u, 0u, refOut}) & 0xFFFFu), -227);
    EXPECT_EQ(static_cast<int16_t>(call("SPBGetDeviceInfo", {1u, 0u, 0u}) & 0xFFFFu), -220);
    EXPECT_EQ(static_cast<int16_t>(call("SPBCloseDevice", {1u}) & 0xFFFFu), 0);
    uint32_t patOut = mem.newPtr(8u, true);
    callLib("CarbonLib", "GetQDGlobalsGray", {patOut});
    EXPECT_EQ(mem.read8(patOut), QuickDraw::PAT_GRAY[0]);
    callLib("CarbonLib", "GetQDGlobalsWhite", {patOut});
    EXPECT_EQ(mem.read8(patOut), QuickDraw::PAT_WHITE[0]);
    EXPECT_EQ(callLib("CarbonLib", "QDIsPortBuffered", {0u}) & 0xFFu, 0u);
    EXPECT_GE(static_cast<int16_t>(callLib("CarbonLib", "GetPixDepth", {0u}) & 0xFFFFu), 8);
    uint32_t stRect = mem.newPtr(8u, true);
    callLib("CarbonLib", "GetWindowStandardState", {0u, stRect});
    EXPECT_GT(mem.readRect(stRect).width(), 0);
    callLib("CarbonLib", "GetWindowUserState", {0u, stRect});
    EXPECT_GT(mem.readRect(stRect).width(), 0);
    call("SetToolboxTrapAddress", {0u, 0xA89Fu});
    call("SetGrowZone", {0u});
    call("InitZone", {0u, 0u, 0u, 0u});
}

TEST(PPCToolboxTest, Sprint37DialogCNTLVisibilityHideShowFindAndCustomNFNT) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().setDepth(tb.colorQD().mainGDevice(), 8, 0, 0);
    auto stub = [&](const char* sym) {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        return tv;
    };
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) {
        std::vector<uint32_t> v(args);
        return cpu.callTVector(stub(sym), v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()));
    };

    // Build clean-room ResourceFork with DLOG/DITL/CNTL + custom FOND/NFNT + 'cfrg'
    ResourceFork rf;
    // CNTL 500: pushbutton "Play"
    std::vector<uint8_t> cntl(28u, 0u);
    cntl[8] = 0; cntl[9] = 0;     // value
    cntl[12] = 0; cntl[13] = 0;   // min
    cntl[14] = 0; cntl[15] = 1;   // max
    cntl[16] = 0; cntl[17] = 0;   // procID = pushButProc (0)
    cntl[22] = 4;                 // title len
    cntl[23] = 'P'; cntl[24] = 'l'; cntl[25] = 'a'; cntl[26] = 'y';
    rf.addOrReplaceResource(fourCC("CNTL"), 500, cntl, "Play");
    // DITL 500: 1 item (type=7 resCtrl -> CNTL 500) at (20, 20, 44, 100)
    std::vector<uint8_t> ditl = {
        0, 0,             // count - 1 = 0 (1 item)
        0, 0, 0, 0,       // placeholder handle
        0, 20, 0, 20,     // top, left
        0, 44, 0, 100,    // bottom, right
        7, 2,             // resCtrl (7), dataLen = 2
        1, 0xF4           // CNTL id 500
    };
    rf.addOrReplaceResource(fourCC("DITL"), 500, ditl, "");
    // DLOG 500: invisible initially (vis=0)
    std::vector<uint8_t> dlog(20u, 0u);
    dlog[0] = 0; dlog[1] = 60; dlog[2] = 0; dlog[3] = 80;
    dlog[4] = 0; dlog[5] = 180; dlog[6] = 1; dlog[7] = 24;
    dlog[8] = 0; dlog[9] = 5;   // movableDBoxProc
    dlog[10] = 0;               // visible = false
    dlog[18] = 1; dlog[19] = 0xF4; // DITL 500
    rf.addOrReplaceResource(fourCC("DLOG"), 500, dlog, "");

    // Custom FOND 32001 ("CardTest") pointing to NFNT 24001 with a solid 4x4 glyph for 'A'
    std::vector<uint8_t> fond(60u, 0u);
    fond[52] = 0; fond[53] = 0;     // 1 assoc entry (count - 1 = 0)
    fond[54] = 0; fond[55] = 12;    // size 12
    fond[56] = 0; fond[57] = 0;     // plain style
    fond[58] = 0x5D; fond[59] = 0xC1; // NFNT id 24001
    rf.addOrReplaceResource(fourCC("FOND"), 32001, fond, "CardTest");

    // NFNT 24001: first='A' (65), last='A' (65), fRectH=4, rowWords=1, glyph width=4 solid 0xF000
    std::vector<uint8_t> nfnt;
    auto push16 = [&](uint16_t v) { nfnt.push_back(static_cast<uint8_t>(v >> 8)); nfnt.push_back(static_cast<uint8_t>(v & 0xFFu)); };
    push16(0x9001u); // fontType
    push16(65u);     // firstChar 'A'
    push16(65u);     // lastChar 'A'
    push16(4u);      // widMax
    push16(0u);      // kernMax
    push16(0u);      // nDescent
    push16(4u);      // fRectWidth
    push16(4u);      // fRectHeight
    push16(12u);     // owTLoc (byte 16 + 12*2 = 40)
    push16(4u);      // ascent
    push16(0u);      // descent
    push16(0u);      // leading
    push16(1u);      // rowWords
    // bitImage: 4 rows * 2 bytes (byte 26..33)
    for (int y = 0; y < 4; ++y) push16(0xF000u);
    // locTable: 3 entries (byte 34..39)
    push16(0u); push16(4u); push16(4u);
    // owTable: 2 entries (byte 40..43)
    nfnt.push_back(0u); nfnt.push_back(5u); // offset=0, width=5 for 'A'
    nfnt.push_back(0xFFu); nfnt.push_back(0xFFu);
    rf.addOrReplaceResource(fourCC("NFNT"), 24001, nfnt, "");

    // Minimal Joy!peff main fragment (no-op blr) + identical sub-fragment "SubLib" in data fork
    std::vector<uint8_t> pef;
    auto push16Pef = [&](uint16_t v) {
        pef.push_back(static_cast<uint8_t>(v >> 8));
        pef.push_back(static_cast<uint8_t>(v & 0xFFu));
    };
    auto push32 = [&](uint32_t v) {
        pef.push_back(static_cast<uint8_t>(v >> 24));
        pef.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
        pef.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        pef.push_back(static_cast<uint8_t>(v & 0xFFu));
    };
    push32(fourCC("Joy!")); push32(fourCC("peff")); push32(fourCC("pwpc")); push32(1u);
    push32(0u); push32(0u); push32(0u); push32(0u);
    push16Pef(2u); push16Pef(1u); push32(0u);
    // Section 0 @ offset 96 (4 bytes: blr)
    push32(0xFFFFFFFFu); push32(0u); push32(4u); push32(4u); push32(4u); push32(96u);
    pef.push_back(0u); pef.push_back(2u); pef.push_back(0u); pef.push_back(0u);
    // Section 1 (loader) @ offset 100 (56 bytes header, mainSection=0, mainOffset=0)
    push32(0xFFFFFFFFu); push32(0u); push32(56u); push32(56u); push32(56u); push32(100u);
    pef.push_back(4u); pef.push_back(2u); pef.push_back(0u); pef.push_back(0u);
    push32(0x4E800020u); // blr
    // Loader header (56 bytes)
    push32(0u); push32(0u); // mainSection = 0, mainOffset = 0
    push32(0xFFFFFFFFu); push32(0u); // initSection = -1
    push32(0xFFFFFFFFu); push32(0u); // termSection = -1
    push32(0u); push32(0u); // numImportedLibraries, numTotalImportedSymbols
    push32(0u); push32(0u); // numRelocSections, relocInstrOffset
    push32(56u); push32(56u); // loaderStringsOffset, exportHashOffset
    push32(0u); push32(0u); // exportHashTablePower, numExportedSymbols

    // Add 'cfrg' containing 2 members: main app "MainApp" + sub-fragment "SubLib" (like FATCarbon 1.3)
    std::vector<uint8_t> cfrg(32u, 0u);
    cfrg[8] = 0; cfrg[9] = 0; cfrg[10] = 0; cfrg[11] = 1; // version 1
    cfrg[28] = 0; cfrg[29] = 0; cfrg[30] = 0; cfrg[31] = 2; // 2 members
    auto appendCfrgMember = [&](uint8_t usage, const char* nm) {
        size_t nlen = std::strlen(nm);
        std::vector<uint8_t> memRec(42u + 1u + nlen, 0u);
        uint32_t arch = fourCC("pwpc");
        memRec[0] = static_cast<uint8_t>(arch >> 24); memRec[1] = static_cast<uint8_t>(arch >> 16);
        memRec[2] = static_cast<uint8_t>(arch >> 8);  memRec[3] = static_cast<uint8_t>(arch);
        memRec[22] = usage;
        memRec[23] = 1; // where = dataFork (1)
        uint32_t mlen = static_cast<uint32_t>(pef.size());
        memRec[28] = static_cast<uint8_t>(mlen >> 24); memRec[29] = static_cast<uint8_t>(mlen >> 16);
        memRec[30] = static_cast<uint8_t>(mlen >> 8);  memRec[31] = static_cast<uint8_t>(mlen);
        memRec[40] = 0; memRec[41] = static_cast<uint8_t>(memRec.size());
        memRec[42] = static_cast<uint8_t>(nlen);
        std::memcpy(&memRec[43], nm, nlen);
        cfrg.insert(cfrg.end(), memRec.begin(), memRec.end());
    };
    appendCfrgMember(1u, "MainApp");
    appendCfrgMember(0u, "SubLib");
    rf.addOrReplaceResource(fourCC("cfrg"), 0, cfrg, "");

    std::string err;
    ASSERT_TRUE(tb.launchApplication("S37Test", pef, rf, err)) << err;

    // 1. Test GetSharedLibrary loading 'cfrg' sub-fragment "SubLib" (Klondike FATCarbon 1.3)
    uint32_t libName = mem.newPtr(16u, true);
    mem.writePString(libName, "SubLib");
    uint32_t connOut = mem.newPtr(8u, true);
    uint32_t mainOut = mem.newPtr(8u, true);
    EXPECT_EQ(static_cast<int16_t>(call("GetSharedLibrary", {libName, fourCC("pwpc"), 1u, connOut, mainOut, 0u}) & 0xFFFFu), 0);
    EXPECT_GE(mem.read32(connOut), 2u);
    EXPECT_NE(mem.read32(mainOut), 0u);

    // 2. Test GetFNum + CharWidth + DrawChar with custom FOND/NFNT (Klondike suit pips)
    uint32_t fnStr = mem.newPtr(16u, true);
    mem.writePString(fnStr, "CardTest");
    uint32_t fnumOut = mem.newPtr(4u, true);
    call("GetFNum", {fnStr, fnumOut});
    EXPECT_EQ(static_cast<int16_t>(mem.read16(fnumOut)), 32001);
    call("TextFont", {32001u});
    call("TextSize", {12u});
    EXPECT_EQ(static_cast<int16_t>(call("CharWidth", {'A'}) & 0xFFFFu), 5);
    call("MoveTo", {10u, 20u});
    call("DrawChar", {'A'});

    // 3. Test hidden dialog SetControlValue does NOT leak, ShowWindow + UpdateDialog draws CNTL, FindDialogItem/HideDialogItem/ShowDialogItem
    uint32_t dlg = call("GetNewDialog", {500u, 0u, 0xFFFFFFFFu});
    ASSERT_NE(dlg, 0u);
    uint32_t typeOut = mem.newPtr(4u, true), hOut = mem.newPtr(4u, true), rOut = mem.newPtr(8u, true);
    call("GetDialogItem", {dlg, 1u, typeOut, hOut, rOut});
    uint32_t ctrlH = mem.read32(hOut);
    ASSERT_NE(ctrlH, 0u);
    call("SetControlValue", {ctrlH, 1u});
    EXPECT_EQ(static_cast<int16_t>(call("FindDialogItem", {dlg, (30u << 16) | 40u}) & 0xFFFFu), 0);
    EXPECT_EQ(static_cast<int16_t>(call("FindDialogItem", {dlg, (5u << 16) | 5u}) & 0xFFFFu), -1);
    call("HideDialogItem", {dlg, 1u});
    EXPECT_EQ(static_cast<int16_t>(call("FindDialogItem", {dlg, (30u << 16) | 40u}) & 0xFFFFu), -1);
    call("ShowDialogItem", {dlg, 1u});
    EXPECT_EQ(static_cast<int16_t>(call("FindDialogItem", {dlg, (30u << 16) | 40u}) & 0xFFFFu), 0);
    call("ShowHide", {dlg, 1u});
    call("UpdateDialog", {dlg, 0u});
    call("DisposeDialog", {dlg});
    EXPECT_EQ(call("LMGetWindowList", {}), 0u);
}

TEST(PPCToolboxTest, SpacewardHoParityImportsWindowListAndCallbackSafety) {
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);
    tb.colorQD().initMainDevice(640, 480, 8);

    // Build a minimal resource fork containing STR# #200 for getindstring
    ResourceFork rf;
    std::vector<uint8_t> strList = {0x00, 0x02, 5, 'H', 'e', 'l', 'l', 'o', 4, '4', '2', '0', '1'};
    rf.addOrReplaceResource(fourCC("STR#"), 200, strList, "");
    tb.vfs().initApplication("ParityTest", rf, {});

    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) -> uint32_t {
        uint32_t tv = 0;
        tb.registerImportStub("InterfaceLib", sym, nullptr, &tv);
        std::vector<uint32_t> av(args);
        return cpu.callTVector(tv, av.data(), static_cast<uint32_t>(av.size()));
    };

    // 1. OffscreenVersion, LMGetSFSaveDisk / LMSetSFSaveDisk, getindstring, stringtonum, numtostring
    EXPECT_EQ(call("OffscreenVersion", {}), 0x00000130u);
    EXPECT_EQ(static_cast<int16_t>(call("LMGetSFSaveDisk", {}) & 0xFFFFu), 1);
    call("LMSetSFSaveDisk", {2u});
    EXPECT_EQ(static_cast<int16_t>(call("LMGetSFSaveDisk", {}) & 0xFFFFu), 2);

    uint32_t cBuf = mem.newPtr(64u, true);
    uint32_t numOut = mem.newPtr(8u, true);
    call("getindstring", {cBuf, 200u, 2u});
    char got[16]{};
    mem.readBytes(cBuf, got, 5u);
    EXPECT_STREQ(got, "4201");
    call("stringtonum", {cBuf, numOut});
    EXPECT_EQ(static_cast<int32_t>(mem.read32(numOut)), 4201);
    call("numtostring", {static_cast<uint32_t>(-987), cBuf});
    mem.readBytes(cBuf, got, 5u);
    EXPECT_STREQ(got, "-987");

    // 2. StandardPutFile populates 88-byte StandardFileReply + PBLockRangeSync / PBUnlockRangeSync
    uint32_t defName = mem.newPtr(32u, true);
    mem.writePString(defName, "Milky Way");
    uint32_t reply = mem.newPtr(88u, true);
    call("StandardPutFile", {0u, defName, reply});
    EXPECT_EQ(mem.read8(reply + 0u), 1u); // sfGood
    EXPECT_EQ(mem.readPString(reply + 12u), "Milky Way");

    uint32_t pb = mem.newPtr(64u, true);
    mem.write32(pb + 36u, 512u);
    EXPECT_EQ(static_cast<int16_t>(call("PBLockRangeSync", {pb}) & 0xFFFFu), 0);
    EXPECT_EQ(mem.read32(pb + 40u), 512u);
    EXPECT_EQ(static_cast<int16_t>(call("PBUnlockRangeSync", {pb}) & 0xFFFFu), 0);

    // 3. PackBits / UnpackBits round-trip
    uint32_t rawBuf = mem.newPtr(32u, true);
    uint32_t pkBuf  = mem.newPtr(64u, true);
    uint32_t outBuf = mem.newPtr(32u, true);
    uint32_t srcPP  = mem.newPtr(4u, true);
    uint32_t dstPP  = mem.newPtr(4u, true);
    const uint8_t sample[12] = {'A', 'A', 'A', 'A', 'A', 1, 2, 3, 'Z', 'Z', 'Z', 'Z'};
    mem.writeBytes(rawBuf, sample, 12u);
    mem.write32(srcPP, rawBuf);
    mem.write32(dstPP, pkBuf);
    call("PackBits", {srcPP, dstPP, 12u});
    EXPECT_GT(mem.read32(dstPP), pkBuf);
    mem.write32(srcPP, pkBuf);
    mem.write32(dstPP, outBuf);
    call("UnpackBits", {srcPP, dstPP, 12u});
    uint8_t unpacked[12]{};
    mem.readBytes(outBuf, unpacked, 12u);
    EXPECT_EQ(std::memcmp(sample, unpacked, 12u), 0);

    // 4. WindowRecord.nextWindow (+144) linked list & ShowWindow/HideWindow/ShowHide RAM visible (+110)
    uint32_t rPtr = mem.newPtr(8u, true);
    mem.writeRect(rPtr, {40, 40, 200, 240});
    uint32_t titleP = mem.newPtr(16u, true);
    mem.writePString(titleP, "W1");
    uint32_t w1 = call("NewCWindow", {0u, rPtr, titleP, 0u, 0u, 0xFFFFFFFFu, 1u, 0u});
    mem.writePString(titleP, "W2");
    uint32_t w2 = call("NewCWindow", {0u, rPtr, titleP, 1u, 0u, 0xFFFFFFFFu, 1u, 0u});
    ASSERT_NE(w1, 0u);
    ASSERT_NE(w2, 0u);
    EXPECT_EQ(mem.read8(w1 + 110u), 0u); // hidden in RAM
    EXPECT_EQ(mem.read8(w2 + 110u), 1u); // visible in RAM
    EXPECT_EQ(mem.read32(lm::WindowList), w2);
    EXPECT_EQ(mem.read32(w2 + 144u), w1); // w2->nextWindow == w1
    EXPECT_EQ(mem.read32(w1 + 144u), 0u);

    call("ShowWindow", {w1});
    EXPECT_EQ(mem.read8(w1 + 110u), 1u);
    call("HideWindow", {w1});
    EXPECT_EQ(mem.read8(w1 + 110u), 0u);
    call("ShowHide", {w1, 1u});
    EXPECT_EQ(mem.read8(w1 + 110u), 1u);

    call("SelectWindow", {w1});
    EXPECT_EQ(mem.read32(lm::WindowList), w1);
    EXPECT_EQ(mem.read32(w1 + 144u), w2);
    EXPECT_EQ(mem.read32(w2 + 144u), 0u);

    call("SendBehind", {w1, 0u});
    EXPECT_EQ(mem.read32(lm::WindowList), w2);
    EXPECT_EQ(mem.read32(w2 + 144u), w1);
    call("DisposeWindow", {w2});
    EXPECT_EQ(mem.read32(lm::WindowList), w1);
    EXPECT_EQ(mem.read32(w1 + 144u), 0u);
    call("DisposeWindow", {w1});
    EXPECT_EQ(mem.read32(lm::WindowList), 0u);

    // 5. PPCCPU::callTVector preserves non-volatile GPRs (r31) even if a callback hits maxCycles
    using namespace ppc_asm;
    uint32_t spinCode = mem.newPtr(16u, true);
    uint32_t spinTV   = mem.newPtr(8u, true);
    mem.write32(spinCode + 0u, li(31, 0x1234)); // clobber r31
    mem.write32(spinCode + 4u, b(0));           // infinite self-branch -> hits maxCycles
    mem.write32(spinTV + 0u, spinCode);
    mem.write32(spinTV + 4u, 0u);
    cpu.gpr[31] = 0xDEADBEEFu;
    cpu.callTVector(spinTV, nullptr, 0u, 32u);
    EXPECT_EQ(cpu.gpr[31], 0xDEADBEEFu);

    // 6. Tight TickCount spin-wait advances ticks so button-flash callbacks never deadlock
    uint32_t t0 = call("TickCount", {});
    uint32_t tAfter = t0;
    for (int i = 0; i < 40; ++i) tAfter = call("TickCount", {});
    EXPECT_GT(tAfter, t0);
    EXPECT_TRUE(tb.missingImports().empty());
}

TEST(PPCToolboxTest, ConfigurableMemoryProfileAndExtended32BitPPCRam) {
    Memory mem;
    QuickDraw qd(mem);
    PPCCPU cpu(mem);
    PPCToolbox tb(mem, cpu, qd);

    // 1. Default 24-bit classic profile caps at 8 MB and masks top address byte
    EXPECT_FALSE(mem.addressing32Bit());
    EXPECT_EQ(mem.extRamSize(), 0u);
    EXPECT_EQ(mem.totalLogicalRamBytes(), RAM_SIZE);
    EXPECT_EQ(mem.maskAddr(0x80020100u), 0x00020100u);
    EXPECT_EQ(mem.newPtr(8u * 1024u * 1024u, false), 0u);
    EXPECT_EQ(mem.lastMemErr(), -108);

    // 2. 32-bit clean 64 MB PowerPC profile allocates multi-MB contiguous Ptr & Handle in EXT_RAM
    MemoryProfile prof{};
    prof.addressing32Bit = true;
    prof.extHeapMB = 64u;
    prof.heapCapBytes = 0u;
    mem.configureMemoryProfile(prof);
    EXPECT_TRUE(mem.addressing32Bit());
    EXPECT_EQ(mem.extRamSize(), 64u * 1024u * 1024u);
    EXPECT_EQ(mem.totalLogicalRamBytes(), RAM_SIZE + 64u * 1024u * 1024u);
    EXPECT_GE(mem.maxBlock(), 64u * 1024u * 1024u);

    uint32_t bigPtr = mem.newPtr(16u * 1024u * 1024u, true);
    ASSERT_GE(bigPtr, EXT_RAM_BASE);
    EXPECT_EQ(mem.getPtrSize(bigPtr), 16u * 1024u * 1024u);
    mem.write32(bigPtr + 0x00F00000u, 0xCAFEBABEu);
    EXPECT_EQ(mem.read32(bigPtr + 0x00F00000u), 0xCAFEBABEu);

    uint32_t bigH = mem.newHandle(12u * 1024u * 1024u, false);
    ASSERT_NE(bigH, 0u);
    uint32_t bigHPtr = mem.derefHandle(bigH);
    ASSERT_GE(bigHPtr, EXT_RAM_BASE);
    mem.blockMove(bigPtr + 0x00F00000u, bigHPtr + 4096u, 4u);
    EXPECT_EQ(mem.read32(bigHPtr + 4096u), 0xCAFEBABEu);

    // 3. ColorQD & QuickDraw resolveHostPtr and PPCCPU execute/load/store seamlessly in EXT_RAM
    EXPECT_NE(mem.rawWritableSlice(bigPtr, 65536u), nullptr);
    using namespace ppc_asm;
    uint32_t code = bigPtr + 0x00100000u;
    uint32_t data = bigPtr + 0x00200000u;
    mem.write32(data, 0x11223344u);
    mem.write32(code + 0u, lwz(4, 0, 3));       // r4 = *(uint32_t*)r3
    mem.write32(code + 4u, addi(4, 4, 1));      // r4 += 1
    mem.write32(code + 8u, stw(4, 4, 3));       // *(uint32_t*)(r3 + 4) = r4
    mem.write32(code + 12u, blr());
    uint32_t tv = mem.newPtr(8u, true);
    mem.write32(tv + 0u, code);
    mem.write32(tv + 4u, 0u);
    uint32_t arg = data;
    cpu.callTVector(tv, &arg, 1u, 100u);
    EXPECT_EQ(mem.read32(data + 4u), 0x11223345u);

    // StripAddress / Gestalt('ram ') honor 32-bit clean profile
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) -> uint32_t {
        uint32_t stubAddr = 0u, tvAddr = 0u;
        tb.registerImportStub("InterfaceLib", sym, &stubAddr, &tvAddr);
        std::vector<uint32_t> v(args);
        return cpu.callTVector(tvAddr, v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()), 1000u);
    };
    EXPECT_EQ(call("StripAddress", {bigPtr}), bigPtr);
    uint32_t respPtr = mem.newPtr(4u, true);
    EXPECT_EQ(call("Gestalt", {fourCC("ram "), respPtr}), 0u);
    EXPECT_EQ(mem.read32(respPtr), mem.totalLogicalRamBytes());

    // 4. Per-app compatibility heap cap accurately enforces FreeMem/MaxBlock/memFullErr
    MemoryProfile capped{};
    capped.addressing32Bit = true;
    capped.extHeapMB = 32u;
    capped.heapCapBytes = 10u * 1024u * 1024u;
    mem.configureMemoryProfile(capped);
    EXPECT_LE(mem.freeMem(), 10u * 1024u * 1024u);
    EXPECT_LE(mem.maxBlock(), 10u * 1024u * 1024u);
    uint32_t okBlk = mem.newPtr(6u * 1024u * 1024u, false);
    EXPECT_GE(okBlk, EXT_RAM_BASE);
    EXPECT_EQ(mem.newPtr(6u * 1024u * 1024u, false), 0u);
    EXPECT_EQ(mem.lastMemErr(), -108);

    // 5. Stopping PPC application cleanly restores 24-bit 8 MB mode
    tb.stopApplication();
    EXPECT_FALSE(mem.addressing32Bit());
    EXPECT_EQ(mem.extRamSize(), 0u);
    EXPECT_EQ(mem.totalLogicalRamBytes(), RAM_SIZE);
}

TEST(PPCToolboxTest, Sprint40FlagshipToolboxAnd32BitBoundsFixes) {
    Memory mem;
    MemoryProfile prof{};
    prof.addressing32Bit = true;
    prof.extHeapMB = 64u;
    mem.configureMemoryProfile(prof);

    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCCPU cpu(mem);
    PPCToolbox tb(mem, cpu, qd);

    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) -> uint32_t {
        uint32_t stubAddr = 0u, tvAddr = 0u;
        tb.registerImportStub("InterfaceLib", sym, &stubAddr, &tvAddr);
        std::vector<uint32_t> v(args);
        return cpu.callTVector(tvAddr, v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()), 10000u);
    };

    // 1. Gestalt('fs  '), Gestalt('thds'), and Gestalt('snd ') return full Mac OS 7.5.5 bitmasks
    uint32_t resp = mem.newPtr(4u, true);
    ASSERT_EQ(call("Gestalt", {fourCC("fs  "), resp}), 0u);
    EXPECT_EQ(mem.read32(resp), 0x00000007u);
    ASSERT_EQ(call("Gestalt", {fourCC("thds"), resp}), 0u);
    EXPECT_EQ(mem.read32(resp), 0x00000007u);
    ASSERT_EQ(call("Gestalt", {fourCC("snd "), resp}), 0u);
    EXPECT_EQ(mem.read32(resp), 0x00001CFBu);

    // 2. GetProcessInformation populates processAppSpec (+56) with leaf filename (no subfolder slash)
    std::vector<uint8_t> dummyPef;
    ResourceFork dummyRf;
    tb.vfs().initApplication("Folder/SubApp", dummyRf, dummyPef);
    uint32_t psn = mem.newPtr(8u, true);
    mem.write32(psn + 4u, 2u);
    uint32_t info = mem.newPtr(64u, true);
    uint32_t namePtr = mem.newPtr(64u, true);
    uint32_t specPtr = mem.newPtr(72u, true);
    mem.write32(info + 0u, 60u);
    mem.write32(info + 4u, namePtr);
    mem.write32(info + 56u, specPtr);
    EXPECT_EQ(call("GetProcessInformation", {psn, info}), 0u);
    EXPECT_EQ(mem.read32(info + 32u), mem.totalLogicalRamBytes());
    EXPECT_EQ(static_cast<int16_t>(mem.read16(specPtr + 0u)), MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(specPtr + 2u)), tb.vfs().appDirID());
    EXPECT_EQ(mem.readPString(specPtr + 6u), "PPCApp");

    // 3. BlockMoveData safely ignores null src/dst without corrupting low RAM or stubs
    uint32_t srcBuf = mem.newPtr(16u, true);
    mem.write32(srcBuf, 0xDEADBEEFu);
    uint32_t sentinelBefore = mem.read32(0x00000000u);
    call("BlockMoveData", {srcBuf, 0u, 16u});
    EXPECT_EQ(mem.read32(0x00000000u), sentinelBefore);
    call("BlockMoveData", {0u, srcBuf, 16u});
    EXPECT_EQ(mem.read32(srcBuf), 0xDEADBEEFu);

    // 4. HSetVol / HGetVol / SetVol / FSMakeFSSpec / PBSetFPosSync / PBGetFPosSync / FSpDirCreate
    int32_t subDirID = 0;
    uint32_t dirSpec = mem.newPtr(72u, true);
    uint32_t outDirPtr = mem.newPtr(4u, true);
    mem.write16(dirSpec + 0u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(dirSpec + 2u, static_cast<uint32_t>(tb.vfs().appDirID()));
    mem.writePString(dirSpec + 6u, "Support", 63);
    EXPECT_EQ(call("FSpDirCreate", {dirSpec, 0u, outDirPtr}), 0u);
    subDirID = static_cast<int32_t>(mem.read32(outDirPtr));
    ASSERT_GT(subDirID, 0);

    int32_t fileId = 0;
    ASSERT_EQ(tb.vfs().createFile(MacVFS::DEFAULT_VREFNUM, subDirID, "LABELS.TXT", fourCC("TEXT"), fourCC("ttxt"), &fileId), 0);
    int16_t wf = 0;
    ASSERT_EQ(tb.vfs().openFork(MacVFS::DEFAULT_VREFNUM, subDirID, "LABELS.TXT", false, 2, wf), 0);
    const char kPayload[] = "0123456789ABCDEF";
    uint32_t act = 0, npos = 0;
    ASSERT_EQ(tb.vfs().writeFork(wf, reinterpret_cast<const uint8_t*>(kPayload), 16u, 1u, 0, act, npos), 0);
    tb.vfs().closeFork(wf);

    EXPECT_EQ(call("HSetVol", {0u, static_cast<uint32_t>(static_cast<int32_t>(MacVFS::DEFAULT_VREFNUM)), static_cast<uint32_t>(subDirID)}), 0u);
    uint32_t outV = mem.newPtr(2u, true), outD = mem.newPtr(4u, true);
    EXPECT_EQ(call("HGetVol", {0u, outV, outD}), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(outD)), subDirID);

    uint32_t nmPtr = mem.newPtr(32u, true);
    mem.writePString(nmPtr, "LABELS.TXT");
    uint32_t foundSpec = mem.newPtr(72u, true);
    EXPECT_EQ(call("FSMakeFSSpec", {0u, 0u, nmPtr, foundSpec}), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(foundSpec + 2u)), subDirID);

    uint32_t refPtr = mem.newPtr(2u, true);
    EXPECT_EQ(call("OpenDF", {nmPtr, static_cast<uint32_t>(static_cast<int32_t>(MacVFS::DEFAULT_VREFNUM)), refPtr}), 0u);
    uint16_t rfNum = mem.read16(refPtr);
    uint32_t pb = mem.newPtr(64u, true);
    mem.write16(pb + 24u, rfNum);
    mem.write16(pb + 44u, 1u); // fsFromStart
    mem.write32(pb + 46u, 10u);
    EXPECT_EQ(call("PBSetFPosSync", {pb}), 0u);
    EXPECT_EQ(mem.read32(pb + 46u), 10u);
    mem.write32(pb + 46u, 0u);
    EXPECT_EQ(call("PBGetFPosSync", {pb}), 0u);
    EXPECT_EQ(mem.read32(pb + 46u), 10u);
    call("FSClose", {rfNum});

    EXPECT_EQ(call("SetVol", {0u, static_cast<uint32_t>(static_cast<int32_t>(MacVFS::APP_WD_REFNUM))}), 0u);
    EXPECT_EQ(call("HGetVol", {0u, outV, outD}), 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(outD)), tb.vfs().appDirID());

    // 5. QD globals, MovePortTo/PortSize, GetRegionBounds, IUCompPString, SetEventMask, KeyTranslate, LMGetKbdType
    uint32_t patPtr = mem.newPtr(8u, true);
    EXPECT_NE(call("GetQDGlobalsBlack", {patPtr}), 0u);
    EXPECT_EQ(mem.read32(patPtr), 0xFFFFFFFFu);
    EXPECT_NE(call("GetQDGlobalsLightGray", {patPtr}), 0u);
    EXPECT_NE(call("GetQDGlobalsDarkGray", {patPtr}), 0u);
    call("SetEventMask", {0x0555u});
    EXPECT_EQ(mem.read16(0x0144u), 0x0555u);
    EXPECT_EQ(call("LMGetKbdType", {}), 2u);
    EXPECT_EQ(call("KeyTranslate", {0u, 0x0000u, 0u}), static_cast<uint32_t>('a'));
    EXPECT_EQ(call("KeyTranslate", {0u, 0x0200u, 0u}), static_cast<uint32_t>('A'));

    uint32_t s1 = mem.newPtr(16u, true), s2 = mem.newPtr(16u, true);
    mem.writePString(s1, "alpha");
    mem.writePString(s2, "BETA");
    EXPECT_LT(static_cast<int16_t>(call("IUCompPString", {s1, s2, 0u})), 0);

    // 6. SndSoundManagerVersion works when output pointer resides in EXT_RAM (> 8 MB)
    uint32_t extOut = mem.newPtr(10u * 1024u * 1024u, true);
    ASSERT_GE(extOut, EXT_RAM_BASE);
    call("SndSoundManagerVersion", {extOut});
    EXPECT_EQ(mem.read32(extOut), 0x03208000u);

    // 7. QuickTime / Navigation / AEObject / MathLib helpers
    uint32_t mvRef = mem.newPtr(2u, true);
    EXPECT_EQ(static_cast<int16_t>(call("OpenMovieFile", {dirSpec, mvRef, 1u})), -43);
    EXPECT_EQ(static_cast<int16_t>(call("CloseMovieFile", {0u})), 0);
    EXPECT_EQ(call("NavServicesCanRun", {}), 1u);
    EXPECT_EQ(call("AEObjectInit", {}), 0u);
    EXPECT_EQ(call("fesetround", {0u}), 0u);
    EXPECT_EQ(call("fetestexcept", {0u}), 0u);
    EXPECT_EQ(call("feclearexcept", {0u}), 0u);

    uint32_t decStr = mem.newPtr(16u, true), ixPtr = mem.newPtr(2u, true);
    uint32_t decBuf = mem.newPtr(24u, true), vpPtr = mem.newPtr(2u, true);
    mem.writeBytes(decStr, "-12.5", 6u);
    mem.write16(ixPtr, 0u);
    call("str2dec", {decStr, ixPtr, decBuf, vpPtr});
    EXPECT_EQ(mem.read16(vpPtr), 1u);
    EXPECT_EQ(mem.read8(decBuf), 1u);
    uint32_t stubD = 0u, tvD = 0u;
    tb.registerImportStub("MathLib", "dec2num", &stubD, &tvD);
    cpu.callTVector(tvD, &decBuf, 1u, 1000u);
    EXPECT_DOUBLE_EQ(cpu.fpr[1], -12.5);

    // 8. GetMemFragment rejects null/invalid buffer cleanly with cfragFragmentCorruptErr (-2809)
    uint32_t connOut = mem.newPtr(4u, true), mainOut = mem.newPtr(4u, true), errOut = mem.newPtr(64u, true);
    EXPECT_EQ(static_cast<int16_t>(call("GetMemFragment", {0u, 16u, 0u, 1u, connOut, mainOut, errOut})), -2809);
}

TEST(PPCToolboxTest, Sprint41PowerMulDivAndPaletteManager) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(320, 240, 8);
    PPCToolbox tb(mem, cpu, qd);

    auto mul   = [](uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 107u | (oe ? 512u : 0u), rc); };
    auto div64 = [](uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 331u | (oe ? 512u : 0u), rc); };
    auto divs  = [](uint32_t d, uint32_t a, uint32_t b, bool oe = false, bool rc = false) { return op31(d, a, b, 363u | (oe ? 512u : 0u), rc); };

    // 1. Disassembler coverage for POWER/MPC601 mul/div/divs
    EXPECT_NE(PPCCPU::disassemble(mul(6, 3, 4), 0).find("mul "), std::string::npos);
    EXPECT_NE(PPCCPU::disassemble(div64(7, 6, 5), 0).find("div "), std::string::npos);
    EXPECT_NE(PPCCPU::disassemble(divs(8, 3, 4), 0).find("divs "), std::string::npos);

    // 2. Real 64-bit mul/div sequence: 22050 * 1066624 / 100000 == 235190 rem 59200
    auto runSnippet = [&](uint32_t entry) {
        cpu.pc = entry;
        cpu.lr = PPCCPU::CALLBACK_RETURN_ADDR;
        cpu.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, 1000u);
    };
    uint32_t code = 0x060000u;
    emitProgram(mem, code, {
        mul(6, 3, 4, false, false),
        div64(7, 6, 5, false, false),
        mfspr(8, 0), // MQ remainder
        blr()
    });
    cpu.reset();
    cpu.gpr[3] = 22050u;
    cpu.gpr[4] = 1066624u;
    cpu.gpr[5] = 100000u;
    runSnippet(code);
    EXPECT_EQ(cpu.gpr[6], 5u);
    EXPECT_EQ(cpu.gpr[7], 235190u);
    EXPECT_EQ(cpu.gpr[8], 59200u);

    // 3. mulo overflow flags and signed negative mul
    emitProgram(mem, code, {
        mul(6, 3, 4, true, true),
        mfspr(9, 1), // XER
        mfspr(10, 0), // MQ
        blr()
    });
    cpu.reset();
    cpu.gpr[3] = 22050u;
    cpu.gpr[4] = 1066624u;
    runSnippet(code);
    EXPECT_NE(cpu.gpr[9] & 0x40000000u, 0u); // XER.OV set
    EXPECT_NE(cpu.gpr[9] & 0x80000000u, 0u); // XER.SO set
    EXPECT_EQ(cpu.gpr[10], 2044222720u); // (22050 * 1066624) & 0xFFFFFFFF

    cpu.reset();
    cpu.gpr[3] = 7u;
    cpu.gpr[4] = static_cast<uint32_t>(-9);
    runSnippet(code);
    EXPECT_EQ(cpu.gpr[6], 0xFFFFFFFFu);
    EXPECT_EQ(cpu.gpr[10], static_cast<uint32_t>(-63));
    EXPECT_EQ(cpu.gpr[9] & 0x40000000u, 0u); // XER.OV cleared
    EXPECT_NE(cpu.cr & 0x80000000u, 0u);     // CR0.LT set

    // 4. divo negative 64/32 and divide-by-zero overflow handling
    emitProgram(mem, code, {
        mtspr(0, 4), // MQ = low 32
        div64(7, 3, 5, true, true),
        mfspr(8, 0), // MQ = rem
        mfspr(9, 1), // XER
        blr()
    });
    int64_t negDividend = -10000000000LL;
    cpu.reset();
    cpu.gpr[3] = static_cast<uint32_t>(static_cast<uint64_t>(negDividend) >> 32);
    cpu.gpr[4] = static_cast<uint32_t>(negDividend);
    cpu.gpr[5] = 1500000000u;
    runSnippet(code);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[7]), -6);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[8]), -1000000000);
    EXPECT_EQ(cpu.gpr[9] & 0x40000000u, 0u);

    cpu.reset();
    cpu.gpr[3] = 1u;
    cpu.gpr[4] = 2u;
    cpu.gpr[5] = 0u;
    runSnippet(code);
    EXPECT_EQ(cpu.gpr[7], 0u);
    EXPECT_EQ(cpu.gpr[8], 0u);
    EXPECT_NE(cpu.gpr[9] & 0x40000000u, 0u);

    // 5. divs and divso (signed 32/32 + INT32_MIN / -1 overflow)
    emitProgram(mem, code, {
        divs(7, 3, 4, true, true),
        mfspr(8, 0),
        mfspr(9, 1),
        blr()
    });
    cpu.reset();
    cpu.gpr[3] = static_cast<uint32_t>(-29);
    cpu.gpr[4] = 6u;
    runSnippet(code);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[7]), -4);
    EXPECT_EQ(static_cast<int32_t>(cpu.gpr[8]), -5);
    EXPECT_EQ(cpu.gpr[9] & 0x40000000u, 0u);

    cpu.reset();
    cpu.gpr[3] = 0x80000000u;
    cpu.gpr[4] = 0xFFFFFFFFu;
    runSnippet(code);
    EXPECT_EQ(cpu.gpr[7], 0u);
    EXPECT_EQ(cpu.gpr[8], 0u);
    EXPECT_NE(cpu.gpr[9] & 0x40000000u, 0u);

    // 6. Palette Manager reserves slot 0 (white) and slot 255 (black) across Activate/Animate
    tb.colorQD().initMainDevice(320, 240, 8);
    auto call = [&](const char* sym, std::initializer_list<uint32_t> args) -> uint32_t {
        uint32_t stubAddr = 0u, tvAddr = 0u;
        tb.registerImportStub("InterfaceLib", sym, &stubAddr, &tvAddr);
        std::vector<uint32_t> v(args);
        return cpu.callTVector(tvAddr, v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()), 10000u);
    };
    uint32_t ctH = mem.newHandle(8u + 256u * 8u, true);
    uint32_t cp = mem.derefHandle(ctH);
    mem.write32(cp + 0u, 777u);
    mem.write16(cp + 4u, 0u);
    mem.write16(cp + 6u, 255u);
    for (int i = 0; i < 256; ++i) {
        uint32_t e = cp + 8u + static_cast<uint32_t>(i) * 8u;
        mem.write16(e + 0u, static_cast<uint16_t>(i));
        uint16_t r = (i == 0) ? 0x0000u : (i == 255 ? 0xFCFCu : (i == 12 ? 0x1111u : 0x3333u));
        uint16_t g = (i == 0) ? 0x0000u : (i == 255 ? 0xFCFCu : (i == 12 ? 0x8888u : 0x4444u));
        uint16_t b = (i == 0) ? 0x0000u : (i == 255 ? 0xFCFCu : (i == 12 ? 0x9999u : 0x5555u));
        mem.write16(e + 2u, r);
        mem.write16(e + 4u, g);
        mem.write16(e + 6u, b);
    }
    uint32_t win = mem.newPtr(170u, true);
    uint32_t palH = tb.colorQD().newPalette(256, ctH, 0x0004 /*pmAnimated*/, 0);
    ASSERT_NE(palH, 0u);
    call("SetPalette", {win, palH, 1u});
    call("ActivatePalette", {win});
    MacRGB16 outClut[256];
    int outCnt = 0;
    ASSERT_TRUE(tb.colorQD().readColorTable(tb.colorQD().mainClut(), outClut, outCnt));
    EXPECT_EQ(outClut[0].r, 0xFFFFu);
    EXPECT_EQ(outClut[0].g, 0xFFFFu);
    EXPECT_EQ(outClut[0].b, 0xFFFFu);
    EXPECT_EQ(outClut[255].r, 0x0000u);
    EXPECT_EQ(outClut[255].g, 0x0000u);
    EXPECT_EQ(outClut[255].b, 0x0000u);
    EXPECT_EQ(outClut[12].r, 0x1111u);

    uint32_t badWhite = mem.newPtr(6u, true);
    mem.write16(badWhite + 0u, 0xFFFFu); mem.write16(badWhite + 2u, 0xFFFFu); mem.write16(badWhite + 4u, 0xFFFFu);
    uint32_t badBlack = mem.newPtr(6u, true);
    mem.write16(badBlack + 0u, 0x0000u); mem.write16(badBlack + 2u, 0x0000u); mem.write16(badBlack + 4u, 0x0000u);
    call("AnimateEntry", {win, 0u, badBlack});
    call("AnimateEntry", {win, 255u, badWhite});
    call("AnimatePalette", {win, ctH, 0u, 0u, 256u});
    ASSERT_TRUE(tb.colorQD().readColorTable(tb.colorQD().mainClut(), outClut, outCnt));
    EXPECT_EQ(outClut[0].r, 0xFFFFu);
    EXPECT_EQ(outClut[255].r, 0x0000u);
    EXPECT_EQ(outClut[12].g, 0x8888u);
}

TEST(PPCToolboxTest, Sprint41ThreadsSetupSndAndDialogControls) {
    using namespace ppc_asm;
    Memory mem;
    PPCCPU cpu(mem);
    QuickDraw qd(mem);
    qd.setColorMode(true);
    qd.setDisplayMode(640, 480, 8);
    PPCToolbox tb(mem, cpu, qd);

    auto call = [&](const char* lib, const char* sym, std::initializer_list<uint32_t> args) -> uint32_t {
        uint32_t stubAddr = 0u, tvAddr = 0u;
        tb.registerImportStub(lib, sym, &stubAddr, &tvAddr);
        std::vector<uint32_t> v(args);
        return cpu.callTVector(tvAddr, v.empty() ? nullptr : v.data(), static_cast<uint32_t>(v.size()), 20000u);
    };

    // 1. SetupSndHeader + GetSoundHeaderOffset round-trip (stdSH 42B and extSH 84B)
    uint32_t sndMono = mem.newHandle(4u, true);
    uint32_t hdrLenP = mem.newPtr(2u, true);
    uint32_t offOutP = mem.newPtr(4u, true);
    EXPECT_EQ(static_cast<int16_t>(call("InterfaceLib", "SetupSndHeader",
        {sndMono, 1u, 22050u << 16, 8u, 0u, 60u, 1024u, hdrLenP})), 0);
    EXPECT_EQ(mem.read16(hdrLenP), 42u);
    uint32_t pm = mem.derefHandle(sndMono);
    EXPECT_EQ(mem.read16(pm + 0u), 1u);
    EXPECT_EQ(mem.read32(pm + 24u), 1024u);
    EXPECT_EQ(mem.read32(pm + 28u), 22050u << 16);
    EXPECT_EQ(mem.read8(pm + 40u), 0x00u); // stdSH
    EXPECT_EQ(mem.read8(pm + 41u), 60u);
    EXPECT_EQ(static_cast<int16_t>(call("InterfaceLib", "GetSoundHeaderOffset", {sndMono, offOutP})), 0);
    EXPECT_EQ(mem.read32(offOutP), 20u);

    uint32_t sndStereo = mem.newHandle(4u, true);
    EXPECT_EQ(static_cast<int16_t>(call("InterfaceLib", "SetupSndHeader",
        {sndStereo, 2u, 44100u << 16, 16u, 0u, 64u, 4096u, hdrLenP})), 0);
    EXPECT_EQ(mem.read16(hdrLenP), 84u);
    uint32_t ps = mem.derefHandle(sndStereo);
    EXPECT_EQ(mem.read32(ps + 24u), 2u);
    EXPECT_EQ(mem.read8(ps + 40u), 0xFFu); // extSH
    EXPECT_EQ(mem.read32(ps + 42u), 1024u); // 4096 / (2ch * 2B)
    EXPECT_EQ(mem.read16(ps + 68u), 16u);
    EXPECT_EQ(static_cast<int16_t>(call("InterfaceLib", "GetSoundHeaderOffset", {sndStereo, offOutP})), 0);
    EXPECT_EQ(mem.read32(offOutP), 20u);

    // 2. Dialog windowKind == dialogKind(2) + custom 0x3E84 push button rendering
    uint32_t boundsP = mem.newPtr(8u, true);
    mem.writeRect(boundsP, {60, 80, 220, 320});
    uint32_t titleP = mem.newPtr(32u, true);
    mem.writePString(titleP, "TestDlg");
    uint32_t itemsH = mem.newHandle(2u, true);
    mem.write16(mem.derefHandle(itemsH), 0xFFFFu);
    uint32_t dlg = call("InterfaceLib", "NewDialog", {0u, boundsP, titleP, 1u, 0u, 0xFFFFFFFFu, 0u, 0u, itemsH});
    ASSERT_NE(dlg, 0u);
    EXPECT_EQ(mem.read16(dlg + 108u), 2u); // dialogKind
    uint32_t btnRectP = mem.newPtr(8u, true);
    mem.writeRect(btnRectP, {100, 120, 122, 190});
    uint32_t btnTitleP = mem.newPtr(16u, true);
    mem.writePString(btnTitleP, "OK");
    uint32_t ctrl = call("InterfaceLib", "NewControl", {dlg, btnRectP, btnTitleP, 1u, 0u, 0u, 1u, 0x3E84u, 0u});
    ASSERT_NE(ctrl, 0u);

    // 3. Virtual Wings Pro imports
    call("InterfaceLib", "LMSetLastSPExtra", {0x12345678u});
    EXPECT_EQ(mem.read32(0x0B4Cu), 0x12345678u);
    call("InterfaceLib", "LMSetSysFontFam", {3u});
    EXPECT_EQ(mem.read16(0x0BA6u), 3u);
    call("InterfaceLib", "LMSetSysFontSize", {10u});
    EXPECT_EQ(mem.read16(0x0BA8u), 10u);
    uint32_t sA = mem.newPtr(16u, true), sB = mem.newPtr(16u, true);
    mem.writeBytes(sA, "Alpha", 5u);
    mem.writeBytes(sB, "ALPHA", 5u);
    EXPECT_EQ(static_cast<int16_t>(call("InterfaceLib", "IUMagPString", {sA, sB, 5u, 5u})), 0);
    mem.writeBytes(sB, "ALPHB", 5u);
    EXPECT_LT(static_cast<int16_t>(call("InterfaceLib", "IUMagPString", {sA, sB, 5u, 5u})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("AppearanceLib", "DrawThemeEditTextFrame", {btnRectP, 1u})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("AppearanceLib", "SetControlFontStyle", {ctrl, 0u})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpInit", {})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpSuspend", {})), 0);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpDevices_ActivateClass", {0u})), 0);
    uint32_t elListOut = mem.newPtr(4u, true);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpElementList_New", {0u, 0u, elListOut, 0u})), 0);
    EXPECT_NE(mem.read32(elListOut), 0u);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpElementList_AddElements", {mem.read32(elListOut), 0u, 0u, 0u})), 0);
    uint32_t elArr = mem.newPtr(8u, true);
    EXPECT_EQ(static_cast<int16_t>(call("InputSprocketLib", "ISpElement_NewVirtualFromNeeds", {2u, 0u, elArr, 0u})), 0);
    EXPECT_NE(mem.read32(elArr + 0u), 0u);
    EXPECT_NE(mem.read32(elArr + 4u), 0u);

    // 4. Genuine cooperative stack-switching ThreadsLib test via a live PEF app
    SyntheticPEFSpec spec;
    spec.imports = {
        {"ThreadsLib", "NewThread",               kPEFTVectorSymbol}, // TOC +16
        {"ThreadsLib", "YieldToAnyThread",        kPEFTVectorSymbol}, // TOC +20
        {"ThreadsLib", "ThreadCurrentStackSpace", kPEFTVectorSymbol}, // TOC +24
        {"ThreadsLib", "DisposeThread",           kPEFTVectorSymbol}, // TOC +28
    };
    spec.dataBytes.resize(128, 0);
    // +0: main TVector, +8: worker TVector (filled after code layout)
    spec.dataRelocs = {0x4601u, 0x4A03u}; // 2 TVectors, 4 imports

    // main():
    //   r31 = 0x55AA (callee-saved sentinel)
    //   NewThread('coop', &data[8], 42, 32768, 0, &data[64], &data[68])
    //   ThreadCurrentStackSpace(tid, &data[72])
    //   data[80] = 1; YieldToAnyThread();
    //   data[80] = 2; YieldToAnyThread();
    //   data[92] = r31;
    //   DisposeThread(tid, 0, 0);
    //   return 0;
    auto& c = spec.codeInsns;
    c.push_back(mflr(0));
    c.push_back(stw(0, 8, 1));
    c.push_back(stwu(1, -64, 1));
    c.push_back(li(31, 0x55AA));
    c.push_back(lis(3, 0x636F)); c.push_back(ori(3, 3, 0x6F70)); // 'coop'
    c.push_back(addi(4, 2, 8));   // worker TVector
    c.push_back(li(5, 42));       // param
    c.push_back(lis(6, 0)); c.push_back(ori(6, 6, 32768));
    c.push_back(li(7, 0));        // options
    c.push_back(addi(8, 2, 64));  // resultPtr
    c.push_back(addi(9, 2, 68));  // outTidPtr
    emitCallImport(c, 16);        // NewThread
    c.push_back(lwz(3, 68, 2));   // tid
    c.push_back(addi(4, 2, 72));  // outFreeStack
    emitCallImport(c, 24);        // ThreadCurrentStackSpace
    c.push_back(li(0, 1)); c.push_back(stw(0, 80, 2));
    emitCallImport(c, 20);        // YieldToAnyThread #1 -> worker starts
    c.push_back(lwz(0, 84, 2));   // record worker checkpoint seen by main after switch-back
    c.push_back(stw(0, 96, 2));
    c.push_back(li(0, 2)); c.push_back(stw(0, 80, 2));
    emitCallImport(c, 20);        // YieldToAnyThread #2 -> worker resumes & exits via __ThreadExit
    c.push_back(stw(31, 92, 2));  // verify r31 preserved across both switches
    c.push_back(lwz(3, 68, 2));
    c.push_back(li(4, 0)); c.push_back(li(5, 0));
    emitCallImport(c, 28);        // DisposeThread
    c.push_back(li(3, 0));
    c.push_back(addi(1, 1, 64));
    c.push_back(lwz(0, 8, 1));
    c.push_back(mtlr(0));
    c.push_back(blr());

    // worker(r3=param):
    uint32_t workerOff = static_cast<uint32_t>(c.size() * 4u);
    spec.dataBytes[8]  = static_cast<uint8_t>((workerOff >> 24) & 0xFFu);
    spec.dataBytes[9]  = static_cast<uint8_t>((workerOff >> 16) & 0xFFu);
    spec.dataBytes[10] = static_cast<uint8_t>((workerOff >> 8)  & 0xFFu);
    spec.dataBytes[11] = static_cast<uint8_t>(workerOff & 0xFFu);
    c.push_back(mflr(0));
    c.push_back(stw(0, 8, 1));
    c.push_back(stwu(1, -64, 1));
    c.push_back(addi(30, 3, 10)); // r30 = 42 + 10 = 52 (must survive yield!)
    c.push_back(li(0, 1)); c.push_back(stw(0, 84, 2));
    emitCallImport(c, 20);        // YieldToAnyThread -> back to main
    c.push_back(stw(30, 88, 2));  // verify r30 survived
    c.push_back(addi(3, 30, 100)); // return 152 -> __ThreadExit writes resultPtr
    c.push_back(addi(1, 1, 64));
    c.push_back(lwz(0, 8, 1));
    c.push_back(mtlr(0));
    c.push_back(blr());

    std::vector<uint8_t> pef = buildSyntheticPEF(spec);
    ResourceFork emptyRf;
    std::string err;
    ASSERT_TRUE(tb.launchPEF("ThreadSwitchApp", pef, emptyRf, err)) << err;
    tb.tickFrame(200000u);
    EXPECT_FALSE(tb.isAppCrashed()) << tb.formatDiagnostics();
    uint32_t d = tb.loadedFragment().sections[1].loadedAddr;
    EXPECT_EQ(mem.read32(d + 64u), 152u);       // __ThreadExit wrote resultPtr
    EXPECT_GE(mem.read32(d + 72u), 32768u);     // ThreadCurrentStackSpace
    EXPECT_EQ(mem.read32(d + 80u), 2u);         // main reached checkpoint 2
    EXPECT_EQ(mem.read32(d + 84u), 1u);         // worker ran checkpoint 1
    EXPECT_EQ(mem.read32(d + 88u), 52u);        // worker callee-saved r30 preserved
    EXPECT_EQ(mem.read32(d + 92u), 0x55AAu);    // main callee-saved r31 preserved
    EXPECT_EQ(mem.read32(d + 96u), 1u);         // main observed worker checkpoint before yield #2
}

} // namespace
} // namespace mac
