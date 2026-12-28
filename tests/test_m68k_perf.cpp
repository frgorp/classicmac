#include "memory.h"
#include "m68k.h"
#include "mem_inspector.h"
#include "sdl_app.h"

#include <gtest/gtest.h>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace mac {
namespace {

static void emit16(Memory& mem, uint32_t& pc, uint16_t w) {
    mem.write16(pc, w);
    pc += 2;
}

static void emit32(Memory& mem, uint32_t& pc, uint32_t l) {
    mem.write32(pc, l);
    pc += 4;
}

static void emitStop(Memory& mem, uint32_t& pc) {
    emit16(mem, pc, 0x4E72);
    emit16(mem, pc, 0x2000);
}

// =========================================================================
// 1. Big-Endian Portability & Memory Bus Layout (8 MB RAM + ROM + VRAM)
// =========================================================================

TEST(MemoryPerfTest, LayoutAndBigEndianPortability) {
    Memory mem;
    EXPECT_EQ(RAM_SIZE, 0x800000u);
    EXPECT_EQ(ROM_BASE, 0x800000u);
    EXPECT_EQ(COLOR_VRAM_BASE, 0x900000u);
    EXPECT_EQ(SCREEN_BASE, 0x3FA700u);
    EXPECT_EQ(HIRES_SCREEN_BASE, 0x3E4000u);

    // Verify big-endian wire format directly in raw RAM bytes
    const uint32_t addr = 0x050000u;
    mem.write32(addr, 0x12345678u);
    const uint8_t* raw = mem.rawRam() + addr;
    EXPECT_EQ(raw[0], 0x12u);
    EXPECT_EQ(raw[1], 0x34u);
    EXPECT_EQ(raw[2], 0x56u);
    EXPECT_EQ(raw[3], 0x78u);
    EXPECT_EQ(mem.read16(addr), 0x1234u);
    EXPECT_EQ(mem.read16(addr + 2), 0x5678u);
    EXPECT_EQ(mem.read32(addr), 0x12345678u);

    // Unaligned big-endian read/write
    mem.write16(addr + 1, 0xABCDu);
    EXPECT_EQ(mem.read8(addr + 1), 0xABu);
    EXPECT_EQ(mem.read8(addr + 2), 0xCDu);
    EXPECT_EQ(mem.read16(addr + 1), 0xABCDu);

    // Portable packRGBA stores [R, G, B, 0xFF] in memory byte order on both LE and BE hosts
    uint32_t packed = detail::packRGBA(0x11, 0x22, 0x33);
    uint8_t bytes[4];
    std::memcpy(bytes, &packed, 4);
    EXPECT_EQ(bytes[0], 0x11u);
    EXPECT_EQ(bytes[1], 0x22u);
    EXPECT_EQ(bytes[2], 0x33u);
    EXPECT_EQ(bytes[3], 0xFFu);

    // 24-bit address masking
    mem.write32(0xFF050010u, 0xCAFEBABEu);
    EXPECT_EQ(mem.read32(0x00050010u), 0xCAFEBABEu);

    // Synthetic ROM is readable (including trap trampolines) and strictly read-only
    EXPECT_EQ(mem.read32(ROM_BASE), 0x434D4143u); // "CMAC"
    EXPECT_EQ(mem.read16(ROM_BASE + 0x10000u + 0x9A0u * 4u), 0xA9A0u);
    EXPECT_EQ(mem.read16(ROM_BASE + 0x10000u + 0x9A0u * 4u + 2u), 0x4E75u); // RTS
    mem.write32(ROM_BASE, 0xDEADBEEFu);
    EXPECT_EQ(mem.read32(ROM_BASE), 0x434D4143u);
    std::string msg;
    EXPECT_EQ(MemInspector::writeMemory(mem, ROM_BASE, MemWriteKind::Word16BE, "1234", msg), 0u);
}

TEST(MemoryPerfTest, DualPoolHeapCompactPurgeMoveHHiAndSetPtrSize) {
    Memory mem;
    EXPECT_GT(mem.freeMem(), 7u * 1024u * 1024u);
    EXPECT_EQ(mem.usedMem(), 0u);

    // Allocate across Pool 1 (3.375 MB) into Pool 2 (HEAP2_BASE..HEAP2_END)
    uint32_t big1 = mem.newPtr(2u * 1024u * 1024u, true);
    uint32_t big2 = mem.newPtr(2u * 1024u * 1024u, true);
    ASSERT_NE(big1, 0u);
    ASSERT_NE(big2, 0u);
    EXPECT_GE(big1, HEAP_BASE);
    EXPECT_LT(big1, HEAP_END);
    EXPECT_GE(big2, HEAP2_BASE);
    EXPECT_LT(big2, HEAP2_END);
    EXPECT_EQ(mem.getPtrSize(big1), 2u * 1024u * 1024u);
    EXPECT_EQ(mem.getPtrSize(big2), 2u * 1024u * 1024u);
    mem.disposePtr(big1);
    mem.disposePtr(big2);
    EXPECT_EQ(mem.usedMem(), 0u);

    // setPtrSize: shrink, grow in-place, and relocate preserving contents
    uint32_t p = mem.newPtr(128, false);
    ASSERT_NE(p, 0u);
    for (uint32_t i = 0; i < 128; ++i) mem.write8(p + i, static_cast<uint8_t>(i ^ 0x5Au));
    EXPECT_TRUE(mem.setPtrSize(p, 64));
    EXPECT_EQ(mem.getPtrSize(p), 64u);
    EXPECT_TRUE(mem.setPtrSize(p, 256));
    EXPECT_EQ(mem.getPtrSize(p), 256u);
    for (uint32_t i = 0; i < 64; ++i) EXPECT_EQ(mem.read8(p + i), static_cast<uint8_t>(i ^ 0x5Au));
    mem.disposePtr(p);

    // Fragment heap with alternating free/relocatable handles, then compactMem & moveHHi
    uint32_t hA = mem.newHandle(4096, true);
    uint32_t hB = mem.newHandle(4096, true);
    uint32_t hC = mem.newHandle(4096, true);
    ASSERT_NE(hA, 0u);
    ASSERT_NE(hB, 0u);
    ASSERT_NE(hC, 0u);
    EXPECT_EQ(mem.getHandleSize(hB), 4096u);

    // Stamp signature in hB and hC to verify contents survive compaction & moveHHi
    mem.write32(mem.derefHandle(hB), 0x11223344u);
    mem.write32(mem.derefHandle(hC), 0x55667788u);

    // Lock hC, leave hB unlocked, free hA -> compactMem slides hB down
    mem.hLock(hC);
    uint32_t oldB = mem.derefHandle(hB);
    uint32_t oldC = mem.derefHandle(hC);
    mem.disposeHandle(hA);
    uint32_t maxAfterCompact = mem.compactMem(1024u * 1024u);
    EXPECT_GE(maxAfterCompact, mem.maxBlock() - 4096u);
    EXPECT_LE(mem.derefHandle(hB), oldB);
    EXPECT_EQ(mem.derefHandle(hC), oldC); // locked handle MUST NOT move
    EXPECT_EQ(mem.read32(mem.derefHandle(hB)), 0x11223344u);
    EXPECT_EQ(mem.read32(mem.derefHandle(hC)), 0x55667788u);

    // moveHHi moves unlocked handle toward high memory while preserving data
    mem.hUnlock(hC);
    mem.moveHHi(hB);
    EXPECT_EQ(mem.read32(mem.derefHandle(hB)), 0x11223344u);

    // hPurge / hNoPurge / purgeMem / emptyHandle
    mem.hPurge(hB);
    EXPECT_NE(mem.hGetState(hB) & 0x40u, 0u);
    mem.hNoPurge(hB);
    EXPECT_EQ(mem.hGetState(hB) & 0x40u, 0u);

    mem.hPurge(hB);
    mem.purgeMem(8192);
    EXPECT_EQ(mem.derefHandle(hB), 0u);
    EXPECT_EQ(mem.getHandleSize(hB), 0u);

    mem.emptyHandle(hC);
    EXPECT_EQ(mem.derefHandle(hC), 0u);
    EXPECT_EQ(mem.getHandleSize(hC), 0u);

    mem.disposeHandle(hB);
    mem.disposeHandle(hC);
    EXPECT_EQ(mem.usedMem(), 0u);

    // Overlapping BlockMove (both forward and backward overlap!)
    const uint32_t bm = 0x060000u;
    for (uint32_t i = 0; i < 64; ++i) mem.write8(bm + i, static_cast<uint8_t>(i + 1));
    mem.blockMove(bm, bm + 16, 48); // overlapping upward shift
    for (uint32_t i = 0; i < 48; ++i) EXPECT_EQ(mem.read8(bm + 16 + i), static_cast<uint8_t>(i + 1));
    mem.blockMove(bm + 16, bm + 8, 48); // overlapping downward shift
    for (uint32_t i = 0; i < 48; ++i) EXPECT_EQ(mem.read8(bm + 8 + i), static_cast<uint8_t>(i + 1));
}

TEST(MemoryPerfTest, ColorVramDirtyTrackingAndClut) {
    Memory mem;
    mem.setDisplayMode(640, 480, 8);
    EXPECT_TRUE(mem.indexedColorMode());
    EXPECT_EQ(mem.screenWidth(), 640u);
    EXPECT_EQ(mem.screenHeight(), 480u);
    EXPECT_EQ(mem.screenDepth(), 8);
    EXPECT_EQ(mem.activeScreenBase(), COLOR_VRAM_BASE);
    EXPECT_EQ(mem.activeScreenRowBytes(), 640);
    EXPECT_EQ(mem.read32(lm::ScrnBase), COLOR_VRAM_BASE);
    EXPECT_EQ(mem.read16(lm::ScreenRow), 640u);

    // Authentic Mac II CLUT invariants: index 0 = white, index 255 = black
    EXPECT_EQ(mem.clutRGBA()[0], detail::packRGBA(255, 255, 255));
    EXPECT_EQ(mem.clutRGBA()[255], detail::packRGBA(0, 0, 0));

    mem.clearDisplayDirty();
    EXPECT_FALSE(mem.vramDirty());
    EXPECT_FALSE(mem.displayDirty());

    // Direct 8/16/32-bit VRAM writes set vramDirty_ and displayDirty_
    mem.write8(COLOR_VRAM_BASE + 7, 0x33u);
    EXPECT_TRUE(mem.vramDirty());
    EXPECT_TRUE(mem.displayDirty());
    EXPECT_EQ(mem.read8(COLOR_VRAM_BASE + 7), 0x33u);

    mem.clearDisplayDirty();
    mem.write16(COLOR_VRAM_BASE + 16, 0xA1B2u);
    EXPECT_TRUE(mem.vramDirty());
    EXPECT_EQ(mem.read16(COLOR_VRAM_BASE + 16), 0xA1B2u);

    mem.clearDisplayDirty();
    mem.write32(COLOR_VRAM_BASE + 32, 0x11223344u);
    EXPECT_TRUE(mem.vramDirty());
    EXPECT_EQ(mem.read32(COLOR_VRAM_BASE + 32), 0x11223344u);

    // CLUT mutation sets dirty flag
    mem.clearDisplayDirty();
    mem.setClutEntry(42, 0x10, 0x20, 0x30);
    EXPECT_TRUE(mem.vramDirty());
    EXPECT_EQ(mem.clutRGBA()[42], detail::packRGBA(0x10, 0x20, 0x30));

    // Re-writing same CLUT entry is a no-op (doesn't spuriously dirty)
    mem.clearDisplayDirty();
    mem.setClutEntry(42, 0x10, 0x20, 0x30);
    EXPECT_FALSE(mem.vramDirty());

    // Switch back to classic 1-bit mode
    mem.setDisplayMode(SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    EXPECT_FALSE(mem.indexedColorMode());
    EXPECT_EQ(mem.activeScreenBase(), SCREEN_BASE);
}

// =========================================================================
// 2. M68k 64K-LUT Fast Ops, O(1) Shifts/Rotates, MOVEM, EvalCond & Yield
// =========================================================================

TEST(M68kPerfTest, ExhaustiveBranchlessEvalCond256) {
    Memory mem;
    M68kCPU cpu(mem);
    for (uint8_t cc = 0; cc < 16; ++cc) {
        for (uint16_t nzvc = 0; nzvc < 16; ++nzvc) {
            cpu.sr = static_cast<uint16_t>(0x2000u | nzvc);
            bool n = (nzvc & sr::N) != 0;
            bool z = (nzvc & sr::Z) != 0;
            bool v = (nzvc & sr::V) != 0;
            bool c = (nzvc & sr::C) != 0;
            bool expected = false;
            switch (cc) {
                case 0x0: expected = true; break;
                case 0x1: expected = false; break;
                case 0x2: expected = !c && !z; break;
                case 0x3: expected = c || z; break;
                case 0x4: expected = !c; break;
                case 0x5: expected = c; break;
                case 0x6: expected = !z; break;
                case 0x7: expected = z; break;
                case 0x8: expected = !v; break;
                case 0x9: expected = v; break;
                case 0xA: expected = !n; break;
                case 0xB: expected = n; break;
                case 0xC: expected = (n == v); break;
                case 0xD: expected = (n != v); break;
                case 0xE: expected = !z && (n == v); break;
                case 0xF: expected = z || (n != v); break;
            }
            EXPECT_EQ(cpu.evalCond(cc), expected) << "cc=" << int(cc) << " nzvc=" << nzvc;
        }
    }
}

TEST(M68kPerfTest, HotMovePostPostIncludingSelfOverlapAndDispOps) {
    Memory mem;
    M68kCPU cpu(mem);

    // Populate source buffer at 0x080000
    for (uint32_t i = 0; i < 16; ++i) mem.write8(0x080000 + i, static_cast<uint8_t>(0xA0 + i));

    uint32_t base = 0x040000, pc = base;
    // MOVEA.L #$080000, A0; MOVEA.L #$090000, A1
    emit16(mem, pc, 0x207C); emit32(mem, pc, 0x080000);
    emit16(mem, pc, 0x227C); emit32(mem, pc, 0x090000);
    // MOVE.B (A0)+,(A1)+ (0x12D8), MOVE.W (A0)+,(A1)+ (0x32D8), MOVE.L (A0)+,(A1)+ (0x22D8)
    emit16(mem, pc, 0x12D8);
    emit16(mem, pc, 0x32D8);
    emit16(mem, pc, 0x22D8);
    // Self-register MOVE.B (A2)+,(A2)+ (0x14DA): reads (A2), A2+=1, writes (A2), A2+=1
    emit16(mem, pc, 0x247C); emit32(mem, pc, 0x091000);
    emit16(mem, pc, 0x14DA);
    // MOVE.L 4(A0), D3 (0x2628 0004); MOVE.L D3, 8(A1) (0x2343 0008)
    emit16(mem, pc, 0x2628); emit16(mem, pc, 0x0004);
    emit16(mem, pc, 0x2343); emit16(mem, pc, 0x0008);
    emitStop(mem, pc);

    mem.write8(0x091000, 0x77);
    mem.write8(0x091001, 0x00);

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(100);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());

    EXPECT_EQ(cpu.a[0], 0x080007u);
    EXPECT_EQ(cpu.a[1], 0x090007u);
    for (uint32_t i = 0; i < 7; ++i) {
        EXPECT_EQ(mem.read8(0x090000 + i), static_cast<uint8_t>(0xA0 + i));
    }
    EXPECT_EQ(cpu.a[2], 0x091002u);
    EXPECT_EQ(mem.read8(0x091001), 0x77u);
    EXPECT_EQ(cpu.d[3], 0xABACADAEu);
    EXPECT_EQ(mem.read32(0x09000Fu), 0xABACADAEu);
}

TEST(M68kPerfTest, O1ShiftsAndRotatesEdgeCases) {
    Memory mem;
    M68kCPU cpu(mem);

    auto runShift = [&](uint16_t op, uint32_t initD0, uint32_t initD1, uint16_t initSR) {
        cpu.reset();
        cpu.d[0] = initD0;
        cpu.d[1] = initD1;
        cpu.sr = initSR;
        uint32_t pc = 0x040100;
        emit16(mem, pc, op);
        emit16(mem, pc, 0x4E71); // NOP (not executed; STOP would overwrite SR!)
        cpu.pc = 0x040100;
        cpu.halted = false;
        EXPECT_EQ(cpu.run(1), 1);
        EXPECT_FALSE(cpu.halted);
        EXPECT_TRUE(cpu.lastError.empty());
    };

    // Count == 0 (via register D1=0): LSL.L D1, D0 (0xE3A8) clears C/V, preserves X!
    runShift(0xE3A8, 0x80000001u, 0, static_cast<uint16_t>(0x2000u | sr::X | sr::C | sr::V));
    EXPECT_EQ(cpu.d[0], 0x80000001u);
    EXPECT_TRUE(cpu.flagX());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagV());
    EXPECT_TRUE(cpu.flagN());
    EXPECT_FALSE(cpu.flagZ());

    // ROXL.L D1, D0 (0xE3B0) with count==0 sets C = X!
    runShift(0xE3B0, 0x12345678u, 0, static_cast<uint16_t>(0x2000u | sr::X));
    EXPECT_EQ(cpu.d[0], 0x12345678u);
    EXPECT_TRUE(cpu.flagX());
    EXPECT_TRUE(cpu.flagC());

    // ASL.L #1, D0 (0xE380) on 0x40000000 -> 0x80000000, N=1, V=1, C=0, X=0
    runShift(0xE380, 0x40000000u, 0, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0x80000000u);
    EXPECT_TRUE(cpu.flagN());
    EXPECT_TRUE(cpu.flagV());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());

    // ASL.B D1, D0 (0xE320) with count=8 on 0x01 -> res=0x00, C=1, X=1, V=1, Z=1
    runShift(0xE320, 0xAABBCC01u, 8, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0xAABBCC00u);
    EXPECT_TRUE(cpu.flagC());
    EXPECT_TRUE(cpu.flagX());
    EXPECT_TRUE(cpu.flagV());
    EXPECT_TRUE(cpu.flagZ());

    // ASL.B D1, D0 with count=9 (>width) on 0x01 -> res=0x00, C=0, X=0, V=1, Z=1
    runShift(0xE320, 0xAABBCC01u, 9, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0xAABBCC00u);
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());
    EXPECT_TRUE(cpu.flagV());
    EXPECT_TRUE(cpu.flagZ());

    // ASR.W D1, D0 (0xE260) with count=20 (>=16) on negative 0x8000 -> 0xFFFF, C=1, X=1, N=1
    runShift(0xE260, 0x12348000u, 20, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0x1234FFFFu);
    EXPECT_TRUE(cpu.flagC());
    EXPECT_TRUE(cpu.flagX());
    EXPECT_TRUE(cpu.flagN());
    EXPECT_FALSE(cpu.flagV());

    // LSR.L D1, D0 (0xE2A8) with count=32 on 0x80000000 -> 0, C=1, X=1, Z=1
    runShift(0xE2A8, 0x80000000u, 32, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0u);
    EXPECT_TRUE(cpu.flagC());
    EXPECT_TRUE(cpu.flagX());
    EXPECT_TRUE(cpu.flagZ());

    // LSR.L D1, D0 with count=33 on 0xFFFFFFFF -> 0, C=0, X=0, Z=1
    runShift(0xE2A8, 0xFFFFFFFFu, 33, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0u);
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());
    EXPECT_TRUE(cpu.flagZ());

    // ROL.L D1, D0 (0xE3B8) by 4 on 0x12345678 -> 0x23456781, C=1, X unchanged!
    runShift(0xE3B8, 0x12345678u, 4, 0x2000u);
    EXPECT_EQ(cpu.d[0], 0x23456781u);
    EXPECT_TRUE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());

    // ROR.W D1, D0 (0xE278) by 16 on 0x00008001 -> 0x00008001, C=1 (MSB), X unchanged!
    runShift(0xE278, 0x55558001u, 16, static_cast<uint16_t>(0x2000u | sr::X));
    EXPECT_EQ(cpu.d[0], 0x55558001u);
    EXPECT_TRUE(cpu.flagC());
    EXPECT_TRUE(cpu.flagX());

    // ROXL.B D1, D0 (0xE330) by 9 (full 9-bit ring) restores value and X!
    runShift(0xE330, 0x000000A5u, 9, static_cast<uint16_t>(0x2000u | sr::X));
    EXPECT_EQ(cpu.d[0], 0x000000A5u);
    EXPECT_TRUE(cpu.flagX());
    EXPECT_TRUE(cpu.flagC());

    // ROXR.B D1, D0 (0xE230) by 1 with X=1 on 0x02 -> 0x81, X=0, C=0
    runShift(0xE230, 0x00000002u, 1, static_cast<uint16_t>(0x2000u | sr::X));
    EXPECT_EQ(cpu.d[0], 0x00000081u);
    EXPECT_FALSE(cpu.flagX());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_TRUE(cpu.flagN());
}

TEST(M68kPerfTest, MovemCtz16AndSubroutineFrameFlow) {
    Memory mem;
    M68kCPU cpu(mem);
    cpu.a[7] = STACK_TOP;
    cpu.d[2] = 0x22222222u;
    cpu.d[5] = 0x55555555u;
    cpu.a[2] = 0x000A2222u;
    cpu.a[4] = 0x000A4444u;

    uint32_t sub = 0x040300u;
    {
        uint32_t pc = sub;
        // LINK A6, #-8
        emit16(mem, pc, 0x4E56); emit16(mem, pc, 0xFFF8);
        // MOVEM.L D2/D5/A2/A4, -(SP) -> predec reversed mask: bit15=D0..bit8=D7, bit7=A0..bit0=A7
        // D2=bit13, D5=bit10, A2=bit5, A4=bit3 => 0x2428
        emit16(mem, pc, 0x48E7); emit16(mem, pc, 0x2428);
        // Clobber D2/D5/A2/A4, compute D0 = 8(A6) * 12(A6)
        emit16(mem, pc, 0x7400); // MOVEQ #0, D2
        emit16(mem, pc, 0x7A00); // MOVEQ #0, D5
        emit16(mem, pc, 0x202E); emit16(mem, pc, 0x0008); // MOVE.L 8(A6), D0
        emit16(mem, pc, 0x242E); emit16(mem, pc, 0x000C); // MOVE.L 12(A6), D2
        emit16(mem, pc, 0xC1C2); // MULS.W D2, D0
        // MOVEM.L (SP)+, D2/D5/A2/A4 -> normal mask: D2=bit2, D5=bit5, A2=bit10, A4=bit12 => 0x1424
        emit16(mem, pc, 0x4CDF); emit16(mem, pc, 0x1424);
        emit16(mem, pc, 0x4E5E); // UNLK A6
        emit16(mem, pc, 0x4E75); // RTS
    }

    uint32_t mainPc = 0x040200u, pc = mainPc;
    emit16(mem, pc, 0x2F3C); emit32(mem, pc, 0xFFFFFFFB); // MOVE.L #-5, -(SP)
    emit16(mem, pc, 0x2F3C); emit32(mem, pc, 0x00000009); // MOVE.L #9, -(SP)
    emit16(mem, pc, 0x4EB9); emit32(mem, pc, sub);        // JSR sub
    emit16(mem, pc, 0x508F);                              // ADDQ.L #8, SP
    emitStop(mem, pc);

    cpu.pc = mainPc;
    cpu.halted = false;
    cpu.run(200);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());
    EXPECT_EQ(static_cast<int32_t>(cpu.d[0]), -45);
    EXPECT_EQ(cpu.d[2], 0x22222222u);
    EXPECT_EQ(cpu.d[5], 0x55555555u);
    EXPECT_EQ(cpu.a[2], 0x000A2222u);
    EXPECT_EQ(cpu.a[4], 0x000A4444u);
    EXPECT_EQ(cpu.a[7], STACK_TOP);
}

TEST(M68kPerfTest, CooperativeYieldAfterATrapPreservesCounts) {
    Memory mem;
    M68kCPU cpu(mem);

    int traps = 0;
    cpu.setTrapHandler([&](uint16_t op, M68kCPU& c) {
        EXPECT_EQ(op, 0xA970u);
        ++traps;
        c.requestYield();
    });

    uint32_t base = 0x040400u, pc = base;
    emit16(mem, pc, 0x4E71); // NOP
    emit16(mem, pc, 0xA970); // _GetNextEvent
    emit16(mem, pc, 0x60FA); // BRA.S -6 (back to NOP)

    cpu.pc = base;
    cpu.halted = false;
    int ran1 = cpu.run(50000);
    EXPECT_EQ(traps, 1);
    EXPECT_EQ(ran1, 2);
    EXPECT_EQ(cpu.totalInstructions, 2u);
    EXPECT_FALSE(cpu.halted);
    EXPECT_TRUE(cpu.yieldRequested);

    // Next slice clears yieldRequested on entry and runs BRA + NOP + TRAP = 3 instructions
    int ran2 = cpu.run(50000);
    EXPECT_EQ(traps, 2);
    EXPECT_EQ(ran2, 3);
    EXPECT_EQ(cpu.totalInstructions, 5u);
}

TEST(M68kPerfTest, Group4UnaryAnd68020SlowFallbackAndTrace) {
    Memory mem;
    M68kCPU cpu(mem);
    cpu.d[0] = 0x00000005u;

    uint32_t base = 0x040500u, pc = base;
    emit16(mem, pc, 0x4480); // NEG.L D0 -> -5 (0xFFFFFFFB)
    emit16(mem, pc, 0x4680); // NOT.L D0 -> 4
    emit16(mem, pc, 0x4840); // SWAP D0  -> 0x00040000
    emit16(mem, pc, 0x4A80); // TST.L D0 -> Z=0, N=0
    emit16(mem, pc, 0x4240); // CLR.W D0 -> 0x00040000, Z=1
    // 68020 EXTB.L D1 (0x49C1) via execSlow
    cpu.d[1] = 0x123456FEu;
    emit16(mem, pc, 0x49C1);
    emitStop(mem, pc);

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(50);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());
    EXPECT_EQ(cpu.d[0], 0x00040000u);
    EXPECT_EQ(cpu.d[1], 0xFFFFFFFEu);
    EXPECT_FALSE(cpu.formatRecentTrace(8).empty());

    // Zero-opcode runaway guard still halts cleanly
    mem.zeroBytes(0x041000u, 256);
    cpu.pc = 0x041000u;
    cpu.halted = false;
    cpu.lastError.clear();
    cpu.run(1000);
    EXPECT_TRUE(cpu.halted);
    EXPECT_FALSE(cpu.lastError.empty());
}

TEST(M68kPerfTest, StackPointerAliasingAndThinkCFastOps) {
    Memory mem;
    M68kCPU cpu(mem);
    const uint32_t sp0 = 0x050000u;
    cpu.a[7] = sp0;
    mem.write32(sp0 + 4, 0xCAFEBABEu);
    mem.write32(sp0 + 8, 0x11223344u);

    // 1. Regression for Wolfenstein 3D (#41): PEA 4(SP) (0x486F 0004) MUST compute SP+4
    // BEFORE decrementing SP! Also verify MOVE.L 8(SP),-(SP) (0x2F2F 0008), MOVE.L SP,-(SP) (0x2F0F),
    // and JSR d16(SP) (0x4EAF) evaluate source EA before SP pre-decrement!
    uint32_t targetSub = 0x040800u;
    {
        uint32_t spc = targetSub;
        emit16(mem, spc, 0x702A); // MOVEQ #42, D0
        emit16(mem, spc, 0x4E75); // RTS
    }
    uint32_t jumpTable = 0x040700u;
    {
        uint32_t jpc = jumpTable;
        emit16(mem, jpc, 0x4EF9); emit32(mem, jpc, targetSub); // JMP abs.L targetSub
    }

    uint32_t base = 0x040600u, pc = base;
    emit16(mem, pc, 0x486F); emit16(mem, pc, 0x0004); // PEA 4(SP) -> pushes sp0 + 4, SP = sp0 - 4
    emit16(mem, pc, 0x2F2F); emit16(mem, pc, 0x000C); // MOVE.L 12(SP), -(SP) -> reads (sp0-4)+12 = sp0+8 (0x11223344), SP = sp0 - 8
    emit16(mem, pc, 0x2F0F);                          // MOVE.L SP, -(SP) -> pushes (sp0 - 8), SP = sp0 - 12
    // THINK C A5 jump table: JSR 0(A5) -> JMP abs.L targetSub -> RTS
    cpu.a[5] = jumpTable;
    emit16(mem, pc, 0x4EAD); emit16(mem, pc, 0x0000); // JSR 0(A5)
    // MOVEA.L (A0), A1; MOVEA.W (A0)+, A2 (pos); MOVEA.W (A0)+, A4 (neg sign-ext!); MOVEA.L (A0)+, A0 (self-overwrite!)
    emit16(mem, pc, 0x2250);                          // MOVEA.L (A0), A1
    emit16(mem, pc, 0x3458);                          // MOVEA.W (A0)+, A2 -> 0x00000007
    emit16(mem, pc, 0x3858);                          // MOVEA.W (A0)+, A4 -> 0xFFFFFFFE
    emit16(mem, pc, 0x2058);                          // MOVEA.L (A0)+, A0 -> 0x00080000 (self-reg overwrite!)
    emit16(mem, pc, 0x4A29); emit16(mem, pc, 0x0002); // TST.B 2(A1) -> negative (0x80)
    emit16(mem, pc, 0xB25B);                          // CMP.W (A3)+, D1 -> Z=1 when equal
    emit16(mem, pc, 0xD5C0);                          // ADDA.W D0, A2 (+42 -> 49)
    emit16(mem, pc, 0x95CA);                          // SUBA.W A2, A2 (0)
    emitStop(mem, pc);

    // Prepare memory for MOVEA/TST/CMP checks
    cpu.a[0] = 0x060000u;
    mem.write32(0x060000u, 0x0007FFFEu); // +0: 0x0007 (pos), +2: 0xFFFE (neg -2!)
    mem.write32(0x060004u, 0x00080000u); // +4: loaded by MOVEA.L (A0)+, A0
    mem.write8(0x080000u, 0x80u);        // 0x0007FFFE + 2 == 0x080000
    cpu.a[3] = 0x060100u;
    mem.write16(0x060100u, 0x1234u);
    cpu.d[1] = 0x00001234u;

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(200);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());

    // Verify exact SP-aliasing pushes!
    EXPECT_EQ(cpu.a[7], sp0 - 12u);
    EXPECT_EQ(mem.read32(sp0 - 4u), sp0 + 4u);    // PEA 4(SP) pushed sp0+4, NOT sp0!
    EXPECT_EQ(mem.read32(sp0 - 8u), 0x11223344u); // MOVE.L 12(SP), -(SP) read sp0+8!
    EXPECT_EQ(mem.read32(sp0 - 12u), sp0 - 8u);   // MOVE.L SP, -(SP) pushed old SP!
    EXPECT_EQ(cpu.d[0], 42u);                     // JSR 0(A5) -> JMP abs.L -> RTS
    EXPECT_EQ(cpu.a[1], 0x0007FFFEu);
    EXPECT_EQ(cpu.a[4], 0xFFFFFFFEu);             // Negative .W sign-extension verified!
    EXPECT_EQ(cpu.a[0], 0x00080000u);             // MOVEA.L (A0)+, A0 did NOT add 4 after overwrite!
    EXPECT_EQ(cpu.a[3], 0x060102u);
    EXPECT_EQ(cpu.a[2], 0u);
}

TEST(M68kPerfTest, Mc68020ScaledIndexedAndMulDivLongFastPaths) {
    Memory mem;
    M68kCPU cpu(mem);

    // Prepare indexed tables at 0x070000
    cpu.a[0] = 0x070000u;
    cpu.a[3] = 0x070100u;
    cpu.d[0] = 3u;           // index = 3
    cpu.d[2] = 0x123456ABu;  // value to store
    mem.write32(0x070100u + 8u + 3u * 4u, 0x0009ABCDu); // 8(A3, D0.L*4)
    mem.write32(0x070000u + 4u + 3u * 4u, 0xDEADBEEFu); // 4(A0, D0.L*4)

    uint32_t base = 0x040900u, pc = base;
    // 1. Wolf3D 68k #1 hot op: MOVE.B D2, 0(A0, D0.L) -> 0x1182, ext=0x0800 (D0.L * 1 + 0)
    emit16(mem, pc, 0x1182); emit16(mem, pc, 0x0800);
    // 2. DinoPark #1 slow op: MOVEA.L 8(A3, D0.L*4), A2 -> 0x2473, ext=0x0C08 (D0.L * 4 + 8)
    emit16(mem, pc, 0x2473); emit16(mem, pc, 0x0C08);
    // 3. Scaled read: MOVE.L 4(A0, D0.L*4), D4 -> 0x2830, ext=0x0C04
    emit16(mem, pc, 0x2830); emit16(mem, pc, 0x0C04);
    // 4. 68020 MULS.L D1, D5:D6 (64-bit) & 32-bit MULS.L D1, D7
    cpu.d[1] = 0x00010000u; // 65536
    cpu.d[6] = 0xFFFE0000u; // -131072 -> product = -8589934592 = 0xFFFFFFFE_00000000
    cpu.d[7] = 7u;
    emit16(mem, pc, 0x4C01); emit16(mem, pc, 0x6C05); // MULS.L D1, D5:D6 (signed 64-bit)
    emit16(mem, pc, 0x4C01); emit16(mem, pc, 0x7800); // MULS.L D1, D7 (signed 32-bit -> 0x00070000)
    // 5. 68020 DIVS.L D1, D5:D6 (64-bit dividend / 32-bit divisor) -> quotient=-131072, rem=0
    emit16(mem, pc, 0x4C41); emit16(mem, pc, 0x6C05);
    emitStop(mem, pc);

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(100);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());

    EXPECT_EQ(mem.read8(0x070003u), 0xABu);
    EXPECT_EQ(cpu.a[2], 0x0009ABCDu);
    EXPECT_EQ(cpu.d[4], 0xDEADBEEFu);
    EXPECT_EQ(cpu.d[7], 0x00070000u);
    EXPECT_EQ(static_cast<int32_t>(cpu.d[6]), -131072);
    EXPECT_EQ(cpu.d[5], 0u);

    // 6. Verify DIVS.L INT64_MIN / -1 sets V=1 safely without host SIGFPE!
    cpu.reset();
    cpu.d[1] = 0xFFFFFFFFu; // -1
    cpu.d[5] = 0x80000000u; // high word of INT64_MIN
    cpu.d[6] = 0x00000000u; // low word of INT64_MIN
    pc = 0x040A00u;
    emit16(mem, pc, 0x4C41); emit16(mem, pc, 0x6C05); // DIVS.L D1, D5:D6
    emit16(mem, pc, 0x4E71);
    cpu.pc = 0x040A00u;
    cpu.halted = false;
    EXPECT_EQ(cpu.run(1), 1);
    EXPECT_TRUE(cpu.flagV());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_EQ(cpu.d[5], 0x80000000u); // unchanged on overflow
    EXPECT_EQ(cpu.d[6], 0x00000000u);
}

TEST(M68kPerfTest, AppleAdbScancodeMappingForGetKeys) {
    // Wolfenstein 3D & Classic Mac core gameplay keys (USB HID -> Apple ADB virtual keycodes)
    EXPECT_EQ(sdlScancodeToMacKeyCode(4),  0x00); // A
    EXPECT_EQ(sdlScancodeToMacKeyCode(22), 0x01); // S
    EXPECT_EQ(sdlScancodeToMacKeyCode(7),  0x02); // D
    EXPECT_EQ(sdlScancodeToMacKeyCode(26), 0x0D); // W
    EXPECT_EQ(sdlScancodeToMacKeyCode(17), 0x2D); // N
    EXPECT_EQ(sdlScancodeToMacKeyCode(29), 0x06); // Z
    EXPECT_EQ(sdlScancodeToMacKeyCode(30), 0x12); // 1
    EXPECT_EQ(sdlScancodeToMacKeyCode(39), 0x1D); // 0
    EXPECT_EQ(sdlScancodeToMacKeyCode(40), 0x24); // Return
    EXPECT_EQ(sdlScancodeToMacKeyCode(41), 0x35); // Escape
    EXPECT_EQ(sdlScancodeToMacKeyCode(42), 0x33); // Backspace
    EXPECT_EQ(sdlScancodeToMacKeyCode(43), 0x30); // Tab
    EXPECT_EQ(sdlScancodeToMacKeyCode(44), 0x31); // Space (Open Door!)
    EXPECT_EQ(sdlScancodeToMacKeyCode(80), 0x7B); // Left Arrow
    EXPECT_EQ(sdlScancodeToMacKeyCode(79), 0x7C); // Right Arrow
    EXPECT_EQ(sdlScancodeToMacKeyCode(81), 0x7D); // Down Arrow
    EXPECT_EQ(sdlScancodeToMacKeyCode(82), 0x7E); // Up Arrow
    // Modifiers (both left & right map to standard Classic Mac ADB keys)
    EXPECT_EQ(sdlScancodeToMacKeyCode(227), 0x37); // LCmd (Fire!)
    EXPECT_EQ(sdlScancodeToMacKeyCode(231), 0x37); // RCmd
    EXPECT_EQ(sdlScancodeToMacKeyCode(225), 0x38); // LShift (Run!)
    EXPECT_EQ(sdlScancodeToMacKeyCode(229), 0x38); // RShift
    EXPECT_EQ(sdlScancodeToMacKeyCode(226), 0x3A); // LOption (Strafe!)
    EXPECT_EQ(sdlScancodeToMacKeyCode(230), 0x3A); // ROption
    EXPECT_EQ(sdlScancodeToMacKeyCode(224), 0x3B); // LCtrl (Fire!)
    EXPECT_EQ(sdlScancodeToMacKeyCode(228), 0x3B); // RCtrl
    // Keypad & function keys
    EXPECT_EQ(sdlScancodeToMacKeyCode(98), 0x52); // KP 0
    EXPECT_EQ(sdlScancodeToMacKeyCode(96), 0x5B); // KP 8
    EXPECT_EQ(sdlScancodeToMacKeyCode(88), 0x4C); // KP Enter
    EXPECT_EQ(sdlScancodeToMacKeyCode(58), 0x7A); // F1
    EXPECT_EQ(sdlScancodeToMacKeyCode(69), 0x6F); // F12
    EXPECT_EQ(sdlScancodeToMacKeyCode(0),  -1);   // Unmapped
    EXPECT_EQ(sdlScancodeToMacKeyCode(999), -1);  // Unmapped

    // Verify all 26 letters map to unique Apple ADB keycodes in [0x00..0x2E]
    std::array<bool, 128> seen{};
    for (int sc = 4; sc <= 29; ++sc) {
        int vk = sdlScancodeToMacKeyCode(sc);
        ASSERT_GE(vk, 0);
        ASSERT_LT(vk, 128);
        EXPECT_FALSE(seen[vk]) << "Duplicate ADB keycode for sc=" << sc;
        seen[vk] = true;
    }

    // ASCII fallback never corrupts KeyMap[0] ('A') for non-'A' keys
    EXPECT_EQ(asciiToMacKeyCode('a'), 0x00u);
    EXPECT_EQ(asciiToMacKeyCode('A'), 0x00u);
    EXPECT_EQ(asciiToMacKeyCode(' '), 0x31u);
    EXPECT_EQ(asciiToMacKeyCode('\r'), 0x24u);
    EXPECT_EQ(asciiToMacKeyCode('w'), 0x0Du);
    EXPECT_EQ(asciiToMacKeyCode(0x01), 0xFFu); // unmapped -> 0xFF, NOT 0!
}

// =========================================================================
// 3. Hot ALU-Imm, EOR & Displacement ADD/SUB Fast Paths + MIPS Benchmark
// =========================================================================

TEST(M68kPerfTest, HotAluImmEorAndDispAluFastPaths) {
    Memory mem;
    M68kCPU cpu(mem);
    cpu.a[0] = 0x060000u;
    mem.write32(0x060004u, 0x00000100u);
    mem.write16(0x060008u, 0x0030u);
    mem.write8(0x06000Au, 0x05u);

    uint32_t base = 0x040B00u, pc = base;
    // MOVEQ #10, D0; ADDI.L #$1000, D0 -> 0x100A
    emit16(mem, pc, 0x700A);
    emit16(mem, pc, 0x0680); emit32(mem, pc, 0x00001000u);
    // SUBI.W #$000A, D0 -> 0x1000
    emit16(mem, pc, 0x0440); emit16(mem, pc, 0x000Au);
    // ORI.L #$000F, D0 -> 0x100F
    emit16(mem, pc, 0x0080); emit32(mem, pc, 0x0000000Fu);
    // ANDI.W #$1005, D0 -> 0x1005
    emit16(mem, pc, 0x0240); emit16(mem, pc, 0x1005u);
    // EORI.B #$FF, D0 -> 0x10FA
    emit16(mem, pc, 0x0A00); emit16(mem, pc, 0x00FFu);
    // MOVEQ #$0F, D1; EOR.B D1, D0 (0xB300) -> 0x10F5
    emit16(mem, pc, 0x720F);
    emit16(mem, pc, 0xB300);
    // ADD.L 4(A0), D0 (0xD0A8 0004) -> 0x11F5
    emit16(mem, pc, 0xD0A8); emit16(mem, pc, 0x0004u);
    // SUB.W 8(A0), D0 (0x9068 0008) -> 0x11C5
    emit16(mem, pc, 0x9068); emit16(mem, pc, 0x0008u);
    // ADD.B 10(A0), D0 (0xD028 000A) -> 0x11CA
    emit16(mem, pc, 0xD028); emit16(mem, pc, 0x000Au);
    emitStop(mem, pc);

    cpu.pc = base;
    cpu.halted = false;
    cpu.run(100);
    ASSERT_TRUE(cpu.halted);
    EXPECT_TRUE(cpu.lastError.empty());
    EXPECT_EQ(cpu.d[0], 0x000011CAu);
}

TEST(M68kPerfTest, M68kPerfBenchmark) {
    using Clock = std::chrono::steady_clock;

    auto bench = [](const char* name, Memory& mem, M68kCPU& cpu, uint32_t entry, int maxInsns) -> double {
        cpu.pc = entry;
        cpu.halted = false;
        cpu.totalInstructions = 0;
        auto t0 = Clock::now();
        int ran = cpu.run(maxInsns);
        auto t1 = Clock::now();
        double sec = std::chrono::duration<double>(t1 - t0).count();
        double mips = (static_cast<double>(ran) / 1e6) / std::max(sec, 1e-9);
        double nsPerInsn = (sec * 1e9) / std::max(ran, 1);
        std::printf("[M68K BENCH] %-26s: %8d insns in %6.2f ms -> %6.1f MIPS (%.2f ns/insn)\n",
                    name, ran, sec * 1e3, mips, nsPerInsn);
        EXPECT_TRUE(cpu.halted) << cpu.lastError;
        EXPECT_TRUE(cpu.lastError.empty());
        EXPECT_GT(ran, 100000);
        return mips;
    };

    // 1. Integer ALU + EOR + ADDI loop (40 passes x 65536 iters x 5 insns = ~13.1M insns -> cap 4M via 10 passes)
    {
        Memory mem; M68kCPU cpu(mem);
        uint32_t base = 0x040000u, pc = base;
        emit16(mem, pc, 0x7001); // MOVEQ #1, D0
        emit16(mem, pc, 0x7203); // MOVEQ #3, D1
        emit16(mem, pc, 0x7407); // MOVEQ #7, D2
        emit16(mem, pc, 0x7E09); // MOVEQ #9, D7 (10 outer passes)
        uint32_t outer = pc;
        emit16(mem, pc, 0x3C3C); emit16(mem, pc, 0xFFFF); // MOVE.W #$FFFF, D6 (65536 iters)
        uint32_t inner = pc;
        emit16(mem, pc, 0xD081);                          // ADD.L D1, D0
        emit16(mem, pc, 0xB181);                          // EOR.L D0, D1
        emit16(mem, pc, 0x0682); emit32(mem, pc, 13u);    // ADDI.L #13, D2
        emit16(mem, pc, 0x51CE); emit16(mem, pc, static_cast<uint16_t>(inner - pc)); // DBRA D6, inner
        emit16(mem, pc, 0x51CF); emit16(mem, pc, static_cast<uint16_t>(outer - pc)); // DBRA D7, outer
        emitStop(mem, pc);
        double mips = bench("Integer ALU+EOR+ADDI Loop", mem, cpu, base, 5000000);
        EXPECT_GT(mips, 20.0);
    }

    // 2. 32-bit MemCopy (16 passes x 65536 longs = 4 MB)
    {
        Memory mem; M68kCPU cpu(mem);
        uint32_t src = 0x100000u, dst = 0x200000u;
        for (uint32_t i = 0; i < 65536u; ++i) mem.write32(src + i * 4u, i ^ 0xA5A55A5Au);
        uint32_t base = 0x040000u, pc = base;
        emit16(mem, pc, 0x7E0F); // MOVEQ #15, D7 (16 passes)
        uint32_t outer = pc;
        emit16(mem, pc, 0x207C); emit32(mem, pc, src);    // MOVEA.L #src, A0
        emit16(mem, pc, 0x227C); emit32(mem, pc, dst);    // MOVEA.L #dst, A1
        emit16(mem, pc, 0x3C3C); emit16(mem, pc, 0xFFFF); // MOVE.W #$FFFF, D6
        uint32_t inner = pc;
        emit16(mem, pc, 0x22D8);                          // MOVE.L (A0)+, (A1)+
        emit16(mem, pc, 0x51CE); emit16(mem, pc, static_cast<uint16_t>(inner - pc)); // DBRA D6, inner
        emit16(mem, pc, 0x51CF); emit16(mem, pc, static_cast<uint16_t>(outer - pc)); // DBRA D7, outer
        emitStop(mem, pc);
        bench("32-bit MemCopy (4 MB)", mem, cpu, base, 5000000);
        EXPECT_EQ(mem.read32(dst + 1234u * 4u), 1234u ^ 0xA5A55A5Au);
    }

    // 3. Struct-Field Displacement ADD/SUB Loop (ADD.L d(A0), D0 + SUB.L d(A0), D1)
    {
        Memory mem; M68kCPU cpu(mem);
        uint32_t rec = 0x080000u;
        mem.write32(rec + 4u, 7u);
        mem.write32(rec + 8u, 3u);
        uint32_t base = 0x040000u, pc = base;
        emit16(mem, pc, 0x207C); emit32(mem, pc, rec);
        emit16(mem, pc, 0x7000); // MOVEQ #0, D0
        emit16(mem, pc, 0x7200); // MOVEQ #0, D1
        emit16(mem, pc, 0x7E09); // 10 passes
        uint32_t outer = pc;
        emit16(mem, pc, 0x3C3C); emit16(mem, pc, 0xFFFF);
        uint32_t inner = pc;
        emit16(mem, pc, 0xD0A8); emit16(mem, pc, 0x0004u); // ADD.L 4(A0), D0
        emit16(mem, pc, 0x92A8); emit16(mem, pc, 0x0008u); // SUB.L 8(A0), D1
        emit16(mem, pc, 0x51CE); emit16(mem, pc, static_cast<uint16_t>(inner - pc));
        emit16(mem, pc, 0x51CF); emit16(mem, pc, static_cast<uint16_t>(outer - pc));
        emitStop(mem, pc);
        bench("Disp Struct ADD/SUB Loop", mem, cpu, base, 5000000);
        EXPECT_EQ(cpu.d[0], 10u * 65536u * 7u);
        EXPECT_EQ(static_cast<int32_t>(cpu.d[1]), -static_cast<int32_t>(10u * 65536u * 3u));
    }
}

TEST(M68kPerfTest, CursorFlickerGuardDebouncesBlitHidesPreservesSustainedAndBoot) {
    CursorFlickerGuard guard;
    const MacCursor& arrow = QuickDraw::standardCursor(CURSOR_ARROW);
    const MacCursor& cross = QuickDraw::standardCursor(CURSOR_CROSS);
    const PPCColorCursor* outCC = nullptr;

    // Normal visible frame records last cursor
    EXPECT_EQ(guard.filter(false, false, &cross, nullptr, &outCC), &cross);
    EXPECT_TRUE(guard.cursorVisible);

    // 1-frame and 2-frame transient HideCursor blips (DinoPark CopyBits blit) must NOT blink out!
    const MacCursor* f1 = guard.filter(false, true, nullptr, nullptr, &outCC);
    ASSERT_NE(f1, nullptr);
    EXPECT_EQ(std::memcmp(f1, &cross, sizeof(MacCursor)), 0);
    const MacCursor* f2 = guard.filter(false, true, nullptr, nullptr, &outCC);
    ASSERT_NE(f2, nullptr);
    EXPECT_EQ(std::memcmp(f2, &cross, sizeof(MacCursor)), 0);

    // Returning to visible resets debounce counter cleanly
    EXPECT_EQ(guard.filter(false, false, &arrow, nullptr, &outCC), &arrow);
    EXPECT_EQ(guard.consecutiveHiddenFrames, 0);

    // Sustained 3+ frame hide (Shufflepuck Cafe / Wolfenstein 3D) hides cursor cleanly!
    EXPECT_NE(guard.filter(false, true, nullptr, nullptr, &outCC), nullptr);
    EXPECT_NE(guard.filter(false, true, nullptr, nullptr, &outCC), nullptr);
    EXPECT_EQ(guard.filter(false, true, nullptr, nullptr, &outCC), nullptr);
    EXPECT_FALSE(guard.cursorVisible);
    EXPECT_EQ(guard.filter(false, true, nullptr, nullptr, &outCC), nullptr);

    // Reappears immediately on first unhidden frame
    EXPECT_EQ(guard.filter(false, false, &arrow, nullptr, &outCC), &arrow);
    EXPECT_TRUE(guard.cursorVisible);

    // Booting always hides immediately with zero debounce
    EXPECT_EQ(guard.filter(true, false, &arrow, nullptr, &outCC), nullptr);
    EXPECT_FALSE(guard.cursorVisible);
}

TEST(M68kPerfTest, BreakpointsWatchpointsAndZeroOverheadWhenEmpty) {
    Memory mem;
    M68kCPU cpu(mem);
    const uint32_t watchAddr = 0x060100u;
    mem.write32(watchAddr, 0x11111111u);

    // Program:
    //   +0:  MOVEQ #1, D0             (0x7001)
    //   +2:  MOVE.L #$22222222, (A0)  (0x20BC 2222 2222)  <-- triggers watchpoint!
    //   +8:  ADDQ.L #5, D0            (0x5A80)            <-- breakpoint target!
    //   +10: ADDQ.L #7, D0            (0x5E80)
    //   +12: STOP #$2700              (0x4E72 2700)
    uint32_t base = 0x040A00u, pc = base;
    emit16(mem, pc, 0x7001);
    emit16(mem, pc, 0x20BC); emit32(mem, pc, 0x22222222u);
    uint32_t bpAddr = pc;
    emit16(mem, pc, 0x5A80);
    emit16(mem, pc, 0x5E80);
    emitStop(mem, pc);

    // 1. Data Watchpoint catches write to watchAddr immediately with exact old/new values!
    cpu.a[0] = watchAddr;
    cpu.pc = base;
    cpu.halted = false;
    cpu.addWatchpoint(watchAddr);
    EXPECT_TRUE(cpu.hasWatchpoint(watchAddr));
    cpu.addBreakpoint(bpAddr);
    EXPECT_TRUE(cpu.hasBreakpoint(bpAddr));

    cpu.run(100);
    EXPECT_TRUE(cpu.hitWatchpoint);
    EXPECT_FALSE(cpu.hitBreakpoint);
    EXPECT_EQ(cpu.lastWatchpointAddr, watchAddr);
    EXPECT_EQ(cpu.lastWatchpointOldVal, 0x11111111u);
    EXPECT_EQ(cpu.lastWatchpointNewVal, 0x22222222u);
    EXPECT_EQ(cpu.pc, bpAddr); // Landed right on bpAddr!

    // 2. Resuming from bpAddr executes bpAddr once without re-triggering, OR hitting bpAddr from base pauses!
    cpu.clearWatchpoints();
    EXPECT_FALSE(cpu.hasWatchpoint(watchAddr));
    cpu.pc = base;
    cpu.d[0] = 0u;
    cpu.halted = false;
    cpu.run(100);
    EXPECT_TRUE(cpu.hitBreakpoint);
    EXPECT_EQ(cpu.lastBreakpointPc, bpAddr);
    EXPECT_EQ(cpu.pc, bpAddr);
    EXPECT_EQ(cpu.d[0], 1u); // Executed MOVEQ + MOVE.L, paused BEFORE ADDQ #5!

    // Resuming from bpAddr steps past bpAddr and runs cleanly to STOP (after the debugger acknowledges
    // the stop -- an unacknowledged stop holds position so host frame loops can't slip past it)!
    EXPECT_EQ(cpu.run(100), 0);
    EXPECT_EQ(cpu.pc, bpAddr);
    cpu.hitBreakpoint = false;
    cpu.run(100);
    EXPECT_FALSE(cpu.hitBreakpoint);
    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 13u); // 1 + 5 + 7!

    // 3. Removing all traps restores zero-overhead fast path!
    cpu.toggleBreakpoint(bpAddr);
    EXPECT_FALSE(cpu.hasBreakpoint(bpAddr));
    EXPECT_TRUE(cpu.breakpoints().empty());
    EXPECT_TRUE(cpu.watchpoints().empty());
}

TEST(M68kPerfTest, HotspotProfilerZeroOverheadWhenDisabledAndTopHotspots) {
    Memory mem;
    M68kCPU cpu(mem);
    cpu.reset();

    // Hot loop:
    //   MOVEQ #50, D1
    // loop:
    //   ADDQ.L #1, D0
    //   SUBQ.L #1, D1
    //   BNE.S  loop (-4)
    //   STOP #$2700
    uint32_t base = 0x040C00u, pc = base;
    emit16(mem, pc, 0x7232); // MOVEQ #50, D1
    uint32_t loopPc = pc;
    emit16(mem, pc, 0x5280); // ADDQ.L #1, D0
    emit16(mem, pc, 0x5381); // SUBQ.L #1, D1
    emit16(mem, pc, 0x66FA); // BNE.S -6 (back to loopPc)
    emitStop(mem, pc);

    // Disabled by default -> 0 samples recorded (fast runHot path!)
    EXPECT_FALSE(cpu.profilerEnabled());
    cpu.pc = base; cpu.d[0] = 0; cpu.halted = false;
    cpu.run(1000);
    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 50u);
    EXPECT_EQ(cpu.profileTotalSamples(), 0u);
    EXPECT_TRUE(cpu.topHotspots().empty());

    // Opt-in enabled -> exact hotspot counts & descending ranking!
    cpu.setProfilerEnabled(true);
    cpu.pc = base; cpu.d[0] = 0; cpu.halted = false;
    cpu.run(1000);
    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 50u);
    EXPECT_EQ(cpu.profileTotalSamples(), 152u); // 1 MOVEQ + 50*3 loop + 1 STOP
    auto spots = cpu.topHotspots(15);
    ASSERT_GE(spots.size(), 4u);
    EXPECT_EQ(spots[0].first, loopPc);
    EXPECT_EQ(spots[0].second, 50u);
    cpu.clearProfileSamples();
    cpu.setProfilerEnabled(false);
    EXPECT_EQ(cpu.profileTotalSamples(), 0u);
}

TEST(M68kPerfTest, Mc68020BitfieldsCasAndTrapcc) {
    Memory mem;
    M68kCPU cpu(mem);
    cpu.reset();

    uint32_t dataAddr = 0x041400u;
    mem.write32(dataAddr + 0u, 0x11223344u);
    mem.write32(dataAddr + 4u, 0x00000000u);
    mem.write16(dataAddr + 8u, 0x1234u);
    mem.write8(dataAddr + 10u, 0x5Au);

    uint32_t base = 0x041000u, pc = base;
    // 1. BFSET D0{4:8}  -> op=0xEEC0, ext=(4<<6)|8 = 0x0108
    uint32_t pcBfset = pc;
    emit16(mem, pc, 0xEEC0u); emit16(mem, pc, 0x0108u);
    // 2. BFCHG D0{8:8}  -> op=0xEAC0, ext=(8<<6)|8 = 0x0208
    emit16(mem, pc, 0xEAC0u); emit16(mem, pc, 0x0208u);
    // 3. BFCLR D0{4:4}  -> op=0xECC0, ext=(4<<6)|4 = 0x0104
    emit16(mem, pc, 0xECC0u); emit16(mem, pc, 0x0104u);
    // 4. BFFFO D0{0:32}, D1 -> op=0xEDC0, ext=(1<<12)|0 = 0x1000 (first 1-bit is at bit 12!)
    uint32_t pcBfffo = pc;
    emit16(mem, pc, 0xEDC0u); emit16(mem, pc, 0x1000u);
    // 5. BFTST D0{12:4} -> op=0xE8C0, ext=(12<<6)|4 = 0x0304 (value = 0xF -> N=1, Z=0)
    emit16(mem, pc, 0xE8C0u); emit16(mem, pc, 0x0304u);
    // 6. BFINS D2, (A0){8:8} -> op=0xEFD0, ext=(2<<12)|(8<<6)|8 = 0x2208 (insert 0x80 -> N=1, Z=0!)
    emit16(mem, pc, 0xEFD0u); emit16(mem, pc, 0x2208u);
    // 7. CAS.L D3, D4, (A0) -> op=0x0ED0, ext=(4<<6)|3 = 0x0103 (match: writes D4 to (A0)!)
    uint32_t pcCasL = pc;
    emit16(mem, pc, 0x0ED0u); emit16(mem, pc, 0x0103u);
    // 8. CAS.W D5, D6, 8(A0) -> op=0x0CE8, ext=(6<<6)|5 = 0x0185, disp=8 (mismatch: loads 0x1234 into D5!)
    emit16(mem, pc, 0x0CE8u); emit16(mem, pc, 0x0185u); emit16(mem, pc, 8u);
    // 9. CAS.B D7, D6, 10(A0) -> op=0x0AE8, ext=(6<<6)|7 = 0x0187, disp=10 (match 0x5A -> writes 0xA5!)
    emit16(mem, pc, 0x0AE8u); emit16(mem, pc, 0x0187u); emit16(mem, pc, 10u);
    // 10. TRAPcc: after CAS.B match, Z=1 -> TRAPEQ.W #$1234 FIRES; TRAPNE.L #$DEADBEEF does NOT; TRAPT FIRES!
    uint32_t pcTrapEq = pc;
    emit16(mem, pc, 0x57FAu); emit16(mem, pc, 0x1234u);       // TRAPEQ.W #$1234
    emit16(mem, pc, 0x56FBu); emit32(mem, pc, 0xDEADBEEFu);   // TRAPNE.L #$DEADBEEF
    emit16(mem, pc, 0x50FCu);                                 // TRAPT
    emitStop(mem, pc);

    // Check 68020 disassembler output
    EXPECT_NE(cpu.disassemble(pcBfset).find("BFSET"), std::string::npos);
    EXPECT_NE(cpu.disassemble(pcBfffo).find("BFFFO"), std::string::npos);
    EXPECT_NE(cpu.disassemble(pcCasL).find("CAS.L"), std::string::npos);
    EXPECT_NE(cpu.disassemble(pcTrapEq).find("TRAPEQ.W"), std::string::npos);

    cpu.d[0] = 0x00000000u;
    cpu.d[2] = 0x00000080u; // inserted into byte 1 of (A0): 0x11223344 -> 0x11803344
    cpu.d[3] = 0x11803344u; // expected compare for CAS.L
    cpu.d[4] = 0xCAFEBABEu; // replacement value for CAS.L
    cpu.d[5] = 0x00009999u; // mismatched expected for CAS.W (mem has 0x1234)
    cpu.d[6] = 0x000000A5u; // update byte for CAS.B
    cpu.d[7] = 0x0000005Au; // expected byte for CAS.B
    cpu.a[0] = dataAddr;
    cpu.pc = base;
    cpu.halted = false;

    cpu.run(200);
    ASSERT_TRUE(cpu.halted) << cpu.lastError;
    // After BFSET{4:8}=0x0FF00000, BFCHG{8:8}=0x0F0F0000, BFCLR{4:4}=0x000F0000:
    EXPECT_EQ(cpu.d[0], 0x000F0000u);
    EXPECT_EQ(cpu.d[1], 12u); // First 1-bit of 0x000F0000 is bit 12!
    EXPECT_EQ(mem.read32(dataAddr + 0u), 0xCAFEBABEu); // CAS.L succeeded!
    EXPECT_EQ(mem.read16(dataAddr + 8u), 0x1234u);     // CAS.W mismatched -> mem untouched!
    EXPECT_EQ(cpu.d[5] & 0xFFFFu, 0x1234u);            // CAS.W loaded current mem into Dc!
    EXPECT_EQ(mem.read8(dataAddr + 10u), 0xA5u);       // CAS.B matched -> updated!
    EXPECT_EQ(cpu.trapccCount, 2u);                    // TRAPEQ.W + TRAPT fired; TRAPNE.L did not!
}

// Sprint 12: 68000 Debugger "Run to Cursor" one-shot temporary breakpoint
TEST(M68kPerfTest, M68kRunToCursorTemporaryBreakpoint) {
    Memory mem;
    M68kCPU cpu(mem);
    // Program: loop 5x adding 3 to D0, then ADDQ #1, then STOP
    //   +0:  MOVEQ #0, D0        (0x7000)
    //   +2:  MOVEQ #4, D1        (0x7204)
    //   +4:  ADDQ.L #3, D0       (0x5680)   <-- loop body
    //   +6:  DBRA D1, -4         (0x51C9 FFFC)
    //   +10: ADDQ.L #1, D0       (0x5280)   <-- Run-to-Cursor target
    //   +12: ADDQ.L #2, D0       (0x5480)
    //   +14: STOP #$2700
    uint32_t base = 0x040C00u, pc = base;
    emit16(mem, pc, 0x7000);
    emit16(mem, pc, 0x7204);
    uint32_t loopAddr = pc;
    emit16(mem, pc, 0x5680);
    emit16(mem, pc, 0x51C9); emit16(mem, pc, 0xFFFC);
    uint32_t target = pc;
    emit16(mem, pc, 0x5280);
    emit16(mem, pc, 0x5480);
    emitStop(mem, pc);

    // 1. Unset: zero-overhead fast path, no stop
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);
    cpu.pc = base;
    cpu.halted = false;
    cpu.run(200);
    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 18u); // 5*3 + 1 + 2
    EXPECT_FALSE(cpu.hitBreakpoint);

    // 2. Run to Cursor stops exactly BEFORE the target, after the full loop, and auto-clears
    cpu.pc = base;
    cpu.halted = false;
    cpu.d[0] = 0u;
    cpu.setTempBreakpoint(target);
    EXPECT_EQ(cpu.tempBreakpoint(), target);
    cpu.run(200);
    EXPECT_TRUE(cpu.hitBreakpoint);
    EXPECT_TRUE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.lastBreakpointPc, target);
    EXPECT_EQ(cpu.pc & 0x00FFFFFFu, target);
    EXPECT_EQ(cpu.d[0], 15u);
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);   // one-shot!
    EXPECT_FALSE(cpu.halted);

    // 3. Unacknowledged stop holds position; after acknowledging, resume runs to completion
    EXPECT_EQ(cpu.run(200), 0);
    EXPECT_EQ(cpu.pc & 0x00FFFFFFu, target);
    cpu.hitBreakpoint = false;
    cpu.hitTempBreakpoint = false;
    cpu.run(200);
    EXPECT_FALSE(cpu.hitBreakpoint);
    EXPECT_FALSE(cpu.hitTempBreakpoint);
    EXPECT_TRUE(cpu.halted);
    EXPECT_EQ(cpu.d[0], 18u);
    EXPECT_TRUE(cpu.breakpoints().empty());

    // 4. Run to Cursor on a loop-body address stops on the FIRST arrival (not the starting PC)
    cpu.pc = loopAddr;
    cpu.halted = false;
    cpu.d[0] = 0u;
    cpu.d[1] = 2u;
    cpu.setTempBreakpoint(loopAddr);
    cpu.run(200);
    EXPECT_TRUE(cpu.hitTempBreakpoint);
    EXPECT_EQ(cpu.pc & 0x00FFFFFFu, loopAddr);
    EXPECT_EQ(cpu.d[0], 3u); // executed the body exactly once before re-arriving

    // 5. clearBreakpoints() also cancels a pending Run to Cursor
    cpu.setTempBreakpoint(target);
    cpu.clearBreakpoints();
    EXPECT_EQ(cpu.tempBreakpoint(), 0u);
}

TEST(M68kPerfTest, DebuggerMemoryQuickJumpTargetsResolveZonesAndStacks) {
    Memory mem;
    // Memory::reset() sets ApplZone to HEAP_BASE; SysZone is unset -> HEAP_BASE fallback
    auto t = mem.quickJumpTargets(0x003AFF00u, 0x003D0000u, 0x00500000u);
    ASSERT_EQ(t.size(), 8u);
    const char* labels[8] = {"LowMem $0000", "SysHeap", "AppHeap", "Framebuffer", "VRAM", "68k A7", "68k A5", "PPC r1"};
    for (size_t i = 0; i < t.size(); ++i) {
        EXPECT_STREQ(t[i].label, labels[i]);
        EXPECT_NE(t[i].tip, nullptr);
    }
    EXPECT_EQ(t[0].addr, 0u);
    EXPECT_EQ(t[1].addr, HEAP_BASE);
    EXPECT_EQ(t[2].addr, HEAP_BASE);
    EXPECT_EQ(t[3].addr, mem.activeScreenBase());
    EXPECT_EQ(t[4].addr, COLOR_VRAM_BASE);
    EXPECT_EQ(t[5].addr, 0x003AFF00u);
    EXPECT_EQ(t[6].addr, 0x003D0000u);
    EXPECT_EQ(t[7].addr, 0x00500000u);
    // Live SysZone / ApplZone low-memory globals win; 24-bit masking and out-of-RAM stacks clamp to 0
    mem.write32(lm::SysZone, 0x00021000u);
    mem.write32(lm::ApplZone, 0x00431000u);
    t = mem.quickJumpTargets(0xFF3AFF00u, 0x0F000000u, 0u);
    EXPECT_EQ(t[1].addr, 0x00021000u);
    EXPECT_EQ(t[2].addr, 0x00431000u);
    EXPECT_EQ(t[5].addr, 0x003AFF00u);
    EXPECT_EQ(t[6].addr, 0u);
    // Garbage zone pointers fall back to the pools
    mem.write32(lm::ApplZone, 0x00000010u);
    EXPECT_EQ(mem.quickJumpTargets(0, 0, 0)[2].addr, HEAP2_BASE);
}

} // namespace
} // namespace mac
